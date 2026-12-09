/*
 * Copyright (C) 2019-2025 Apple Inc. All rights reserved.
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

#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <WebCore/GCOwnedRef.h>
#include <WebCore/Position.h>
#include <WebCore/Range.h>
#include <WebCore/StaticRange.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/WeakHashMap.h>

namespace WebCore {

class DOMSetAdapter;
class Document;
class RenderObject;

// Owned by a Highlight, which keeps its range alive (Highlight::m_ranges).
class HighlightRange : public RefCountedAndCanMakeWeakPtr<HighlightRange> {
public:
    static Ref<HighlightRange> create(AbstractRange& range)
    {
        return adoptRef(*new HighlightRange(range));
    }

    AbstractRange& range() const LIFETIME_BOUND { return m_range.get(); }
    const Position& startPosition() const LIFETIME_BOUND { return m_startPosition; }
    void setStartPosition(Position&& startPosition) { m_startPosition = WTF::move(startPosition); }
    const Position& endPosition() const LIFETIME_BOUND { return m_endPosition; }
    void setEndPosition(Position&& endPosition) { m_endPosition = WTF::move(endPosition); }

    bool needsPositionUpdate() const { return m_needsPositionUpdate; }
    void setNeedsPositionUpdate() { m_needsPositionUpdate = true; }
    void didUpdatePositions() { m_needsPositionUpdate = false; }

private:
    explicit HighlightRange(AbstractRange& range)
        : m_range(range)
    {
        if (RefPtr liveRange = dynamicDowncast<Range>(range))
            liveRange->didAssociateWithHighlight();
    }

    const GCOwnedRef<AbstractRange> m_range;
    Position m_startPosition;
    Position m_endPosition;
    bool m_needsPositionUpdate { true };
};

// GC allocated (GC DOM Phase 3 prework O5, must-convert #37): it lives in its main-world JS wrapper cell
// and traces its ranges, so a highlight no longer pins them from its own memory. Ref<> is a pin.
class Highlight final : public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(Highlight);
public:
    using GCRootType = Highlight;

    WEBCORE_EXPORT static Ref<Highlight> create(FixedVector<std::reference_wrapper<AbstractRange>>&&);
    ~Highlight();
    static void repaintRange(const AbstractRange&);
    void clearFromSetLike();
    bool addToSetLike(AbstractRange&);
    bool removeFromSetLike(const AbstractRange&);
    void initializeSetLike(DOMSetAdapter&);

    enum class Type : uint8_t { Highlight, SpellingError, GrammarError };
    Type type() const { return m_type; }
    void setType(Type type) { m_type = type; }

    int priority() const { return m_priority; }
    void setPriority(int);

    void repaint();
    NODELETE void setAllRangesNeedPositionUpdate();
    const Vector<Ref<HighlightRange>>& highlightRanges() const LIFETIME_BOUND { return m_highlightRanges; }

    const Vector<Ref<HighlightRange>>& highlightRangesFor(const RenderObject&) LIFETIME_BOUND;
    void updateHighlightRangesForRendererIfNeeded(Document&);
    void invalidateHighlightRangesForRenderer();

    // GC thread (bound into s_gcTypeInfo).
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const { m_ranges.visit(visitor, *this); }

private:
    explicit Highlight(FixedVector<std::reference_wrapper<AbstractRange>>&&);

    // The range of each element of m_highlightRanges, in the same multiset; traced. HighlightRange::m_range
    // points into it.
    GCMemberVector<AbstractRange> m_ranges;
    Vector<Ref<HighlightRange>> m_highlightRanges;
    SingleThreadWeakHashMap<RenderObject, Vector<Ref<HighlightRange>>> m_highlightRangesForRenderer;
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_highlightRangesForRendererDocument;
    uint64_t m_highlightRangesForRendererDOMTreeVersion { 0 };
    uint64_t m_highlightRangesForRendererRenderTreeVersion { 0 };
    Type m_type { Type::Highlight };
    int m_priority { 0 };
};

} // namespace WebCore
