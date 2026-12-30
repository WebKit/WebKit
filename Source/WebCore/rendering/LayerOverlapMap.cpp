/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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
#include "LayerOverlapMap.h"
#include "Logging.h"
#include "RenderLayer.h"
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

struct RectList {
    Vector<LayoutRect> rects;
    LayoutRect boundingRect;

    static constexpr size_t recentRectsToTestForContainment = 4;

    bool isAlreadyCovered(const LayoutRect& rect) const
    {
        size_t recentCount = std::min(recentRectsToTestForContainment, rects.size());
        Borrow borrowedRects { rects };
        auto recentRects = borrowedRects.get() | std::views::reverse | std::views::take(recentCount);
        return std::ranges::any_of(recentRects, [&](auto& existingRect) { return existingRect.contains(rect); });
    }

    void removeRecentRectsCoveredBy(const LayoutRect& rect)
    {
        size_t recentCount = std::min(recentRectsToTestForContainment, rects.size());
        rects.removeAllMatching([&](auto& existingRect) { return rect.contains(existingRect); }, rects.size() - recentCount);
    }

    void append(const LayoutRect& rect)
    {
        if (isAlreadyCovered(rect))
            return;

        removeRecentRectsCoveredBy(rect);

        rects.append(rect);
        boundingRect.unite(rect);
    }

    void append(const RectList& rectList)
    {
        for (auto& rect : borrow(rectList.rects))
            append(rect);
    }

    NODELETE bool intersects(const LayoutRect& rect) const
    {
        if (!rects.size() || !rect.intersects(boundingRect))
            return false;

        for (const auto& currentRect : rects) {
            if (currentRect.intersects(rect))
                return true;
        }
        return false;
    }
};

static TextStream& operator<<(TextStream& ts, const RectList& rectList)
{
    ts << "bounds "_s << rectList.boundingRect << " ("_s << rectList.rects << " rects)"_s;
    return ts;
}

// Used to store overlap rects in a way that takes overflow into account.
// It stores a tree whose nodes are layers with composited scrolling. The tree is built lazily as layers are added whose containing block
// chains contain composited scrollers. The tree always starts at the root layer.
// Checking for overlap involves finding the node for the clipping layer enclosing the given layer (or the root),
// and comparing against the bounds of earlier siblings.
class OverlapMapContainer {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(OverlapMapContainer);
public:
    OverlapMapContainer(const RenderLayer& rootLayer, const RenderLayer& scopeLayer)
        : m_rootScope(rootLayer)
        , m_scopeLayer(scopeLayer)
    {
    }

    // Layers are added in z-order, lazily creating clipping scopes as necessary.
    void add(const RenderLayer&, const LayoutRect& bounds, const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers);
    NODELETE bool overlapsLayers(const RenderLayer&, const LayoutRect& bounds, const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers) const;
    bool isCoveredByRecentRects(const LayoutRect& bounds, const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers) const;
    void append(std::unique_ptr<OverlapMapContainer>&&);

    bool isEmpty() const;
    
    String dump(unsigned) const;

    NODELETE const RenderLayer& scopeLayer() const { return m_scopeLayer.get(); }

private:
    struct ClippingScope {
        ClippingScope(const RenderLayer& inLayer)
            : layer(inLayer)
        {
        }

        ClippingScope(const LayerOverlapMap::LayerAndBounds& layerAndBounds)
            : layer(layerAndBounds.layer.get())
            , bounds(layerAndBounds.bounds)
        {
        }

        NODELETE ClippingScope* childWithLayer(const RenderLayer& layer) const
        {
            for (auto& child : children) {
                if (&child.layer.get() == &layer)
                    return const_cast<ClippingScope*>(&child);
            }
            return nullptr;
        }

        ClippingScope* addChildWithLayerAndBounds(const LayerOverlapMap::LayerAndBounds& layerAndBounds)
        {
            children.append({ layerAndBounds });
            return &children.last();
        }

