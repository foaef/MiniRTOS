#pragma once

#include <cstddef>
#include <iosfwd>
#include <memory>
#include <vector>

#include "kernel/Task.hpp"
#include "kernel/TraceLog.hpp"

class Hal;
class VehicleState;

// The RTOS kernel: owns the tasks, runs the timer service and the scheduler.
// Every tick (1 ms) it:
//   1. timer service: wakes every DELAYED task whose wake time has come (-> READY)
//   2. checks deadlines (a late task gets a chance to react, e.g. cut the motor)
//   3. scheduler: the most important READY or RUNNING task gets the CPU; if that is not
//      the task that was running, the running one is preempted (-> READY)
//   4. runs that task for one tick; when its job is done it goes back to DELAYED
// Every task must have its own priority, so "the most important task" is always clear.
class Kernel {
    std::vector<std::unique_ptr<Task>> tasks_;
    TraceLog trace_;
    int now_ = 0;
    int running_ = -1;  // index of the RUNNING task, -1 when the CPU is idle
    int idleTicks_ = 0;
    int switches_ = 0;  // context switches: how often the CPU moved to another task

    void wakeDueTasks();
    int pickNext() const;  // index of the most important READY or RUNNING task, -1 if none
    void switchTo(int next);

public:
    explicit Kernel(std::size_t traceCapacity);
    Kernel(const Kernel& other);
    Kernel& operator=(Kernel other);
    ~Kernel() = default;

    // Throws SchedulingError when the name or the priority is already used.
    void addTask(std::unique_ptr<Task> task);

    void tick(Hal& hal, VehicleState& state);

    // Worst response time of each task, worked out on paper (response time analysis):
    //   R = wcet + sum over more important tasks of ceil(R / their period) * their wcet,
    // repeated until R stops changing. Stops early once R passes the deadline.
    std::vector<int> responseTimeBounds() const;
    bool isSchedulable() const;  // every bound fits its deadline

    double cpuLoad() const;
    int totalMisses() const;

    friend void swap(Kernel& first, Kernel& second) noexcept;
    friend std::ostream& operator<<(std::ostream& os, const Kernel& kernel);
};
