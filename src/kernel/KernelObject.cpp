#include "kernel/KernelObject.hpp"

#include <algorithm>
#include <ostream>
#include <utility>

#include "common/Errors.hpp"

KernelObject::KernelObject(std::string name) : name_(std::move(name)) {
    if (name_.empty()) {
        throw SchedulingError("a kernel object needs a name");
    }
}

void KernelObject::addWaiter(int task) {
    if (std::find(waiters_.begin(), waiters_.end(), task) != waiters_.end()) {
        throw KernelError("task " + std::to_string(task) + " already waits on '" + name_ + "'");
    }
    waiters_.push_back(task);
    mostWaiters_ = std::max(mostWaiters_, static_cast<int>(waiters_.size()));
}

void KernelObject::removeWaiter(int task) {
    const auto found = std::find(waiters_.begin(), waiters_.end(), task);
    if (found == waiters_.end()) {
        throw KernelError("task " + std::to_string(task) + " does not wait on '" + name_ + "'");
    }
    waiters_.erase(found);
}

std::ostream& operator<<(std::ostream& os, const KernelObject& object) {
    os << object.name_ << ": ";
    object.printDetails(os);
    os << ", " << object.waiters_.size() << " waiting (most ever " << object.mostWaiters_ << ")";
    return os;
}