        ClippingScope* addChild(const ClippingScope& child)
        {
            ASSERT(&layer.get() != &child.layer.get());
            children.append(child);
            return &children.last();
        }

        void appendRect(const LayoutRect& bounds)
        {
            rectList.append(bounds);
        }

        const CheckedRef<const RenderLayer> layer;
        LayoutRect bounds; // Bounds of the composited clip.
        Vector<ClippingScope> children;
        RectList rectList;
    };

    NODELETE static ClippingScope* clippingScopeContainingLayerChildRecursive(const ClippingScope& currNode, const RenderLayer& layer)
    {
        for (auto& child : currNode.children) {
            if (&layer == &child.layer.get())
                return const_cast<ClippingScope*>(&currNode);

            if (auto* foundNode = clippingScopeContainingLayerChildRecursive(child, layer))
                return foundNode;
        }

        return nullptr;
    }

    NODELETE ClippingScope* scopeContainingLayer(const RenderLayer& layer) const
    {
        return clippingScopeContainingLayerChildRecursive(m_rootScope, layer);
    }
    
    static void mergeClippingScopesRecursive(const ClippingScope& sourceScope, ClippingScope& destScope);

    ClippingScope* ensureClippingScopeForLayers(const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers);
    ClippingScope* findClippingScopeForLayers(const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers) const;

    void recursiveOutputToStream(TextStream&, const ClippingScope&, unsigned depth) const;

    NODELETE const ClippingScope& rootScope() const LIFETIME_BOUND { return m_rootScope; }
    NODELETE ClippingScope& rootScope() LIFETIME_BOUND { return m_rootScope; }

    ClippingScope m_rootScope;
    const CheckedRef<const RenderLayer> m_scopeLayer;
};

NODELETE bool OverlapMapContainer::isEmpty() const
{
    return m_rootScope.rectList.rects.isEmpty() && m_rootScope.children.isEmpty();
}

ALWAYS_INLINE void OverlapMapContainer::add(const RenderLayer&, const LayoutRect& bounds, const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers)
{
    auto* layerScope = ensureClippingScopeForLayers(enclosingClippingLayers);
    layerScope->appendRect(bounds);
}

bool OverlapMapContainer::overlapsLayers(const RenderLayer&, const LayoutRect& bounds, const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers) const
{
    if (m_rootScope.rectList.intersects(bounds))
        return true;

    if (m_rootScope.children.isEmpty())
        return false;

    // Find the ClippingScope for which this layer is a child.
    auto* clippingScope = findClippingScopeForLayers(enclosingClippingLayers);
    if (!clippingScope)
        return false;

    if (clippingScope->rectList.intersects(bounds))
        return true;

    // FIXME: In some cases do we have to walk up the ancestor clipping scope chain?
    return false;
}

void OverlapMapContainer::mergeClippingScopesRecursive(const ClippingScope& sourceScope, ClippingScope& destScope)
{
    ASSERT(&sourceScope.layer.get() == &destScope.layer.get());
    destScope.rectList.append(sourceScope.rectList);

    for (auto& sourceChildScope : borrow(sourceScope.children)) {
        ClippingScope* destChild = destScope.childWithLayer(sourceChildScope.layer.get());
        if (destChild)
            mergeClippingScopesRecursive(sourceChildScope, *destChild);
        else {
            // New child, just copy the whole subtree.
            destScope.addChild(sourceChildScope);
        }
    }
}

void OverlapMapContainer::append(std::unique_ptr<OverlapMapContainer>&& otherContainer)
{
    mergeClippingScopesRecursive(otherContainer->rootScope(), m_rootScope);
}

OverlapMapContainer::ClippingScope* OverlapMapContainer::ensureClippingScopeForLayers(const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers)
{
    ASSERT(enclosingClippingLayers.size());
    ASSERT(enclosingClippingLayers[0].layer->isRenderViewLayer());

    auto* currScope = &m_rootScope;
    Borrow borrowedEnclosingClippingLayers { enclosingClippingLayers };
    for (unsigned i = 1; i < borrowedEnclosingClippingLayers->size(); ++i) {
        auto& scopeLayerAndBounds = borrowedEnclosingClippingLayers[i];
        auto* childScope = currScope->childWithLayer(scopeLayerAndBounds.layer.get());
        if (!childScope)
            childScope = currScope->addChildWithLayerAndBounds(scopeLayerAndBounds);

        currScope = childScope;
    }

    return const_cast<ClippingScope*>(currScope);
}

