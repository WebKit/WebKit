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

#pragma once

#include <WebCore/GCWeak.h>
#include <WebCore/LayoutPoint.h>
#include <WebCore/LayoutSize.h>
#include <WebCore/Path.h>
#include <WebCore/StyleLineWidth.h>
#include <WebCore/StyleZoomPrimitives.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class HTMLAreaElement;
class WeakPtrImplWithEventTargetData;

// The shape and coords attributes of an <area>.
struct ImageMapAreaShape {
    enum class Kind : uint8_t { Default, Poly, Rect, Circle };

    Kind kind { Kind::Rect };
    Vector<double> coords;

    bool isDefault() const { return kind == Kind::Default; }
    // The size is only used by the default shape, which covers the whole image.
    Path path(const LayoutSize& = { }) const;

    bool operator==(const ImageMapAreaShape&) const = default;
};

// The areas of a <map>, built from its <area> elements. The images using the map share it.
class ImageMap : public RefCounted<ImageMap> {
    WTF_MAKE_TZONE_ALLOCATED(ImageMap);
public:
    struct Area {
        Area(HTMLAreaElement&, ImageMapAreaShape&&);

        GCWeak<HTMLAreaElement, WeakPtrImplWithEventTargetData> element;
        ImageMapAreaShape shape;
        // Empty for the default shape.
        Path path;

        bool operator==(const Area&) const;
    };

    static Ref<ImageMap> create(Vector<Area>&& areas) { return adoptRef(*new ImageMap(WTF::move(areas))); }

    const Vector<Area>& areas() const LIFETIME_BOUND { return m_areas; }

    // The first area containing the location, in the coordinates of the unzoomed image. A default area applies
    // when no other area does.
    HTMLAreaElement* areaAt(const LayoutPoint&) const;

    bool operator==(const ImageMap&) const;

private:
    explicit ImageMap(Vector<Area>&& areas)
        : m_areas(WTF::move(areas))
    {
    }

    const Vector<Area> m_areas;
};

// The focus ring of the focused <area> of an image.
struct ImageMapFocusRing {
    // The focused area in the ImageMap of the image.
    size_t areaIndex { 0 };
    Style::LineWidth outlineWidth;
    Style::ZoomFactor zoom;

    bool operator==(const ImageMapFocusRing&) const = default;
};

} // namespace WebCore
