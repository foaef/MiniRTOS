#pragma once

#include <stdexcept>
#include <string>

// Base of all errors of this project. Every derived class names its category, so main
// can report any of them through a single catch of RtosError.
class RtosError : public std::runtime_error {
public:
    explicit RtosError(const std::string& message) : std::runtime_error(message) {}

    // A short name for the kind of error, used when it is reported ("config", "kernel", ...).
    virtual const char* category() const noexcept = 0;
};

// A data file (config or ride) is missing, malformed or has impossible values.
class ConfigError : public RtosError {
public:
    explicit ConfigError(const std::string& message) : RtosError(message) {}
    const char* category() const noexcept override { return "config"; }
};

// The task set was described in a way the kernel cannot work with.
class SchedulingError : public RtosError {
public:
    explicit SchedulingError(const std::string& message) : RtosError(message) {}
    const char* category() const noexcept override { return "scheduling"; }
};

// The kernel was asked to do something impossible, e.g. run a task that is not
// RUNNING. Only a bug in the kernel itself can cause it.
class KernelError : public RtosError {
public:
    explicit KernelError(const std::string& message) : RtosError(message) {}
    const char* category() const noexcept override { return "kernel"; }
};

// The firmware asked the hardware for something it cannot do (a firmware bug).
class HardwareError : public RtosError {
public:
    explicit HardwareError(const std::string& message) : RtosError(message) {}
    const char* category() const noexcept override { return "hardware"; }
};