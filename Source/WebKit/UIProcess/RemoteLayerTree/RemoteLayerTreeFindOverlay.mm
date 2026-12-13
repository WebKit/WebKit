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

#import "config.h"
#import "RemoteLayerTreeFindOverlay.h"

#import "FindOverlayPainter.h"
#import "RemoteLayerTreeDrawingAreaProxy.h"
#import "RemoteLayerTreeHost.h"
#import "RemoteLayerTreeNode.h"
#import "RemoteLayerTreeTransaction.h"
#import "RemoteScrollingCoordinatorProxy.h"
#import "WebFindOptions.h"
#import "WebFrameProxy.h"
#import "WebPageProxy.h"
#import "WebProcessProxy.h"
#import <QuartzCore/QuartzCore.h>
#import <WebCore/AffineTransform.h>
#import <WebCore/ColorSpaceCG.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/GraphicsLayerCA.h>
#import <WebCore/IntPointHash.h>
#import <WebCore/PageOverlay.h>
#import <WebCore/PathUtilities.h>
#import <WebCore/TileController.h>
#import <WebCore/TiledBacking.h>
#import <WebCore/WebActionDisablingCALayerDelegate.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/CompletionHandler.h>
#import <wtf/Condition.h>
#import <wtf/Lock.h>
#import <wtf/MathExtras.h>
#import <wtf/RunLoop.h>
#import <wtf/Scope.h>
#import <wtf/SetForScope.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/ThreadSafeRefCounted.h>

@interface WKFindOverlayLayer : CALayer
@end

@implementation WKFindOverlayLayer
@end

@interface WKFindOverlayFadeOutDelegate : NSObject <CAAnimationDelegate>
- (instancetype)initWithFindOverlay:(WebKit::RemoteLayerTreeFindOverlay&)findOverlay;
@end

@implementation WKFindOverlayFadeOutDelegate {
    WeakPtr<WebKit::RemoteLayerTreeFindOverlay> _findOverlay;
}

- (instancetype)initWithFindOverlay:(WebKit::RemoteLayerTreeFindOverlay&)findOverlay
{
    if (!(self = [super init]))
        return nil;

    _findOverlay = findOverlay;
    return self;
}

- (void)animationDidStop:(CAAnimation *)animation finished:(BOOL)finished
{
    if (CheckedPtr findOverlay = _findOverlay)
        findOverlay->fadeOutAnimationDidStop(finished);
}

@end

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeFindOverlay);

static NSString * const fadeAnimationKey { @"findOverlayFade" };
// A paint rect is the rect that the web process passes to paintFindOverlay() for one tile of its find overlay layer, or for the whole
// layer when the layer is untiled. Each tile of the overlay's TileController paints part of one paint rect.
static constexpr double paintRectSize { WebCore::kDefaultTileSize };
// The web process sets the container size, so bound the tile count well within the int tile indices.
static constexpr double maximumTileCountPerAxis { 1 << 24 };
static constexpr Seconds fadeInTimeout { 100_ms };

enum class FindOverlayCoverageDirection : uint8_t { Horizontal = 1 << 0, Vertical = 1 << 1 };

static bool hasFiniteCoordinates(const FloatRect& rect)
{
    return std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height());
}

// An absolute tolerance because areEssentiallyEqual() is relative and so never treats a value near 0 as 0.
static bool areNearlyEqual(FloatPoint a, FloatPoint b)
{
    constexpr float tolerance { 1.f / 1024 };
    return std::abs(a.x() - b.x()) <= tolerance && std::abs(a.y() - b.y()) <= tolerance;
}

// Unlike AffineTransform::isIdentityOrTranslation(), allows the rounding error of transforms that the layer tree composes.
static bool isOnlyTranslation(const AffineTransform& transform)
{
    return areNearlyEqual(FloatPoint(transform.a(), transform.b()), { 1, 0 }) && areNearlyEqual(FloatPoint(transform.c(), transform.d()), { 0, 1 });
}

class HeldTilePaints : public ThreadSafeRefCounted<HeldTilePaints, WTF::DestructionThread::Main> {
public:
    static Ref<HeldTilePaints> create(RemoteLayerTreeFindOverlay& findOverlay) { return adoptRef(*new HeldTilePaints(findOverlay)); }

    void waitWhileHeld()
    {
        ASSERT(!isMainRunLoop());
        Locker locker { m_lock };
        if (!m_isHeld)
            return;
        ++m_heldPaintCount;
        RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }] {
            protectedThis->heldPaintCountDidChange();
        });
        while (m_isHeld)
            m_condition.wait(m_lock);
        --m_heldPaintCount;
    }

    void release()
    {
        Locker locker { m_lock };
        m_isHeld = false;
        m_condition.notifyAll();
    }

    unsigned heldPaintCount() const
    {
        Locker locker { m_lock };
        return m_heldPaintCount;
    }

private:
    explicit HeldTilePaints(RemoteLayerTreeFindOverlay& findOverlay)
        : m_findOverlay(findOverlay)
    {
    }

    void heldPaintCountDidChange()
    {
        if (CheckedPtr findOverlay = m_findOverlay)
            findOverlay->heldPaintCountDidChange();
    }

    WeakPtr<RemoteLayerTreeFindOverlay> m_findOverlay;
    mutable Lock m_lock;
    Condition m_condition;
    unsigned m_heldPaintCount WTF_GUARDED_BY_LOCK(m_lock) { 0 };
    bool m_isHeld WTF_GUARDED_BY_LOCK(m_lock) { true };
};

class FindOverlayTiledBackingClient final : public TiledBackingClient, public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<FindOverlayTiledBackingClient, WTF::DestructionThread::Main> {
public:
    static Ref<FindOverlayTiledBackingClient> create(RemoteLayerTreeFindOverlay& findOverlay) { return adoptRef(*new FindOverlayTiledBackingClient(findOverlay)); }

    WTF_ABSTRACT_THREAD_SAFE_REF_COUNTED_AND_CAN_MAKE_WEAK_PTR_IMPL;

private:
    explicit FindOverlayTiledBackingClient(RemoteLayerTreeFindOverlay& findOverlay)
        : m_findOverlay(findOverlay)
    {
    }

    TilePainter createTilePainter(TiledBacking& tiledBacking, const FloatRect& tileRect) final
    {
        CheckedPtr findOverlay { m_findOverlay };
        return findOverlay ? findOverlay->createTilePainter(tiledBacking, tileRect) : TilePainter { };
    }

    std::optional<IntSize> customTileSize(const TiledBacking& tiledBacking) const final
    {
        CheckedPtr findOverlay { m_findOverlay };
        return findOverlay ? findOverlay->customTileSize(tiledBacking) : std::nullopt;
    }

    void willRepaintTile(TiledBacking&, TileGridIdentifier, TileIndex, const FloatRect&, const FloatRect&) final { }
    void willRemoveTile(TiledBacking&, TileGridIdentifier, TileIndex) final { }
    void willRepaintAllTiles(TiledBacking&, TileGridIdentifier) final { }
    void willRevalidateTiles(TiledBacking&, TileGridIdentifier, TileRevalidationType) final { }
    void didRevalidateTiles(TiledBacking&, TileGridIdentifier, TileRevalidationType, const HashSet<TileIndex>&) final { }
    void didAddGrid(TiledBacking&, TileGridIdentifier) final { }
    void willRemoveGrid(TiledBacking&, TileGridIdentifier) final { }
    void coverageRectDidChange(TiledBacking&, const FloatRect&) final { }
    void willRepaintTilesAfterScaleFactorChange(TiledBacking&, TileGridIdentifier) final { }
    void didRepaintTilesAfterScaleFactorChange(TiledBacking&, TileGridIdentifier) final { }
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    std::optional<DynamicContentScalingDisplayList> dynamicContentScalingDisplayListForTile(TiledBacking&, TileGridIdentifier, TileIndex) final { return std::nullopt; }
#endif

    WeakPtr<RemoteLayerTreeFindOverlay> m_findOverlay;
};

