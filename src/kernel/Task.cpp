#include "kernel/Task.hpp"

#include <algorithm>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

#include "common/Errors.hpp"

std::ostream& operator<<(std::ostream& os, TaskState state) {
    switch (state) {
        case TaskState::READY: return os << "READY";
        case TaskState::RUNNING: return os << "RUNNING";
        case TaskState::DELAYED: return os << "DELAYED";
        case TaskState::BLOCKED: return os << "BLOCKED";
    }
    return os << "UNKNOWN";
}

Task::Task(TaskSpec spec) : spec_(std::move(spec)), priority_(spec_.priority()) {}

void Task::onDeadlineMiss(Hal& /*hal*/, VehicleState& /*vehicle*/) {}

void Task::require(TaskState expected, const char* action) const {
    if (state_ != expected) {
        std::ostringstream message;
        message << "cannot " << action << " task '" << spec_.name() << "': it is " << state_;
        throw KernelError(message.str());
    }
}

void Task::startJob(int releaseTime) {
    state_ = TaskState::READY;
    releasedAt_ = releaseTime;
    remaining_ = spec_.wcet();
    missed_ = false;
    jobs_++;
}

bool Task::wakeIfDue(int now) {
    if (state_ != TaskState::DELAYED || now < wakeAt_) {
        return false;
    }
    startJob(wakeAt_);  // measured from when the job should have started
    return true;
}

void Task::releaseByEvent(int now) {
    require(TaskState::BLOCKED, "release");
    startJob(now);
}

void Task::checkDeadline(int now, Hal& hal, VehicleState& vehicle) {
    if (hasJob() && !missed_ && now >= releasedAt_ + spec_.deadline()) {
        missed_ = true;
        misses_++;
        onDeadlineMiss(hal, vehicle);
    }
}

void Task::dispatch() {
    require(TaskState::READY, "dispatch");
    state_ = TaskState::RUNNING;
}

void Task::preempt() {
    require(TaskState::RUNNING, "preempt");
    state_ = TaskState::READY;
    preemptions_++;
}

bool Task::runOneTick(int now, Hal& hal, VehicleState& vehicle) {
    require(TaskState::RUNNING, "run");
    remaining_--;
    if (remaining_ > 0) {
        return false;
    }
    const int finishedAt = now + 1;  // the job used the whole tick `now`
    worstResponse_ = std::max(worstResponse_, finishedAt - releasedAt_);
    execute(hal, vehicle);
    return true;
}

void Task::sleepUntilNextPeriod(int now) {
    require(TaskState::RUNNING, "put to sleep");
    // delayUntil(release + period): if that time has already passed, wake at once.
    wakeAt_ = releasedAt_ + spec_.period();
    if (wakeAt_ < now + 1) {
        lateFinishes_++;
    }
    state_ = TaskState::DELAYED;
}

void Task::block() {
    if (state_ == TaskState::READY || state_ == TaskState::BLOCKED || hasJob()) {
        std::ostringstream message;
        message << "cannot block task '" << spec_.name() << "': it is " << state_;
        throw KernelError(message.str());
    }
    state_ = TaskState::BLOCKED;
}

void Task::waitForLock() {
    require(TaskState::READY, "make wait for its mutex");
    if (holdsLock_) {
        throw KernelError("task '" + spec_.name() + "' waits for a mutex it already holds");
    }
    state_ = TaskState::BLOCKED;
    lockWaits_++;
}

void Task::takeLock() {
    if (!hasJob() || holdsLock_) {
        throw KernelError("task '" + spec_.name() + "' cannot take its mutex now");
    }
    holdsLock_ = true;
    if (state_ == TaskState::BLOCKED) {
        state_ = TaskState::READY;  // it was waiting for the mutex: its job can go on
    }
}

void Task::dropLock() {
    if (!holdsLock_) {
        throw KernelError("task '" + spec_.name() + "' gives back a mutex it does not hold");
    }
    holdsLock_ = false;
    priority_ = spec_.priority();
}

void Task::inheritPriority(int donorPriority) {
    if (!holdsLock_) {
        throw KernelError("task '" + spec_.name() + "' can only inherit a priority while holding a mutex");
    }
    if (donorPriority > priority_) {
        priority_ = donorPriority;
        inheritances_++;
    }
}

std::ostream& operator<<(std::ostream& os, const Task& task) {
    os << task.spec_ << "\n    state=" << task.state_ << " jobs=" << task.jobs_ << " missed=" << task.misses_
       << " preempted=" << task.preemptions_ << " late finishes=" << task.lateFinishes_;
    if (!task.spec_.lock().empty()) {
        os << " waited for mutex=" << task.lockWaits_ << " inherited priority=" << task.inheritances_;
    }
    os << " worst response=" << task.worstResponse_ << " | ";
    task.printSettings(os);
    return os;
}