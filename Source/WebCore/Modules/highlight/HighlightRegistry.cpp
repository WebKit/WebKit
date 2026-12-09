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

#include "config.h"
#include "HighlightRegistry.h"

#include "Document.h"
#include "FloatRect.h"
#include "GCRootedContainers.h"
#include "HighlightHitResult.h"
#include "HighlightsFromPointOptions.h"
#include "IDLTypes.h"
#include "JSDOMMapLike.h"
#include "JSHighlight.h"
#include "NodeDocument.h"
#include "RenderObject.h"
#include "ShadowRoot.h"
#include "SimpleRange.h"
#include "StaticRange.h"
#include <algorithm>
#include <wtf/Borrow.h>

namespace WebCore {

HighlightRegistry::HighlightRegistry(Document& document)
    : m_document(document)
{
}

void HighlightRegistry::initializeMapLike(DOMMapAdapter& map)
{
    for (auto& [name, highlight] : m_map) {
        auto& protectedHighlight = highlightFromMapValue(highlight);
        map.set<IDLDOMString, IDLGCInterface<Highlight>>(name, protectedHighlight);
    }
}

Vector<HighlightHitResult> HighlightRegistry::highlightsFromPoint(Document& document, float x, float y, HighlightsFromPointOptions&& options)
{
    document.updateLayout();

    FloatPoint point { x, y };

    auto reachableGivenShadowRoots = [&](const Node& node) {
        for (auto* shadowRoot = node.containingShadowRoot(); shadowRoot;) {
            if (!options.shadowRoots.containsIf([&](auto& allowed) { return allowed.get() == shadowRoot; }))
                return false;
            auto* host = shadowRoot->host();
            shadowRoot = host ? host->containingShadowRoot() : nullptr;
        }
        return true;
    };

    struct HitCandidate {
        int priority { 0 };
        size_t registrationIndex { 0 };
        Vector<GCPersistent<AbstractRange>> ranges;
        GCPersistent<Highlight> highlight;
    };
    Vector<HitCandidate> candidates;

    size_t index = 0;
    for (auto& entry : m_map) {
        auto& highlight = highlightFromMapValue(entry.value);
        Vector<GCPersistent<AbstractRange>> matchingRanges;
        auto highlightRanges = highlight.highlightRanges();
        for (auto& highlightRange : borrow(highlightRanges)) {
            auto* abstractRange = highlightRange->range();
            if (!abstractRange || abstractRange->collapsed())
                continue;

            auto& startContainer = abstractRange->startContainer();
            if (&startContainer.document() != &document)
                continue;

            if (!reachableGivenShadowRoots(startContainer))
                continue;

            if (auto* staticRange = dynamicDowncast<StaticRange>(abstractRange); staticRange && !staticRange->computeValidity())
                continue;

            for (auto& rect : RenderObject::clientTextRects(makeSimpleRange(*abstractRange))) {
                if (rect.contains(point)) {
                    matchingRanges.append(abstractRange);
                    break;
                }
            }
        }

        if (!matchingRanges.isEmpty())
            candidates.append({ highlight.priority(), index, WTF::move(matchingRanges), highlight });
        ++index;
    }

    std::ranges::sort(candidates, [](auto& a, auto& b) {
        if (a.priority != b.priority)
            return a.priority > b.priority;
        return a.registrationIndex > b.registrationIndex;
    });

    return WTF::map(WTF::move(candidates), [](auto&& candidate) {
        return HighlightHitResult { WTF::move(candidate.highlight), WTF::move(candidate.ranges) };
    });
}

void HighlightRegistry::setFromMapLike(AtomString&& key, Highlight& highlight)
{
    if (auto* previousHighlight = m_map.get(key))
        previousHighlight->repaint();

    {
        Locker locker { m_mapLock };
        m_map.set(WTF::move(key), &highlight);
    }
    if (auto* document = m_document.get())
        nodeWriteBarrier(*document);
    highlight.setAllRangesNeedPositionUpdate();
    highlight.repaint();
}

void HighlightRegistry::clear()
{
    GCRootedVector<Highlight*> highlights;
    {
        Locker locker { m_mapLock };
        highlights.reserveInitialCapacity(m_map.size());
        for (auto* highlight : m_map.values())
            highlights.append(highlight);
        m_map.clear();
    }
    for (auto* highlight : highlights)
        highlight->clearFromSetLike();
}

void HighlightRegistry::clearForDocumentDestruction()
{
    Locker locker { m_mapLock };
    m_map.clear();
}

bool HighlightRegistry::remove(const AtomString& key)
{
    Highlight* highlight = nullptr;
    {
        Locker locker { m_mapLock };
        highlight = m_map.take(key);
    }
    if (!highlight)
        return false;

    highlight->repaint();
    return true;
}

#if ENABLE(APP_HIGHLIGHTS)
void HighlightRegistry::setHighlightVisibility(HighlightVisibility highlightVisibility)
{
    if (m_highlightVisibility == highlightVisibility)
        return;
    
    m_highlightVisibility = highlightVisibility;
    
    for (auto& highlight : m_map)
        highlight.value->repaint();
}
#endif

static const AtomString& annotationHighlightKey()
{
    static NeverDestroyed<const AtomString> key { "annotationHighlightKey"_s };
    return key.get();
}

void HighlightRegistry::addAnnotationHighlightWithRange(StaticRange& value)
{
    auto& key = annotationHighlightKey();
    if (auto* highlight = m_map.get(key)) {
        highlight->addToSetLike(value);
        return;
    }
    setFromMapLike(AtomString { key }, Highlight::create(FixedVector<GCPersistent<AbstractRange>> { GCPersistent<AbstractRange> { value } }));
}

}