static void configureLayer(CALayer *layer, NSString *name)
{
    [layer setName:name];
    [layer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [layer setAnchorPoint:CGPointZero];
}

static bool hasAffineTransformsToRootContentsLayer(CALayer *layer, CALayer *rootContentsLayer)
{
    for (RetainPtr ancestor { layer }; ancestor != rootContentsLayer; ancestor = [ancestor superlayer]) {
        if (!ancestor || !CATransform3DIsAffine([ancestor transform]) || !CATransform3DIsAffine([[ancestor superlayer] sublayerTransform]))
            return false;
    }
    return true;
}

static std::optional<AffineTransform> affineTransformToContainer(CALayer *layer, CALayer *rootContentsLayer, CALayer *containerLayer)
{
    if (!hasAffineTransformsToRootContentsLayer(layer, rootContentsLayer) || !hasAffineTransformsToRootContentsLayer(containerLayer, rootContentsLayer))
        return std::nullopt;

    CGPoint origin { [containerLayer convertPoint:CGPointZero fromLayer:layer] };
    CGPoint xUnit { [containerLayer convertPoint:CGPointMake(1, 0) fromLayer:layer] };
    CGPoint yUnit { [containerLayer convertPoint:CGPointMake(0, 1) fromLayer:layer] };
    AffineTransform transform { xUnit.x - origin.x, xUnit.y - origin.y, yUnit.x - origin.x, yUnit.y - origin.y, origin.x, origin.y };
    if (!transform.inverse())
        return std::nullopt;
    return transform;
}

// AffineTransform::mapRect() narrows the translation to float before adding it, so add it in double precision.
static FloatRect mapRect(const AffineTransform& transform, const FloatRect& rect)
{
    if (!transform.isIdentityOrTranslation())
        return transform.mapRect(rect);
    return { FloatPoint { static_cast<float>(rect.x() + transform.e()), static_cast<float>(rect.y() + transform.f()) }, rect.size() };
}

static Vector<FloatRect, 4> rectsAround(const FloatRect& bounds, const FloatRect& innerRect)
{
    Vector<FloatRect, 4> rects;
    for (FloatRect rect : {
        FloatRect { bounds.x(), bounds.y(), bounds.width(), innerRect.y() - bounds.y() },
        FloatRect { bounds.x(), innerRect.maxY(), bounds.width(), bounds.maxY() - innerRect.maxY() },
        FloatRect { bounds.x(), innerRect.y(), innerRect.x() - bounds.x(), innerRect.height() },
        FloatRect { innerRect.maxX(), innerRect.y(), bounds.maxX() - innerRect.maxX(), innerRect.height() } }) {
        if (!rect.isEmpty())
            rects.append(rect);
    }
    return rects;
}

struct FindOverlayPaintRectGridAxis {
    enum class Level : bool { Tile, PaintRect };

    double length { 0 };
    double paintRectLength { 1 };
    double tileLength { 1 };

    bool operator==(const FindOverlayPaintRectGridAxis&) const = default;

    // Rounding error at an exact tile or paint rect edge must not add a tile or a paint rect.
    static constexpr double edgeTolerance { 1e-6 };

    static unsigned count(double length, double pieceLength)
    {
        return length > 0 ? std::max(1u, static_cast<unsigned>(std::ceil(length / pieceLength - edgeTolerance))) : 0;
    }
    unsigned tilesPerPaintRect() const { return count(paintRectLength, tileLength); }
    unsigned paintRectCount() const { return count(length, paintRectLength); }
    double paintRectStart(unsigned paintRectIndex) const { return paintRectIndex * paintRectLength; }
    double paintRectEnd(unsigned paintRectIndex) const { return std::min((paintRectIndex + 1) * paintRectLength, length); }
    unsigned tileCountInPaintRect(unsigned paintRectIndex) const { return count(paintRectEnd(paintRectIndex) - paintRectStart(paintRectIndex), tileLength); }
    unsigned paintRectIndexForTile(unsigned tile) const { return tile / tilesPerPaintRect(); }
    double tileStart(unsigned tile) const { return paintRectStart(paintRectIndexForTile(tile)) + (tile % tilesPerPaintRect()) * tileLength; }
    double tileEnd(unsigned tile) const { return std::min(tileStart(tile) + tileLength, paintRectEnd(paintRectIndexForTile(tile))); }

    unsigned paintRectIndexAt(double coordinate) const
    {
        return std::min(static_cast<unsigned>(std::max(0., std::floor(coordinate / paintRectLength))), paintRectCount() - 1);
    }

    unsigned tileIndexAt(double coordinate) const
    {
        unsigned paintRectIndex { paintRectIndexAt(coordinate) };
        auto tileInPaintRect { static_cast<unsigned>(std::max(0., std::floor((coordinate - paintRectStart(paintRectIndex)) / tileLength))) };
        return paintRectIndex * tilesPerPaintRect() + std::min(tileInPaintRect, tileCountInPaintRect(paintRectIndex) - 1);
    }

    std::pair<int, int> indicesIntersecting(double start, double end, Level level) const
    {
        start = std::max(start, 0.);
        end = std::min(end, length);
        if (start >= end || !paintRectCount())
            return { 0, 0 };
        double last { end - edgeTolerance * tileLength };
        if (level == Level::PaintRect)
            return { static_cast<int>(paintRectIndexAt(start)), static_cast<int>(paintRectIndexAt(last)) + 1 };
        return { static_cast<int>(tileIndexAt(start)), static_cast<int>(tileIndexAt(last)) + 1 };
    }
};

// paintFindOverlay() joins touching holes only when a paint has at most 20 match rects. To draw the same pixels as the web process, each
// tile is painted with all the match rects of its paint rect.
struct FindOverlayPaintRectGrid {
    FindOverlayPaintRectGridAxis x;
    FindOverlayPaintRectGridAxis y;
    double scale { 0 };
    double pageScale { 0 };
    bool isTiled { false };

    bool operator==(const FindOverlayPaintRectGrid&) const = default;

    // Rounding each edge separately keeps the shared edges of neighboring tiles equal.
    static FloatRect rect(double left, double top, double right, double bottom)
    {
        FloatPoint origin { narrowPrecisionToFloat(left), narrowPrecisionToFloat(top) };
        return { origin, FloatSize { narrowPrecisionToFloat(right) - origin.x(), narrowPrecisionToFloat(bottom) - origin.y() } };
    }

    FloatRect tileRect(const IntPoint& tile) const
    {
        return rect(x.tileStart(tile.x()), y.tileStart(tile.y()), x.tileEnd(tile.x()), y.tileEnd(tile.y()));
    }

    IntPoint paintRectIndexForTile(const IntPoint& tile) const { return { static_cast<int>(x.paintRectIndexForTile(tile.x())), static_cast<int>(y.paintRectIndexForTile(tile.y())) }; }

    FloatRect paintRect(const IntPoint& paintRectIndex) const
    {
        return rect(x.paintRectStart(paintRectIndex.x()), y.paintRectStart(paintRectIndex.y()), x.paintRectEnd(paintRectIndex.x()), y.paintRectEnd(paintRectIndex.y()));
    }

    IntRect indicesIntersecting(const FloatRect& rect, FindOverlayPaintRectGridAxis::Level level) const
    {
        auto [left, right] { x.indicesIntersecting(rect.x(), rect.maxX(), level) };
        auto [top, bottom] { y.indicesIntersecting(rect.y(), rect.maxY(), level) };
        if (left >= right || top >= bottom)
            return { };
        return { left, top, right - left, bottom - top };
    }
    IntRect tilesIntersecting(const FloatRect& rect) const { return indicesIntersecting(rect, FindOverlayPaintRectGridAxis::Level::Tile); }
    IntRect paintRectIndicesIntersecting(const FloatRect& rect) const { return indicesIntersecting(rect, FindOverlayPaintRectGridAxis::Level::PaintRect); }

    FloatRect rectOfTiles(const IntRect& tiles) const
    {
        if (tiles.isEmpty())
            return { };
        return unionRect(tileRect(tiles.minXMinYCorner()), tileRect(tiles.maxXMaxYCorner() - IntSize { 1, 1 }));
    }

    IntRect tilesOfPaintRect(const IntPoint& paintRectIndex) const
    {
        auto tiles { [](const FindOverlayPaintRectGridAxis& axis, int paintRectIndex) {
            int first { paintRectIndex * static_cast<int>(axis.tilesPerPaintRect()) };
            return std::pair { first, first + static_cast<int>(axis.tileCountInPaintRect(paintRectIndex)) };
        } };
        auto [left, right] { tiles(x, paintRectIndex.x()) };
        auto [top, bottom] { tiles(y, paintRectIndex.y()) };
        return { left, top, right - left, bottom - top };
    }

    IntRect paintRectIndicesOfTiles(const IntRect& tiles) const
    {
        if (tiles.isEmpty())
            return { };
        IntPoint first { paintRectIndexForTile(tiles.minXMinYCorner()) };
        IntPoint last { paintRectIndexForTile(tiles.maxXMaxYCorner() - IntSize { 1, 1 }) };
        return { first, IntSize { last - first } + IntSize { 1, 1 } };
    }
};

// Split each paint rect into 1, 2, or 4 tiles per side so that each tile is at most 512 device pixels.
static unsigned tilesPerPaintRectSide(double deviceScale)
{
    unsigned count { 1 };
    while (count < deviceScale)
        count *= 2;
    return count;
}

// Bound the tile count by the view size because the main frame's process sets the layer bounds and transforms.
static bool tilesAreBoundedByView(const FindOverlayPaintRectGrid& paintRectGrid, const FloatSize& containerSize, const FloatSize& visibleSize, const IntSize& viewSize)
{
    double tileLength { paintRectGrid.x.tileLength };
    auto maximumVisibleTileCount { [&paintRectGrid, tileLength](int viewLength) {
        return 2 * (std::ceil(viewLength / (tileLength * paintRectGrid.pageScale)) + 2);
    } };
    return std::max(containerSize.width(), containerSize.height()) / tileLength <= maximumTileCountPerAxis
        && visibleSize.width() / tileLength <= maximumVisibleTileCount(viewSize.width())
        && visibleSize.height() / tileLength <= maximumVisibleTileCount(viewSize.height());
}

static FindOverlayPaintRectGrid makePaintRectGrid(const FloatSize& containerSize, double deviceScale, double pageScale, FindOverlayOwnerType ownerType)
{
    double scale { deviceScale * pageScale };
    // WebFoundTextRangeController's page overlay is always a tiled layer.
    bool isTiled { ownerType == FindOverlayOwnerType::WebFoundTextRangeController || GraphicsLayerCA::sizeRequiresTiledLayer(containerSize, narrowPrecisionToFloat(pageScale)) };
    double paintRectLength { paintRectSize / pageScale };
    double tileLength { paintRectLength / tilesPerPaintRectSide(deviceScale) };
    auto axis { [isTiled, paintRectLength, tileLength](double length) {
        return FindOverlayPaintRectGridAxis { length, isTiled ? paintRectLength : std::max(length, tileLength), tileLength };
    } };
    return { axis(containerSize.width()), axis(containerSize.height()), scale, pageScale, isTiled };
}

static OptionSet<FindOverlayCoverageDirection> tileCoverageDirections(const FloatRect& containerBounds, const FloatRect& visibleRect)
{
    if (containerBounds.width() > visibleRect.width())
        return { FindOverlayCoverageDirection::Horizontal, FindOverlayCoverageDirection::Vertical };
    return { FindOverlayCoverageDirection::Vertical };
}

static FloatRect tileCoverageRect(const FindOverlayPaintRectGrid& paintRectGrid, const FloatRect& containerBounds, const FloatRect& visibleRect)
{
    if (visibleRect.isEmpty())
        return { };
    FloatRect rect { visibleRect };
    auto directions { tileCoverageDirections(containerBounds, visibleRect) };
    if (directions.contains(FindOverlayCoverageDirection::Horizontal))
        rect.inflateX(paintRectGrid.x.tileLength);
    rect.inflateY(paintRectGrid.y.tileLength);
    return intersection(paintRectGrid.rectOfTiles(paintRectGrid.tilesIntersecting(rect)), containerBounds);
}

static FloatRect matchSearchRectForTiles(const FindOverlayPaintRectGrid& paintRectGrid, const FloatRect& keyedRect)
{
    auto paintRects { paintRectGrid.paintRectIndicesOfTiles(paintRectGrid.tilesIntersecting(keyedRect)) };
    if (paintRects.isEmpty())
        return { };
    return findOverlayMatchSearchRect(enclosingIntRect(unionRect(paintRectGrid.paintRect(paintRects.minXMinYCorner()), paintRectGrid.paintRect(paintRects.maxXMaxYCorner() - IntSize { 1, 1 }))));
}

static TiledBacking::TileCoverage tileCoverage(OptionSet<FindOverlayCoverageDirection> directions)
{
    TiledBacking::TileCoverage coverage { TiledBacking::CoverageForVisibleArea };
    if (directions.contains(FindOverlayCoverageDirection::Horizontal))
        coverage |= TiledBacking::CoverageForHorizontalScrolling;
    if (directions.contains(FindOverlayCoverageDirection::Vertical))
        coverage |= TiledBacking::CoverageForVerticalScrolling;
    return coverage;
}

struct FindOverlayTileKey {
    FloatRect webProcessPaintRect;
    FloatRect tileRect;
    bool shouldDrawEachRect { false };
    Vector<FloatRect> matchRects;

    bool operator==(const FindOverlayTileKey&) const = default;
};

struct FindOverlayTiles {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlayTiles);

    FindOverlayPaintRectGrid paintRectGrid;
    RefPtr<GraphicsLayer> tiledLayer;
    HashMap<IntPoint, Vector<FloatRect>> paintRectMatchRects;
    HashMap<IntPoint, FindOverlayTileKey> tileKeys;
    Vector<FloatRect> holeRects;
};

