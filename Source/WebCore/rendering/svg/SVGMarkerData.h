/*
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include "FloatConversion.h"
#include "Path.h"
#include <array>
#include <numeric>

namespace WebCore {

class RenderSVGResourceMarker;

enum class SVGMarkerType : uint8_t {
    Start,
    Middle,
    End
};

struct MarkerPosition {
    MarkerPosition(SVGMarkerType useType, const FloatPoint& useOrigin, float useAngle)
        : type(useType)
        , origin(useOrigin)
        , angle(useAngle)
    {
    }

    SVGMarkerType type;
    FloatPoint origin;
    float angle;
};

class SVGMarkerData {
public:
    SVGMarkerData(Vector<MarkerPosition>& positions, bool reverseStart)
        : m_positions(positions)
        , m_reverseStart(reverseStart)
    {
    }

    static void updateFromPathElement(SVGMarkerData& markerData, const PathElement& element)
    {
        // First update the outslope for the previous element.
        if (element.type == PathElement::Type::CloseSubpath) {
            // A zero-length closepath takes the direction at the end of the preceding segment.
            // https://w3c.github.io/svgwg/svg2-draft/paths.html#PathDirectionality
            if (markerData.isZeroLengthClosePath())
                markerData.m_outslopePoints = markerData.m_inslopePoints;
            else
                markerData.updateOutslope(markerData.m_subpathStart);
        } else if (element.type != PathElement::Type::MoveToPoint)
            markerData.updateOutslope(element.points[0]);

        // Record the marker for the previous element.
        if (markerData.m_elementIndex > 0) {
            SVGMarkerType markerType = markerData.m_elementIndex == 1 ? SVGMarkerType::Start : SVGMarkerType::Middle;
            SVGMarkerType markerTypeForOrientation;
            if (markerData.m_previousWasMoveTo)
                markerTypeForOrientation = SVGMarkerType::Start;
            else if (element.type == PathElement::Type::MoveToPoint)
                markerTypeForOrientation = SVGMarkerType::End;
            else
                markerTypeForOrientation = markerType;
            markerData.m_positions.append(MarkerPosition(markerType, markerData.m_origin, markerData.currentAngle(markerTypeForOrientation)));
        }

        // Update our marker data for this element.
        markerData.updateMarkerDataForPathElement(element);
        markerData.m_previousWasMoveTo = element.type == PathElement::Type::MoveToPoint;
        ++markerData.m_elementIndex;
    }

    void pathIsDone()
    {
        m_positions.append(MarkerPosition(SVGMarkerType::End, m_origin, currentAngle(SVGMarkerType::End)));
    }

private:
    float currentAngle(SVGMarkerType type) const
    {
        // For details of this calculation, see: http://www.w3.org/TR/SVG/single-page.html#painting-MarkerElement
        FloatPoint inSlope(m_inslopePoints[1] - m_inslopePoints[0]);
        FloatPoint outSlope(m_outslopePoints[1] - m_outslopePoints[0]);

        double inAngle = rad2deg(inSlope.slopeAngleRadians());
        double outAngle = rad2deg(outSlope.slopeAngleRadians());

        switch (type) {
        case SVGMarkerType::Start:
            if (m_reverseStart)
                return narrowPrecisionToFloat(outAngle - 180);
            return narrowPrecisionToFloat(outAngle);
        case SVGMarkerType::Middle:
            // WK193015: Prevent bugs due to angles being non-continuous.
            if (std::abs(inAngle - outAngle) > 180)
                inAngle += 360;
            return narrowPrecisionToFloat(std::midpoint(inAngle, outAngle));
        case SVGMarkerType::End:
            return narrowPrecisionToFloat(inAngle);
        }

        ASSERT_NOT_REACHED();
        return 0;
    }

    // A closepath whose current point is already the subpath start, after at least one drawing segment.
    bool isZeroLengthClosePath() const
    {
        return !m_previousWasMoveTo && m_origin == m_subpathStart;
    }

    void updateOutslope(const FloatPoint& point)
    {
        m_outslopePoints[0] = m_origin;
        m_outslopePoints[1] = point;
    }

    void updateInslope(const FloatPoint& point)
    {
        m_inslopePoints[0] = m_origin;
        m_inslopePoints[1] = point;
    }

    void updateMarkerDataForPathElement(const PathElement& element)
    {
        auto& points = element.points;

        switch (element.type) {
        case PathElement::Type::AddQuadCurveToPoint:
            // FIXME: https://bugs.webkit.org/show_bug.cgi?id=33115 (PathElement::Type::AddQuadCurveToPoint not handled for <marker>)
            m_origin = points[1];
            break;
        case PathElement::Type::AddCurveToPoint:
            m_inslopePoints[0] = points[1];
            m_inslopePoints[1] = points[2];
            m_origin = points[2];
            break;
        case PathElement::Type::MoveToPoint:
            m_subpathStart = points[0];
            [[fallthrough]];
        case PathElement::Type::AddLineToPoint:
            updateInslope(points[0]);
            m_origin = points[0];
            break;
        case PathElement::Type::CloseSubpath:
            if (!isZeroLengthClosePath())
                updateInslope(m_subpathStart);
            m_origin = m_subpathStart;
            break;
        }
    }

    Vector<MarkerPosition>& m_positions;
    unsigned m_elementIndex { 0 };
    FloatPoint m_origin;
    FloatPoint m_subpathStart;
    std::array<FloatPoint, 2> m_inslopePoints;
    std::array<FloatPoint, 2> m_outslopePoints;
    bool m_reverseStart;
    bool m_previousWasMoveTo { false };
};

} // namespace WebCore