ALWAYS_INLINE bool OverlapMapContainer::isCoveredByRecentRects(const LayoutRect& bounds, const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers) const
{
    auto* clippingScope = findClippingScopeForLayers(enclosingClippingLayers);
    if (!clippingScope)
        return false;

    return clippingScope->rectList.isAlreadyCovered(bounds);
}

NODELETE OverlapMapContainer::ClippingScope* OverlapMapContainer::findClippingScopeForLayers(const LayerOverlapMap::LayerAndBoundsVector& enclosingClippingLayers) const
{
    ASSERT(enclosingClippingLayers.size());
    ASSERT(enclosingClippingLayers[0].layer->isRenderViewLayer());

    const auto* currScope = &m_rootScope;
    for (unsigned i = 1; i < enclosingClippingLayers.size(); ++i) {
        auto& scopeLayerAndBounds = enclosingClippingLayers[i];
        auto* childScope = currScope->childWithLayer(scopeLayerAndBounds.layer.get());
        if (!childScope)
            return nullptr;

        currScope = childScope;
    }

    return const_cast<ClippingScope*>(currScope);
}

void OverlapMapContainer::recursiveOutputToStream(TextStream& ts, const ClippingScope& scope, unsigned depth) const
{
    ts << '\n' << indent << TextStream::Repeat { 2 * depth, ' ' } << " scope for layer "_s << &scope.layer.get() << " rects "_s << scope.rectList;
    for (auto& childScope : borrow(scope.children))
        recursiveOutputToStream(ts, childScope, depth + 1);
}

String OverlapMapContainer::dump(unsigned indent) const
{
    TextStream multilineStream;
    multilineStream.increaseIndent(indent);
    multilineStream << "overlap container - root layer " <<  &m_rootScope.layer.get() << " scope layer " << &m_scopeLayer.get() << " rects " << m_rootScope.rectList;

    for (auto& childScope : borrow(m_rootScope.children))
        recursiveOutputToStream(multilineStream, childScope, 1);

    return multilineStream.release();
}

LayerOverlapMap::LayerOverlapMap(const RenderLayer& rootLayer)
    : m_geometryMap(MapCoordinatesMode::UseTransforms)
    , m_rootLayer(rootLayer)
{
    // Begin assuming the root layer will be composited so that there is
    // something on the stack. The root layer should also never get an
    // popCompositingContainer call.
    pushCompositingContainer(rootLayer);
}

LayerOverlapMap::~LayerOverlapMap() = default;

bool LayerOverlapMap::isCoveredByRecentRects(const LayoutRect& bounds, const LayerAndBoundsVector& enclosingClippingLayers) const
{
    if (m_overlapStack.size() < 2)
        return false;

    if (!borrow(m_overlapStack)[m_overlapStack.size() - 2]->isCoveredByRecentRects(bounds, enclosingClippingLayers))
        return false;

    if (m_speculativeOverlapStack.size() >= 2
        && !borrow(m_speculativeOverlapStack)[m_speculativeOverlapStack.size() - 2]->isCoveredByRecentRects(bounds, enclosingClippingLayers))
        return false;

    return true;
}

