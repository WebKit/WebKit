/*
 * Copyright (C) 2019-2023 Apple Inc. All rights reserved.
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
#include "Highlight.h"

#include "Document.h"
#include "IDLTypes.h"
#include "JSDOMSetLike.h"
#include "JSHighlight.h"
#include "JSStaticRange.h"
#include "NodeTraversal.h"
#include "Range.h"
#include "RenderBlockFlow.h"
#include "RenderHighlight.h"
#include "RenderObjectDocument.h"
#include "StaticRange.h"
#include <wtf/Borrow.h>
#include <wtf/NeverDestroyed.h>

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(Highlight);

void Highlight::repaintRange(const AbstractRange& range)
{
    auto sortedRange = makeSimpleRange(range);
    if (is_gt(treeOrder<ComposedTree>(sortedRange.start, sortedRange.end)))
        std::swap(sortedRange.start, sortedRange.end);
    // Highlight decorations can paint outside a renderer's ink overflow, so also repaint containing blocks (collected to avoid redundant repaints of shared containers).
    SingleThreadWeakHashSet<RenderBoxModelObject> containingBlocks;
    for (GCKeepAliveRef node : intersectingNodes(sortedRange)) {
        if (CheckedPtr renderer = node->renderer()) {
            renderer->repaint();
            if (CheckedPtr containingBlock = renderer->containingBlock())
                containingBlocks.add(*containingBlock);
        }
    }
    for (CheckedRef containingBlock : containingBlocks)
        containingBlock->repaint();
}

Ref<Highlight> Highlight::create(FixedVector<std::reference_wrapper<AbstractRange>>&& initialRanges)
{
    return adoptRef(*new Highlight(WTF::move(initialRanges)));
}

Highlight::~Highlight()
{
    // Runs at sweep. The positions of the HighlightRanges hold nodes, whose last deref must not run in
    // a GC destructor (D11). Nothing may read range() from here on: the ranges can be dead too.
    // m_highlightRangesForRenderer holds only ranges that are also in m_highlightRanges.
    if (m_highlightRanges.isEmpty())
        return;
    deferUntilAfterSweep([highlightRanges = WTF::move(m_highlightRanges), highlightRangesForRenderer = WTF::move(m_highlightRangesForRenderer)] { });
}

Highlight::Highlight(FixedVector<std::reference_wrapper<AbstractRange>>&& initialRanges)
{
    didConstructGCRoot(this);
    m_ranges.set(*this, WTF::map(initialRanges, [](AbstractRange& range) {
        return Ref { range };
    }));
    m_highlightRanges = WTF::map(initialRanges, [&](std::reference_wrapper<AbstractRange>& range) {
        return HighlightRange::create(range.get());
    });
}

void Highlight::initializeSetLike(DOMSetAdapter& set)
{
    for (auto& highlightRange : borrow(m_highlightRanges))
        set.add<IDLInterface<AbstractRange>>(highlightRange->range());
}

bool Highlight::removeFromSetLike(const AbstractRange& range)
{
    invalidateHighlightRangesForRenderer();
    bool removed = m_highlightRanges.removeFirstMatching([&range](const Ref<HighlightRange>& current) {
        repaintRange(range);
        return &current->range() == &range;
    });
    if (removed)
        m_ranges.removeFirst(*this, const_cast<AbstractRange&>(range));
    return removed;
}

void Highlight::clearFromSetLike()
{
    invalidateHighlightRangesForRenderer();
    for (auto& highlightRange : std::exchange(m_highlightRanges, { }))
        repaintRange(highlightRange->range());
    m_ranges.clear(*this);
}

bool Highlight::addToSetLike(AbstractRange& range)
{
    invalidateHighlightRangesForRenderer();
    auto index = m_highlightRanges.findIf([&range](const Ref<HighlightRange>& current) {
        return &current->range() == &range;
    });
    if (index == notFound) {
        repaintRange(range);
        m_ranges.append(*this, range);
        m_highlightRanges.append(HighlightRange::create(range));
        return true;
    }
    // Move to last since SetLike is an ordered set.
    Ref highlightRangeToMove = WTF::move(borrow(m_highlightRanges)[index]);
    m_highlightRanges.append(WTF::move(highlightRangeToMove));
    m_highlightRanges.removeAt(index);
    return false;
}

void Highlight::repaint()
{
    for (auto& highlightRange : borrow(m_highlightRanges))
        repaintRange(highlightRange->range());
}

void Highlight::setAllRangesNeedPositionUpdate()
{
    for (auto& highlightRange : m_highlightRanges)
        highlightRange->setNeedsPositionUpdate();
}

void Highlight::invalidateHighlightRangesForRenderer()
{
    m_highlightRangesForRenderer.clear();
    m_highlightRangesForRendererDocument = nullptr;
}

void Highlight::updateHighlightRangesForRendererIfNeeded(Document& document)
{
    if (m_highlightRangesForRendererDocument == &document
        && m_highlightRangesForRendererDOMTreeVersion == document.domTreeVersion()
        && m_highlightRangesForRendererRenderTreeVersion == document.renderTreeVersion())
        return;

    m_highlightRangesForRenderer.clear();
    m_highlightRangesForRendererDocument = document;
    m_highlightRangesForRendererDOMTreeVersion = document.domTreeVersion();
    m_highlightRangesForRendererRenderTreeVersion = document.renderTreeVersion();

    RenderHighlight renderHighlight;
    for (auto& highlightRange : borrow(m_highlightRanges)) {
        if (!renderHighlight.setRenderRange(highlightRange))
            continue;
        if (&renderHighlight.start()->document() != &document)
            continue;
        renderHighlight.forEachRendererInRange([&](RenderObject& renderer) {
            auto& rangesForRenderer = m_highlightRangesForRenderer.ensure(renderer, [] {
                return Vector<Ref<HighlightRange>> { };
            }).iterator->value;
            if (rangesForRenderer.isEmpty() || rangesForRenderer.last().ptr() != highlightRange.ptr())
                rangesForRenderer.append(highlightRange);
        });
    }
}

const Vector<Ref<HighlightRange>>& Highlight::highlightRangesFor(const RenderObject& renderer)
{
    updateHighlightRangesForRendererIfNeeded(renderer.document());

    auto it = m_highlightRangesForRenderer.find(renderer);
    if (it == m_highlightRangesForRenderer.end()) {
        static NeverDestroyed<Vector<Ref<HighlightRange>>> emptyVector;
        return emptyVector.get();
    }
    return it->value;
}

void Highlight::setPriority(int priority)
{
    if (m_priority == priority)
        return;
    m_priority = priority;
    repaint();
}

} // namespace WebCore
