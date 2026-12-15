#include "firmware/TaskFactory.hpp"

#include "common/Errors.hpp"
#include "firmware/AssistTask.hpp"
#include "firmware/BatteryTask.hpp"
#include "firmware/BrakeTask.hpp"
#include "firmware/SensorTask.hpp"

const std::map<std::string, TaskFactory::Creator> TaskFactory::creators_ = {
    {"assist", [](const TaskSpec& spec, const Config& config) -> std::unique_ptr<Task> {
         return std::make_unique<AssistTask>(spec, config);
     }},
    {"battery", [](const TaskSpec& spec, const Config& config) -> std::unique_ptr<Task> {
         return std::make_unique<BatteryTask>(spec, config);
     }},
    {"brake", [](const TaskSpec& spec, const Config& /*config*/) -> std::unique_ptr<Task> {
         return std::make_unique<BrakeTask>(spec);
     }},
    {"sensors", [](const TaskSpec& spec, const Config& config) -> std::unique_ptr<Task> {
         return std::make_unique<SensorTask>(spec, config);
     }},
};

std::unique_ptr<Task> TaskFactory::create(const TaskSpec& spec, const Config& config) {
    const auto found = creators_.find(spec.type());
    if (found == creators_.end()) {
        std::string known;
        for (const std::string& type : knownTypes()) {
            known += (known.empty() ? "" : ", ") + type;
        }
        throw ConfigError("task '" + spec.name() + "' has unknown type '" + spec.type() + "' (known: " + known + ")");
    }
    return found->second(spec, config);
}

std::vector<std::string> TaskFactory::knownTypes() {
    std::vector<std::string> types;
    types.reserve(creators_.size());
    for (const auto& entry : creators_) {
        types.push_back(entry.first);
    }
    return types;
}