struct FindOverlayRootGeometry {
    FrameIdentifier frameID;
    FindOverlayDataGeneration generation;
    bool isMainFrameRoot { false };
    std::optional<AffineTransform> transformToContainer;
    std::optional<FloatRect> clipRect;
    Vector<FloatRect> rectsMappedUnderLock;

    bool operator==(const FindOverlayRootGeometry&) const = default;
};

struct FindOverlayLayerTreeInputs {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlayLayerTreeInputs);

    Vector<FindOverlayRootGeometry> roots;
    FloatRect containerBounds;
    FloatRect visibleRect;
    double deviceScale { 1 };
    double pageScale { 1 };
    FindOverlayPaintRectGrid paintRectGrid;
    FloatRect coverageRect;
    bool didKeepOnlyNearestMatchRects { false };
};

// The rects are in container units so that the corner radius does not scale with a CSS transform on the frame.
struct FindOverlayTextIndicatorKey {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlayTextIndicatorKey);

    FrameIdentifier rootFrameID;
    RefPtr<NativeImage> contentImage;
    Vector<FloatRect> textRects;
    FloatSize size;
    FloatRect paintedRect;
    FloatSize textBoundingRectOffset;
    IntSize surfaceSize;
    double scale { 1 };

    bool operator==(const FindOverlayTextIndicatorKey&) const = default;
};

struct FindOverlayTextIndicatorPlacement {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlayTextIndicatorPlacement);

    FloatRect clipRect;
    FloatRect layerFrame;
    FindOverlayTextIndicatorKey key;
    bool isVisible { false };
};

struct FindOverlayMappedTextIndicator {
    FrameIdentifier rootFrameID;
    FloatRect textBoundingRect;
    FloatRect clipRect;
    Vector<FloatRect> textRects;
    RefPtr<NativeImage> contentImage;
};

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlayTiles);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlayLayerTreeInputs);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlayTextIndicatorKey);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlayTextIndicatorPlacement);

static bool hasSameTilesAndHoles(const FindOverlayLayerTreeInputs& previous, const FindOverlayLayerTreeInputs& inputs)
{
    return previous.roots == inputs.roots
        && previous.containerBounds == inputs.containerBounds
        && previous.paintRectGrid == inputs.paintRectGrid
        && previous.coverageRect == inputs.coverageRect
        && (!previous.didKeepOnlyNearestMatchRects || previous.visibleRect == inputs.visibleRect);
}

RemoteLayerTreeFindOverlay::RemoteLayerTreeFindOverlay(RemoteLayerTreeDrawingAreaProxy& drawingArea, FindOverlayOwnerType ownerType)
    : m_drawingArea(drawingArea)
    , m_ownerType(ownerType)
    , m_statisticsTimer(RunLoop::mainSingleton(), "RemoteLayerTreeFindOverlay::StatisticsTimer"_s, this, &RemoteLayerTreeFindOverlay::callStatisticsCompletionHandlersIfIdle)
    , m_fadeInTimer(RunLoop::mainSingleton(), "RemoteLayerTreeFindOverlay::FadeInTimer"_s, this, &RemoteLayerTreeFindOverlay::callFadeInHandler)
{
}

// Leave the container and its tiles in the layer tree so that the old layer tree keeps showing the overlay during a process swap.
RemoteLayerTreeFindOverlay::~RemoteLayerTreeFindOverlay()
{
    callFadeInHandler();
    if (m_tiles)
        m_tiles->tiledLayer = nullptr;
    m_textIndicatorLayer = nullptr;
    m_textIndicatorClipLayer = nullptr;
    if (RefPtr heldTilePaints = std::exchange(m_heldTilePaints, nullptr))
        heldTilePaints->release();
    for (auto& completionHandler : std::exchange(m_statisticsCompletionHandlers, { }))
        completionHandler({ });
}

RetainPtr<CALayer> RemoteLayerTreeFindOverlay::rootContentsLayer() const
{
    Ref drawingArea { m_drawingArea };
    if (!drawingArea->hasRemoteLayerTreeHost())
        return nullptr;

    RefPtr node { drawingArea->remoteLayerTreeHost().nodeForID(m_rootContentsLayerID.asOptional()) };
    if (!node || node->remoteContextHostingIdentifier())
        return nullptr;
    return node->layer();
}

bool RemoteLayerTreeFindOverlay::anotherFindOverlayIsShown() const
{
    bool isShown { false };
    protect(m_drawingArea)->forEachFindOverlay([this, &isShown](auto& findOverlay) {
        isShown |= &findOverlay != this && findOverlay.m_isShown;
    });
    return isShown;
}

void RemoteLayerTreeFindOverlay::ensureContainerLayer()
{
    if (m_containerLayer)
        return;

    m_containerLayer = adoptNS([[WKFindOverlayLayer alloc] init]);
    configureLayer(m_containerLayer, @"Find overlay");
    [m_containerLayer setOpacity:0];
}

bool RemoteLayerTreeFindOverlay::isShownOrFadingOut() const
{
    return m_isShown || [m_containerLayer animationForKey:fadeAnimationKey];
}

bool RemoteLayerTreeFindOverlay::attachContainerLayer(CALayer *rootContentsLayer)
{
    Ref drawingArea { m_drawingArea };
    RetainPtr documentOverlayRootLayer { drawingArea->remoteLayerTreeHost().layerForID(m_documentOverlayRootLayerID.asOptional()) };
    return drawingArea->attachFindOverlayContainerLayer(m_ownerType, m_containerLayer, rootContentsLayer, documentOverlayRootLayer);
}

void RemoteLayerTreeFindOverlay::setRootContentsLayerID(std::optional<PlatformLayerIdentifier> layerID, std::optional<PlatformLayerIdentifier> documentOverlayRootLayerID)
{
    if (!layerID)
        return;

    // A fade out must not dim a new main frame document.
    bool rootContentsLayerDidChange { m_rootContentsLayerID && *m_rootContentsLayerID != *layerID };
    m_rootContentsLayerID = *layerID;
    m_documentOverlayRootLayerID = documentOverlayRootLayerID;
    if (rootContentsLayerDidChange && !m_isShown && [m_containerLayer animationForKey:fadeAnimationKey]) {
        [m_containerLayer removeAnimationForKey:fadeAnimationKey];
        fadeOutDidFinish();
    }
    // WKWebView is still fading out WebFoundTextRangeController's overlay, so the new document shows the dimming without the old holes.
    if (rootContentsLayerDidChange && !m_isShown && m_hasPendingFadeOut && m_ownerType == FindOverlayOwnerType::WebFoundTextRangeController) {
        removeTiles();
        if (RetainPtr rootContentsLayer = this->rootContentsLayer())
            attachContainerLayer(rootContentsLayer);
        updateDimmingLayers();
    }
    if (std::exchange(m_hasPendingShow, false)) {
        show();
        return;
    }
    if (!m_containerLayer || !isShownOrFadingOut())
        return;

    if (RetainPtr rootContentsLayer = this->rootContentsLayer())
        attachContainerLayer(rootContentsLayer);
}

void RemoteLayerTreeFindOverlay::reset()
{
    callFadeInHandler();
    m_hasPendingShow = false;
    if (!m_rootContentsLayerID)
        return;

    m_rootContentsLayerID = std::nullopt;
    m_documentOverlayRootLayerID = std::nullopt;
    m_isShown = false;
    m_hasPendingFadeOut = false;
    m_rootsThatSentMatchRectsSinceHide.clear();
    if (!m_containerLayer)
        return;

    [m_containerLayer removeAnimationForKey:fadeAnimationKey];
    [m_containerLayer setOpacity:0];
    protect(m_drawingArea)->detachFindOverlayContainerLayer(m_ownerType, m_containerLayer);
    removeTiles();
    removeTextIndicator();
}

void RemoteLayerTreeFindOverlay::matchRectsDidChange(FrameIdentifier rootFrameID)
{
    if (!m_isShown)
        m_rootsThatSentMatchRectsSinceHide.add(rootFrameID);
}

// Also stored while the find overlay is hidden so that the next show of the find overlay draws the text indicator.
void RemoteLayerTreeFindOverlay::textIndicatorDidChange(FrameIdentifier rootFrameID, ProcessIdentifier processIdentifier, RemoteLayerTreeTransaction::FindOverlayTextIndicator&& textIndicator)
{
    ++m_statistics.receivedTextIndicatorCount;
    m_textIndicators.removeAllMatching([&](auto& storedTextIndicator) {
        return storedTextIndicator.rootFrameID == rootFrameID || rootFrameIsGoneOrInAnotherProcess(storedTextIndicator);
    });
    if (!textIndicator.textRectsInBoundingRectCoordinates.isEmpty())
        m_textIndicators.append({ rootFrameID, processIdentifier, WTF::move(textIndicator) });
}

