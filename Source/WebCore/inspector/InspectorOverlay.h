/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2019-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/BoxExtents.h>
#include <WebCore/Color.h>
#include <WebCore/FloatLine.h>
#include <WebCore/FloatQuad.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FloatSize.h>
#include <WebCore/GCPersistent.h>
#include <WebCore/GCWeak.h>
#include <WebCore/InspectorBackendClient.h>
#include <WebCore/InspectorOverlayLabel.h>
#include <WebCore/Path.h>
#include <WebCore/Timer.h>
#include <wtf/AbstractCanMakeCheckedPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/Deque.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakHashMap.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace Inspector {
using ErrorString = String;

template <typename T>
using ErrorStringOr = std::expected<T, ErrorString>;
}

namespace WebCore {

class WeakPtrImplWithEventTargetData;
class FontCascade;
class FloatPoint;
class GraphicsContext;
class InspectorBackendClient;
class LocalFrame;
class LocalFrameView;
class Node;
class NodeList;
class Page;
class PageInspectorController;
class RenderObject;

struct InspectorOverlayHighlight {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(InspectorOverlayHighlight);

    enum class Type : uint8_t {
        None, // Provides only non-quad information, including grid overlays.
        Node, // Provides 4 quads: margin, border, padding, content. In nodeInfos for CoordinateSystem::MainFrameView.
        NodeList, // Provides a list of nodes. One entry per node in nodeInfos for CoordinateSystem::MainFrameView.
        Rects, // Provides a list of quads.
    };

    struct Config {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Config);
        Color content;
        Color contentOutline;
        Color padding;
        Color border;
        Color margin;
        bool showInfo { false };
        bool usePageCoordinates { false };
    };

    struct GridHighlightOverlay {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(GridHighlightOverlay);

        struct Area {
            WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Area);
            String name;
            FloatQuad quad;

            friend bool operator==(const Area&, const Area&) = default;
        };

        Color color;
        Vector<FloatLine> gridLines;
        Vector<FloatQuad> gaps;
        Vector<Area> areas;
        Vector<InspectorOverlayLabel> labels;

        friend bool operator==(const GridHighlightOverlay&, const GridHighlightOverlay&) = default;
    };

    struct FlexHighlightOverlay {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(FlexHighlightOverlay);

        Color color;
        FloatQuad containerBounds;
        Vector<FloatQuad> itemBounds;
        Vector<FloatQuad> mainAxisGaps;
        Vector<FloatQuad> mainAxisSpaceBetweenItemsAndGaps;
        Vector<FloatQuad> spaceBetweenItemsAndCrossAxisSpace;
        Vector<FloatQuad> crossAxisGaps;
        Vector<InspectorOverlayLabel> labels;

        friend bool operator==(const FlexHighlightOverlay&, const FlexHighlightOverlay&) = default;
    };

    struct RulerData {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(RulerData);

        static constexpr bool isValidPageZoomFactor(float zoom) { return zoom >= 0.01f && zoom <= 100; }

        FloatRect bounds;
        Vector<FloatRect> boundsForGuides;
        float pageZoomFactor { 1 };
        String fontFamily;

        friend bool operator==(const RulerData&, const RulerData&) = default;
    };

    struct ShapeOutside {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(ShapeOutside);

        std::optional<FloatQuad> boundingQuad;
        std::optional<Path> marginPath;
        Path shapePath;

        friend bool operator==(const ShapeOutside& a, const ShapeOutside& b)
        {
            return a.boundingQuad == b.boundingQuad
                && a.marginPath.has_value() == b.marginPath.has_value()
                && (!a.marginPath || a.marginPath->definitelyEqual(*b.marginPath))
                && a.shapePath.definitelyEqual(b.shapePath);
        }
    };

    struct NodeInfo {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(NodeInfo);

        Vector<FloatQuad> quads;
        std::optional<ShapeOutside> shapeOutside;
        Vector<InspectorOverlayLabel::Content> titleContents;
        std::optional<GridHighlightOverlay> gridHighlightOverlay;
        std::optional<FlexHighlightOverlay> flexHighlightOverlay;

        friend bool operator==(const NodeInfo&, const NodeInfo&) = default;
    };

    void setDataFromConfig(const Config& config)
    {
        contentColor = config.content;
        contentOutlineColor = config.contentOutline;
        paddingColor = config.padding;
        borderColor = config.border;
        marginColor = config.margin;
        usePageCoordinates = config.usePageCoordinates;
    }

    Color contentColor;
    Color contentOutlineColor;
    Color paddingColor;
    Color borderColor;
    Color marginColor;

    Type type { Type::Node };
    bool usePageCoordinates { true };
    Vector<FloatQuad> quads;
    Vector<GridHighlightOverlay> gridHighlightOverlays;
    Vector<FlexHighlightOverlay> flexHighlightOverlays;
    std::optional<RulerData> rulerData;
    // Only for CoordinateSystem::MainFrameView, where each highlighted node, with its own grid and flex
    // overlays, goes here instead of into quads, gridHighlightOverlays and flexHighlightOverlays.
    Vector<NodeInfo> nodeInfos;
    bool showRulers { false };

    friend bool operator==(const InspectorOverlayHighlight&, const InspectorOverlayHighlight&) = default;

    using Bounds = FloatRect;
};

