#include "kernel/Mutex.hpp"

#include <ostream>
#include <utility>

#include "common/Errors.hpp"

Mutex::Mutex(std::string name) : KernelObject(std::move(name)) {}

std::unique_ptr<KernelObject> Mutex::clone() const { return std::make_unique<Mutex>(*this); }

bool Mutex::tryAcquire(int task) {
    if (isLocked()) {
        contended_++;
        return false;
    }
    owner_ = task;
    locks_++;
    return true;
}

void Mutex::release(int task) {
    if (task != owner_) {
        const std::string who = task == FROM_ISR ? "an interrupt" : "task " + std::to_string(task);
        throw KernelError(who + " cannot unlock mutex '" + name() + "': it does not own it");
    }
    owner_ = FREE;
}

int Mutex::owner() const {
    if (!isLocked()) {
        throw KernelError("mutex '" + name() + "' has no owner");
    }
    return owner_;
}

void Mutex::printDetails(std::ostream& os) const {
    os << "mutex, ";
    if (isLocked()) {
        os << "held by task " << owner_;
    } else {
        os << "free";
    }
    os << ", locked " << locks_ << " times, contended " << contended_ << " times";
}