void RemoteLayerTreeFindOverlay::show(CompletionHandler<void()>&& fadeInHandler)
{
    callFadeInHandler();
    if (fadeInHandler) {
        m_fadeInHandler = WTF::move(fadeInHandler);
        m_fadeInTimer.startOneShot(fadeInTimeout);
    }

    if (m_isShown) {
        callFadeInHandlerIfVisibleTilesArePainted();
        return;
    }

    // After a navigation to another process, the find reply can come before the first layer tree commit.
    if (!m_rootContentsLayerID) {
        m_hasPendingShow = true;
        return;
    }

    m_isShown = true;
    ensureContainerLayer();
    if (RetainPtr rootContentsLayer = this->rootContentsLayer())
        attachContainerLayer(rootContentsLayer);
    animateOpacity(1);
    setNeedsUpdate();
}

void RemoteLayerTreeFindOverlay::hide()
{
    callFadeInHandler();
    m_hasPendingShow = false;
    m_rootsThatSentMatchRectsSinceHide.clear();
    if (!m_isShown)
        return;

    m_isShown = false;
    // The find indicator disappears at once while the find overlay fades out.
    if (m_ownerType == FindOverlayOwnerType::FindController)
        removeTextIndicator();
    animateOpacity(0);
}

// A process without matches clears its rects only in a later layer tree commit.
void RemoteLayerTreeFindOverlay::clearMatchRectsInProcess(ProcessIdentifier processIdentifier)
{
    if (!m_rootContentsLayerID)
        return;

    RefPtr page { m_drawingArea->page() };
    bool didClearMatchRects { false };
    for (RefPtr frame = page ? page->mainFrame() : nullptr; frame; frame = frame->traverseNext().frame) {
        if (!frame->findOverlayData() || frame->process().coreProcessIdentifier() != processIdentifier)
            continue;
        frame->clearFindOverlayData();
        didClearMatchRects = true;
    }
    if (didClearMatchRects)
        setNeedsUpdate();
}

// Start each fade where the timing function gives the current opacity so that the opacity does not jump.
void RemoteLayerTreeFindOverlay::animateOpacity(float targetOpacity)
{
    // WKWebView fades the layer that holds the container of WebFoundTextRangeController's overlay.
    if (m_ownerType == FindOverlayOwnerType::WebFoundTextRangeController) {
        [m_containerLayer setOpacity:m_fadeInHandler ? 0 : 1];
        m_hasPendingFadeOut = !targetOpacity;
        return;
    }

    // The timing function is symmetric about its midpoint, so the new fade starts as far along as the running fade has left to go.
    double progress { 0 };
    if (RetainPtr runningFade { [m_containerLayer animationForKey:fadeAnimationKey] }) {
        double elapsed { [m_containerLayer convertTime:CACurrentMediaTime() fromLayer:nil] - [runningFade beginTime] };
        progress = 1 - std::clamp(elapsed / [runningFade duration], 0., 1.);
    }

    [m_containerLayer setOpacity:targetOpacity];
    m_hasPendingFadeOut = !targetOpacity;
    if (progress >= 1) {
        [m_containerLayer removeAnimationForKey:fadeAnimationKey];
        if (!targetOpacity)
            fadeOutDidFinish();
        return;
    }

    RetainPtr animation { [CABasicAnimation animationWithKeyPath:@"opacity"] };
    [animation setFromValue:@(1 - targetOpacity)];
    [animation setToValue:@(targetOpacity)];
    [animation setDuration:PageOverlay::fadeAnimationDuration().seconds()];
    [animation setBeginTime:[m_containerLayer convertTime:CACurrentMediaTime() fromLayer:nil] - progress * PageOverlay::fadeAnimationDuration().seconds()];
    [animation setTimingFunction:[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut]];
    if (!targetOpacity)
        [animation setDelegate:adoptNS([[WKFindOverlayFadeOutDelegate alloc] initWithFindOverlay:*this])];
    [m_containerLayer addAnimation:animation forKey:fadeAnimationKey];
}

// The fade out also ends when CA removes the fade early, as when the view leaves the window.
void RemoteLayerTreeFindOverlay::fadeOutAnimationDidStop(bool finished)
{
    if (finished || ![m_containerLayer animationForKey:fadeAnimationKey])
        fadeOutDidFinish();
}

void RemoteLayerTreeFindOverlay::detach()
{
    hide();
    fadeOutDidFinish();
}

void RemoteLayerTreeFindOverlay::fadeOutDidFinish()
{
    if (m_isShown || !std::exchange(m_hasPendingFadeOut, false))
        return;

    protect(m_drawingArea)->detachFindOverlayContainerLayer(m_ownerType, m_containerLayer);
    removeTiles();
    // hide() removed FindController's find indicator, so a find indicator received since then is for the next find.
    if (m_ownerType == FindOverlayOwnerType::WebFoundTextRangeController)
        removeTextIndicator();
    updateDimmingLayers();

    // A busy process may not have handled the request that hid the overlay, so clear the rects stored before that request.
    // Another find overlay of the page may still draw those rects, so the rects stay while that overlay is shown.
    if (!anotherFindOverlayIsShown()) {
        RefPtr page { m_drawingArea->page() };
        for (RefPtr frame = page ? page->mainFrame() : nullptr; frame; frame = frame->traverseNext().frame) {
            if (!m_rootsThatSentMatchRectsSinceHide.contains(frame->frameID()))
                frame->clearFindOverlayData();
        }
    }
    m_rootsThatSentMatchRectsSinceHide.clear();
}

void RemoteLayerTreeFindOverlay::setNeedsUpdate()
{
    if (m_hasScheduledUpdate || !m_isShown)
        return;

    m_hasScheduledUpdate = true;
    addPreCommitHandler(&RemoteLayerTreeFindOverlay::updateFromLayerTree);
}

// WKWebView changes the visible rect in a pre-commit handler, and CA drops a handler added in that phase.
void RemoteLayerTreeFindOverlay::visibleRectDidChange()
{
    if (!m_isShown)
        return;
    if ([CATransaction currentPhase] != kCATransactionPhasePreCommit) {
        setNeedsUpdate();
        return;
    }
    updateFromLayerTree();
}

void RemoteLayerTreeFindOverlay::visibilityDidChange()
{
    updateIsInWindow();
    setNeedsUpdate();
}

void RemoteLayerTreeFindOverlay::statisticsForTesting(CompletionHandler<void(Statistics&&)>&& completionHandler)
{
    if (!isIdleForTesting()) {
        m_statisticsCompletionHandlers.append(WTF::move(completionHandler));
        // A dropped paint does not ask for a commit, so check again until the tiles are idle.
        if (!m_statisticsTimer.isActive())
            m_statisticsTimer.startRepeating(16_ms);
        return;
    }

    auto statistics { m_statistics };
    statistics.layerQueriesUnderLock = m_layerQueriesUnderLock;
    statistics.heldPaintCount = m_heldTilePaints ? m_heldTilePaints->heldPaintCount() : 0;
    statistics.dimmingLayers = m_dimmingLayers.size();
    if (RefPtr tiledLayer = m_tiles ? m_tiles->tiledLayer : nullptr) {
        auto tileStatistics { protect(tiledLayer->tiledBacking())->tilePaintingStatisticsForTesting() };
        statistics.paintCount += tileStatistics.paintCount;
        statistics.contentsScale = tileStatistics.contentsScale;
        statistics.tileLayers += tileStatistics.tileLayerCount;
        statistics.paintedTiles += tileStatistics.tilesWithContents;
        statistics.backingBytes += tileStatistics.contentsBytes;
    }
    if (RefPtr textIndicatorLayer = m_textIndicatorLayer) {
        auto tileStatistics { protect(textIndicatorLayer->tiledBacking())->tilePaintingStatisticsForTesting() };
        statistics.textIndicatorPaintCount += tileStatistics.paintCount;
        statistics.backingBytes += tileStatistics.contentsBytes;
    }
    for (CALayer *layer in [m_containerLayer sublayers]) {
        if ([[layer name] hasSuffix:@"Find overlay text indicator clip"])
            ++statistics.textIndicatorLayers;
    }
    completionHandler(WTF::move(statistics));
}

Vector<FloatRect> RemoteLayerTreeFindOverlay::holeRectsForTesting() const
{
    return m_tiles ? m_tiles->holeRects : Vector<FloatRect> { };
}

std::optional<FloatRect> RemoteLayerTreeFindOverlay::textIndicatorRectForTesting() const
{
    if (!m_textIndicatorPlacement || !m_textIndicatorClipLayer || ![protect(m_textIndicatorClipLayer)->platformLayer() superlayer])
        return std::nullopt;
    return m_textIndicatorPlacement->layerFrame;
}

bool RemoteLayerTreeFindOverlay::isIdleForTesting() const
{
    if (m_hasScheduledUpdate || m_hasScheduledLayerFlush)
        return false;
    // HeldTilePaints never holds the text indicator's paints.
    if (RefPtr textIndicatorLayer = m_textIndicatorLayer; textIndicatorLayer && protect(textIndicatorLayer->tiledBacking())->tilePaintingStatisticsForTesting().paintsInFlight)
        return false;

    RefPtr tiledLayer { m_tiles ? m_tiles->tiledLayer : nullptr };
    if (!tiledLayer)
        return true;
    auto tileStatistics { protect(tiledLayer->tiledBacking())->tilePaintingStatisticsForTesting() };
    if (tileStatistics.paintsInFlight)
        return tileStatistics.paintsInFlight == (m_heldTilePaints ? m_heldTilePaints->heldPaintCount() : 0);
    if (!m_isShown)
        return true;
    if (!textIndicatorIsPainted() && !protect(m_drawingArea)->isChangingPageScale())
        return false;
    return !tileStatistics.tilesWaitingForPaint && !tileStatistics.tilesReadyToShow && !tileStatistics.hasPendingGridSwap;
}

