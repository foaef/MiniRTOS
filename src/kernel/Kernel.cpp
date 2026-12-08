#include "kernel/Kernel.hpp"

#include <iomanip>
#include <ostream>
#include <utility>

#include "common/Errors.hpp"
#include "kernel/Semaphore.hpp"

Kernel::Kernel(std::size_t traceCapacity) : trace_(traceCapacity) {}

Kernel::Kernel(const Kernel& other)
    : triggers_(other.triggers_),
      trace_(other.trace_),
      now_(other.now_),
      running_(other.running_),
      idleTicks_(other.idleTicks_),
      switches_(other.switches_) {
    tasks_.reserve(other.tasks_.size());
    for (const auto& task : other.tasks_) {
        tasks_.push_back(task->clone());
    }
    objects_.reserve(other.objects_.size());
    for (const auto& object : other.objects_) {
        objects_.push_back(object->clone());
    }
}

Kernel& Kernel::operator=(Kernel other) {
    swap(*this, other);
    return *this;
}

void swap(Kernel& first, Kernel& second) noexcept {
    using std::swap;
    swap(first.tasks_, second.tasks_);
    swap(first.triggers_, second.triggers_);
    swap(first.objects_, second.objects_);
    swap(first.trace_, second.trace_);
    swap(first.now_, second.now_);
    swap(first.running_, second.running_);
    swap(first.idleTicks_, second.idleTicks_);
    swap(first.switches_, second.switches_);
}

void Kernel::addSemaphore(const std::string& name, int maxCount) {
    for (const auto& object : objects_) {
        if (object->name() == name) {
            throw SchedulingError("two kernel objects are called '" + name + "'");
        }
    }
    objects_.push_back(std::make_unique<Semaphore>(name, maxCount));
}

int Kernel::objectId(const std::string& name) const {
    for (std::size_t i = 0; i < objects_.size(); i++) {
        if (objects_[i]->name() == name) {
            return static_cast<int>(i);
        }
    }
    throw SchedulingError("there is no kernel object called '" + name + "'");
}

void Kernel::addTask(std::unique_ptr<Task> task) {
    for (const auto& existing : tasks_) {
        if (existing->spec().name() == task->spec().name()) {
            throw SchedulingError("two tasks are called '" + task->spec().name() + "'");
        }
        if (existing->spec().priority() == task->spec().priority()) {
            throw SchedulingError("'" + existing->spec().name() + "' and '" + task->spec().name() +
                                  "' have the same priority");
        }
    }
    const std::string& trigger = task->spec().trigger();
    const int object = trigger.empty() ? -1 : objectId(trigger);
    tasks_.push_back(std::move(task));
    triggers_.push_back(object);
    if (object >= 0) {
        tasks_.back()->block();  // an event-driven task starts by waiting for its first event
        waitForEvent(static_cast<int>(tasks_.size()) - 1, now_);
    }
}

void Kernel::wakeDueTasks() {
    for (const auto& task : tasks_) {
        task->wakeIfDue(now_);
    }
}

int Kernel::pickNext() const {
    int best = -1;
    for (std::size_t i = 0; i < tasks_.size(); i++) {
        const Task& task = *tasks_[i];
        if (task.state() != TaskState::READY && task.state() != TaskState::RUNNING) {
            continue;
        }
        if (best < 0 || task.spec().priority() > tasks_[static_cast<std::size_t>(best)]->spec().priority()) {
            best = static_cast<int>(i);
        }
    }
    return best;
}

// A context switch: the running task (if any) goes back to READY, the new one becomes
// RUNNING. On the Pico this is where the CPU registers would be saved and restored.
void Kernel::switchTo(int next) {
    if (running_ >= 0) {
        tasks_[static_cast<std::size_t>(running_)]->preempt();
    }
    if (next >= 0) {
        tasks_[static_cast<std::size_t>(next)]->dispatch();
        switches_++;
    }
    running_ = next;
}

void Kernel::tick(Hal& hal, VehicleState& state) {
    wakeDueTasks();
    for (const auto& task : tasks_) {
        task->checkDeadline(now_, hal, state);
    }

    const int next = pickNext();
    if (next != running_) {
        switchTo(next);
    }

    if (running_ < 0) {
        idleTicks_++;
        trace_.record(-1);
    } else {
        trace_.record(running_);
        Task& task = *tasks_[static_cast<std::size_t>(running_)];
        if (task.runOneTick(now_, hal, state)) {
            finishJob(running_);
            running_ = -1;  // its job is done; the CPU is free again
        }
    }
    now_++;
}

