#pragma once

#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

// Something a task can wait for (block on). The kernel keeps them in a list and refers
// to tasks by their index, so a kernel object never holds pointers to tasks.
//   tryAcquire: a task asks for the object; true means it got it and can go on
//   release:    the object is given back (by a task, or by an interrupt: FROM_ISR)
// When an object is released, the kernel offers it to its most important waiting task.
class KernelObject {
    std::string name_;
    std::vector<int> waiters_;  // indices of the tasks BLOCKED on this object
    int mostWaiters_ = 0;       // the longest the wait list ever was

    // The object's own state, for operator<<.
    virtual void printDetails(std::ostream& os) const = 0;

protected:
    explicit KernelObject(std::string name);
    KernelObject(const KernelObject&) = default;
    KernelObject& operator=(const KernelObject&) = default;

public:
    static constexpr int FROM_ISR = -1;  // the "task" that releases an object from an interrupt

    virtual ~KernelObject() = default;
    virtual std::unique_ptr<KernelObject> clone() const = 0;

    virtual bool available() const = 0;  // would tryAcquire succeed right now?
    virtual bool tryAcquire(int task) = 0;
    virtual void release(int task) = 0;

    const std::string& name() const { return name_; }
    const std::vector<int>& waiters() const { return waiters_; }
    void addWaiter(int task);
    void removeWaiter(int task);

    friend std::ostream& operator<<(std::ostream& os, const KernelObject& object);
};