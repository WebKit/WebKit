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

#include <WebCore/AccessibilityMockObject.h>
#include <WebCore/CharacterRange.h>

namespace WebCore {

class AccessibilityRenderObject;
class Text;

// One paragraph of a preformatted text object, exposed in its place. The text object keeps its text runs and
// stays the anchor of every text marker; a segment only refers to a range of the text node's data.
class AccessibilityTextSegment final : public AccessibilityMockObject {
public:
    static Ref<AccessibilityTextSegment> create(AXID, AXObjectCache&, unsigned index);
    virtual ~AccessibilityTextSegment();

    // The paragraph's content as DOM offsets into the text node's data, from the text object's paragraph ranges.
    CharacterRange domRange() const;

    AccessibilityRenderObject* textObject() const;
    Text* textNode() const;
    std::optional<SimpleRange> segmentRange() const;
    String stringValue() const final;
    String textUnderElement(TextUnderElementMode = { }) const final { return stringValue(); }
    LayoutRect elementRect() const final;
    LayoutRect boundingBoxRect() const final { return elementRect(); }

    bool hasBoldFont() const final;
    bool hasItalicFont() const final;
    bool hasUnderline() const final;
    bool hasSameFont(AXCoreObject&) final;
    bool hasSameFontColor(AXCoreObject&) final;
    bool hasSameStyle(AXCoreObject&) final;
    RefPtr<Element> actionElement() const final;
    VisiblePositionRange selectedVisiblePositionRange() const final;
    void setSelectedVisiblePositionRange(const VisiblePositionRange&) const final;
    VisiblePosition visiblePositionForIndex(int) const final;
    int indexForVisiblePosition(const VisiblePosition&) const final;

    // The object whose style and renderer serve a segment's style APIs: its text object.
    static Ref<AXCoreObject> styleSource(AXCoreObject&);

private:
    explicit AccessibilityTextSegment(AXID, AXObjectCache&, unsigned index);

    AccessibilityRole determineAccessibilityRole() final { return AccessibilityRole::StaticText; }
    bool isTextSegment() const final { return true; }
    bool computeIsIgnored() const final;
    bool canHaveChildren() const final { return false; }
    void addChildren() final;
    // A segment belongs to its text object for its whole life, also while the text object rebuilds its children.
    void detachFromParent() final { }

    const unsigned m_index;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::AccessibilityTextSegment)
    static bool isType(const WebCore::AccessibilityObject& object) { return object.isTextSegment(); }
SPECIALIZE_TYPE_TRAITS_END()
