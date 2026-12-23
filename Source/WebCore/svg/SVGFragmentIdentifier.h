/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "FloatRect.h"
#include "SVGPreserveAspectRatioValue.h"
#include "SVGTransformList.h"
#include "SVGZoomAndPanType.h"
#include "SpatialMediaFragment.h"
#include <optional>
#include <wtf/Variant.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

// https://w3c.github.io/svgwg/svg2-draft/linking.html#SVGFragmentIdentifiersDefinitions
class SVGFragmentIdentifier {
public:
    struct InvalidViewSpecification { };

    struct ViewSpecification {
        std::optional<FloatRect> viewBox;
        std::optional<SVGPreserveAspectRatioValue> preserveAspectRatio;
        std::optional<SVGZoomAndPanType> zoomAndPan;
        SVGTransformList::ParsedTransforms transforms;
    };

    // "xywh=0,0,10,10" could be a media fragment or the ID of a <view>. We need the SVG image's document to know which, so we keep both representations.
    struct IdentifierOrMediaFragment {
        String identifier;
        std::optional<SpatialMediaFragment> spatialMediaFragment;
    };

    using Value = Variant<InvalidViewSpecification, ViewSpecification, IdentifierOrMediaFragment>;

    explicit SVGFragmentIdentifier(StringView fragmentIdentifier);

    const Value& value() const LIFETIME_BOUND { return m_value; }

private:
    Value m_value;
};

} // namespace WebCore