void RemoteLayerTreeFindOverlay::callStatisticsCompletionHandlersIfIdle()
{
    if (m_statisticsCompletionHandlers.isEmpty()) {
        m_statisticsTimer.stop();
        return;
    }
    if (!isIdleForTesting())
        return;
    m_statisticsTimer.stop();
    for (auto& completionHandler : std::exchange(m_statisticsCompletionHandlers, { }))
        statisticsForTesting(WTF::move(completionHandler));
}

void RemoteLayerTreeFindOverlay::heldPaintCountDidChange()
{
    callStatisticsCompletionHandlersIfIdle();
}

bool RemoteLayerTreeFindOverlay::visibleTilesArePainted() const
{
    if (!m_tiles || !m_tiles->tiledLayer || m_hasScheduledUpdate || m_hasScheduledLayerFlush)
        return false;
    if (m_textIndicatorPlacement && m_textIndicatorPlacement->isVisible && !textIndicatorIsPainted())
        return false;
    RefPtr mainTiledLayer { m_tiles->tiledLayer };
    return !protect(mainTiledLayer->tiledBacking())->hasVisibleTilesWaitingForPaint();
}

void RemoteLayerTreeFindOverlay::callFadeInHandlerIfVisibleTilesArePainted()
{
    if (m_fadeInHandler && visibleTilesArePainted())
        callFadeInHandler();
}

void RemoteLayerTreeFindOverlay::callFadeInHandler()
{
    m_fadeInTimer.stop();
    if (!m_fadeInHandler)
        return;

    RefPtr mainTiledLayer { m_tiles ? m_tiles->tiledLayer : nullptr };
    m_statistics.visibleTilesWerePaintedAtFadeIn = mainTiledLayer && !protect(mainTiledLayer->tiledBacking())->hasVisibleTilesWaitingForPaint();
    m_statistics.textIndicatorWasPaintedAtFadeIn = m_textIndicatorPlacement && textIndicatorIsPainted();
    [m_containerLayer setOpacity:1];
    std::exchange(m_fadeInHandler, { })();
}

void RemoteLayerTreeFindOverlay::addPreCommitHandler(void (RemoteLayerTreeFindOverlay::*handler)())
{
    auto add { [weakThis = WeakPtr { *this }, handler] {
        // Create an implicit transaction so that the handler runs even when no layer changed.
        [CATransaction activate];
        [CATransaction addCommitHandler:makeBlockPtr([weakThis, handler] {
            if (CheckedPtr checkedThis = weakThis)
                ((*checkedThis).*handler)();
        }).get() forPhase:kCATransactionPhasePreCommit];
    } };
    // CA drops a pre-commit handler that is added from inside another pre-commit handler, and [CATransaction activate]
    // can't start a new transaction during a commit. So once the commit is past its pre-layout phase, add the handler on
    // the next run loop turn instead.
    auto phase { [CATransaction currentPhase] };
    if (phase == kCATransactionPhaseNull || phase == kCATransactionPhasePreLayout) {
        add();
        return;
    }
    RunLoop::mainSingleton().dispatch(WTF::move(add));
}

void RemoteLayerTreeFindOverlay::updateFromLayerTree()
{
    m_hasScheduledUpdate = false;
    m_hasScheduledLayerFlush = false;
    auto callStatisticsCompletionHandlers { makeScopeExit([checkedThis = CheckedPtr { this }] {
        checkedThis->callFadeInHandlerIfVisibleTilesArePainted();
        checkedThis->callStatisticsCompletionHandlersIfIdle();
    }) };

    RetainPtr rootContentsLayer { this->rootContentsLayer() };
    if (!rootContentsLayer)
        return;

    Ref drawingArea { m_drawingArea };
    RefPtr page { drawingArea->page() };
    if (!page)
        return;

    // The holes stay unchanged while the overlay fades out.
    if (!m_isShown)
        return;

    if (!attachContainerLayer(rootContentsLayer))
        return;

    auto& host { drawingArea->remoteLayerTreeHost() };
    RetainPtr rootLayer { host.rootLayer() };
    // The drawing area detaches the root layer while it hides the page content.
    if (!rootLayer)
        return;

    RefPtr scrollingCoordinator { page->scrollingCoordinatorProxy() };
    if (!scrollingCoordinator)
        return;

    FindOverlayLayerTreeInputs inputs { .containerBounds = [m_containerLayer bounds], .deviceScale = page->deviceScaleFactor() };
    double pageScale { 1 };
    std::optional<FindOverlayMappedTextIndicator> mappedTextIndicator;
    {
        // Pre-commit handlers run before CA takes its transaction lock, so taking the scrolling tree lock here matches the scrolling thread's lock order.
        Locker locker { scrollingCoordinator->scrollingTreeLock() };

        RetainPtr containerLayer { m_containerLayer };
        if (auto visibleRect = drawingArea->findOverlayVisibleRect(containerLayer)) {
            inputs.visibleRect = *visibleRect;
            ++m_layerQueriesUnderLock;
        } else
            inputs.visibleRect = inputs.containerBounds;

        if (auto scale = drawingArea->findOverlayPageScale(containerLayer)) {
            ++m_layerQueriesUnderLock;
            if (std::isfinite(*scale) && *scale > 0)
                pageScale = *scale;
        }
        if (auto exposedRect = page->viewExposedRect())
            inputs.visibleRect.intersect(FloatRect { [containerLayer convertRect:*exposedRect fromLayer:rootLayer] });

        inputs.roots = collectRootGeometry(rootContentsLayer, inputs.visibleRect);
        mappedTextIndicator = mapTextIndicator(inputs, rootContentsLayer);
    }

    // The tiles stretch with the page while the page scale changes.
    bool isChangingPageScale { drawingArea->isChangingPageScale() };
    inputs.pageScale = isChangingPageScale && m_tiles ? m_tiles->paintRectGrid.pageScale : pageScale;
    inputs.paintRectGrid = makePaintRectGrid(inputs.containerBounds.size(), inputs.deviceScale, inputs.pageScale, m_ownerType);
    FloatRect visibleRect { intersection(inputs.visibleRect, inputs.containerBounds) };
    if (!tilesAreBoundedByView(inputs.paintRectGrid, inputs.containerBounds.size(), visibleRect.size(), drawingArea->size()))
        visibleRect = { };
    inputs.coverageRect = tileCoverageRect(inputs.paintRectGrid, inputs.containerBounds, visibleRect);

    SetForScope isUpdating { m_isUpdating, true };
    float deviceScale { narrowPrecisionToFloat(inputs.deviceScale) };
    float tilePageScale { narrowPrecisionToFloat(inputs.pageScale) };
    bool scaleDidChange { m_deviceScale != deviceScale || m_pageScale != tilePageScale };
    m_deviceScale = deviceScale;
    m_pageScale = tilePageScale;
    if (scaleDidChange) {
        if (RefPtr tiledLayer = m_tiles ? m_tiles->tiledLayer : nullptr)
            tiledLayer->noteDeviceOrPageScaleFactorChangedIncludingDescendants();
        if (RefPtr textIndicatorClipLayer = m_textIndicatorClipLayer)
            textIndicatorClipLayer->noteDeviceOrPageScaleFactorChangedIncludingDescendants();
    }
    updateTextIndicatorPlacement(WTF::move(mappedTextIndicator), inputs.paintRectGrid.scale, visibleRect);

    if (m_tiles && m_lastUpdateInputs && hasSameTilesAndHoles(*m_lastUpdateInputs, inputs))
        ++m_statistics.skippedUpdates;
    else {
        ++m_statistics.mappingPasses;
        updateTiles(inputs);
        m_lastUpdateInputs = makeUnique<FindOverlayLayerTreeInputs>(WTF::move(inputs));
    }

    RefPtr mainTiledLayer { m_tiles->tiledLayer };
    mainTiledLayer->setTileCoverage(tileCoverage(tileCoverageDirections(FloatRect { { }, mainTiledLayer->size() }, visibleRect)));
    updateTextIndicatorLayer();
    m_lastVisibleRect = visibleRect;
    flushLayers(visibleRect);
    updateDimmingLayers();
}

Vector<FindOverlayRootGeometry> RemoteLayerTreeFindOverlay::collectRootGeometry(CALayer *rootContentsLayer, const FloatRect& visibleRect) const
{
    Ref drawingArea { m_drawingArea };
    RefPtr page { drawingArea->page() };
    if (!page)
        return { };

    auto& host { drawingArea->remoteLayerTreeHost() };
    Vector<FindOverlayRootGeometry> roots;
    for (RefPtr frame = page->mainFrame(); frame; frame = frame->traverseNext().frame) {
        auto& findOverlayData { frame->findOverlayData() };
        if (!findOverlayData || findOverlayData->matchRects.isEmpty())
            continue;

        RetainPtr layer { host.layerForID(findOverlayData->rootContentsLayerID) };
        if (!layer)
            continue;

        if (auto root = snapshotRoot(*frame, layer, rootContentsLayer, visibleRect))
            roots.append(WTF::move(*root));
    }
    return roots;
}

std::optional<FindOverlayRootGeometry> RemoteLayerTreeFindOverlay::snapshotRoot(WebFrameProxy& frame, CALayer *layer, CALayer *rootContentsLayer, const FloatRect& visibleRect) const
{
    RetainPtr containerLayer { m_containerLayer };
    // Clip the holes of roots other than the main frame to draw the same pixels as the web process painter.
    FindOverlayRootGeometry root { .frameID = frame.frameID(), .generation = frame.findOverlayDataGeneration(), .isMainFrameRoot = layer == rootContentsLayer };
    if (!root.isMainFrameRoot) {
        root.clipRect = visibleRect;
        RetainPtr ancestor { layer };
        for (; ancestor && ancestor != rootContentsLayer; ancestor = [ancestor superlayer]) {
            if (![ancestor masksToBounds])
                continue;
            root.clipRect->intersect([containerLayer convertRect:[ancestor bounds] fromLayer:ancestor]);
            ++m_layerQueriesUnderLock;
        }
        if (!ancestor)
            return std::nullopt;
    }

    root.transformToContainer = affineTransformToContainer(layer, rootContentsLayer, containerLayer);
    m_layerQueriesUnderLock += 3;
    auto& findOverlayData { frame.findOverlayData() };
    if (!root.transformToContainer && findOverlayData) {
        root.rectsMappedUnderLock = findOverlayData->matchRects.map([&](auto& rect) -> FloatRect {
            return [containerLayer convertRect:rect fromLayer:layer];
        });
        m_layerQueriesUnderLock += findOverlayData->matchRects.size();
    }
    return root;
}

