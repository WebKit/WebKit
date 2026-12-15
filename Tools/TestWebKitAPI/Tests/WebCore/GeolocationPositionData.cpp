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

#include <WebCore/GeolocationPositionData.h>
#include <cmath>
#include <limits>

namespace TestWebKitAPI {

using WebCore::GeolocationPositionData;

static constexpr double infinity = std::numeric_limits<double>::infinity();
static constexpr double notANumber = std::numeric_limits<double>::quiet_NaN();
static constexpr double huge = 1e308;

static GeolocationPositionData position(double latitude, double longitude, double accuracy = 8)
{
    return { 1000, latitude, longitude, accuracy };
}

static GeolocationPositionData coarsen(const GeolocationPositionData& source)
{
    auto coarse = source.coarsened();
    EXPECT_TRUE(coarse);
    return coarse.value_or(GeolocationPositionData { });
}

static void expectWellFormed(const GeolocationPositionData& coarse)
{
    EXPECT_TRUE(std::isfinite(coarse.latitude));
    EXPECT_TRUE(std::isfinite(coarse.longitude));
    EXPECT_TRUE(std::isfinite(coarse.accuracy));
    EXPECT_LE(std::abs(coarse.latitude), 90);
    EXPECT_GE(coarse.longitude, -180);
    EXPECT_LE(coarse.longitude, 180);
    EXPECT_GE(coarse.accuracy, 5000);
    EXPECT_FALSE(std::fmod(coarse.accuracy, 1000));
    EXPECT_FALSE(!coarse.latitude && std::signbit(coarse.latitude));
    EXPECT_FALSE(!coarse.longitude && std::signbit(coarse.longitude));
    EXPECT_FALSE(coarse.altitude);
    EXPECT_FALSE(coarse.altitudeAccuracy);
    EXPECT_FALSE(coarse.heading);
    EXPECT_FALSE(coarse.speed);
    EXPECT_FALSE(coarse.floorLevel);
}

TEST(GeolocationPositionData, CoarsenedSnapsToTheCellCenter)
{
    auto coarse = coarsen(position(37.331, -122.031));
    EXPECT_NEAR(37.342342, coarse.latitude, 0.0001);
    EXPECT_NEAR(-122.021411, coarse.longitude, 0.0001);
    EXPECT_EQ(1000, coarse.timestamp);
    expectWellFormed(coarse);
}

TEST(GeolocationPositionData, CoarsenedClearsOptionalFields)
{
    GeolocationPositionData source { 1000, 37.331, -122.031, 8, 25, 5, 90, 3, 2 };
    expectWellFormed(coarsen(source));
}

TEST(GeolocationPositionData, CoarsenedRefusesNonFiniteCoordinates)
{
    for (double value : { notANumber, infinity, -infinity }) {
        EXPECT_FALSE(position(value, -122.031).coarsened());
        EXPECT_FALSE(position(37.331, value).coarsened());
        EXPECT_FALSE(position(value, value).coarsened());
    }
}

TEST(GeolocationPositionData, CoarsenedRefusesNonFiniteCoordinatesEvenWhenAlreadyCoarsened)
{
    for (double value : { notANumber, infinity, -infinity }) {
        GeolocationPositionData latitudeBroken { 1000, value, -122.031, 5000, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, true };
        GeolocationPositionData longitudeBroken { 1000, 37.331, value, 5000, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, true };
        EXPECT_FALSE(latitudeBroken.coarsened());
        EXPECT_FALSE(longitudeBroken.coarsened());
    }
}

TEST(GeolocationPositionData, CoarsenedTreatsInvalidAccuracyAsTheWorstCase)
{
    auto worstCase = coarsen(position(37.331, -122.031, 20038000)).accuracy;
    EXPECT_GE(worstCase, 20038000);
    for (double value : { notANumber, infinity, -infinity, -5.0, -0.001 }) {
        auto coarse = coarsen(position(37.331, -122.031, value));
        expectWellFormed(coarse);
        EXPECT_EQ(worstCase, coarse.accuracy);
    }
}

TEST(GeolocationPositionData, CoarsenedRefusesLatitudeOutOfRange)
{
    for (double value : { 90.0001, -90.0001, 100.0, -100.0, huge, -huge })
        EXPECT_FALSE(position(value, -122.031).coarsened());
    EXPECT_TRUE(position(90, -122.031).coarsened());
    EXPECT_TRUE(position(-90, -122.031).coarsened());
}

TEST(GeolocationPositionData, CoarsenedHandlesHugeFiniteInput)
{
    for (double value : { huge, -huge }) {
        expectWellFormed(coarsen(position(37.331, value)));
        expectWellFormed(coarsen(position(37.331, -122.031, value)));
    }
}

TEST(GeolocationPositionData, CoarsenedNeverReportsLessThanTheSourceAccuracy)
{
    EXPECT_GE(coarsen(position(37.331, -122.031, 6500)).accuracy, 6500);
    EXPECT_GE(coarsen(position(37.331, -122.031, 12000)).accuracy, 12000);
}

TEST(GeolocationPositionData, CoarsenedZeroHasNoSign)
{
    auto coarse = coarsen(position(-0.001, -0.001));
    EXPECT_FALSE(std::signbit(coarse.latitude));
    EXPECT_FALSE(std::signbit(coarse.longitude));
    EXPECT_EQ(0, coarse.latitude);
    EXPECT_EQ(0, coarse.longitude);
}

TEST(GeolocationPositionData, CoarsenedPutsBothSidesOfTheAntimeridianInOneCell)
{
    // 44.054 is a latitude row where cellCount / 2 times the step is not exactly 180 in double arithmetic.
    for (double latitude : { 0.0, 44.054, 47.4, -47.4, 64.7, -16.5 }) {
        auto east = coarsen(position(latitude, 179.99));
        auto west = coarsen(position(latitude, -179.99));
        EXPECT_EQ(east.longitude, west.longitude);
        EXPECT_EQ(east.latitude, west.latitude);
        EXPECT_EQ(-180, east.longitude);
        expectWellFormed(east);
        expectWellFormed(west);
    }
}

TEST(GeolocationPositionData, CoarsenedTwiceEqualsCoarsenedOnce)
{
    auto source = position(37.331, -122.031, 8);
    EXPECT_FALSE(source.isCoarsened);
    auto once = coarsen(source);
    auto twice = coarsen(once);
    EXPECT_TRUE(once.isCoarsened);
    EXPECT_TRUE(twice.isCoarsened);
    EXPECT_EQ(once.latitude, twice.latitude);
    EXPECT_EQ(once.longitude, twice.longitude);
    EXPECT_EQ(once.accuracy, twice.accuracy);
    EXPECT_EQ(5000, once.accuracy);
}

TEST(GeolocationPositionData, CoarsenedWrapsLongitudeOutsideRange)
{
    EXPECT_EQ(coarsen(position(0, 10)).longitude, coarsen(position(0, 370)).longitude);
    EXPECT_EQ(coarsen(position(0, 170)).longitude, coarsen(position(0, -190)).longitude);
    EXPECT_EQ(coarsen(position(0, std::remainder(huge, 360.0))).longitude, coarsen(position(0, huge)).longitude);
}

TEST(GeolocationPositionData, CoarsenedUsesOneCellAtThePoles)
{
    for (double latitude : { 90.0, -90.0 }) {
        for (double longitude : { -179.99, -90.0, 0.0, 90.0, 179.99 }) {
            auto coarse = coarsen(position(latitude, longitude));
            EXPECT_EQ(0, coarse.longitude);
            expectWellFormed(coarse);
        }
    }
}

} // namespace TestWebKitAPI