void LayerOverlapMap::add(const RenderLayer& layer, const LayoutRect& bounds, const LayerAndBoundsVector& enclosingClippingLayers)
{
    // Layers do not contribute to overlap immediately--instead, they will
    // contribute to overlap as soon as their composited ancestor has been
    // recursively processed and popped off the stack.
    ASSERT(m_overlapStack.size() >= 2);
    Borrow overlapStack { m_overlapStack };
    auto& container = overlapStack[overlapStack->size() - 2];
    container->add(layer, bounds, enclosingClippingLayers);
    if (m_speculativeOverlapStack.size()) {
        ASSERT(m_speculativeOverlapStack.size() >= 2);
        borrow(m_speculativeOverlapStack)[m_speculativeOverlapStack.size() - 2]->add(layer, bounds, enclosingClippingLayers);
    }

    LOG_WITH_STREAM(CompositingOverlap, stream << "layer " << &layer << " contributes to overlap in the scope of layer " << &container->scopeLayer() << ", added to map " << *this);

    m_isEmpty = false;
}

bool LayerOverlapMap::overlapsLayers(const RenderLayer& layer, const LayoutRect& bounds, const LayerAndBoundsVector& enclosingClippingLayers) const
{
    // Negative z-order children are traversed with a speculative compositing container live, but they
    // still have to be tested against layers that were already composited earlier in paint order,
    // otherwise they never composite for overlap and paint behind those layers' GraphicsLayers. The
    // top of m_overlapStack is untouched for the lifetime of the speculative container, so it is the
    // overlap state as of the speculative push: it has the already-composited layers, but nothing the
    // negative z-order children contribute, so they still don't force each other to composite.
    ASSERT(m_speculativeOverlapStack.isEmpty() || m_speculativeOverlapStack.last()->isEmpty());
    return m_overlapStack.last()->overlapsLayers(layer, bounds, enclosingClippingLayers);
}

void LayerOverlapMap::pushCompositingContainer(const RenderLayer& layer)
{
    confirmSpeculativeCompositingContainer();
    m_overlapStack.append(makeUnique<OverlapMapContainer>(m_rootLayer.get(), layer));
}

void LayerOverlapMap::popCompositingContainer(const RenderLayer& layer)
{
    ASSERT_UNUSED(layer, &m_overlapStack.last()->scopeLayer() == &layer);
    auto container = m_overlapStack.takeLast();
    borrow(m_overlapStack)->last()->append(WTF::move(container));
}

void LayerOverlapMap::pushSpeculativeCompositingContainer(const RenderLayer& layer)
{
    // Create a duplicate copy of the overlap stack, push the container to one,
    // and make all future add calls apply to both stacks.
    // If we end up needing the compositing container, then we copy across the speculative
    // stack to replace the main, otherwise we throw the speculative stack away.
    // If we already have a speculative stack (and we've recursed into this), then just force
    // a real compositing container on the outer, since otherwise we'd have to start
    // tracking four possible outcomes.
    confirmSpeculativeCompositingContainer();
    for (auto& container : borrow(m_overlapStack))
        m_speculativeOverlapStack.append(makeUnique<OverlapMapContainer>(*container));
    m_speculativeOverlapStack.append(makeUnique<OverlapMapContainer>(m_rootLayer.get(), layer));
}

void LayerOverlapMap::confirmSpeculativeCompositingContainer()
{
    if (m_speculativeOverlapStack.size()) {
        m_overlapStack.clear();
        m_overlapStack.swap(m_speculativeOverlapStack);
    }
}

bool LayerOverlapMap::maybePopSpeculativeCompositingContainer()
{
    if (m_speculativeOverlapStack.size()) {
        m_speculativeOverlapStack.clear();
        return true;
    }
    return false;
}

static TextStream& operator<<(TextStream& ts, const OverlapMapContainer& container)
{
    ts << container.dump(ts.indent());
    return ts;
}

TextStream& operator<<(TextStream& ts, const LayerOverlapMap& overlapMap)
{
    TextStream multilineStream;

    TextStream::GroupScope scope(ts);
    multilineStream << "LayerOverlapMap\n";
    multilineStream.increaseIndent(2);

    bool needNewline = false;
    for (auto& container : overlapMap.overlapStack()) {
        if (needNewline)
            multilineStream << "\n";
        else
            needNewline = true;
        multilineStream << indent << *container;
    }

    ts << multilineStream.release();
    return ts;
}

} // namespace WebCore

