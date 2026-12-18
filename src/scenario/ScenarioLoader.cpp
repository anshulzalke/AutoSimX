#include "autosimx/scenario/ScenarioLoader.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace autosimx::scenario {

namespace {

using Json = nlohmann::json;

bool isFiniteNumber(const Json& val) noexcept {
    return val.is_number() && std::isfinite(val.get<double>());
}

bool readRequiredNumber(const Json& obj,
                        const char* key,
                        double& outValue,
                        const std::string& context,
                        std::string& outError) {
    if (!obj.contains(key)) {
        outError = context + ": missing required numeric field '" + key + "'.";
        return false;
    }
    if (!isFiniteNumber(obj.at(key))) {
        outError = context + ": field '" + key + "' must be a finite number.";
        return false;
    }
    outValue = obj.at(key).get<double>();
    return true;
}

bool readOptionalNumber(const Json& obj,
                        const char* key,
                        double& outValue,
                        const std::string& context,
                        std::string& outError) {
    if (!obj.contains(key)) {
        return true;
    }
    if (!isFiniteNumber(obj.at(key))) {
        outError = context + ": field '" + key + "' must be a finite number.";
        return false;
    }
    outValue = obj.at(key).get<double>();
    return true;
}

bool readNodeId(const Json& val,
                const world::RoadGraph& graph,
                world::NodeId& outId,
                const std::string& context,
                std::string& outError) {
    if (!val.is_number_integer() || val.get<std::int64_t>() < 0) {
        outError = context + ": node ID must be a non-negative integer.";
        return false;
    }
    const auto raw = static_cast<world::NodeId>(val.get<std::uint64_t>());
    if (!graph.hasNode(raw)) {
        outError = context + ": node ID " + std::to_string(raw) + " does not exist in the road graph.";
        return false;
    }
    outId = raw;
    return true;
}

bool parseVehicleState(const Json& obj,
                       vehicle::VehicleState& outState,
                       const std::string& context,
                       std::string& outError) {
    if (!obj.is_object()) {
        outError = context + ": initialState must be a JSON object.";
        return false;
    }
    if (!readRequiredNumber(obj, "x", outState.x, context + ".initialState", outError) ||
        !readRequiredNumber(obj, "y", outState.y, context + ".initialState", outError) ||
        !readRequiredNumber(obj, "heading", outState.heading, context + ".initialState", outError) ||
        !readRequiredNumber(obj, "speed", outState.speed, context + ".initialState", outError)) {
        return false;
    }
    return true;
}

bool parseSignalPhase(const std::string& text, world::SignalPhase& outPhase) noexcept {
    if (text == "green") {
        outPhase = world::SignalPhase::Green;
        return true;
    }
    if (text == "yellow") {
        outPhase = world::SignalPhase::Yellow;
        return true;
    }
    if (text == "red") {
        outPhase = world::SignalPhase::Red;
        return true;
    }
    return false;
}

bool parseEgoConfig(const Json& egoJson,
                    const world::RoadGraph& roadGraph,
                    core::Mode mode,
                    const std::string& ctx,
                    const std::string& defaultLabel,
                    EgoScenarioConfig& outEgo,
                    std::string& outError) {
    outEgo.label = defaultLabel;
    if (egoJson.contains("label")) {
        if (!egoJson.at("label").is_string() || egoJson.at("label").get<std::string>().empty()) {
            outError = ctx + ": 'label' must be a non-empty string.";
            return false;
        }
        outEgo.label = egoJson.at("label").get<std::string>();
    }

    if (!readOptionalNumber(egoJson, "cruiseSpeed", outEgo.cruiseSpeed, ctx, outError)) {
        return false;
    }
    if (outEgo.cruiseSpeed <= 0.0) {
        outError = "Field '" + ctx + ".cruiseSpeed' must be strictly positive.";
        return false;
    }

    if (egoJson.contains("startNode")) {
        world::NodeId startId = 0;
        if (!readNodeId(egoJson.at("startNode"), roadGraph, startId, ctx + ".startNode", outError)) {
            return false;
        }
        outEgo.startNode = startId;
    }
    if (egoJson.contains("goalNode")) {
        world::NodeId goalId = 0;
        if (!readNodeId(egoJson.at("goalNode"), roadGraph, goalId, ctx + ".goalNode", outError)) {
            return false;
        }
        outEgo.goalNode = goalId;
    }
    if (outEgo.startNode.has_value() != outEgo.goalNode.has_value()) {
        outError = "Both '" + ctx + ".startNode' and '" + ctx + ".goalNode' must be provided together.";
        return false;
    }

    if (egoJson.contains("waypoints")) {
        const Json& wpArr = egoJson.at("waypoints");
        if (!wpArr.is_array() || wpArr.size() < 2) {
            outError = ctx + ": 'waypoints' must be an array with at least 2 points.";
            return false;
        }
        for (std::size_t w = 0; w < wpArr.size(); ++w) {
            const std::string wpCtx = ctx + ".waypoints[" + std::to_string(w) + "]";
            if (!wpArr[w].is_object()) {
                outError = wpCtx + " must be an object.";
                return false;
            }
            world::Vec2 pt{};
            if (!readRequiredNumber(wpArr[w], "x", pt.x, wpCtx, outError) ||
                !readRequiredNumber(wpArr[w], "y", pt.y, wpCtx, outError)) {
                return false;
            }
            outEgo.waypoints.push_back(pt);
        }
    }

    if (mode == core::Mode::Autonomous &&
        !outEgo.startNode.has_value() &&
        outEgo.waypoints.empty()) {
        outError = "Autonomous scenario requires '" + ctx + ".startNode'/'goalNode' or 'waypoints'.";
        return false;
    }

    if (egoJson.contains("initialState")) {
        vehicle::VehicleState initState{};
        if (!parseVehicleState(egoJson.at("initialState"), initState, ctx, outError)) {
            return false;
        }
        outEgo.initialState = initState;
    }
    return true;
}

} // namespace

