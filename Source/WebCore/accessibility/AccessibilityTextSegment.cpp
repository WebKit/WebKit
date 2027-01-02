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
#include "Element.h"
#include "GeometryUtilities.h"
#include "Position.h"
#include "RenderObject.h"
#include "SimpleRange.h"
#include "Text.h"
#include "TextIterator.h"
#include "VisiblePosition.h"

namespace WebCore {

AccessibilityTextSegment::AccessibilityTextSegment(AXID axID, AXObjectCache& cache, unsigned index)
    : AccessibilityMockObject(axID, cache)
    , m_index(index)
{
}

AccessibilityTextSegment::~AccessibilityTextSegment() = default;

Ref<AccessibilityTextSegment> AccessibilityTextSegment::create(AXID axID, AXObjectCache& cache, unsigned index)
{
    return adoptRef(*new AccessibilityTextSegment(axID, cache, index));
}

CharacterRange AccessibilityTextSegment::domRange() const
{
    RefPtr textObject = this->textObject();
    if (!textObject)
        return { };
    const auto& ranges = textObject->textSegmentRanges();
    return m_index < ranges.size() ? ranges[m_index] : CharacterRange { };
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

    auto domRange = this->domRange();
    unsigned length = textNode->length();
    unsigned start = std::min<unsigned>(domRange.location, length);
    unsigned end = std::clamp<unsigned>(domRange.location + domRange.length, start, length);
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
    return !textObject || textObject->computeIsIgnoredIgnoringTextSegments();
}

Ref<AXCoreObject> AccessibilityTextSegment::styleSource(AXCoreObject& object)
{
    RefPtr liveObject = dynamicDowncast<AccessibilityObject>(object);
    if (RefPtr segment = liveObject ? dynamicDowncast<AccessibilityTextSegment>(*liveObject) : nullptr) {
        if (RefPtr textObject = segment->textObject())
            return textObject.releaseNonNull();
    }
    return object;
}

bool AccessibilityTextSegment::hasBoldFont() const
{
    RefPtr textObject = this->textObject();
    return textObject && textObject->hasBoldFont();
}

bool AccessibilityTextSegment::hasItalicFont() const
{
    RefPtr textObject = this->textObject();
    return textObject && textObject->hasItalicFont();
}

bool AccessibilityTextSegment::hasUnderline() const
{
    RefPtr textObject = this->textObject();
    return textObject && textObject->hasUnderline();
}

bool AccessibilityTextSegment::hasSameFont(AXCoreObject& object)
{
    RefPtr textObject = this->textObject();
    return textObject && textObject->hasSameFont(styleSource(object).get());
}

bool AccessibilityTextSegment::hasSameFontColor(AXCoreObject& object)
{
    RefPtr textObject = this->textObject();
    return textObject && textObject->hasSameFontColor(styleSource(object).get());
}

bool AccessibilityTextSegment::hasSameStyle(AXCoreObject& object)
{
    RefPtr textObject = this->textObject();
    return textObject && textObject->hasSameStyle(styleSource(object).get());
}

RefPtr<Element> AccessibilityTextSegment::actionElement() const
{
    RefPtr textObject = this->textObject();
    return textObject ? textObject->actionElement() : nullptr;
}

VisiblePositionRange AccessibilityTextSegment::selectedVisiblePositionRange() const
{
    RefPtr<AccessibilityObject> textObject = this->textObject();
    return textObject ? textObject->selectedVisiblePositionRange() : VisiblePositionRange { };
}

void AccessibilityTextSegment::setSelectedVisiblePositionRange(const VisiblePositionRange& range) const
{
    if (RefPtr textObject = this->textObject())
        textObject->setSelectedVisiblePositionRange(range);
}

VisiblePosition AccessibilityTextSegment::visiblePositionForIndex(int index) const
{
    std::optional range = segmentRange();
    if (!range || index < 0)
        return { };
    return VisiblePosition { makeContainerOffsetPosition(resolveCharacterRange(*range, { static_cast<uint64_t>(index), 0 }).start) };
}

int AccessibilityTextSegment::indexForVisiblePosition(const VisiblePosition& position) const
{
    std::optional range = segmentRange();
    auto boundary = makeBoundaryPoint(position);
    if (!range || !boundary || !contains(*range, *boundary))
        return 0;
    return characterCount({ range->start, *boundary });
}

void AccessibilityTextSegment::addChildren()
{
    AX_ASSERT(!m_childrenInitialized);
    m_childrenInitialized = true;
}

} // namespace WebCore
