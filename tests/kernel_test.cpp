// Tests of the kernel through its public interface (plain assert, no test framework).
// The tasks here are small test tasks that only write their name into a log when a job
// finishes, so the tests can check who ran, and in which order.

// assert() disappears when NDEBUG is defined (Release builds): keep the checks on always.
#undef NDEBUG
#include <cassert>
#include <functional>
#include <memory>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "common/Config.hpp"
#include "common/Errors.hpp"
#include "firmware/VehicleState.hpp"
#include "hal/Hal.hpp"
#include "kernel/Kernel.hpp"
#include "kernel/Mutex.hpp"
#include "kernel/Semaphore.hpp"
#include "kernel/Task.hpp"

namespace {

    using Log = std::vector<std::string>;

    // A task that writes its name into a shared log every time one of its jobs finishes.
    class LoggingTask final : public Task {
        std::shared_ptr<Log> log_;

        void execute(Hal& /*hal*/, VehicleState& /*vehicle*/) override { log_->push_back(spec().name()); }
        void printSettings(std::ostream& os) const override { os << "logs its name"; }

    public:
        LoggingTask(const TaskSpec& spec, std::shared_ptr<Log> log) : Task(spec), log_(std::move(log)) {}
        [[nodiscard]] std::unique_ptr<Task> clone() const override { return std::make_unique<LoggingTask>(*this); }
    };

    // The tasks in these tests never touch the hardware; the fake only counts watchdog kicks.
    class NoHardware final : public Hal {
        int kicks_ = 0;

        void printStatus(std::ostream& os) const override { os << "no hardware"; }

    public:
        [[nodiscard]] int kicks() const { return kicks_; }
        void kickWatchdog() override { kicks_++; }
        [[nodiscard]] bool brakePressed() const override { return false; }
        void attachBrakeInterrupt(std::function<void()> /*handler*/) override {}
        [[nodiscard]] double throttleVoltage() const override { return 0; }
        [[nodiscard]] double pedalCadenceRpm() const override { return 0; }
        [[nodiscard]] double wheelSpeedKmh() const override { return 0; }
        [[nodiscard]] double packVoltage() const override { return 0; }
        void setMotorPower(double /*watts*/) override {}
    };

    struct Bench {
        std::shared_ptr<Log> log = std::make_shared<Log>();
        NoHardware hal;
        VehicleState vehicle{0, 100};
        Kernel kernel{16};

        void add(const TaskSpec& spec) { kernel.addTask(std::make_unique<LoggingTask>(spec, log)); }
        void run(int ticks) {
            for (int i = 0; i < ticks; i++) {
                kernel.tick(hal, vehicle);
            }
        }
    };

    template <typename Error, typename Action>
    bool throws(Action action) {
        try {
            action();
        } catch (const Error&) {
            return true;
        }
        return false;
    }

    std::string text(const Kernel& kernel) {
        std::ostringstream out;
        out << kernel;
        return out.str();
    }

    void periodicTaskRunsOncePerPeriod() {
        Bench bench;
        bench.add(TaskSpec("a", "test", 1, 10, 2, 10));
        bench.run(1);
        assert(bench.log->empty() && "a 2-tick job is not done after 1 tick");
        bench.run(1);
        assert(bench.log->size() == 1);
        bench.run(28);  // ticks 2..29: jobs released at 10 and 20
        assert(bench.log->size() == 3);
        assert(bench.kernel.totalMisses() == 0);
    }

    void moreImportantTaskPreemptsLessImportantOne() {
        Bench bench;
        bench.add(TaskSpec("low", "test", 1, 100, 6, 100));
        bench.add(TaskSpec("high", "test", 2, 5, 1, 5));
        bench.run(10);
        // tick 0 high, ticks 1-4 low, tick 5 high (preempts low), tick 6 low finishes
        assert((*bench.log == Log{"high", "high", "low"}));
    }

    void eventDrivenTaskWaitsForItsSemaphore() {
        Bench bench;
        bench.kernel.addSemaphore("irq", 1);
        bench.add(TaskSpec("handler", "test", 5, 5, 1, 5, "irq"));
        bench.run(20);
        assert(bench.log->empty() && "no event, so the handler never runs");
        bench.kernel.giveFromIsr(bench.kernel.objectId("irq"));
        bench.run(1);
        assert((*bench.log == Log{"handler"}) && "the handler runs in the tick right after the interrupt");
    }

    void semaphoreCountsAndLosesEvents() {
        Semaphore semaphore("s", 1);
        assert(!semaphore.available());
        semaphore.release(KernelObject::FROM_ISR);
        semaphore.release(KernelObject::FROM_ISR);  // full: this event is lost
        const bool first = semaphore.tryAcquire(0);
        const bool second = semaphore.tryAcquire(0);
        assert(first && !second && "only one event was kept");
        std::ostringstream out;
        out << semaphore;
        assert(out.str().find("lost 1") != std::string::npos);
    }

    void onlyTheOwnerCanUnlockAMutex() {
        Mutex mutex("m");
        const bool locked = mutex.tryAcquire(2);
        const bool lockedAgain = mutex.tryAcquire(1);
        assert(locked && !lockedAgain && "a locked mutex cannot be taken again");
        const bool otherTaskRefused = throws<KernelError>([&] { mutex.release(1); });
        const bool interruptRefused = throws<KernelError>([&] { mutex.release(KernelObject::FROM_ISR); });
        assert(otherTaskRefused && interruptRefused);
        mutex.release(2);
        const bool freeHasNoOwner = throws<KernelError>([&] { (void)mutex.owner(); });
        assert(mutex.available() && freeHasNoOwner);
    }