ScenarioLoadResult ScenarioLoader::loadFromFile(const std::string& filePath,
                                                const world::RoadGraph& roadGraph) {
    ScenarioLoadResult result{};
    std::ifstream file(filePath);
    if (!file.is_open()) {
        result.errorMessage = "Failed to open scenario file: " + filePath;
        return result;
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();
    return parseFromString(buffer.str(), roadGraph, filePath);
}

ScenarioLoadResult ScenarioLoader::parseFromString(const std::string& jsonText,
                                                   const world::RoadGraph& roadGraph,
                                                   const std::string& sourceLabel) {
    ScenarioLoadResult result{};
    Json root;
    try {
        root = Json::parse(jsonText);
    } catch (const Json::parse_error& err) {
        result.errorMessage = "Malformed JSON in '" + sourceLabel + "': " + err.what();
        return result;
    }

    if (!root.is_object()) {
        result.errorMessage = "Scenario root must be a JSON object.";
        return result;
    }

    ScenarioDefinition def{};
    def.sourcePath = sourceLabel;

    // 1. Required top-level metadata
    if (!root.contains("name") || !root.at("name").is_string() || root.at("name").get<std::string>().empty()) {
        result.errorMessage = "Scenario is missing a non-empty string field 'name'.";
        return result;
    }
    def.name = root.at("name").get<std::string>();

    if (root.contains("description")) {
        if (!root.at("description").is_string()) {
            result.errorMessage = "Field 'description' must be a string.";
            return result;
        }
        def.description = root.at("description").get<std::string>();
    }

    if (!root.contains("seed") || !root.at("seed").is_number_integer() || root.at("seed").get<std::int64_t>() < 0) {
        result.errorMessage = "Scenario is missing a non-negative integer field 'seed'.";
        return result;
    }
    def.seed = root.at("seed").get<std::uint32_t>();

    if (!readOptionalNumber(root, "timeStep", def.timeStep, "scenario", result.errorMessage)) {
        return result;
    }
    if (def.timeStep <= 0.0) {
        result.errorMessage = "Field 'timeStep' must be strictly positive.";
        return result;
    }

    if (root.contains("mode")) {
        if (!root.at("mode").is_string()) {
            result.errorMessage = "Field 'mode' must be a string ('manual' or 'autonomous').";
            return result;
        }
        const std::string modeStr = root.at("mode").get<std::string>();
        if (modeStr == "manual") {
            def.initialMode = core::Mode::Manual;
        } else if (modeStr == "autonomous") {
            def.initialMode = core::Mode::Autonomous;
        } else {
            result.errorMessage = "Invalid 'mode': '" + modeStr + "'. Expected 'manual' or 'autonomous'.";
            return result;
        }
    }

    if (root.contains("emergencyBrakingEnabled")) {
        if (!root.at("emergencyBrakingEnabled").is_boolean()) {
            result.errorMessage = "Field 'emergencyBrakingEnabled' must be a boolean.";
            return result;
        }
        def.emergencyBrakingEnabled = root.at("emergencyBrakingEnabled").get<bool>();
    }

    if (root.contains("continuousLoop")) {
        if (!root.at("continuousLoop").is_boolean()) {
            result.errorMessage = "Field 'continuousLoop' must be a boolean.";
            return result;
        }
        def.continuousLoop = root.at("continuousLoop").get<bool>();
    }

    // 2. Ego configuration
    if (!root.contains("ego") || !root.at("ego").is_object()) {
        result.errorMessage = "Scenario is missing required object field 'ego'.";
        return result;
    }
    if (!parseEgoConfig(root.at("ego"), roadGraph, def.initialMode, "ego", "Ego-Red",
                        def.ego, result.errorMessage)) {
        return result;
    }

    if (root.contains("secondaryEgos")) {
        const Json& secArr = root.at("secondaryEgos");
        if (!secArr.is_array()) {
            result.errorMessage = "Field 'secondaryEgos' must be an array.";
            return result;
        }
        for (std::size_t i = 0; i < secArr.size(); ++i) {
            const std::string ctx = "secondaryEgos[" + std::to_string(i) + "]";
            if (!secArr[i].is_object()) {
                result.errorMessage = ctx + " must be an object.";
                return result;
            }
            EgoScenarioConfig secEgo{};
            const std::string defaultLbl = (i == 0) ? "Ego-Blue" : ("Ego-" + std::to_string(i + 2));
            if (!parseEgoConfig(secArr[i], roadGraph, core::Mode::Autonomous, ctx, defaultLbl,
                                secEgo, result.errorMessage)) {
                return result;
            }
            def.secondaryEgos.push_back(std::move(secEgo));
        }
    }

    // 3. Static obstacles
    if (root.contains("staticObstacles")) {
        const Json& obsArr = root.at("staticObstacles");
        if (!obsArr.is_array()) {
            result.errorMessage = "Field 'staticObstacles' must be an array.";
            return result;
        }
        for (std::size_t i = 0; i < obsArr.size(); ++i) {
            const std::string ctx = "staticObstacles[" + std::to_string(i) + "]";
            const Json& item = obsArr[i];
            if (!item.is_object()) {
                result.errorMessage = ctx + " must be an object.";
                return result;
            }
            world::StaticObstacle obs{};
            obs.id = i + 1;
            if (!readRequiredNumber(item, "x", obs.position.x, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "y", obs.position.y, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "length", obs.length, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "width", obs.width, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "heading", obs.heading, ctx, result.errorMessage)) {
                return result;
            }
            if (obs.length <= 0.0 || obs.width <= 0.0) {
                result.errorMessage = ctx + ": 'length' and 'width' must be strictly positive.";
                return result;
            }
            if (item.contains("label")) {
                if (!item.at("label").is_string()) {
                    result.errorMessage = ctx + ": 'label' must be a string.";
                    return result;
                }
                obs.label = item.at("label").get<std::string>();
            }
            def.staticObstacles.push_back(std::move(obs));
        }
    }

    // 4. Traffic lights
    if (root.contains("trafficLights")) {
        const Json& lightsArr = root.at("trafficLights");
        if (!lightsArr.is_array()) {
            result.errorMessage = "Field 'trafficLights' must be an array.";
            return result;
        }
        for (std::size_t i = 0; i < lightsArr.size(); ++i) {
            const std::string ctx = "trafficLights[" + std::to_string(i) + "]";
            const Json& item = lightsArr[i];
            if (!item.is_object()) {
                result.errorMessage = ctx + " must be an object.";
                return result;
            }

            world::TrafficLightConfig tl{};
            tl.id = i + 1;
            if (!readRequiredNumber(item, "x", tl.position.x, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "y", tl.position.y, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "stopLineX", tl.stopLinePosition.x, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "stopLineY", tl.stopLinePosition.y, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "approachHeading", tl.approachHeading, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "greenDuration", tl.greenDuration, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "yellowDuration", tl.yellowDuration, ctx, result.errorMessage) ||
                !readRequiredNumber(item, "redDuration", tl.redDuration, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "initialElapsed", tl.initialElapsed, ctx, result.errorMessage)) {
                return result;
            }

            if (!item.contains("initialPhase") || !item.at("initialPhase").is_string()) {
                result.errorMessage = ctx + ": missing string field 'initialPhase'.";
                return result;
            }
            if (!parseSignalPhase(item.at("initialPhase").get<std::string>(), tl.initialPhase)) {
                result.errorMessage = ctx + ": invalid 'initialPhase'. Expected 'green', 'yellow', or 'red'.";
                return result;
            }
            if (!tl.isValid()) {
                result.errorMessage = ctx + ": traffic light durations must be positive (yellow >= 0).";
                return result;
            }
            if (item.contains("intersectionNodeId")) {
                world::NodeId nodeId = 0;
                if (!readNodeId(item.at("intersectionNodeId"), roadGraph, nodeId, ctx + ".intersectionNodeId", result.errorMessage)) {
                    return result;
                }
                tl.intersectionNodeId = nodeId;
            }
            if (item.contains("label")) {
                if (!item.at("label").is_string()) {
                    result.errorMessage = ctx + ": 'label' must be a string.";
                    return result;
                }
                tl.label = item.at("label").get<std::string>();
            }
            def.trafficLights.push_back(std::move(tl));
        }
    }

    // 5. Traffic vehicles
    if (root.contains("trafficVehicles")) {
        const Json& vehArr = root.at("trafficVehicles");
        if (!vehArr.is_array()) {
            result.errorMessage = "Field 'trafficVehicles' must be an array.";
            return result;
        }
        for (std::size_t i = 0; i < vehArr.size(); ++i) {
            const std::string ctx = "trafficVehicles[" + std::to_string(i) + "]";
            const Json& item = vehArr[i];
            if (!item.is_object()) {
                result.errorMessage = ctx + " must be an object.";
                return result;
            }

            traffic::TrafficVehicleConfig tv{};
            tv.id = i + 1;
            tv.seed = def.seed + static_cast<std::uint32_t>(i + 1);

            if (item.contains("waypoints")) {
                const Json& wpArr = item.at("waypoints");
                if (!wpArr.is_array() || wpArr.size() < 2) {
                    result.errorMessage = ctx + ": 'waypoints' must be an array with at least 2 points.";
                    return result;
                }
                for (std::size_t w = 0; w < wpArr.size(); ++w) {
                    const std::string wpCtx = ctx + ".waypoints[" + std::to_string(w) + "]";
                    if (!wpArr[w].is_object()) {
                        result.errorMessage = wpCtx + " must be an object.";
                        return result;
                    }
                    world::Vec2 pt{};
                    if (!readRequiredNumber(wpArr[w], "x", pt.x, wpCtx, result.errorMessage) ||
                        !readRequiredNumber(wpArr[w], "y", pt.y, wpCtx, result.errorMessage)) {
                        return result;
                    }
                    tv.waypoints.push_back(pt);
                }
            }

            if (item.contains("route")) {
                if (!item.at("route").is_array()) {
                    result.errorMessage = ctx + ": field 'route' must be an array.";
                    return result;
                }
                const Json& routeArr = item.at("route");
                if (routeArr.size() < 2 && tv.waypoints.size() < 2) {
                    result.errorMessage = ctx + ": 'route' must contain at least 2 nodes.";
                    return result;
                }
                for (std::size_t r = 0; r < routeArr.size(); ++r) {
                    world::NodeId nodeId = 0;
                    if (!readNodeId(routeArr[r], roadGraph, nodeId, ctx + ".route[" + std::to_string(r) + "]", result.errorMessage)) {
                        return result;
                    }
                    tv.routeNodes.push_back(nodeId);
                }
            } else if (tv.waypoints.size() < 2) {
                result.errorMessage = ctx + ": missing required array field 'route'.";
                return result;
            }

            if (!readRequiredNumber(item, "desiredSpeed", tv.desiredSpeed, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "length", tv.length, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "width", tv.width, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "wheelbase", tv.wheelbase, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "safeTimeHeadway", tv.safeTimeHeadway, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "minFollowingGap", tv.minFollowingGap, ctx, result.errorMessage) ||
                !readOptionalNumber(item, "laneOffsetMeters", tv.laneOffsetMeters, ctx, result.errorMessage)) {
                return result;
            }

            if (item.contains("loop")) {
                if (!item.at("loop").is_boolean()) {
                    result.errorMessage = ctx + ": 'loop' must be a boolean.";
                    return result;
                }
                tv.loopRoute = item.at("loop").get<bool>();
            }
            if (item.contains("seed")) {
                if (!item.at("seed").is_number_integer() || item.at("seed").get<std::int64_t>() < 0) {
                    result.errorMessage = ctx + ": 'seed' must be a non-negative integer.";
                    return result;
                }
                tv.seed = item.at("seed").get<std::uint32_t>();
            }
            if (item.contains("label")) {
                if (!item.at("label").is_string()) {
                    result.errorMessage = ctx + ": 'label' must be a string.";
                    return result;
                }
                tv.label = item.at("label").get<std::string>();
            }
            if (item.contains("initialState")) {
                vehicle::VehicleState tvInit{};
                if (!parseVehicleState(item.at("initialState"), tvInit, ctx, result.errorMessage)) {
                    return result;
                }
                tv.initialState = tvInit;
            }

            if (!tv.isValid(roadGraph)) {
                result.errorMessage = ctx + ": invalid physical parameters or route configuration.";
                return result;
            }
            def.trafficVehicles.push_back(std::move(tv));
        }
    }

    result.ok = true;
    result.scenario = std::move(def);
    return result;
}

std::vector<std::string> ScenarioLoader::discoverScenarios(const std::string& directory) {
    namespace fs = std::filesystem;
    std::vector<std::string> paths;
    std::error_code ec;
    if (!fs::exists(directory, ec) || !fs::is_directory(directory, ec)) {
        return paths;
    }

    for (const auto& entry : fs::directory_iterator(directory, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".json") {
            paths.push_back(entry.path().lexically_normal().string());
        }
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

std::string ScenarioLoader::findScenariosDirectory(const std::string& executablePath) {
    namespace fs = std::filesystem;
    std::vector<fs::path> candidates{
        fs::current_path() / "assets" / "scenarios",
        fs::current_path().parent_path() / "assets" / "scenarios"
    };
    if (!executablePath.empty()) {
        const fs::path exeDir = fs::path(executablePath).parent_path();
        candidates.push_back(exeDir / "assets" / "scenarios");
        candidates.push_back(exeDir.parent_path() / "assets" / "scenarios");
    }

    std::error_code ec;
    for (const auto& candidate : candidates) {
        if (fs::exists(candidate, ec) && fs::is_directory(candidate, ec)) {
            return candidate.lexically_normal().string();
        }
    }
    return {};
}

} // namespace autosimx::scenario
