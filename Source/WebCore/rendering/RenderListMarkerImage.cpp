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
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "RenderListMarkerImage.h"

#include "ConcreteObjectSize.h"
#include "FontMetrics.h"
#include "NaturalDimensions.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderObjectInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleListStyleImageSizing.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderListMarkerImage);

RenderListMarkerImage::RenderListMarkerImage(Document& document, UniqueRef<Style::ComputedStyle>&& style, Style::Image& image)
    : RenderImage(Type::ListMarkerImage, document, WTF::move(style), &image)
{
    ASSERT(isRenderListMarkerImage());
}

RenderListMarkerImage::~RenderListMarkerImage() = default;

ConcreteObjectSize RenderListMarkerImage::concreteObjectSize(NaturalDimensions zoomedNaturalDimensions) const
{
    // FIXME: The spec says this should be 1em - https://drafts.csswg.org/css-lists-3/#valdef-list-style-image-image
    LayoutUnit markerSide = protect(style())->metricsOfPrimaryFont().intAscent() / 2_lu;
    return Style::ListStyleImageSizing { markerSide }.resolve(zoomedNaturalDimensions);
}

LayoutUnit RenderListMarkerImage::computeReplacedLogicalWidth(IsComputingIntrinsicSize) const
{
    auto size = concreteObjectSize(zoomedNaturalDimensions()).size();
    return LayoutUnit { isHorizontalWritingMode() ? size.width() : size.height() };
}

LayoutUnit RenderListMarkerImage::computeReplacedLogicalHeight(std::optional<LayoutUnit>) const
{
    auto size = concreteObjectSize(zoomedNaturalDimensions()).size();
    return LayoutUnit { isHorizontalWritingMode() ? size.height() : size.width() };
}

} // namespace WebCore
