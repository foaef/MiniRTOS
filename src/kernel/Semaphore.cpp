#include "kernel/Semaphore.hpp"

#include <ostream>
#include <utility>

#include "common/Errors.hpp"

Semaphore::Semaphore(std::string name, int maxCount) : KernelObject(std::move(name)), maxCount_(maxCount) {
    if (maxCount_ < 1) {
        throw SchedulingError("semaphore '" + this->name() + "' needs a max count of at least 1");
    }
}

std::unique_ptr<KernelObject> Semaphore::clone() const { return std::make_unique<Semaphore>(*this); }

bool Semaphore::tryAcquire(int /*task*/) {
    if (count_ == 0) {
        return false;
    }
    count_--;
    takes_++;
    return true;
}

void Semaphore::release(int /*task*/) {
    gives_++;
    if (count_ < maxCount_) {
        count_++;
    } else {
        lost_++;
    }
}

void Semaphore::printDetails(std::ostream& os) const {
    os << "semaphore, count " << count_ << "/" << maxCount_ << ", given " << gives_ << ", taken " << takes_
       << ", lost " << lost_;
}