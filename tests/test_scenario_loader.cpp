#include "autosimx/scenario/ScenarioLoader.hpp"
#include "autosimx/world/RoadGraph.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace {

using autosimx::scenario::ScenarioLoader;
using autosimx::world::RoadGraph;

TEST(ScenarioLoaderTest, LoadsAndValidatesAllSevenScenarioFiles) {
    const RoadGraph graph = RoadGraph::createDefaultNetwork();
    const std::string dir = ScenarioLoader::findScenariosDirectory();
    ASSERT_FALSE(dir.empty()) << "Could not locate assets/scenarios directory.";

    const auto files = ScenarioLoader::discoverScenarios(dir);
    ASSERT_GE(files.size(), 11U);

    for (const auto& path : files) {
        const auto res = ScenarioLoader::loadFromFile(path, graph);
        EXPECT_TRUE(res.ok) << "Failed on " << path << ": " << res.errorMessage;
        EXPECT_FALSE(res.scenario.name.empty());
    }
}

TEST(ScenarioLoaderTest, RejectsMissingFileAndMalformedJson) {
    const RoadGraph graph = RoadGraph::createDefaultNetwork();

    const auto missing = ScenarioLoader::loadFromFile("/nonexistent/path/bad.json", graph);
    EXPECT_FALSE(missing.ok);
    EXPECT_FALSE(missing.errorMessage.empty());

    const auto malformed = ScenarioLoader::parseFromString("{ invalid json ::: ", graph);
    EXPECT_FALSE(malformed.ok);
    EXPECT_FALSE(malformed.errorMessage.empty());
}

TEST(ScenarioLoaderTest, RejectsMissingRequiredFieldsAndBadValues) {
    const RoadGraph graph = RoadGraph::createDefaultNetwork();

    // Missing 'seed' and 'ego'
    const auto missingFields = ScenarioLoader::parseFromString(R"({"name": "Incomplete"})", graph);
    EXPECT_FALSE(missingFields.ok);

    // Invalid node reference (999)
    const auto badNode = ScenarioLoader::parseFromString(R"({
        "name": "Bad Node",
        "seed": 1,
        "mode": "autonomous",
        "ego": { "startNode": 0, "goalNode": 999 }
    })", graph);
    EXPECT_FALSE(badNode.ok);

    // Negative physical obstacle dimension
    const auto badObstacle = ScenarioLoader::parseFromString(R"({
        "name": "Negative Obstacle",
        "seed": 1,
        "mode": "manual",
        "ego": {},
        "staticObstacles": [
            { "x": 10.0, "y": 0.0, "length": -2.0, "width": 1.5 }
        ]
    })", graph);
    EXPECT_FALSE(badObstacle.ok);

    // Negative traffic light duration
    const auto badLight = ScenarioLoader::parseFromString(R"({
        "name": "Bad Light",
        "seed": 1,
        "mode": "manual",
        "ego": {},
        "trafficLights": [
            {
                "x": 0, "y": 0, "stopLineX": 0, "stopLineY": 0,
                "approachHeading": 0, "greenDuration": -5.0,
                "yellowDuration": 2.0, "redDuration": 5.0,
                "initialPhase": "red"
            }
        ]
    })", graph);
    EXPECT_FALSE(badLight.ok);
}

} // namespace
