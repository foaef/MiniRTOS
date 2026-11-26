#include "firmware/TaskFactory.hpp"

#include "firmware/AssistTask.hpp"
#include "firmware/BatteryTask.hpp"
#include "firmware/BrakeTask.hpp"
#include "common/Errors.hpp"
#include "firmware/SensorTask.hpp"

std::unique_ptr<Task> makeTask(const TaskSpec& spec, const Config& config) {
    if (spec.type() == "brake") {
        return std::make_unique<BrakeTask>(spec);
    }
    if (spec.type() == "sensors") {
        return std::make_unique<SensorTask>(spec, config);
    }
    if (spec.type() == "assist") {
        return std::make_unique<AssistTask>(spec, config);
    }
    if (spec.type() == "battery") {
        return std::make_unique<BatteryTask>(spec, config);
    }
    throw ConfigError("task '" + spec.name() + "' has unknown type '" + spec.type() + "'");
}
