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
#include "AccessibilityTextSegment.h"

#include "AXObjectCache.h"
#include "AccessibilityObjectInlines.h"
#include "AccessibilityRenderObject.h"
#include "GeometryUtilities.h"
#include "RenderObject.h"
#include "SimpleRange.h"
#include "Text.h"
#include "TextIterator.h"

namespace WebCore {

AccessibilityTextSegment::AccessibilityTextSegment(AXID axID, AXObjectCache& cache)
    : AccessibilityMockObject(axID, cache)
{
}

AccessibilityTextSegment::~AccessibilityTextSegment() = default;

Ref<AccessibilityTextSegment> AccessibilityTextSegment::create(AXID axID, AXObjectCache& cache)
{
    return adoptRef(*new AccessibilityTextSegment(axID, cache));
}

AccessibilityRenderObject* AccessibilityTextSegment::textObject() const
{
    return dynamicDowncast<AccessibilityRenderObject>(m_parent);
}

Text* AccessibilityTextSegment::textNode() const
{
    RefPtr textObject = this->textObject();
    return textObject ? dynamicDowncast<Text>(textObject->node()) : nullptr;
}

std::optional<SimpleRange> AccessibilityTextSegment::segmentRange() const
{
    RefPtr textNode = this->textNode();
    if (!textNode)
        return std::nullopt;

    unsigned length = textNode->length();
    unsigned start = std::min<unsigned>(m_domRange.location, length);
    unsigned end = std::clamp<unsigned>(m_domRange.location + m_domRange.length, start, length);
    return SimpleRange { { *textNode, start }, { *textNode, end } };
}

String AccessibilityTextSegment::stringValue() const
{
    std::optional range = segmentRange();
    return range ? plainText(*range) : String();
}

LayoutRect AccessibilityTextSegment::elementRect() const
{
    std::optional range = segmentRange();
    if (!range)
        return { };
    return unionRect(RenderObject::absoluteTextRects(*range).span());
}

bool AccessibilityTextSegment::computeIsIgnored() const
{
    RefPtr textObject = this->textObject();
    if (!textObject || textObject->textSegmentsAreHidden())
        return true;
    return isIgnoredByDefault();
}

void AccessibilityTextSegment::addChildren()
{
    AX_ASSERT(!m_childrenInitialized);
    m_childrenInitialized = true;
}

} // namespace WebCore
