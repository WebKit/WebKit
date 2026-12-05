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

#pragma once

#include <WebCore/GraphicsLayer.h>
#include <WebCore/LayoutRect.h>
#include <WebCore/RectCorners.h>
#include <WebCore/RenderLayer.h>
#include <WebCore/ScrollTypes.h>
#include <wtf/InlineWeakPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WTF {
class TextStream;
}

namespace WebCore {

class RenderLayerCompositor;
class ScrollingCoordinator;

struct CompositedClipData {
    CompositedClipData(RenderLayer* layer, const LayoutRoundedRect& roundedRect, bool isOverflowScrollEntry, const RectCorners<float>& curvatures = { 1.0f, 1.0f, 1.0f, 1.0f }, bool followsBorderShape = false)
        : clippingLayer(layer)
        , clipRect(roundedRect)
        , isOverflowScroll(isOverflowScrollEntry)
        , cornerCurvatures(curvatures)
        , clipsToBorderShape(followsBorderShape)
    {
    }

    friend bool operator==(const CompositedClipData&, const CompositedClipData&) = default;

    InlineWeakPtr<RenderLayer> clippingLayer; // For scroller entries, the scrolling layer. For other entries, the most-descendant layer that has a clip.
    LayoutRoundedRect clipRect; // In the coordinate system of the RenderLayer that owns the stack.
    bool isOverflowScroll { false };
    RectCorners<float> cornerCurvatures { 1.0f, 1.0f, 1.0f, 1.0f };
    bool clipsToBorderShape { false }; // True if the clipping layer's renderer has a border-shape, which clips with a path rather than the rounded rect.
};


// This class encapsulates the set of layers and their scrolling tree nodes representing clipping in the layer's containing block ancestry,
// but not in its paint order ancestry.
class LayerAncestorClippingStack {
    WTF_MAKE_TZONE_ALLOCATED(LayerAncestorClippingStack);
public:
    LayerAncestorClippingStack(Vector<CompositedClipData>&&);
    ~LayerAncestorClippingStack() = default;

    NODELETE bool hasAnyScrollingLayers() const;
    
    NODELETE bool equalToClipData(const Vector<CompositedClipData>&) const;
    bool updateWithClipData(RenderLayerCompositor&, Vector<CompositedClipData>&&);
    
    Vector<CompositedClipData> compositedClipData() const;

    void clear(RenderLayerCompositor&);
    void detachFromScrollingCoordinator(RenderLayerCompositor&);

    void updateScrollingNodeLayers(ScrollingCoordinator&);

    NODELETE GraphicsLayer* firstLayer() const;
    NODELETE GraphicsLayer* lastLayer() const;
    NODELETE std::optional<ScrollingNodeID> lastOverflowScrollProxyNodeID() const;

    struct ClippingStackEntry {
        CompositedClipData clipData;
        Markable<ScrollingNodeID> overflowScrollProxyNodeID; // The node for repositioning the scrolling proxy layer.
        RefPtr<GraphicsLayer> clippingLayer;
        RefPtr<GraphicsLayer> scrollingLayer; // Only present for scrolling entries.
        RefPtr<GraphicsLayer> shapeMaskLayer; // Only present when the clip is not a rounded rect.

        GraphicsLayer* parentForSublayers() const
        {
            return scrollingLayer ? scrollingLayer.get() : clippingLayer.get();
        }
        
        GraphicsLayer* childForSuperlayers() const
        {
            return clippingLayer.get();
        }
    };

    Vector<ClippingStackEntry>& stack() LIFETIME_BOUND { return m_stack; }
    const Vector<ClippingStackEntry>& stack() const LIFETIME_BOUND { return m_stack; }

private:
    // Order is ancestors to descendants.
    Vector<ClippingStackEntry> m_stack;
};

TextStream& operator<<(TextStream&, const LayerAncestorClippingStack&);

} // namespace WebCore