// Owner of an InspectorOverlay: a PageInspectorController (page overlay) or, under Site Isolation,
// a LocalFrame's FrameInspectorController (frame overlay). ref()/deref() pin the owner, not the
// overlay, which is not RefCounted; AbstractCanMakeCheckedPtr lets the overlay hold a CheckedRef.
class InspectorOverlayOwner : public AbstractCanMakeCheckedPtr {
public:
    virtual ~InspectorOverlayOwner() = default;

    NODELETE virtual void overlayOwnerRef() const = 0;
    virtual void overlayOwnerDeref() const = 0;

    // Null for a frame overlay once its frame is detached.
    NODELETE virtual Page* overlayOwnerPage() const = 0;

    // Not cached by callers: destroyed by PageInspectorController::inspectedPageDestroyed().
    NODELETE virtual InspectorBackendClient* overlayOwnerBackendClient() const = 0;

    // The frame whose state the overlay holds, or null for the page overlay.
    NODELETE virtual LocalFrame* overlayOwnerFrame() const { return nullptr; }

    // Flex line-wrap positions for line separators, from the owning DOM agent's cache.
    virtual Vector<size_t> overlayOwnerFlexLineStarts(const RenderObject&) const { return { }; }
};

class InspectorOverlay : public CanMakeWeakPtr<InspectorOverlay> {
    WTF_MAKE_TZONE_ALLOCATED(InspectorOverlay);
public:
    explicit InspectorOverlay(InspectorOverlayOwner&);
    ~InspectorOverlay();

    NODELETE void ref() const;
    void deref() const;

    using Highlight = InspectorOverlayHighlight;

    struct Grid {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Grid);

        struct Config {
            WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Config);

            Color gridColor;
            bool showLineNames { false };
            bool showLineNumbers { false };
            bool showExtendedGridLines { false };
            bool showTrackSizes { false };
            bool showAreaNames { false };
            bool showOrderNumbers { false };
        };

        GCWeak<Node, WeakPtrImplWithEventTargetData> gridNode;
        Config config;
    };

    struct Flex {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Flex);

        struct Config {
            WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Config);

            Color flexColor;
            bool showOrderNumbers { false };
        };

        GCWeak<Node, WeakPtrImplWithEventTargetData> flexNode;
        Config config;
    };

    enum class CoordinateSystem {
        View, // Adjusts for the main frame's scroll offset.
        Document, // Does not adjust for the main frame's scroll offset.
        MainFrameView, // Main frame view coordinates across isolated frames, with each node in nodeInfos.
    };

    struct PageGeometry {
        FloatSize viewportSize;
        FloatBoxExtent obscuredContentInsets;
        IntPoint scrollOffset;
        FloatSize visualViewportSize;
        float pageScaleFactor { 1 };
        float pageZoomFactor { 1 };
        String fontFamily;

        friend bool operator==(const PageGeometry&, const PageGeometry&) = default;
    };

    struct FrameHighlightGeometry {
        struct NodeGeometry {
            FloatRect bounds;
            FloatRect titleBounds;
            FloatRect guidesBounds;
        };
        Vector<NodeGeometry> nodes;
    };

    struct DrawnRulers {
        bool drawTopEdge { true };
        bool drawLeftEdge { true };
        String viewportSizeText;
    };

    struct FrameHighlightsGeometry {
        Vector<FrameHighlightGeometry> frames;
        std::optional<DrawnRulers> rulers;
    };

    void update();
    void paint(GraphicsContext&);
    void getHighlight(Highlight&, CoordinateSystem);
    NODELETE bool shouldShowOverlay() const;

    void hideHighlight();
    void highlightNodeList(NodeList*, const Highlight::Config&, const std::optional<Grid::Config>& = std::nullopt, const std::optional<Flex::Config>& = std::nullopt, bool showRulers = false);
    void highlightNode(Node*, const Highlight::Config&, const std::optional<Grid::Config>& = std::nullopt, const std::optional<Flex::Config>& = std::nullopt, bool showRulers = false);
    void highlightQuad(std::unique_ptr<FloatQuad>, const Highlight::Config&);

    void setShowPaintRects(bool);
    void showPaintRect(const FloatRect&);
    unsigned paintRectCount() const { return m_paintRects.size(); }

    void setShowRulers(bool);
    // While the UI process draws the ruler bars for frame highlights, this overlay still draws its own
    // highlight's guide lines, but not a second set of bars.
    void setRulerBarsSuppressed(bool);
    NODELETE bool drawsRulerBars() const;

    NODELETE Node* highlightedNode() const;
    unsigned gridOverlayCount() const { return m_activeGridOverlays.size(); }
    unsigned flexOverlayCount() const { return m_activeFlexOverlays.size(); }

    void didSetSearchingForNode(bool enabled);

    void setIndicating(bool indicating);

    // Multiple grid and flex overlays can be active at the same time. These methods
    // will fail if the node is not a grid or if the node has been GC'd.

    Inspector::ErrorStringOr<void> setGridOverlayForNode(Node&, const InspectorOverlay::Grid::Config&);
    Inspector::ErrorStringOr<void> clearGridOverlayForNode(Node&);
    void clearAllGridOverlays();

    Inspector::ErrorStringOr<void> setFlexOverlayForNode(Node&, const InspectorOverlay::Flex::Config&);
    Inspector::ErrorStringOr<void> clearFlexOverlayForNode(Node&);
    void clearAllFlexOverlays();

    WEBCORE_EXPORT static void drawGridOverlay(GraphicsContext&, const InspectorOverlayHighlight::GridHighlightOverlay&);
    WEBCORE_EXPORT static void drawFlexOverlay(GraphicsContext&, const InspectorOverlayHighlight::FlexHighlightOverlay&);

    struct RulerViewport {
        FloatSize size;
        FloatSize visualViewportSize;
        FloatBoxExtent obscuredContentInsets;
        FloatPoint scrollOffset;
        float pageScaleFactor { 1 };
    };

    // Return what they drew, for testing.
    WEBCORE_EXPORT static FloatRect drawBounds(GraphicsContext&, std::span<const FloatRect>, const RulerViewport&);
    WEBCORE_EXPORT static std::optional<DrawnRulers> drawRulers(GraphicsContext&, const Highlight::RulerData&, const RulerViewport&, const Path& titlePath);

    // Whether a frame highlight gets guide lines and ruler bars, given the page's Show Rulers state.
    WEBCORE_EXPORT static bool frameHighlightShowsRulers(const Highlight&, bool showRulers);

    // Draws the ruler bars once, after every highlight, so highlights of several frames do not stack their rulers.
    WEBCORE_EXPORT static FrameHighlightsGeometry drawFrameHighlights(GraphicsContext&, const Vector<std::reference_wrapper<const Highlight>>&, const PageGeometry&, bool showRulers);