void Kernel::giveFromIsr(int object) {
    objects_.at(static_cast<std::size_t>(object))->release(KernelObject::FROM_ISR);
    handOff(object, now_);
}

void Kernel::finishJob(int task) {
    if (triggers_[static_cast<std::size_t>(task)] < 0) {
        tasks_[static_cast<std::size_t>(task)]->sleepUntilNextPeriod(now_);
    } else {
        tasks_[static_cast<std::size_t>(task)]->block();
        waitForEvent(task, now_ + 1);
    }
}

void Kernel::waitForEvent(int task, int releaseTime) {
    KernelObject& object = *objects_[static_cast<std::size_t>(triggers_[static_cast<std::size_t>(task)])];
    if (object.tryAcquire(task)) {
        tasks_[static_cast<std::size_t>(task)]->releaseByEvent(releaseTime);  // an event was already waiting
    } else {
        object.addWaiter(task);
    }
}

void Kernel::handOff(int object, int releaseTime) {
    KernelObject& target = *objects_[static_cast<std::size_t>(object)];
    while (!target.waiters().empty()) {
        const int task = mostImportantWaiter(target);
        if (!target.tryAcquire(task)) {
            return;
        }
        target.removeWaiter(task);
        tasks_[static_cast<std::size_t>(task)]->releaseByEvent(releaseTime);
    }
}

int Kernel::mostImportantWaiter(const KernelObject& object) const {
    int best = -1;
    for (const int task : object.waiters()) {
        if (best < 0 ||
            tasks_[static_cast<std::size_t>(task)]->spec().priority() >
                tasks_[static_cast<std::size_t>(best)]->spec().priority()) {
            best = task;
        }
    }
    return best;
}

std::vector<int> Kernel::responseTimeBounds() const {
    std::vector<int> bounds;
    bounds.reserve(tasks_.size());
    for (const auto& task : tasks_) {
        const TaskSpec& spec = task->spec();
        int response = spec.wcet();
        while (response <= spec.deadline()) {
            int next = spec.wcet();
            for (const auto& other : tasks_) {
                const TaskSpec& higher = other->spec();
                if (higher.priority() > spec.priority()) {
                    const int releases = (response + higher.period() - 1) / higher.period();  // rounded up
                    next += releases * higher.wcet();
                }
            }
            if (next == response) {
                break;
            }
            response = next;
        }
        bounds.push_back(response);
    }
    return bounds;
}

bool Kernel::isSchedulable() const {
    const std::vector<int> bounds = responseTimeBounds();
    for (std::size_t i = 0; i < tasks_.size(); i++) {
        if (bounds[i] > tasks_[i]->spec().deadline()) {
            return false;
        }
    }
    return true;
}

double Kernel::cpuLoad() const {
    if (now_ == 0) {
        return 0;
    }
    return static_cast<double>(now_ - idleTicks_) / now_;
}

int Kernel::totalMisses() const {
    int total = 0;
    for (const auto& task : tasks_) {
        total += task->misses();
    }
    return total;
}

std::ostream& operator<<(std::ostream& os, const Kernel& kernel) {
    os << "Kernel{tick " << kernel.now_ << ", CPU load " << std::fixed << std::setprecision(1)
       << kernel.cpuLoad() * 100 << "%, " << kernel.switches_ << " context switches, "
       << kernel.totalMisses() << " missed deadlines}\n";
    const std::vector<int> bounds = kernel.responseTimeBounds();
    for (std::size_t i = 0; i < kernel.tasks_.size(); i++) {
        const Task& task = *kernel.tasks_[i];
        os << "  [" << i << "] " << task << "\n    response bound on paper=";
        if (bounds[i] <= task.spec().deadline()) {
            os << bounds[i] << "\n";
        } else {
            os << "over the deadline (" << task.spec().deadline() << "): can miss\n";
        }
    }
    for (const auto& object : kernel.objects_) {
        os << "  object " << *object << "\n";
    }
    os << "  trace " << kernel.trace_;
    return os;
}