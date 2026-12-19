#pragma once

#include "autosimx/world/Vec2.hpp"

#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace autosimx::world {

/**
 * @brief Geographic WGS84 coordinate.
 */
struct GeoCoordinate {
    double latitude{0.0};  ///< Degrees north [-90, 90]
    double longitude{0.0}; ///< Degrees east [-180, 180]
    double altitude{0.0};  ///< Meters above reference plane
};

/**
 * @brief Equirectangular local ENU <-> WGS84 GPS coordinate mapper and
 *        agricultural field swath waypoint generator.
 */
class GeoCoordinateMapper {
public:
    static constexpr double kEarthRadiusMeters = 6378137.0;

    explicit GeoCoordinateMapper(double originLatDeg = 41.5067,
                                 double originLonDeg = -90.5151,
                                 double originAltMeters = 180.0) noexcept
        : originLatDeg_(originLatDeg)
        , originLonDeg_(originLonDeg)
        , originAltMeters_(originAltMeters)
        , cosOriginLat_(std::cos(originLatDeg * std::numbers::pi / 180.0)) {}

    [[nodiscard]] GeoCoordinate localToGps(const Vec2& localMeters) const noexcept {
        constexpr double kRadToDeg = 180.0 / std::numbers::pi;
        const double dLat = (localMeters.y / kEarthRadiusMeters) * kRadToDeg;
        const double dLon = (localMeters.x / (kEarthRadiusMeters * cosOriginLat_)) * kRadToDeg;
        return GeoCoordinate{
            .latitude = originLatDeg_ + dLat,
            .longitude = originLonDeg_ + dLon,
            .altitude = originAltMeters_
        };
    }

    [[nodiscard]] Vec2 gpsToLocal(const GeoCoordinate& gps) const noexcept {
        constexpr double kDegToRad = std::numbers::pi / 180.0;
        const double dLatRad = (gps.latitude - originLatDeg_) * kDegToRad;
        const double dLonRad = (gps.longitude - originLonDeg_) * kDegToRad;
        return Vec2{
            .x = dLonRad * kEarthRadiusMeters * cosOriginLat_,
            .y = dLatRad * kEarthRadiusMeters
        };
    }

    /**
     * @brief Generates boustrophedon (back-and-forth) parallel swath waypoints
     *        covering a rectangular agricultural field.
     */
    [[nodiscard]] static std::vector<Vec2> generateAgFieldWaypoints(
        double originX,
        double originY,
        double fieldLengthM,
        double fieldWidthM,
        double swathWidthM = 6.0) {
        std::vector<Vec2> waypoints;
        if (fieldLengthM <= 0.0 || fieldWidthM <= 0.0 || swathWidthM <= 0.0) {
            return waypoints;
        }
        const std::size_t rows = static_cast<std::size_t>(
            std::max(1.0, std::floor(fieldWidthM / swathWidthM) + 1.0));
        waypoints.reserve(rows * 2);
        for (std::size_t r = 0; r < rows; ++r) {
            const double y = originY + std::min(fieldWidthM, static_cast<double>(r) * swathWidthM);
            if (r % 2 == 0) {
                waypoints.push_back(Vec2{originX, y});
                waypoints.push_back(Vec2{originX + fieldLengthM, y});
            } else {
                waypoints.push_back(Vec2{originX + fieldLengthM, y});
                waypoints.push_back(Vec2{originX, y});
            }
        }
        return waypoints;
    }

    [[nodiscard]] double originLatitude() const noexcept { return originLatDeg_; }
    [[nodiscard]] double originLongitude() const noexcept { return originLonDeg_; }

private:
    double originLatDeg_;
    double originLonDeg_;
    double originAltMeters_;
    double cosOriginLat_;
};

} // namespace autosimx::world
