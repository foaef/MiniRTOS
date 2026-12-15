// MiniRTOS: a small fixed-priority real-time kernel running e-bike firmware tasks.
// On the PC the bike is simulated (SimHal); on the Pico 2 a PicoHal will take its place.
//
// Data files: assets/ebike_config.txt (bike, battery, assist, tasks) and the ride file it names.
// 1 tick = 1 ms.

#include <iostream>
#include <string>
#include <vector>

#include "common/Config.hpp"
#include "common/Errors.hpp"
#include "kernel/Kernel.hpp"
#include "sim/SimHal.hpp"
#include "firmware/TaskFactory.hpp"
#include "firmware/VehicleState.hpp"

int main(int argc, char** argv) {
    try {
        const std::string path = argc > 1 ? argv[1] : "assets/ebike_config.txt";

        const Config config(path);
        std::cout << config << "\n\n";

        SimHal bike(config);
        VehicleState state(bike.wheelSpeedKmh(), 100);
        
        Kernel kernel(config.whole("trace.capacity"));
        for (const auto& [name, maxCount] : config.semaphores()) {
            kernel.addSemaphore(name, maxCount);
        }
        for (const std::string& name : config.mutexes()) {
            kernel.addMutex(name);
        }
        for (const TaskSpec& spec : config.tasks()) {
            kernel.addTask(TaskFactory::create(spec, config));
        }

        // Interrupt wiring: the brake lever's interrupt gives the semaphore named in the config.
        const int brakeIrq = kernel.objectId(config.text("irq.brake"));
        bike.attachBrakeInterrupt([&kernel, brakeIrq] { kernel.giveFromIsr(brakeIrq); });

        // Check on paper before running: can every task always meet its deadline?
        // Bounds are in the order the tasks were added, the same order as config.tasks().
        std::cout << "Response time analysis: the task set is "
                  << (kernel.isSchedulable() ? "schedulable" : "NOT schedulable") << "\n";
        const std::vector<int> bounds = kernel.responseTimeBounds();
        for (std::size_t i = 0; i < bounds.size(); i++) {
            const TaskSpec& spec = config.tasks()[i];
            std::cout << "  " << spec.name() << ": ";
            if (bounds[i] <= spec.deadline()) {
                std::cout << "worst response " << bounds[i] << " / deadline " << spec.deadline() << "\n";
            } else {
                std::cout << "over its deadline (" << spec.deadline() << "): can miss\n";
            }
        }
        std::cout << "\n";

        // Run the ride; keep a snapshot of the kernel halfway (copy and assignment).
        const int duration = config.whole("sim.duration_ms");
        Kernel halfway = kernel;
        for (int now = 0; now < duration; now++) {
            bike.step(now);               // the world moves
            kernel.tick(bike, state);     // the kernel runs one tick
            if (now == duration / 2) {
                halfway = kernel;
            }
        }

        std::cout << "Halfway:\n" << halfway << "\n\nEnd of the ride:\n" << kernel << "\n\n";
        std::cout << state << "\n" << bike << "\n";
        std::cout << "\nSafety: worst time from brake press to motor off = " << bike.worstBrakeReactionMs()
                  << " ms, missed deadlines = " << kernel.totalMisses() << "\n";
        return kernel.totalMisses() == 0 ? 0 : 2;
    } catch (const KernelError& error) {
        // a kernel bug: an impossible task state change
        std::cerr << error.category() << " error: " << error.what() << "\n";
        return 3;
    } catch (const HardwareError& error) {
        // a firmware bug: on the real bike this is where the watchdog would cut the motor
        std::cerr << error.category() << " error: " << error.what() << "\n";
        return 3;
    } catch (const RtosError& error) {
        // any other error of ours is a setup problem (a bad config or ride file, or a task
        // set the kernel cannot run): nothing has run yet, so report it and stop
        std::cerr << error.category() << " error: " << error.what() << "\n";
        return 1;
    }
}
