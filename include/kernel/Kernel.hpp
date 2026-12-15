#pragma once

#include <cstddef>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

#include "kernel/KernelObject.hpp"
#include "kernel/Task.hpp"
#include "kernel/TraceLog.hpp"

class Hal;
class VehicleState;

// The RTOS kernel: owns the tasks and the kernel objects, runs the timer service and
// the scheduler. Every tick (1 ms) it:
//   1. timer service: wakes every DELAYED task whose wake time has come (-> READY)
//   2. checks deadlines (a late task gets a chance to react, e.g. cut the motor)
//   3. scheduler: the most important READY or RUNNING task gets the CPU; if that is not
//      the task that was running, the running one is preempted (-> READY)
//   4. runs that task for one tick; when its job is done the task sleeps until its next
//      period (DELAYED) or, if it is event-driven, waits for its next event (BLOCKED)
//   5. kicks the hardware watchdog, but only if no task is overdue; a kernel that falls
//      behind stops kicking, and the watchdog then stops the motor
// Interrupts can arrive between ticks (giveFromIsr) and make a BLOCKED task READY.
// Every task must have its own priority, so "the most important task" is always clear.
class Kernel {
    std::vector<std::unique_ptr<Task>> tasks_;
    std::vector<int> triggers_;  // per task: the kernel object that starts its jobs, -1 = periodic
    std::vector<int> locks_;     // per task: the mutex its jobs must hold, -1 = none
    std::vector<std::unique_ptr<KernelObject>> objects_;
    TraceLog trace_;
    int now_ = 0;
    int running_ = -1;  // index of the RUNNING task, -1 when the CPU is idle
    int idleTicks_ = 0;
    int switches_ = 0;  // context switches: how often the CPU moved to another task
    int unkickedTicks_ = 0;  // ticks in which the watchdog was not kicked (a task was overdue)

    void wakeDueTasks();
    int pickNext() const;  // index of the most important READY or RUNNING task, -1 if none
    void switchTo(int next);
    void finishJob(int task);  // the task's job is done: sleep or wait for the next event
    // Event-driven task: take its next event now if one is waiting, otherwise block.
    void waitForEvent(int task, int releaseTime);
    // Offers a released object to its waiting tasks, the most important first.
    void handOff(int object, int releaseTime);
    int mostImportantWaiter(const KernelObject& object) const;
    // Puts `task` on the object's wait list (it is already BLOCKED).
    void waitOn(int object, int task);
    // Priority inheritance: if the object is a locked mutex, its owner runs at the priority
    // of the most important task waiting for it.
    void applyInheritance(const KernelObject& object);
    // The picked task may run only if it holds its mutex; false means it had to wait for it.
    bool acquireLock(int task);
    void releaseLock(int task);  // at the end of the job
    void addObject(std::unique_ptr<KernelObject> object);
    // The longest a task can wait for a mutex held by a less important task (one whole job
    // of that task, with priority inheritance).
    int blockingTime(const TaskSpec& spec) const;

public:
    explicit Kernel(std::size_t traceCapacity);
    Kernel(const Kernel& other);
    Kernel& operator=(Kernel other);
    ~Kernel() = default;

    // Throws SchedulingError when the name is already used or the max count is below 1.
    void addSemaphore(const std::string& name, int maxCount);
    // Throws SchedulingError when the name is already used.
    void addMutex(const std::string& name);
    // The index of the kernel object called `name`; throws SchedulingError if there is none.
    int objectId(const std::string& name) const;

    // Throws SchedulingError when the name or the priority is already used, or when the
    // task's "on" object is not a semaphore or its "uses" object is not a mutex.
    void addTask(std::unique_ptr<Task> task);

    void tick(Hal& hal, VehicleState& state);
    // Called from an interrupt handler: gives the object, waking a task that waits for it.
    void giveFromIsr(int object);

    // Worst response time of each task, worked out on paper (response time analysis):
    //   R = wcet + B + sum over more important tasks of ceil(R / their period) * their wcet,
    // repeated until R stops changing. B is the blocking time (see blockingTime).
    // Stops early once R passes the deadline.
    std::vector<int> responseTimeBounds() const;
    bool isSchedulable() const;  // every bound fits its deadline

    double cpuLoad() const;
    int totalMisses() const;

    friend void swap(Kernel& first, Kernel& second) noexcept;
    friend std::ostream& operator<<(std::ostream& os, const Kernel& kernel);
};