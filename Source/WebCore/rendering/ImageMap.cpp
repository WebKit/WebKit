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
#include "ImageMap.h"

#include "HTMLAreaElement.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ImageMap);

Path ImageMapAreaShape::path(const LayoutSize& size) const
{
    if (coords.isEmpty() && !isDefault())
        return { };

    Path path;
    switch (kind) {
    case Kind::Poly:
        if (coords.size() >= 6) {
            int numPoints = coords.size() / 2;
            path.moveTo(FloatPoint(coords[0], coords[1]));
            for (int i = 1; i < numPoints; ++i)
                path.addLineTo(FloatPoint(coords[i * 2], coords[i * 2 + 1]));
            path.closeSubpath();
        }
        break;
    case Kind::Circle:
        if (coords.size() >= 3) {
            auto radius = coords[2];
            if (radius > 0)
                path.addEllipseInRect(FloatRect(coords[0] - radius, coords[1] - radius, 2 * radius, 2 * radius));
        }
        break;
    case Kind::Rect:
        if (coords.size() >= 4) {
            auto x0 = coords[0];
            auto y0 = coords[1];
            auto x1 = coords[2];
            auto y1 = coords[3];
            path.addRect(FloatRect(x0, y0, x1 - x0, y1 - y0));
        }
        break;
    case Kind::Default:
        path.addRect({ { 0, 0 }, size });
        break;
    }
    return path;
}

ImageMap::Area::Area(HTMLAreaElement& element, ImageMapAreaShape&& shape)
    : element(element)
    , shape(WTF::move(shape))
    , path(this->shape.isDefault() ? Path { } : this->shape.path())
{
}

bool ImageMap::Area::operator==(const Area& other) const
{
    return element == other.element && shape == other.shape;
}

bool ImageMap::operator==(const ImageMap& other) const
{
    return m_areas == other.m_areas;
}

RefPtr<HTMLAreaElement> ImageMap::areaAt(const LayoutPoint& location) const
{
    RefPtr<HTMLAreaElement> defaultArea;
    for (auto& area : borrow(m_areas)) {
        if (area.shape.isDefault()) {
            if (!defaultArea)
                defaultArea = area.element.get();
            continue;
        }
        if (area.path.contains(location, WindRule::EvenOdd))
            return area.element.get();
    }
    return defaultArea;
}

} // namespace WebCore