Vector<FloatRect> RemoteLayerTreeFindOverlay::mapMatchRects(FindOverlayLayerTreeInputs& inputs, const FloatRect& matchSearchRect) const
{
    Vector<FloatRect> matchRects;
    for (auto& root : borrow(inputs.roots)) {
        RefPtr frame { WebFrameProxy::webFrame(root.frameID) };
        if (!frame)
            continue;
        auto& findOverlayData { frame->findOverlayData() };
        if (!findOverlayData)
            continue;

        // Snap the holes because the layers of a root other than the main frame, and so its text, are snapped to device pixels.
        bool shouldSnapToDevicePixels { root.transformToContainer && isOnlyTranslation(*root.transformToContainer) };
        auto addRect { [&root, &matchSearchRect, &matchRects, shouldSnapToDevicePixels, scale = inputs.paintRectGrid.scale](FloatRect mappedRect) {
            if (!hasFiniteCoordinates(mappedRect))
                return;
            if (root.clipRect) {
                mappedRect = shouldSnapToDevicePixels ? roundRectToDevicePixels(mappedRect, narrowPrecisionToFloat(scale)) : FloatRect { enclosingIntRect(mappedRect) };
                mappedRect.intersect(*root.clipRect);
            }
            if (mappedRect.intersects(matchSearchRect))
                matchRects.append(mappedRect);
        } };

        if (!root.transformToContainer) {
            for (auto& rect : borrow(root.rectsMappedUnderLock))
                addRect(rect);
            continue;
        }

        FloatRect matchSearchRectInContainer { matchSearchRect };
        matchSearchRectInContainer.inflate(1);
        auto inverse { root.transformToContainer->inverse() };
        FloatRect matchSearchRectInRoot { inverse ? inverse->mapRect(matchSearchRectInContainer) : FloatRect::infiniteRect() };
        for (auto& rect : borrow(findOverlayData->matchRects)) {
            if (rect.intersects(matchSearchRectInRoot))
                addRect(mapRect(*root.transformToContainer, rect));
        }
    }

    constexpr auto maximumMatchRectCount { RemoteLayerTreeTransaction::FindOverlayData::maximumMatchRectCount };
    if (matchRects.size() <= maximumMatchRectCount)
        return matchRects;

    inputs.didKeepOnlyNearestMatchRects = true;
    return RemoteLayerTreeTransaction::FindOverlayData::nearestMatchRects(inputs.visibleRect, WTF::move(matchRects));
}

void RemoteLayerTreeFindOverlay::updateTiles(FindOverlayLayerTreeInputs& inputs)
{
    if (!m_tiles)
        m_tiles = makeUnique<FindOverlayTiles>(FindOverlayTiles { .paintRectGrid = inputs.paintRectGrid });
    ensureTiledLayer(*m_tiles);

    m_tiles->paintRectGrid = inputs.paintRectGrid;
    protect(m_tiles->tiledLayer)->setSize(inputs.containerBounds.size());

    // Compute keys only for the tiles that the TileController keeps, plus one more tile on each side in case its coverage rounds differently.
    auto& paintRectGrid { inputs.paintRectGrid };
    FloatRect keyedRect { inputs.coverageRect };
    if (!keyedRect.isEmpty()) {
        keyedRect.inflateX(narrowPrecisionToFloat(paintRectGrid.x.tileLength));
        keyedRect.inflateY(narrowPrecisionToFloat(paintRectGrid.y.tileLength));
        keyedRect = intersection(paintRectGrid.rectOfTiles(paintRectGrid.tilesIntersecting(keyedRect)), inputs.containerBounds);
    }
    auto matchRects { mapMatchRects(inputs, matchSearchRectForTiles(paintRectGrid, keyedRect)) };
    updateTileKeys(*m_tiles, WTF::move(matchRects), keyedRect);
}

// A tile repaints only when its key changes, so the key holds everything that the tile's paint depends on.
void RemoteLayerTreeFindOverlay::updateTileKeys(FindOverlayTiles& overlayTiles, Vector<FloatRect>&& matchRects, const FloatRect& keyedRect)
{
    auto& paintRectGrid { overlayTiles.paintRectGrid };
    auto keyedTiles { paintRectGrid.tilesIntersecting(keyedRect) };
    auto keyedPaintRects { paintRectGrid.paintRectIndicesOfTiles(keyedTiles) };

    // Each paint rect gets the match rects that the web process would use for a paint of the same rect.
    HashMap<IntPoint, Vector<FloatRect>> paintRectMatchRects;
    for (auto& rect : borrow(matchRects)) {
        // One more pixel covers the rounding out of each paint rect.
        FloatRect candidateRect { findOverlayMatchSearchRect(enclosingIntRect(rect)) };
        candidateRect.inflate(1);
        auto paintRectIndices { intersection(paintRectGrid.paintRectIndicesIntersecting(candidateRect), keyedPaintRects) };
        for (int y = paintRectIndices.y(); y < paintRectIndices.maxY(); ++y) {
            for (int x = paintRectIndices.x(); x < paintRectIndices.maxX(); ++x) {
                if (rect.intersects(findOverlayMatchSearchRect(enclosingIntRect(paintRectGrid.paintRect({ x, y })))))
                    paintRectMatchRects.add({ x, y }, Vector<FloatRect> { }).iterator->value.append(rect);
            }
        }
    }

    // PathUtilities joins touching rects into one path, so a tile gets every rect of each touching group that reaches the tile.
    auto reachesTile { [](const FloatRect& matchRect, const FloatRect& tileRect) {
        return findOverlayMatchDecorationRect(matchRect).intersects(tileRect);
    } };
    HashMap<IntPoint, Vector<FloatRect>> tileMatchRects;
    for (auto& [paintRectIndex, rects] : borrow(paintRectMatchRects)) {
        auto tilesInPaintRect { intersection(paintRectGrid.tilesOfPaintRect(paintRectIndex), keyedTiles) };
        if (rects.size() > PathUtilities::maximumShrinkWrappedRectCount) {
            for (auto& rect : borrow(rects)) {
                auto tiles { intersection(paintRectGrid.tilesIntersecting(findOverlayMatchDecorationRect(rect)), tilesInPaintRect) };
                for (int y = tiles.y(); y < tiles.maxY(); ++y) {
                    for (int x = tiles.x(); x < tiles.maxX(); ++x) {
                        if (reachesTile(rect, paintRectGrid.tileRect({ x, y })))
                            tileMatchRects.add({ x, y }, Vector<FloatRect> { }).iterator->value.append(rect);
                    }
                }
            }
            continue;
        }

        Vector<size_t> parents { rects.size(), [](size_t index) {
            return index;
        } };
        auto findRoot { [&parents](size_t index) {
            while (parents[index] != index)
                index = parents[index] = parents[parents[index]];
            return index;
        } };
        for (size_t i = 0; i < rects.size(); ++i) {
            FloatRect rect { rects[i] };
            rect.inflate(0.5);
            for (size_t j = i + 1; j < rects.size(); ++j) {
                if (rect.intersects(rects[j]))
                    parents[std::max(findRoot(i), findRoot(j))] = std::min(findRoot(i), findRoot(j));
            }
        }
        for (int y = tilesInPaintRect.y(); y < tilesInPaintRect.maxY(); ++y) {
            for (int x = tilesInPaintRect.x(); x < tilesInPaintRect.maxX(); ++x) {
                FloatRect tileRect { paintRectGrid.tileRect({ x, y }) };
                Vector<size_t> reachingRoots;
                for (size_t i = 0; i < rects.size(); ++i) {
                    if (reachesTile(borrow(rects)[i], tileRect))
                        reachingRoots.append(findRoot(i));
                }
                Vector<FloatRect> rectsForTile;
                for (size_t i = 0; i < rects.size(); ++i) {
                    if (reachingRoots.contains(findRoot(i)))
                        rectsForTile.append(borrow(rects)[i]);
                }
                if (!rectsForTile.isEmpty())
                    tileMatchRects.add({ x, y }, WTF::move(rectsForTile));
            }
        }
    }

    HashMap<IntPoint, FindOverlayTileKey> tileKeys;
    for (auto& [tileIndex, rects] : borrow(tileMatchRects)) {
        auto paintRectIndex { paintRectGrid.paintRectIndexForTile(tileIndex) };
        bool shouldDrawEachRect { paintRectMatchRects.find(paintRectIndex)->value.size() > PathUtilities::maximumShrinkWrappedRectCount };
        tileKeys.add(tileIndex, FindOverlayTileKey { paintRectGrid.paintRect(paintRectIndex), paintRectGrid.tileRect(tileIndex), shouldDrawEachRect, WTF::move(rects) });
    }

    RefPtr tiledLayer { overlayTiles.tiledLayer };
    auto setTileNeedsDisplay { [&paintRectGrid, &tiledLayer](const IntPoint& tileIndex) {
        // Inset so that rounding at the tile's edges does not reach a neighboring tile.
        FloatRect tileRect { paintRectGrid.tileRect(tileIndex) };
        tileRect.inflate(-std::min({ 1.f, tileRect.width() / 4, tileRect.height() / 4 }));
        tiledLayer->setNeedsDisplayInRect(tileRect);
    } };
    for (auto& [tileIndex, key] : borrow(tileKeys)) {
        auto iterator { overlayTiles.tileKeys.find(tileIndex) };
        if (iterator == overlayTiles.tileKeys.end() || iterator->value != key)
            setTileNeedsDisplay(tileIndex);
    }
    // A tile without a key gets an empty painter and shows the default tile color.
    for (auto& tileIndex : borrow(overlayTiles.tileKeys).keys()) {
        if (!tileKeys.contains(tileIndex))
            setTileNeedsDisplay(tileIndex);
    }

    overlayTiles.paintRectMatchRects = WTF::move(paintRectMatchRects);
    overlayTiles.tileKeys = WTF::move(tileKeys);
    overlayTiles.holeRects = WTF::move(matchRects);
}

