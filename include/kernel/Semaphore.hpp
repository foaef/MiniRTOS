#pragma once

#include <iosfwd>
#include <memory>
#include <string>

#include "kernel/KernelObject.hpp"

// A counting semaphore: a counter of events that happened and were not handled yet.
// An interrupt gives it (release), a task takes it (tryAcquire) and handles one event.
// The count never goes above maxCount; an event that arrives when it is full is lost,
// which is counted, because a lost brake interrupt would be a safety problem.
class Semaphore final : public KernelObject {
    int count_ = 0;
    int maxCount_;
    int gives_ = 0;
    int takes_ = 0;
    int lost_ = 0;

    void printDetails(std::ostream& os) const override;

public:
    Semaphore(std::string name, int maxCount);
    std::unique_ptr<KernelObject> clone() const override;

    bool available() const override { return count_ > 0; }
    bool tryAcquire(int task) override;
    void release(int task) override;
};