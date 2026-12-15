/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "GeolocationPositionData.h"

#include <algorithm>
#include <wtf/MathExtras.h>

namespace WebCore {

std::optional<GeolocationPositionData> GeolocationPositionData::coarsened() const
{
    // A coordinate with no cell would be snapped to a place it never was, so the caller must report an error.
    if (!std::isfinite(latitude) || !std::isfinite(longitude) || std::abs(latitude) > 90)
        return std::nullopt;

    if (isCoarsened)
        return *this;

    constexpr double metersPerDegree = 111'000;
    constexpr double cellMeters = 5000;
    constexpr double accuracyStepMeters = 1000;
    // Cap on the source accuracy: half the Earth's circumference, the farthest apart two points can be.
    constexpr double accuracyCapMeters = 20'038'000;
    constexpr double latitudeStepDegrees = cellMeters / metersPerDegree;

    // A negative accuracy means CoreLocation has no valid fix, so it is treated like a missing one, as the worst case.
    double sourceAccuracy = (std::isfinite(accuracy) && accuracy >= 0) ? std::min(accuracy, accuracyCapMeters) : accuracyCapMeters;

    double snappedLatitude = std::clamp(std::round(latitude / latitudeStepDegrees) * latitudeStepDegrees, -90.0, 90.0);

    // Snapped latitude sets the longitude step so the longitude cell cannot reveal the true latitude. An even cell count
    // makes 0, 180 and -180 cell centers, so both sides of the antimeridian land in one cell. The poles have one cell.
    constexpr double minimumCosine = 0.0001;
    double rawStepDegrees = std::min(latitudeStepDegrees / std::max(std::cos(deg2rad(snappedLatitude)), minimumCosine), 360.0);
    int64_t cellCount = std::max<int64_t>(1, 2 * static_cast<int64_t>(std::floor(180 / rawStepDegrees)));
    double stepDegrees = 360.0 / cellCount;

    double snappedLongitude = 0;
    if (cellCount > 1) {
        int64_t half = cellCount / 2;
        int64_t index = std::llround(std::remainder(longitude, 360.0) / stepDegrees);
        snappedLongitude = (index >= half || index <= -half) ? -180.0 : index * stepDegrees;
    }

    // std::round gives -0.0 just south of the equator, and a page can tell -0.0 from 0.0.
    if (!snappedLatitude)
        snappedLatitude = 0;

    // The reported accuracy must reach the true position: the source error plus the farthest snapping can move the point,
    // measured at the cell's equator-ward edge, never tighter than one cell, and rounded up to a whole kilometer.
    double equatorwardLatitude = std::max(std::abs(snappedLatitude) - latitudeStepDegrees / 2, 0.0);
    double halfCellEastWestMeters = (stepDegrees / 2) * metersPerDegree * std::cos(deg2rad(equatorwardLatitude));
    double maximumSnapDisplacementMeters = std::hypot(cellMeters / 2, halfCellEastWestMeters);

    double coarseAccuracyMeters = std::ceil(std::max(cellMeters, sourceAccuracy + maximumSnapDisplacementMeters) / accuracyStepMeters) * accuracyStepMeters;
    GeolocationPositionData coarse { timestamp, snappedLatitude, snappedLongitude, coarseAccuracyMeters };
    coarse.isCoarsened = true;
    return coarse;
}

} // namespace WebCore