std::optional<IntSize> RemoteLayerTreeFindOverlay::customTileSize(const TiledBacking& tiledBacking) const
{
    if (!m_tiles || !m_tiles->tiledLayer || protect(m_tiles->tiledLayer)->tiledBacking() != &tiledBacking)
        return std::nullopt;
    auto& paintRectGrid { m_tiles->paintRectGrid };
    return IntSize { static_cast<int>(std::round(paintRectGrid.x.tileLength * paintRectGrid.pageScale)), static_cast<int>(std::round(paintRectGrid.y.tileLength * paintRectGrid.pageScale)) };
}

TilePainter RemoteLayerTreeFindOverlay::createTilePainter(const TiledBacking& tiledBacking, const FloatRect& tileRect)
{
    if (m_textIndicatorLayer && protect(m_textIndicatorLayer)->tiledBacking() == &tiledBacking) {
        if (!m_textIndicatorLayerKey || !m_textIndicatorLayerKey->contentImage)
            return { };
        auto& key { *m_textIndicatorLayerKey };
        return [textRects = key.textRects, size = key.size, textBoundingRectOffset = key.textBoundingRectOffset, contentImage = key.contentImage](GraphicsContext& context) {
            context.translate(textBoundingRectOffset);
            paintFindOverlayTextIndicator(context, { { }, size }, textRects, *contentImage);
        };
    }

    if (!m_tiles || !m_tiles->tiledLayer || protect(m_tiles->tiledLayer)->tiledBacking() != &tiledBacking)
        return { };

    auto& overlayTiles { *m_tiles };
    auto& paintRectGrid { overlayTiles.paintRectGrid };
    if (!paintRectGrid.x.paintRectCount() || !paintRectGrid.y.paintRectCount())
        return { };

    auto center { tileRect.center() };
    IntPoint tileIndex { static_cast<int>(paintRectGrid.x.tileIndexAt(center.x())), static_cast<int>(paintRectGrid.y.tileIndexAt(center.y())) };
    if (!overlayTiles.tileKeys.contains(tileIndex))
        return { };

    auto paintRectIndex { paintRectGrid.paintRectIndexForTile(tileIndex) };
    return [webProcessPaintRect = FloatRect { enclosingIntRect(paintRectGrid.paintRect(paintRectIndex)) }, matchRects = overlayTiles.paintRectMatchRects.get(paintRectIndex), heldTilePaints = m_heldTilePaints](GraphicsContext& context) {
        paintFindOverlay(context, webProcessPaintRect, matchRects, CompositeOperator::Copy);
        if (heldTilePaints)
            heldTilePaints->waitWhileHeld();
    };
}

void RemoteLayerTreeFindOverlay::notifyFlushRequired(const GraphicsLayer*)
{
    setNeedsLayerFlush();
}

FindOverlayTiledBackingClient& RemoteLayerTreeFindOverlay::tiledBackingClient()
{
    if (!m_tiledBackingClient)
        m_tiledBackingClient = FindOverlayTiledBackingClient::create(*this);
    return *m_tiledBackingClient;
}

void RemoteLayerTreeFindOverlay::ensureTiledLayer(FindOverlayTiles& overlayTiles)
{
    if (overlayTiles.tiledLayer)
        return;

    Ref tiledLayer { GraphicsLayer::create(nullptr, *this, GraphicsLayer::Type::TiledBacking) };
    tiledLayer->setName("Find overlay tiles"_s);
    tiledLayer->setAnchorPoint({ });
    tiledLayer->setDrawsContent(true);
    tiledLayer->setAllowsBackingStoreDetaching(false);
    tiledLayer->setIsInWindow(isInWindow());
    CheckedPtr tiledBacking { tiledLayer->tiledBacking() };
    tiledBacking->setClient(protect(tiledBackingClient()).ptr());
    tiledBacking->setPaintsTilesOffMainThread(true);
    tiledBacking->setDefaultTileColor(findOverlayBackgroundColor);
    [m_containerLayer addSublayer:tiledLayer->platformLayer()];
    overlayTiles.tiledLayer = WTF::move(tiledLayer);
}

void RemoteLayerTreeFindOverlay::destroyTiledLayer(FindOverlayTiles& overlayTiles)
{
    RefPtr tiledLayer { overlayTiles.tiledLayer };
    if (!tiledLayer)
        return;

    auto tileStatistics { protect(tiledLayer->tiledBacking())->tilePaintingStatisticsForTesting() };
    m_statistics.paintCount += tileStatistics.paintCount + tileStatistics.paintsInFlight;
    protect(tiledLayer->tiledBacking())->setClient(nullptr);

    [tiledLayer->platformLayer() removeFromSuperlayer];
    GraphicsLayer::unparentAndClear(overlayTiles.tiledLayer);
    overlayTiles.tileKeys.clear();
}

FloatRect RemoteLayerTreeFindOverlay::tiledLayerCoveredRect() const
{
    if (!m_tiles || !m_tiles->tiledLayer)
        return { };

    CheckedPtr tiledBacking { protect(m_tiles->tiledLayer)->tiledBacking() };
    auto extent { tiledBacking->tileGridExtent() };
    if (extent.isEmpty())
        return { };

    // In floats because IntRect::scale() would truncate the edges.
    auto rect { unionRect(tiledBacking->rectForTile(extent.minXMinYCorner()), tiledBacking->rectForTile(extent.maxXMaxYCorner() - IntSize { 1, 1 })) };
    rect.scale(1 / tiledBacking->tilingScaleFactor());
    return rect;
}

// Painted tiles arrive outside a CA commit, so the pre-commit handler can usually be added at once.
void RemoteLayerTreeFindOverlay::setNeedsLayerFlush()
{
    if (m_isUpdating || !m_isShown || m_hasScheduledUpdate || m_hasScheduledLayerFlush)
        return;

    m_hasScheduledLayerFlush = true;
    addPreCommitHandler(&RemoteLayerTreeFindOverlay::flushLayers);
}

// Painted tiles change only tile contents, so a flush does not read the layer tree.
void RemoteLayerTreeFindOverlay::flushLayers()
{
    if (!std::exchange(m_hasScheduledLayerFlush, false) || !m_isShown || !m_tiles)
        return;

    SetForScope isUpdating { m_isUpdating, true };
    flushLayers(m_lastVisibleRect);
    updateDimmingLayers();
    callFadeInHandlerIfVisibleTilesArePainted();
    callStatisticsCompletionHandlersIfIdle();
}

void RemoteLayerTreeFindOverlay::flushLayers(const FloatRect& visibleRect)
{
    // The tiles stretch with the page while the page scale changes.
    if (protect(m_drawingArea)->isChangingPageScale())
        return;

    SetForScope isFlushingLayers { m_isFlushingLayers, true };
    if (m_tiles && m_tiles->tiledLayer)
        protect(m_tiles->tiledLayer)->flushCompositingState(visibleRect);
    if (RefPtr textIndicatorClipLayer = m_textIndicatorClipLayer)
        textIndicatorClipLayer->flushCompositingState(visibleRect);
}

// A hidden view can still show its page content, so the tiles stay in the window until the content is hidden too.
bool RemoteLayerTreeFindOverlay::isInWindow() const
{
    Ref<DrawingAreaProxy> drawingArea { m_drawingArea };
    RefPtr page { drawingArea->page() };
    return !page || page->isViewVisible() || drawingArea->hasVisibleContent();
}

void RemoteLayerTreeFindOverlay::updateIsInWindow()
{
    if (RefPtr tiledLayer = m_tiles ? m_tiles->tiledLayer : nullptr)
        tiledLayer->setIsInWindow(isInWindow());
    if (RefPtr textIndicatorLayer = m_textIndicatorLayer)
        textIndicatorLayer->setIsInWindow(isInWindow());
}

void RemoteLayerTreeFindOverlay::setHoldsTilePaintsForTesting(bool holdsTilePaints)
{
    if (holdsTilePaints) {
        if (!m_heldTilePaints)
            m_heldTilePaints = HeldTilePaints::create(*this);
        return;
    }
    if (RefPtr heldTilePaints = std::exchange(m_heldTilePaints, nullptr))
        heldTilePaints->release();
}

bool RemoteLayerTreeFindOverlay::rootFrameIsGoneOrInAnotherProcess(const StoredTextIndicator& storedTextIndicator)
{
    RefPtr rootFrame { WebFrameProxy::webFrame(storedTextIndicator.rootFrameID) };
    return !rootFrame || rootFrame->process().coreProcessIdentifier() != storedTextIndicator.processIdentifier;
}

