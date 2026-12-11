#pragma once

#include <iosfwd>
#include <memory>
#include <string>

#include "kernel/KernelObject.hpp"

// A mutex guards something only one task may use at a time (here: the motor output).
// Unlike a semaphore it has an owner: only the task that locked it may unlock it, and an
// interrupt can never release it. Because of the owner, the kernel can apply priority
// inheritance: while a more important task waits for the mutex, the owner runs with that
// task's priority, so a medium-priority task cannot keep the owner (and the waiter) off the
// CPU. Without it, the waiter would suffer "priority inversion".
class Mutex final : public KernelObject {
    static constexpr int FREE = -1;

    int owner_ = FREE;    // index of the task holding the mutex
    int locks_ = 0;       // times it was locked
    int contended_ = 0;   // times a task found it already locked and had to wait

    void printDetails(std::ostream& os) const override;

public:
    explicit Mutex(std::string name);
    std::unique_ptr<KernelObject> clone() const override;

    bool available() const override { return !isLocked(); }
    bool tryAcquire(int task) override;
    void release(int task) override;  // throws KernelError unless `task` is the owner

    bool isLocked() const { return owner_ != FREE; }
    int owner() const;  // throws KernelError when the mutex is free
};
