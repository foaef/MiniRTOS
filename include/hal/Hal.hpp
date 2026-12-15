#pragma once

#include <functional>
#include <iosfwd>

// Hardware abstraction layer: the only way the firmware talks to the bike.
// SimHal implements it on the PC; on the Pico 2 a PicoHal will read GPIO/ADC
// and drive the motor PWM instead, and the tasks will not change.
class Hal {
    virtual void printStatus(std::ostream& os) const = 0;

public:
    Hal() = default;
    virtual ~Hal() = default;
    Hal(const Hal&) = delete;
    Hal& operator=(const Hal&) = delete;

    virtual bool brakePressed() const = 0;
    // Registers the interrupt handler called every time the brake lever is pressed or
    // released (a GPIO interrupt on both edges on the Pico). Keep the handler short:
    // it should only wake a task, e.g. by giving a semaphore.
    virtual void attachBrakeInterrupt(std::function<void()> handler) = 0;
    // Raw throttle signal in volts. A hall throttle gives about 0.8 V at rest and 4.2 V fully
    // twisted; anything far outside that range means a broken wire or a short.
    virtual double throttleVoltage() const = 0;
    virtual double pedalCadenceRpm() const = 0;  // from the pedal assist sensor (PAS)
    virtual double wheelSpeedKmh() const = 0;
    virtual double packVoltage() const = 0;
    virtual void setMotorPower(double watts) = 0;
    // Tells the hardware watchdog that the firmware is alive. If it is not kicked for too
    // long, the watchdog resets the chip, which also stops the motor: a firmware that hangs
    // or falls behind can never leave the motor running.
    virtual void kickWatchdog() = 0;

    friend std::ostream& operator<<(std::ostream& os, const Hal& hal);
};