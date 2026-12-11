#include "kernel/TaskSpec.hpp"

#include <ostream>
#include <utility>

#include "common/Errors.hpp"

TaskSpec::TaskSpec(std::string name, std::string type, int priority, int period, int wcet, int deadline,
                   std::string trigger, std::string lock)
    : name_(std::move(name)),
      type_(std::move(type)),
      priority_(priority),
      period_(period),
      wcet_(wcet),
      deadline_(deadline),
      trigger_(std::move(trigger)),
      lock_(std::move(lock)) {
    if (wcet_ <= 0 || wcet_ > deadline_ || deadline_ > period_) {
        throw ConfigError("task '" + name_ + "': need 0 < wcet <= deadline <= period");
    }
}

std::ostream& operator<<(std::ostream& os, const TaskSpec& spec) {
    os << spec.name_ << " (" << spec.type_ << ") priority=" << spec.priority_;
    if (spec.trigger_.empty()) {
        os << " period=" << spec.period_;
    } else {
        os << " on " << spec.trigger_ << " (events at least " << spec.period_ << " apart)";
    }
    os << " wcet=" << spec.wcet_ << " deadline=" << spec.deadline_;
    if (!spec.lock_.empty()) {
        os << " uses " << spec.lock_;
    }
    return os;
}