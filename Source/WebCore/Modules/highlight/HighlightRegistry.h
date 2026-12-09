/*
 * Copyright (C) 2019-2020 Apple Inc. All rights reserved.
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

#include <WebCore/Highlight.h>
#include <WebCore/HighlightVisibility.h>
#include <wtf/Lock.h>
#include <wtf/OrderedHashMap.h>
#include <wtf/WeakPtr.h>
#include <wtf/RefCounted.h>
#include <wtf/text/AtomStringHash.h>

namespace WebCore {

class DOMMapAdapter;
class Document;
class DOMString;
class Highlight;
class StaticRange;
class WeakPtrImplWithEventTargetData;

struct HighlightHitResult;
struct HighlightsFromPointOptions;

// A value of HighlightRegistry::map().
inline Highlight& highlightFromMapValue(Highlight* value) { return *value; }

// GC DOM (INTERFACE-CHANGES P3O-9): the map does not pin its highlights. The owner document traces them
// (Document::visitGCMembers), and so does the JS maplike's backing map in the registry's wrapper, which holds
// the same highlights; a pin here would keep the document alive through its own ranges.
class HighlightRegistry : public RefCounted<HighlightRegistry> {
public:
    static Ref<HighlightRegistry> create(Document& document) { return adoptRef(*new HighlightRegistry(document)); }
    using HighlightMap = OrderedHashMap<AtomString, Highlight*>;

    void initializeMapLike(DOMMapAdapter&);
    void setFromMapLike(AtomString&&, Ref<Highlight>&&);
    void clear();
    bool remove(const AtomString&);
    bool isEmpty() const { return map().isEmpty(); }    

    HighlightVisibility highlightsVisibility() const { return m_highlightVisibility; }
#if ENABLE(APP_HIGHLIGHTS)
    WEBCORE_EXPORT void setHighlightVisibility(HighlightVisibility);
#endif
    
    WEBCORE_EXPORT void addAnnotationHighlightWithRange(Ref<StaticRange>&&);
    const HighlightMap& map() const LIFETIME_BOUND { return m_map; }

    // GC thread, from the owner document's visitGCMembers.
    template<typename Visitor> void visitHighlightsInGCThread(Visitor& visitor) const
    {
        Locker locker { m_mapLock };
        for (auto* highlight : m_map.values())
            visitor.appendUnbarriered(gcCell(*highlight));
    }
    // ~Document, at sweep: forgets the highlights without touching them (they may be dead too).
    void clearForDocumentDestruction();

    Vector<HighlightHitResult> highlightsFromPoint(Document&, float x, float y, HighlightsFromPointOptions&&);
    
private:
    explicit HighlightRegistry(Document&);
    HighlightMap m_map;
    mutable Lock m_mapLock; // Mutations of m_map, and the GC thread's visit.
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_document; // Barriered after a store into m_map.

    HighlightVisibility m_highlightVisibility { HighlightVisibility::Hidden };
};

}