private:
    using TimeRectPair = std::pair<MonotonicTime, FloatRect>;

    struct RulerExclusion {
        Highlight::Bounds bounds;
        Path titlePath;
    };

    RulerExclusion drawNodeHighlight(GraphicsContext&, Node&);
    RulerExclusion drawQuadHighlight(GraphicsContext&, const FloatQuad&);
    void drawPaintRects(GraphicsContext&, const Deque<TimeRectPair>&);
    void drawBounds(GraphicsContext&, const Highlight::Bounds&);
    void drawRulers(GraphicsContext&, const RulerExclusion&);

    std::optional<Highlight::RulerData> buildRulerData(const Highlight::Bounds&) const;
    std::optional<RulerViewport> rulerViewport() const;
    static FrameHighlightGeometry drawFrameHighlight(GraphicsContext&, const Highlight&, const PageGeometry&, bool showRulers, std::optional<RulerExclusion>&);

    Path drawElementTitle(GraphicsContext&, Node&, const Highlight::Bounds&);
    
    Highlight::NodeInfo buildNodeInfo(Node&, const LocalFrameView& localRootView);
    std::optional<InspectorOverlayHighlight::GridHighlightOverlay> buildGridOverlay(const InspectorOverlay::Grid&, bool offsetBoundsByScroll = false, const LocalFrameView* localRootViewForMainFrameView = nullptr);
    std::optional<InspectorOverlayHighlight::FlexHighlightOverlay> buildFlexOverlay(const InspectorOverlay::Flex&);

    void updatePaintRectsTimerFired();

    bool removeGridOverlayForNode(Node&);
    bool removeFlexOverlayForNode(Node&);

    // Null once the owner is detached from its page; every geometry path must tolerate that.
    NODELETE Page* page() const;

    // The frame this overlay draws in: the owner's local root, else the page's local main frame.
    NODELETE LocalFrame* frameForGeometry() const;

    // True when scoped to one frame rather than the whole page.
    bool isFrameScoped() const { return !!m_owner->overlayOwnerFrame(); }

    // Single answer to "are rulers being drawn", so the guide lines and tooltip insets agree.
    NODELETE bool shouldDrawRulers() const;

    const CheckedRef<const InspectorOverlayOwner> m_owner;

    GCPersistent<Node> m_highlightNode;
    GCPersistent<NodeList> m_highlightNodeList;
    Highlight::Config m_nodeHighlightConfig;
    std::optional<Grid::Config> m_nodeGridOverlayConfig;
    std::optional<Flex::Config> m_nodeFlexOverlayConfig;

    std::unique_ptr<FloatQuad> m_highlightQuad;
    Highlight::Config m_quadHighlightConfig;

    Deque<TimeRectPair> m_paintRects;
    Timer m_paintRectUpdateTimer;

    Vector<InspectorOverlay::Grid> m_activeGridOverlays;
    Vector<InspectorOverlay::Flex> m_activeFlexOverlays;

    bool m_isVisible { false };
    bool m_indicating { false };
    bool m_showPaintRects { false };
    bool m_showRulers { false };
    bool m_showRulersForNodeHighlight { false };
    bool m_rulerBarsSuppressed { false };
};

} // namespace WebCore
