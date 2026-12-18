#pragma once

#include "autosimx/scenario/ScenarioDefinition.hpp"
#include "autosimx/world/RoadGraph.hpp"

#include <string>
#include <vector>

namespace autosimx::scenario {

/**
 * @brief Result returned when loading and validating a JSON scenario.
 */
struct ScenarioLoadResult {
    bool ok{false};
    ScenarioDefinition scenario{};
    std::string errorMessage{};
};

/**
 * @brief Validates and loads simulation scenarios from JSON files using nlohmann/json.
 */
class ScenarioLoader {
public:
    /**
     * @brief Loads and validates a scenario JSON file against `roadGraph`.
     */
    [[nodiscard]] static ScenarioLoadResult loadFromFile(const std::string& filePath,
                                                         const world::RoadGraph& roadGraph);

    /**
     * @brief Parses and validates a scenario from raw JSON text against `roadGraph`.
     */
    [[nodiscard]] static ScenarioLoadResult parseFromString(const std::string& jsonText,
                                                            const world::RoadGraph& roadGraph,
                                                            const std::string& sourceLabel = "<memory>");

    /**
     * @brief Discovers sorted `.json` scenario files in `directory`.
     */
    [[nodiscard]] static std::vector<std::string> discoverScenarios(const std::string& directory);

    /**
     * @brief Locates the scenarios directory relative to CWD or executable path.
     */
    [[nodiscard]] static std::string findScenariosDirectory(const std::string& executablePath = {});
};

} // namespace autosimx::scenario
