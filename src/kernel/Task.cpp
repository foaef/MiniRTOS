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
    }
    return os << "UNKNOWN";
}

Task::Task(TaskSpec spec) : spec_(std::move(spec)) {}

void Task::onDeadlineMiss(Hal& /*hal*/, VehicleState& /*vehicle*/) {}

void Task::require(TaskState expected, const char* action) const {
    if (state_ != expected) {
        std::ostringstream message;
        message << "cannot " << action << " task '" << spec_.name() << "': it is " << state_;
        throw KernelError(message.str());
    }
}

bool Task::wakeIfDue(int now) {
    if (state_ != TaskState::DELAYED || now < wakeAt_) {
        return false;
    }
    state_ = TaskState::READY;
    releasedAt_ = wakeAt_;  // measured from when the job should have started
    remaining_ = spec_.wcet();
    missed_ = false;
    jobs_++;
    return true;
}

void Task::checkDeadline(int now, Hal& hal, VehicleState& vehicle) {
    if (state_ != TaskState::DELAYED && !missed_ && now >= releasedAt_ + spec_.deadline()) {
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

void Task::runOneTick(int now, Hal& hal, VehicleState& vehicle) {
    require(TaskState::RUNNING, "run");
    remaining_--;
    if (remaining_ == 0) {
        finishJob(now, hal, vehicle);
    }
}

void Task::finishJob(int now, Hal& hal, VehicleState& vehicle) {
    const int finishedAt = now + 1;  // the job used the whole tick `now`
    worstResponse_ = std::max(worstResponse_, finishedAt - releasedAt_);
    execute(hal, vehicle);

    // delayUntil(release + period): if that time has already passed, wake at once.
    wakeAt_ = releasedAt_ + spec_.period();
    if (wakeAt_ < finishedAt) {
        lateFinishes_++;
    }
    state_ = TaskState::DELAYED;
}

std::ostream& operator<<(std::ostream& os, const Task& task) {
    os << task.spec_ << "\n    state=" << task.state_ << " jobs=" << task.jobs_ << " missed=" << task.misses_
       << " preempted=" << task.preemptions_ << " late finishes=" << task.lateFinishes_
       << " worst response=" << task.worstResponse_ << " | ";
    task.printSettings(os);
    return os;
}
