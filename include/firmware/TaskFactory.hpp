#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/Config.hpp"
#include "kernel/Task.hpp"

// Factory: builds the right Task subclass for the `type` written on a task line of the
// config file. The types live in one table (creators_), so adding a new kind of task means
// writing its class and adding one entry to that table; nothing that uses tasks changes,
// because the kernel only ever sees them as Task.
class TaskFactory {
    using Creator = std::unique_ptr<Task> (*)(const TaskSpec& spec, const Config& config);

    static const std::map<std::string, Creator> creators_;  // type name -> how to build it

public:
    TaskFactory() = delete;  // only static members: nothing to construct

    // Throws ConfigError, listing the known types, when the type is unknown.
    static std::unique_ptr<Task> create(const TaskSpec& spec, const Config& config);
    static std::vector<std::string> knownTypes();
};
