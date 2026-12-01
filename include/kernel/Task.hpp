#pragma once

#include <iosfwd>
#include <memory>
#include <string>

#include "kernel/TaskSpec.hpp"

class Hal;
class VehicleState;

// The states a task moves through; only the kernel changes them.
//   DELAYED --(wake time reached)--> READY --(picked)--> RUNNING --(job done)--> DELAYED
//                                      ^                    |
//                                      +----(preempted)-----+
enum class TaskState { READY, RUNNING, DELAYED };

std::ostream& operator<<(std::ostream& os, TaskState state);

// A periodic task. Every job needs `wcet` ticks of CPU; when it is done the task
// sleeps with delayUntil(release + period), like vTaskDelayUntil in FreeRTOS. If a job
// finishes after its next release time, the task wakes again at once to catch up.
// The kernel part (states, jobs, deadlines) is the same for every task and lives here;
// what a task actually does is in the derived classes.
class Task {
    TaskSpec spec_;
    TaskState state_ = TaskState::DELAYED;
    int wakeAt_ = 0;      // DELAYED until this tick; the first job is released at tick 0
    int releasedAt_ = 0;  // release time of the current job (when it was meant to start)
    int remaining_ = 0;   // CPU ticks the current job still needs
    bool missed_ = false; // the current job already missed its deadline
    int jobs_ = 0;
    int misses_ = 0;
    int preemptions_ = 0;  // times a more important task took the CPU from this one
    int lateFinishes_ = 0; // jobs that finished after their next release time
    int worstResponse_ = 0;

    // What the task does when a job finishes.
    virtual void execute(Hal& hal, VehicleState& vehicle) = 0;
    // What the task does when a job misses its deadline (default: nothing).
    virtual void onDeadlineMiss(Hal& hal, VehicleState& vehicle);
    // Extra text for operator<< (the task's own settings).
    virtual void printSettings(std::ostream& os) const = 0;

    // Throws KernelError unless the task is in `expected` (a kernel bug otherwise).
    void require(TaskState expected, const char* action) const;

    // The job got all its CPU time: record it, do the work, sleep until the next release.
    void finishJob(int now, Hal& hal, VehicleState& vehicle);

protected:
    explicit Task(TaskSpec spec);
    Task(const Task&) = default;
    Task& operator=(const Task&) = default;

public:
    virtual ~Task() = default;
    virtual std::unique_ptr<Task> clone() const = 0;

    const TaskSpec& spec() const { return spec_; }
    TaskState state() const { return state_; }
    int misses() const { return misses_; }

    // Kernel side: the timer service and the scheduler call these.
    bool wakeIfDue(int now);  // DELAYED -> READY when the wake time has come; starts a new job
    void checkDeadline(int now, Hal& hal, VehicleState& vehicle);
    void dispatch();  // READY -> RUNNING
    void preempt();   // RUNNING -> READY
    void runOneTick(int now, Hal& hal, VehicleState& vehicle);  // must be RUNNING

    friend std::ostream& operator<<(std::ostream& os, const Task& task);
};
