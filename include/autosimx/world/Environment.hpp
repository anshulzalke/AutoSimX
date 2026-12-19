#pragma once

#include <algorithm>
#include <cctype>
#include <string>

namespace autosimx::world {

/**
 * @brief Surface terrain classification affecting vehicle dynamics and traction.
 */
enum class TerrainType {
    NormalRoad,
    RoughTerrain,
    AgriculturalField,
    LowVisibility
};

/**
 * @brief Ambient weather condition affecting visibility and braking grip.
 */
enum class WeatherType {
    Clear,
    Rain,
    Fog,
    Night
};

/**
 * @brief Combined terrain and weather modifiers applied during simulation steps.
 */
struct EnvironmentConditions {
    TerrainType terrain{TerrainType::NormalRoad};
    WeatherType weather{WeatherType::Clear};
    double visibilityMeters{120.0};            ///< Effective sensor/visual range [m]
    double frictionMultiplier{1.0};            ///< Tire-road grip factor (0.1 .. 1.0]
    double rollingResistanceMultiplier{1.0};   ///< Coasting resistance factor >= 1.0
    double fuelRateMultiplier{1.0};            ///< Fuel burn rate factor >= 1.0
    double speedCapMultiplier{1.0};            ///< Cruise speed cap factor (0.2 .. 1.0]

    [[nodiscard]] static constexpr EnvironmentConditions from(
        TerrainType terrain,
        WeatherType weather = WeatherType::Clear) noexcept {
        EnvironmentConditions env{};
        env.terrain = terrain;
        env.weather = weather;

        switch (terrain) {
        case TerrainType::NormalRoad:
            env.frictionMultiplier = 1.0;
            env.rollingResistanceMultiplier = 1.0;
            env.fuelRateMultiplier = 1.0;
            env.speedCapMultiplier = 1.0;
            env.visibilityMeters = 120.0;
            break;
        case TerrainType::RoughTerrain:
            env.frictionMultiplier = 0.72;
            env.rollingResistanceMultiplier = 2.1;
            env.fuelRateMultiplier = 1.45;
            env.speedCapMultiplier = 0.65;
            env.visibilityMeters = 90.0;
            break;
        case TerrainType::AgriculturalField:
            env.frictionMultiplier = 0.60;
            env.rollingResistanceMultiplier = 2.8;
            env.fuelRateMultiplier = 1.75;
            env.speedCapMultiplier = 0.55;
            env.visibilityMeters = 100.0;
            break;
        case TerrainType::LowVisibility:
            env.frictionMultiplier = 0.85;
            env.rollingResistanceMultiplier = 1.15;
            env.fuelRateMultiplier = 1.05;
            env.speedCapMultiplier = 0.50;
            env.visibilityMeters = 18.0;
            break;
        }

        switch (weather) {
        case WeatherType::Clear:
            break;
        case WeatherType::Rain:
            env.frictionMultiplier *= 0.80;
            env.rollingResistanceMultiplier *= 1.15;
            env.fuelRateMultiplier *= 1.08;
            env.speedCapMultiplier *= 0.85;
            env.visibilityMeters = std::min(env.visibilityMeters, 55.0);
            break;
        case WeatherType::Fog:
            env.speedCapMultiplier *= 0.65;
            env.visibilityMeters = std::min(env.visibilityMeters, 22.0);
            break;
        case WeatherType::Night:
            env.speedCapMultiplier *= 0.80;
            env.visibilityMeters = std::min(env.visibilityMeters, 35.0);
            break;
        }

        env.frictionMultiplier = std::clamp(env.frictionMultiplier, 0.25, 1.0);
        env.speedCapMultiplier = std::clamp(env.speedCapMultiplier, 0.25, 1.0);
        return env;
    }

    [[nodiscard]] static constexpr const char* terrainToString(TerrainType t) noexcept {
        switch (t) {
        case TerrainType::NormalRoad:        return "normal_road";
        case TerrainType::RoughTerrain:      return "rough_terrain";
        case TerrainType::AgriculturalField: return "agricultural_field";
        case TerrainType::LowVisibility:     return "low_visibility";
        }
        return "normal_road";
    }

    [[nodiscard]] static constexpr const char* weatherToString(WeatherType w) noexcept {
        switch (w) {
        case WeatherType::Clear: return "clear";
        case WeatherType::Rain:  return "rain";
        case WeatherType::Fog:   return "fog";
        case WeatherType::Night: return "night";
        }
        return "clear";
    }

    [[nodiscard]] static TerrainType parseTerrain(const std::string& raw) noexcept {
        std::string s = raw;
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (s == "rough_terrain" || s == "rough") return TerrainType::RoughTerrain;
        if (s == "agricultural_field" || s == "ag_field" || s == "field" || s == "farm") {
            return TerrainType::AgriculturalField;
        }
        if (s == "low_visibility" || s == "fog") return TerrainType::LowVisibility;
        return TerrainType::NormalRoad;
    }

    [[nodiscard]] static WeatherType parseWeather(const std::string& raw) noexcept {
        std::string s = raw;
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (s == "rain" || s == "rainy") return WeatherType::Rain;
        if (s == "fog" || s == "foggy") return WeatherType::Fog;
        if (s == "night" || s == "dark") return WeatherType::Night;
        return WeatherType::Clear;
    }
};

} // namespace autosimx::world