// The text indicator is drawn even when its root frame has no match rects.
std::optional<FindOverlayMappedTextIndicator> RemoteLayerTreeFindOverlay::mapTextIndicator(const FindOverlayLayerTreeInputs& inputs, CALayer *rootContentsLayer)
{
    auto& host { m_drawingArea->remoteLayerTreeHost() };
    // A document that the root frame replaced has no root contents layer anymore.
    m_textIndicators.removeAllMatching([&host](auto& storedTextIndicator) {
        return rootFrameIsGoneOrInAnotherProcess(storedTextIndicator) || !host.layerForID(storedTextIndicator.textIndicator.rootContentsLayerID.asOptional());
    });
    if (m_textIndicators.isEmpty())
        return std::nullopt;

    auto& storedTextIndicator { m_textIndicators.last() };
    auto& textIndicator { storedTextIndicator.textIndicator };
    RefPtr rootFrame { WebFrameProxy::webFrame(storedTextIndicator.rootFrameID) };
    RetainPtr layer { host.layerForID(textIndicator.rootContentsLayerID.asOptional()) };
    if (!rootFrame || !layer)
        return std::nullopt;

    auto& findOverlayData { rootFrame->findOverlayData() };
    bool findOverlayDataHasSameLayer { findOverlayData && findOverlayData->rootContentsLayerID == *textIndicator.rootContentsLayerID };
    size_t rootIndex { findOverlayDataHasSameLayer ? inputs.roots.findIf([&storedTextIndicator](auto& root) {
        return root.frameID == storedTextIndicator.rootFrameID;
    }) : notFound };
    std::optional<FindOverlayRootGeometry> rootWithoutMatchRects;
    if (rootIndex == notFound) {
        rootWithoutMatchRects = snapshotRoot(*rootFrame, layer, rootContentsLayer, inputs.visibleRect);
        if (!rootWithoutMatchRects)
            return std::nullopt;
    }
    auto& root { rootWithoutMatchRects ? *rootWithoutMatchRects : inputs.roots[rootIndex] };

    // A web process draws a text indicator only over the contents of the web process's root frame.
    ++m_layerQueriesUnderLock;
    if (!FloatRect { [layer bounds] }.intersects(textIndicator.textBoundingRect))
        return std::nullopt;

    FloatRect mappedTextBoundingRect;
    if (root.transformToContainer)
        mappedTextBoundingRect = mapRect(*root.transformToContainer, textIndicator.textBoundingRect);
    else {
        mappedTextBoundingRect = [m_containerLayer convertRect:textIndicator.textBoundingRect fromLayer:layer];
        ++m_layerQueriesUnderLock;
    }
    if (!hasFiniteCoordinates(mappedTextBoundingRect) || mappedTextBoundingRect.isEmpty() || textIndicator.textBoundingRect.isEmpty())
        return std::nullopt;

    FloatSize rootContentsLayerToContainerScale { mappedTextBoundingRect.size() / textIndicator.textBoundingRect.size() };
    return FindOverlayMappedTextIndicator {
        storedTextIndicator.rootFrameID,
        mappedTextBoundingRect,
        root.clipRect ? intersection(*root.clipRect, inputs.containerBounds) : inputs.containerBounds,
        textIndicator.textRectsInBoundingRectCoordinates.map([&](auto rect) {
            rect.scale(rootContentsLayerToContainerScale.width(), rootContentsLayerToContainerScale.height());
            return rect;
        }),
        textIndicator.contentImage,
    };
}

void RemoteLayerTreeFindOverlay::updateTextIndicatorPlacement(std::optional<FindOverlayMappedTextIndicator>&& mappedTextIndicator, double scale, const FloatRect& visibleRect)
{
    m_textIndicatorPlacement = nullptr;
    if (!mappedTextIndicator)
        return;

    // The text indicator layer starts on a device pixel of the container, and its TileController paints only the tiles in its coverage.
    auto& textBoundingRect { mappedTextIndicator->textBoundingRect };
    FloatRect paintedRect { intersection(textBoundingRect, mappedTextIndicator->clipRect) };
    if (paintedRect.isEmpty())
        return;

    double left { std::floor(paintedRect.x() * scale) };
    double top { std::floor(paintedRect.y() * scale) };
    IntSize surfaceSize { clampTo<int>(std::ceil(paintedRect.maxX() * scale) - left), clampTo<int>(std::ceil(paintedRect.maxY() * scale) - top) };
    if (surfaceSize.isEmpty())
        return;

    FloatPoint layerOrigin { narrowPrecisionToFloat(left / scale), narrowPrecisionToFloat(top / scale) };
    FloatSize layerSize { surfaceSize };
    layerSize.scale(narrowPrecisionToFloat(1 / scale));
    FindOverlayTextIndicatorKey key {
        mappedTextIndicator->rootFrameID,
        WTF::move(mappedTextIndicator->contentImage),
        WTF::move(mappedTextIndicator->textRects),
        textBoundingRect.size(),
        { toFloatPoint(paintedRect.location() - textBoundingRect.location()), paintedRect.size() },
        textBoundingRect.location() - layerOrigin,
        surfaceSize,
        scale,
    };
    m_textIndicatorPlacement = makeUnique<FindOverlayTextIndicatorPlacement>(FindOverlayTextIndicatorPlacement { mappedTextIndicator->clipRect, { layerOrigin, layerSize }, WTF::move(key), paintedRect.intersects(visibleRect) });
}

// The text indicator draws above the find holes, so the clip layer stays the last sublayer.
void RemoteLayerTreeFindOverlay::updateTextIndicatorLayer()
{
    if (!m_textIndicatorPlacement || !m_containerLayer) {
        removeTextIndicatorLayer();
        return;
    }

    // Until the new paint shows, a change of scale or of subpixel position keeps the old tiles, and any other change shows the find hole.
    auto& placement { *m_textIndicatorPlacement };
    auto& layerKey { m_textIndicatorLayerKey };
    if (layerKey && (layerKey->rootFrameID != placement.key.rootFrameID || layerKey->contentImage != placement.key.contentImage || layerKey->textRects != placement.key.textRects || layerKey->size != placement.key.size || layerKey->paintedRect != placement.key.paintedRect))
        removeTextIndicatorLayer();

    if (!m_textIndicatorLayer) {
        Ref clipLayer { GraphicsLayer::create(nullptr, *this, GraphicsLayer::Type::Normal) };
        clipLayer->setName("Find overlay text indicator clip"_s);
        clipLayer->setAnchorPoint({ });
        clipLayer->setMasksToBounds(true);
        Ref textIndicatorLayer { GraphicsLayer::create(nullptr, *this, GraphicsLayer::Type::TiledBacking) };
        textIndicatorLayer->setName("Find overlay text indicator"_s);
        textIndicatorLayer->setAnchorPoint({ });
        textIndicatorLayer->setDrawsContent(true);
        textIndicatorLayer->setAllowsBackingStoreDetaching(false);
        CheckedPtr tiledBacking { textIndicatorLayer->tiledBacking() };
        tiledBacking->setClient(protect(tiledBackingClient()).ptr());
        tiledBacking->setPaintsTilesOffMainThread(true);
        textIndicatorLayer->setIsInWindow(isInWindow());
        clipLayer->addChild(textIndicatorLayer.copyRef());
        m_textIndicatorClipLayer = WTF::move(clipLayer);
        m_textIndicatorLayer = WTF::move(textIndicatorLayer);
    }

    Ref clipLayer { *m_textIndicatorClipLayer };
    Ref textIndicatorLayer { *m_textIndicatorLayer };
    RetainPtr textIndicatorSuperlayer { protect(m_drawingArea)->findOverlayTextIndicatorSuperlayer(m_ownerType, m_containerLayer) };
    RetainPtr clipPlatformLayer { clipLayer->platformLayer() };
    if ([[textIndicatorSuperlayer sublayers] lastObject] != clipPlatformLayer)
        [textIndicatorSuperlayer addSublayer:clipPlatformLayer];
    clipLayer->setPosition(placement.clipRect.location());
    clipLayer->setSize(placement.clipRect.size());
    textIndicatorLayer->setPosition(placement.layerFrame.location() - toFloatSize(placement.clipRect.location()));
    textIndicatorLayer->setSize(placement.layerFrame.size());

    if (layerKey && *layerKey == placement.key)
        return;
    layerKey = makeUnique<FindOverlayTextIndicatorKey>(placement.key);
    textIndicatorLayer->setNeedsDisplay();
}

bool RemoteLayerTreeFindOverlay::textIndicatorIsPainted() const
{
    if (!m_textIndicatorPlacement)
        return true;
    RefPtr textIndicatorLayer { m_textIndicatorLayer };
    return textIndicatorLayer && m_textIndicatorLayerKey && *m_textIndicatorLayerKey == m_textIndicatorPlacement->key && !protect(textIndicatorLayer->tiledBacking())->hasVisibleTilesWaitingForPaint();
}

// A paint still in flight when the text indicator layer is removed is counted as painted.
void RemoteLayerTreeFindOverlay::removeTextIndicatorLayer()
{
    m_textIndicatorLayerKey = nullptr;
    RefPtr textIndicatorLayer { m_textIndicatorLayer };
    if (!textIndicatorLayer)
        return;

    auto tileStatistics { protect(textIndicatorLayer->tiledBacking())->tilePaintingStatisticsForTesting() };
    m_statistics.textIndicatorPaintCount += tileStatistics.paintCount + tileStatistics.paintsInFlight;
    protect(textIndicatorLayer->tiledBacking())->setClient(nullptr);
    [protect(m_textIndicatorClipLayer)->platformLayer() removeFromSuperlayer];
    GraphicsLayer::unparentAndClear(m_textIndicatorLayer);
    m_textIndicatorClipLayer = nullptr;
}

void RemoteLayerTreeFindOverlay::removeTextIndicator()
{
    m_textIndicators.clear();
    m_textIndicatorPlacement = nullptr;
    removeTextIndicatorLayer();
}

void RemoteLayerTreeFindOverlay::clearTextIndicators()
{
    removeTextIndicator();
    callFadeInHandlerIfVisibleTilesArePainted();
}

void RemoteLayerTreeFindOverlay::removeTiles()
{
    if (m_tiles)
        destroyTiledLayer(*m_tiles);
    m_tiles = nullptr;
    m_lastUpdateInputs = nullptr;
}

void RemoteLayerTreeFindOverlay::updateDimmingLayers()
{
    if (!m_containerLayer)
        return;

    FloatRect bounds { [m_containerLayer bounds] };
    FloatRect coveredRect { intersection(tiledLayerCoveredRect(), bounds) };
    Vector<FloatRect, 4> dimmingRects { coveredRect.isEmpty() ? Vector<FloatRect, 4> { bounds } : rectsAround(bounds, coveredRect) };

    while (m_dimmingLayers.size() > dimmingRects.size())
        [m_dimmingLayers.takeLast() removeFromSuperlayer];
    while (m_dimmingLayers.size() < dimmingRects.size()) {
        RetainPtr layer { adoptNS([[CALayer alloc] init]) };
        configureLayer(layer, @"Find overlay dimming");
        [layer setBackgroundColor:cachedCGColor(findOverlayBackgroundColor).get()];
        [m_containerLayer insertSublayer:layer atIndex:0];
        m_dimmingLayers.append(WTF::move(layer));
    }
    for (size_t i = 0; i < dimmingRects.size(); ++i) {
        if (!CGRectEqualToRect([m_dimmingLayers[i] frame], dimmingRects[i]))
            [m_dimmingLayers[i] setFrame:dimmingRects[i]];
    }
}

} // namespace WebKit

