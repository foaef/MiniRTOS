#pragma once

#include <iosfwd>
#include <memory>
#include <string>

#include "kernel/TaskSpec.hpp"

class Hal;
class VehicleState;

// The states a task moves through; only the kernel changes them.
//   DELAYED --(wake time reached)-+                         +--(job done, periodic)--> DELAYED
//                                 +--> READY --(picked)--> RUNNING
//   BLOCKED --(object given)------+      ^                  |  +--(job done, event)-----> BLOCKED
//                                        +---(preempted)----+
// DELAYED waits for a time, BLOCKED waits for a kernel object: for its next event (a
// semaphore, no job yet), or, in the middle of a job, for a mutex held by another task.
enum class TaskState { READY, RUNNING, DELAYED, BLOCKED };

std::ostream& operator<<(std::ostream& os, TaskState state);

// A task does its work in jobs; every job needs `wcet` ticks of CPU. A job is started
// either by time or by an event:
//   - periodic: when a job is done the task sleeps with delayUntil(release + period), like
//     vTaskDelayUntil in FreeRTOS; a job finished after its next release wakes it at once
//   - event-driven: when a job is done the task blocks on a kernel object (e.g. the brake
//     interrupt's semaphore); the next job starts when the object is given
// The kernel decides which of the two applies; the task only provides the transitions.
// The kernel part (states, jobs, deadlines) is the same for every task and lives here;
// what a task actually does is in the derived classes.
class Task {
    TaskSpec spec_;
    TaskState state_ = TaskState::DELAYED;
    int priority_;           // effective priority: the base one, or a higher inherited one
    bool holdsLock_ = false; // the current job holds its mutex
    int wakeAt_ = 0;      // DELAYED until this tick; the first job is released at tick 0
    int releasedAt_ = 0;  // release time of the current job (when it was meant to start)
    int remaining_ = 0;   // CPU ticks the current job still needs (0 = no job)
    bool missed_ = false; // the current job already missed its deadline
    int jobs_ = 0;
    int misses_ = 0;
    int preemptions_ = 0;  // times a more important task took the CPU from this one
    int lateFinishes_ = 0; // jobs that finished after their next release time
    int lockWaits_ = 0;    // times the job had to wait for its mutex
    int inheritances_ = 0; // times this task ran with a borrowed (inherited) priority
    int worstResponse_ = 0;

    // What the task does when a job finishes.
    virtual void execute(Hal& hal, VehicleState& vehicle) = 0;
    // What the task does when a job misses its deadline (default: nothing).
    virtual void onDeadlineMiss(Hal& hal, VehicleState& vehicle);
    // Extra text for operator<< (the task's own settings).
    virtual void printSettings(std::ostream& os) const = 0;

    // Throws KernelError unless the task is in `expected` (a kernel bug otherwise).
    void require(TaskState expected, const char* action) const;

    void startJob(int releaseTime);  // -> READY with a new job

protected:
    explicit Task(TaskSpec spec);
    Task(const Task&) = default;
    Task& operator=(const Task&) = default;

public:
    virtual ~Task() = default;
    virtual std::unique_ptr<Task> clone() const = 0;

    const TaskSpec& spec() const { return spec_; }
    TaskState state() const { return state_; }
    int priority() const { return priority_; }  // effective priority, used by the scheduler
    bool hasJob() const { return remaining_ > 0; }
    bool isOverdue() const { return hasJob() && missed_; }  // past its deadline, still not done
    bool holdsLock() const { return holdsLock_; }
    int misses() const { return misses_; }

    // Kernel side: the timer service, the scheduler and the kernel objects call these.
    bool wakeIfDue(int now);         // DELAYED -> READY when the wake time has come
    void releaseByEvent(int now);    // BLOCKED -> READY: the object it waited for was given
    void checkDeadline(int now, Hal& hal, VehicleState& vehicle);
    void dispatch();  // READY -> RUNNING
    void preempt();   // RUNNING -> READY
    // One tick of CPU (must be RUNNING). Returns true when the job is done: the task's
    // work has run, and the kernel must then call sleepUntilNextPeriod or block.
    bool runOneTick(int now, Hal& hal, VehicleState& vehicle);
    void sleepUntilNextPeriod(int now);  // RUNNING -> DELAYED (delayUntil)
    void block();                        // RUNNING (or new) -> BLOCKED

    // Mutex side: a job that uses a mutex must hold it before it can run.
    void waitForLock();  // READY (job not started) -> BLOCKED: the mutex is taken
    void takeLock();     // the job now holds its mutex; BLOCKED -> READY if it was waiting
    void dropLock();     // the job gave the mutex back; any inherited priority ends
    // Priority inheritance: run at least at `donorPriority` while holding the mutex.
    void inheritPriority(int donorPriority);

    friend std::ostream& operator<<(std::ostream& os, const Task& task);
};