    // low holds the mutex when high (which needs it) and medium arrive. With priority
    // inheritance low runs at high's priority, finishes and hands the mutex over, so high
    // goes before medium. Without it, medium would run first: priority inversion.
    void priorityInheritancePreventsInversion() {
        Bench bench;
        bench.kernel.addMutex("m");
        bench.kernel.addSemaphore("go_high", 1);
        bench.kernel.addSemaphore("go_medium", 1);
        bench.add(TaskSpec("low", "test", 1, 100, 3, 100, "", "m"));
        bench.add(TaskSpec("medium", "test", 2, 100, 2, 100, "go_medium"));
        bench.add(TaskSpec("high", "test", 3, 100, 1, 100, "go_high", "m"));
        bench.run(1);  // low starts its job and locks the mutex
        bench.kernel.giveFromIsr(bench.kernel.objectId("go_high"));
        bench.kernel.giveFromIsr(bench.kernel.objectId("go_medium"));
        bench.run(10);
        assert((*bench.log == Log{"low", "high", "medium"}));
    }

    void responseTimeAnalysisIncludesBlocking() {
        Bench bench;
        bench.kernel.addSemaphore("brake_irq", 1);
        bench.kernel.addMutex("motor");
        bench.add(TaskSpec("brake", "test", 4, 5, 1, 5, "brake_irq", "motor"));
        bench.add(TaskSpec("sensors", "test", 3, 10, 1, 8));
        bench.add(TaskSpec("assist", "test", 2, 20, 2, 15, "", "motor"));
        bench.add(TaskSpec("battery", "test", 1, 100, 3, 100));
        // brake and sensors can wait up to one assist job (2) for the motor mutex
        assert((bench.kernel.responseTimeBounds() == std::vector<int>{3, 4, 4, 8}));
        assert(bench.kernel.isSchedulable());
    }

    void kernelRejectsBadTaskSets() {
        Bench bench;
        bench.kernel.addSemaphore("s", 1);
        bench.kernel.addMutex("m");
        bench.add(TaskSpec("a", "test", 1, 10, 1, 10));
        const bool samePriority = throws<SchedulingError>([&] { bench.add(TaskSpec("b", "test", 1, 10, 1, 10)); });
        const bool sameName = throws<SchedulingError>([&] { bench.add(TaskSpec("a", "test", 2, 10, 1, 10)); });
        const bool unknownObject = throws<SchedulingError>([&] { bench.add(TaskSpec("c", "test", 3, 10, 1, 10, "x")); });
        const bool onMutex = throws<SchedulingError>([&] { bench.add(TaskSpec("d", "test", 4, 10, 1, 10, "m")); });
        const bool usesSemaphore = throws<SchedulingError>([&] { bench.add(TaskSpec("e", "test", 5, 10, 1, 10, "", "s")); });
        const bool nameTaken = throws<SchedulingError>([&] { bench.kernel.addMutex("s"); });
        const bool badTiming = throws<ConfigError>([] { const TaskSpec tooSlow("f", "test", 1, 10, 11, 10); });
        assert(samePriority && sameName && unknownObject && onMutex && usesSemaphore && nameTaken && badTiming);
    }

    void copiedKernelIsIndependent() {
        Bench bench;
        bench.add(TaskSpec("a", "test", 1, 10, 1, 10));
        bench.run(15);
        const Kernel snapshot = bench.kernel;  // deep copy: the tasks are cloned
        const std::string before = text(snapshot);
        bench.run(50);
        assert(text(snapshot) == before && "running the original must not change the copy");
        assert(text(bench.kernel) != before);
    }

    // The kernel kicks the watchdog every tick, except while a task is past its deadline.
    void watchdogIsKickedOnlyWhileNoTaskIsOverdue() {
        Bench bench;
        bench.add(TaskSpec("hog", "test", 2, 100, 30, 100));
        bench.add(TaskSpec("victim", "test", 1, 10, 1, 10));
        bench.run(10);
        assert(bench.hal.kicks() == 10 && "victim is late, but not past its deadline yet");
        bench.run(20);  // ticks 10-29: hog keeps the CPU, victim is overdue from tick 10
        assert(bench.hal.kicks() == 10 && "no kicks while victim is overdue");
        bench.run(5);  // ticks 30-34: victim catches up, so the kicks come back
        assert(bench.hal.kicks() == 15);
    }

    void errorsAreReportedThroughTheirBase() {
        try {
            throw SchedulingError("x");
        } catch (const RtosError& error) {
            assert(std::string(error.category()) == "scheduling");
        }
    }

    void configFileIsRead() {
        // CTest runs the tests from the project root, so the real config file is at hand.
        const Config config("assets/ebike_config.txt");
        assert(config.tasks().size() == 4);
        assert(config.semaphores().size() == 1);
        assert(config.mutexes().size() == 1);
        assert(config.tasks().front().trigger() == "brake_irq");
        const bool missingFileRefused = throws<ConfigError>([] { Config missing("assets/no_such_file.txt"); });
        assert(missingFileRefused);
    }

}  // namespace

int main() {
    periodicTaskRunsOncePerPeriod();
    moreImportantTaskPreemptsLessImportantOne();
    eventDrivenTaskWaitsForItsSemaphore();
    semaphoreCountsAndLosesEvents();
    onlyTheOwnerCanUnlockAMutex();
    priorityInheritancePreventsInversion();
    responseTimeAnalysisIncludesBlocking();
    kernelRejectsBadTaskSets();
    copiedKernelIsIndependent();
    watchdogIsKickedOnlyWhileNoTaskIsOverdue();
    errorsAreReportedThroughTheirBase();
    configFileIsRead();
    return 0;
}
