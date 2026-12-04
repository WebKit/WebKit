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

#if PLATFORM(MAC)

#import "FindOverlayPainter.h"
#import "RemoteLayerTreeDrawingAreaProxyMac.h"
#import "RemoteLayerTreeHost.h"
#import "RemoteLayerTreeNode.h"
#import "RemoteLayerTreeTransaction.h"
#import "RemoteScrollingCoordinatorProxy.h"
#import "WebFrameProxy.h"
#import "WebPageProxy.h"
#import "WebProcessProxy.h"
#import <IOSurface/IOSurfaceRef.h>
#import <QuartzCore/QuartzCore.h>
#import <WebCore/AffineTransform.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/GraphicsLayerCA.h>
#import <WebCore/IOSurface.h>
#import <WebCore/ImageBufferBackend.h>
#import <WebCore/IntPointHash.h>
#import <WebCore/LayoutRect.h>
#import <WebCore/PageOverlay.h>
#import <WebCore/PathUtilities.h>
#import <WebCore/TileController.h>
#import <WebCore/WebActionDisablingCALayerDelegate.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/CompletionHandler.h>
#import <wtf/MathExtras.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/PageBlock.h>
#import <wtf/RunLoop.h>
#import <wtf/Scope.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/WorkQueue.h>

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
// A paint unit is one tile of the web process's find overlay layer, or the whole layer when untiled.
static constexpr double paintUnitSize { WebCore::kDefaultTileSize };
static constexpr double tileSizeInDevicePixels { 512 };
// The web process sets the container size, so bound the tile grid well within the int tile indices.
static constexpr double maximumTileCountPerAxis { 1 << 24 };
// Each raster job needs a new IOSurface and a CPU bitmap context.
static constexpr unsigned maximumRasterJobsInFlight { 2 };
// A root plane covers only one frame, so its tiles are half as tall as main plane tiles.
static constexpr double rootPlaneTileHeightInDevicePixels { 256 };
static constexpr double rootPlaneMargin { 16384 };
static constexpr double rootPlaneExtent { 1 << 20 };
static constexpr Seconds rootMotionInterval { 300_ms };
// The longest a finished raster waits before it shows.
static constexpr Seconds rasterResultsDelay { 16_ms };

static bool hasFiniteCoordinates(const FloatRect& rect)
{
    return std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height());
}

static float distanceSquared(const FloatRect& rect, const FloatRect& visibleRect)
{
    float horizontalDistance { std::max({ visibleRect.x() - rect.maxX(), rect.x() - visibleRect.maxX(), 0.f }) };
    float verticalDistance { std::max({ visibleRect.y() - rect.maxY(), rect.y() - visibleRect.maxY(), 0.f }) };
    return horizontalDistance * horizontalDistance + verticalDistance * verticalDistance;
}

static bool hasMatchRects(const WebFrameProxy& frame)
{
    auto& findOverlayData { frame.findOverlayData() };
    return findOverlayData && !findOverlayData->matchRects.isEmpty();
}

// An absolute tolerance because areEssentiallyEqual() is relative and so never treats a value near 0 as 0.
static bool areNearlyEqual(FloatPoint a, FloatPoint b)
{
    constexpr float tolerance { 1.f / 1024 };
    return std::abs(a.x() - b.x()) <= tolerance && std::abs(a.y() - b.y()) <= tolerance;
}

static std::optional<FloatPoint> originIfOnlyTranslated(CALayer *layer, CALayer *containerLayer)
{
    CGPoint origin { [containerLayer convertPoint:CGPointZero fromLayer:layer] };
    CGPoint xUnit { [containerLayer convertPoint:CGPointMake(1, 0) fromLayer:layer] };
    CGPoint yUnit { [containerLayer convertPoint:CGPointMake(0, 1) fromLayer:layer] };
    if (!areNearlyEqual(FloatPoint(xUnit.x - origin.x, xUnit.y - origin.y), { 1, 0 }) || !areNearlyEqual(FloatPoint(yUnit.x - origin.x, yUnit.y - origin.y), { 0, 1 }))
        return std::nullopt;
    return FloatPoint { origin };
}

static bool isDescendantOrSelf(CALayer *layer, CALayer *ancestor)
{
    for (; layer; layer = [layer superlayer]) {
        if (layer == ancestor)
            return true;
    }
    return false;
}

static size_t allocationBytes(const IntSize& sizeInDevicePixels)
{
    size_t bytesPerRow { IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, static_cast<size_t>(sizeInDevicePixels.width()) * 4) };
    return roundUpToMultipleOf(pageSize(), IOSurfaceAlignProperty(kIOSurfaceAllocSize, static_cast<size_t>(sizeInDevicePixels.height()) * bytesPerRow));
}

static Ref<ConcurrentWorkQueue> rasterQueue()
{
    static NeverDestroyed<Ref<ConcurrentWorkQueue>> queue { ConcurrentWorkQueue::create("com.apple.WebKit.FindOverlayRaster"_s, WorkQueue::QOS::UserInteractive) };
    return queue.get();
}

// Released on the raster queue because releasing an IOSurface calls into the kernel.
struct FindOverlaySurface {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlaySurface);

    explicit FindOverlaySurface(std::unique_ptr<WebCore::IOSurface>&& surface)
        : ioSurface(WTF::move(surface))
    {
    }

    ~FindOverlaySurface()
    {
        if (!isMainRunLoop())
            return;
        // Core Animation holds a layer's old contents until the Core Animation commit ends.
        RunLoop::mainSingleton().dispatch([ioSurface = WTF::move(ioSurface)] mutable {
            rasterQueue()->dispatch([ioSurface = WTF::move(ioSurface)] { });
        });
    }

    id layerContents() const { return ioSurface->asLayerContents(); }
    size_t totalBytes() const { return ioSurface->totalBytes(); }
    IntSize size() const { return ioSurface->size(); }

    std::unique_ptr<WebCore::IOSurface> ioSurface;
};

// Paints with the CPU because an accelerated context would keep a GPU renderer and its caches in the UI process.
static std::unique_ptr<FindOverlaySurface> paintSurface(const IntSize& size, NOESCAPE const Function<void(GraphicsContext&)>& paint)
{
    ASSERT(!isMainRunLoop());
    auto surface { WebCore::IOSurface::create(nullptr, size, ColorSpace::SRGB(), WebCore::IOSurface::Name::LayerBacking, WebCore::IOSurface::Format::BGRA) };
    if (!surface)
        return nullptr;

    {
        auto lockAndContext { surface->createBitmapPlatformContext() };
        if (!lockAndContext)
            return nullptr;

        RetainPtr platformContext { lockAndContext->context };
        CGContextClearRect(platformContext.get(), CGRectMake(0, 0, size.width(), size.height()));
        GraphicsContextCG context { platformContext.get() };
        context.setCTM(AffineTransform { 1, 0, 0, -1, 0, static_cast<double>(size.height()) });
        paint(context);
    }
    return makeUnique<FindOverlaySurface>(WTF::move(surface));
}

static void configureLayer(CALayer *layer, NSString *name)
{
    [layer setName:name];
    [layer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [layer setAnchorPoint:CGPointZero];
}

static std::optional<AffineTransform> affineTransformToContainer(CALayer *layer, CALayer *rootContentsLayer, CALayer *containerLayer)
{
    for (CALayer *ancestor = layer; ancestor != rootContentsLayer; ancestor = [ancestor superlayer]) {
        if (!ancestor || !CATransform3DIsAffine([ancestor transform]) || !CATransform3DIsAffine([[ancestor superlayer] sublayerTransform]))
            return std::nullopt;
    }

    CGPoint origin { [containerLayer convertPoint:CGPointZero fromLayer:layer] };
    CGPoint xUnit { [containerLayer convertPoint:CGPointMake(1, 0) fromLayer:layer] };
    CGPoint yUnit { [containerLayer convertPoint:CGPointMake(0, 1) fromLayer:layer] };
    AffineTransform transform { xUnit.x - origin.x, xUnit.y - origin.y, yUnit.x - origin.x, yUnit.y - origin.y, origin.x, origin.y };
    if (!transform.inverse())
        return std::nullopt;
    return transform;
}

// Similar to -[CALayer convertRect:fromLayer:], map a translated rect in double precision.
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

struct FindOverlayTileAxis {
    enum class Level : bool { Tile, Unit };

    double length { 0 };
    double unitLength { 1 };
    double tileLength { 1 };

    bool operator==(const FindOverlayTileAxis&) const = default;

    // Rounding error at an exact tile or unit edge must not add a tile or a unit.
    static constexpr double edgeTolerance { 1e-6 };

    static unsigned count(double length, double pieceLength)
    {
        return length > 0 ? std::max(1u, static_cast<unsigned>(std::ceil(length / pieceLength - edgeTolerance))) : 0;
    }
    unsigned tilesPerUnit() const { return count(unitLength, tileLength); }
    unsigned unitCount() const { return count(length, unitLength); }
    double unitStart(unsigned unit) const { return unit * unitLength; }
    double unitEnd(unsigned unit) const { return std::min((unit + 1) * unitLength, length); }
    unsigned tileCountInUnit(unsigned unit) const { return count(unitEnd(unit) - unitStart(unit), tileLength); }
    unsigned tileCount() const
    {
        unsigned units { unitCount() };
        return units ? (units - 1) * tilesPerUnit() + tileCountInUnit(units - 1) : 0;
    }
    unsigned unitForTile(unsigned tile) const { return tile / tilesPerUnit(); }
    double tileStart(unsigned tile) const { return unitStart(unitForTile(tile)) + (tile % tilesPerUnit()) * tileLength; }
    double tileEnd(unsigned tile) const { return std::min(tileStart(tile) + tileLength, unitEnd(unitForTile(tile))); }

    unsigned unitAt(double coordinate) const
    {
        return std::min(static_cast<unsigned>(std::max(0., std::floor(coordinate / unitLength))), unitCount() - 1);
    }

    unsigned tileAt(double coordinate) const
    {
        unsigned unit { unitAt(coordinate) };
        auto tileInUnit { static_cast<unsigned>(std::max(0., std::floor((coordinate - unitStart(unit)) / tileLength))) };
        return unit * tilesPerUnit() + std::min(tileInUnit, tileCountInUnit(unit) - 1);
    }

    std::pair<int, int> indicesMeeting(double start, double end, Level level) const
    {
        start = std::max(start, 0.);
        end = std::min(end, length);
        if (start >= end || !unitCount())
            return { 0, 0 };
        double last { end - edgeTolerance * tileLength };
        if (level == Level::Unit)
            return { static_cast<int>(unitAt(start)), static_cast<int>(unitAt(last)) + 1 };
        return { static_cast<int>(tileAt(start)), static_cast<int>(tileAt(last)) + 1 };
    }
};

struct FindOverlayTileGrid {
    FindOverlayTileAxis x;
    FindOverlayTileAxis y;
    double scale { 0 };
    double pageScale { 0 };
    bool isTiled { false };

    bool operator==(const FindOverlayTileGrid&) const = default;

    // Rounding each edge separately keeps the shared edges of neighboring tiles equal.
    static FloatRect rect(double left, double top, double right, double bottom)
    {
        FloatPoint origin { narrowPrecisionToFloat(left), narrowPrecisionToFloat(top) };
        return { origin, FloatSize { narrowPrecisionToFloat(right) - origin.x(), narrowPrecisionToFloat(bottom) - origin.y() } };
    }

    // Ignores the container size because a size change only changes the tiles at the container's edges.
    bool hasSameTiling(const FindOverlayTileGrid& other) const
    {
        return scale == other.scale && pageScale == other.pageScale && isTiled == other.isTiled;
    }

    FloatRect tileRect(const IntPoint& tile) const
    {
        return rect(x.tileStart(tile.x()), y.tileStart(tile.y()), x.tileEnd(tile.x()), y.tileEnd(tile.y()));
    }

    IntPoint unitForTile(const IntPoint& tile) const { return { static_cast<int>(x.unitForTile(tile.x())), static_cast<int>(y.unitForTile(tile.y())) }; }

    FloatRect unitRect(const IntPoint& unit) const
    {
        return rect(x.unitStart(unit.x()), y.unitStart(unit.y()), x.unitEnd(unit.x()), y.unitEnd(unit.y()));
    }

    // Rounding error must not add a device pixel to a tile surface.
    static constexpr double surfaceSizeTolerance { 1e-3 };

    IntSize tileSurfaceSize(const IntPoint& tile) const
    {
        auto size { tileRect(tile).size() };
        return { static_cast<int>(std::ceil(size.width() * scale - surfaceSizeTolerance)), static_cast<int>(std::ceil(size.height() * scale - surfaceSizeTolerance)) };
    }

    IntRect indicesMeeting(const FloatRect& rect, FindOverlayTileAxis::Level level) const
    {
        auto [left, right] { x.indicesMeeting(rect.x(), rect.maxX(), level) };
        auto [top, bottom] { y.indicesMeeting(rect.y(), rect.maxY(), level) };
        if (left >= right || top >= bottom)
            return { };
        return { left, top, right - left, bottom - top };
    }
    IntRect tilesMeeting(const FloatRect& rect) const { return indicesMeeting(rect, FindOverlayTileAxis::Level::Tile); }
    IntRect unitsMeeting(const FloatRect& rect) const { return indicesMeeting(rect, FindOverlayTileAxis::Level::Unit); }

    FloatRect rectOfTiles(const IntRect& tiles) const
    {
        if (tiles.isEmpty())
            return { };
        return unionRect(tileRect(tiles.minXMinYCorner()), tileRect(tiles.maxXMaxYCorner() - IntSize { 1, 1 }));
    }

    IntRect tilesOfUnit(const IntPoint& unit) const
    {
        auto tiles { [](const FindOverlayTileAxis& axis, int unit) {
            int first { unit * static_cast<int>(axis.tilesPerUnit()) };
            return std::pair { first, first + static_cast<int>(axis.tileCountInUnit(unit)) };
        } };
        auto [left, right] { tiles(x, unit.x()) };
        auto [top, bottom] { tiles(y, unit.y()) };
        return { left, top, right - left, bottom - top };
    }

    IntRect unitsOfTiles(const IntRect& tiles) const
    {
        if (tiles.isEmpty())
            return { };
        IntPoint first { unitForTile(tiles.minXMinYCorner()) };
        IntPoint last { unitForTile(tiles.maxXMaxYCorner() - IntSize { 1, 1 }) };
        return { first, IntSize { last - first } + IntSize { 1, 1 } };
    }
};

// Bound the tile count by the view size because the main frame's process sets the layer bounds and transforms.
static bool tilesAreBoundedByView(const FindOverlayTileGrid& grid, const FloatSize& containerSize, const FloatSize& visibleSize, const IntSize& viewSize)
{
    double tileLength { tileSizeInDevicePixels / grid.scale };
    double deviceScale { grid.scale / grid.pageScale };
    auto maximumVisibleTileCount { [deviceScale](int viewLength) {
        return 2 * (std::ceil(viewLength * deviceScale / tileSizeInDevicePixels) + std::ceil(viewLength / paintUnitSize) + 2);
    } };
    return std::max(containerSize.width(), containerSize.height()) / tileLength <= maximumTileCountPerAxis
        && visibleSize.width() / tileLength <= maximumVisibleTileCount(viewSize.width())
        && visibleSize.height() / tileLength <= maximumVisibleTileCount(viewSize.height());
}

static FindOverlayTileGrid makeTileGrid(const FloatSize& containerSize, double deviceScale, double pageScale)
{
    double scale { deviceScale * pageScale };
    bool isTiled { GraphicsLayerCA::sizeRequiresTiledLayer(containerSize, narrowPrecisionToFloat(pageScale)) };
    double tileLength { tileSizeInDevicePixels / scale };
    auto axis { [isTiled, pageScale, tileLength](double length) {
        return FindOverlayTileAxis { length, isTiled ? paintUnitSize / pageScale : std::max(length, tileLength), tileLength };
    } };
    return { axis(containerSize.width()), axis(containerSize.height()), scale, pageScale, isTiled };
}

static FloatRect rootPlaneGridRect(double pageScale)
{
    double unitLength { paintUnitSize / pageScale };
    float margin { narrowPrecisionToFloat(std::ceil(rootPlaneMargin / unitLength) * unitLength) };
    float length { margin + narrowPrecisionToFloat(rootPlaneExtent) };
    return { -margin, -margin, length, length };
}

static FindOverlayTileGrid makeRootPlaneGrid(double scale, double pageScale)
{
    double unitLength { paintUnitSize / pageScale };
    double length { std::ceil(rootPlaneMargin / unitLength) * unitLength + rootPlaneExtent };
    return { { length, unitLength, tileSizeInDevicePixels / scale }, { length, unitLength, rootPlaneTileHeightInDevicePixels / scale }, scale, pageScale, true };
}

static double snapToDevicePixels(double value, double scale)
{
    return std::round(value * scale) / scale;
}

static FloatPoint snapToDevicePixels(const FloatPoint& point, double scale)
{
    return { narrowPrecisionToFloat(snapToDevicePixels(point.x(), scale)), narrowPrecisionToFloat(snapToDevicePixels(point.y(), scale)) };
}

static FloatRect snapToDevicePixels(const FloatRect& rect, double scale)
{
    return FindOverlayTileGrid::rect(snapToDevicePixels(rect.x(), scale), snapToDevicePixels(rect.y(), scale), snapToDevicePixels(rect.maxX(), scale), snapToDevicePixels(rect.maxY(), scale));
}

struct FindOverlayTileKey {
    double scale { 0 };
    FloatRect unitRect;
    FloatRect tileRect;
    bool drawsEachRect { false };
    Vector<FloatRect> matchRects;
    Vector<FloatRect> clearRects;

    bool operator==(const FindOverlayTileKey&) const = default;
};

struct FindOverlayTile {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlayTile);

    RetainPtr<CALayer> layer;
    std::optional<FindOverlayTileKey> wantedKey;
    std::optional<FindOverlayTileKey> paintedKey;
    std::unique_ptr<FindOverlaySurface> surface;
    std::optional<FindOverlayTileKey> rasterKey;
    std::optional<FindOverlayTileKey> readyKey;
    std::unique_ptr<FindOverlaySurface> readySurface;
    float distanceToVisibleRect { 0 };
    bool isInCoverage { false };
    bool isVisible { false };
};

// Rounds root plane holes as the main plane does so that a hole does not change when its root gets or loses a root plane.
struct FindOverlayRootRectRounding {
    FloatSize originFraction;
    FloatSize snappingOffset;

    bool operator==(const FindOverlayRootRectRounding&) const = default;

    static FindOverlayRootRectRounding forOrigin(const FloatPoint& origin, const FloatPoint& snappedOrigin)
    {
        FloatPoint integralOrigin { std::floor(origin.x()), std::floor(origin.y()) };
        return { origin - integralOrigin, snappedOrigin - integralOrigin };
    }

    FloatRect holeRect(const FloatRect& matchRect) const
    {
        FloatRect rect { enclosingIntRect(FloatRect { matchRect.location() + originFraction, matchRect.size() }) };
        rect.move(-snappingOffset);
        return rect;
    }
};

struct FindOverlayRootPlaneClip {
    FrameIdentifier frameID;
    FloatRect clipRect;

    bool operator==(const FindOverlayRootPlaneClip&) const = default;
};

struct FindOverlayTileArea {
    IntRect coverage;
    IntRect visibleTiles;
    FloatRect visibleRect;
    Vector<FloatRect> clearRects;

    bool operator==(const FindOverlayTileArea&) const = default;
};

struct FindOverlayTilePlane {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlayTilePlane);

    FindOverlayTilePlaneIdentifier identifier;
    FindOverlayTileGrid grid;
    HashMap<IntPoint, UniqueRef<FindOverlayTile>> tiles;
    HashMap<IntPoint, Vector<FloatRect>> unitMatchRects;
    IntRect coverage;
    Vector<FloatRect> holeRects;
    bool isAttached { false };
    Vector<FindOverlayRootPlaneClip> rootPlaneClips;
    std::optional<FindOverlayRootPlaneClip> root;
    RetainPtr<CALayer> clipLayer;
    FloatSize tileOriginInRoot;
    FloatPoint tileOriginInContainer;
    FindOverlayRootRectRounding rootRectRounding;
    FindOverlayDataGeneration rootGeneration;
    std::optional<FindOverlayTileArea> area;
    uint64_t usedBytes { 0 };
};

struct FindOverlayRootSnapshot {
    FrameIdentifier frameID;
    FindOverlayDataGeneration generation;
    bool isMainFrameRoot { false };
    std::optional<AffineTransform> transformToContainer;
    std::optional<FloatSize> originCorrection;
    std::optional<FloatRect> clipRect;
    // Unlike clipRect, not intersected with the visible rect so that a main frame scroll does not change layerClipRect.
    std::optional<FloatRect> layerClipRect;
    Vector<FloatRect> rectsMappedUnderLock;

    bool operator==(const FindOverlayRootSnapshot&) const = default;
};

struct FindOverlayRootPlaneTarget {
    FrameIdentifier frameID;
    FloatRect clipRect;
    FloatPoint origin;
    FindOverlayRootRectRounding rounding;
};

struct FindOverlayUpdateInputs {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(FindOverlayUpdateInputs);

    Vector<FindOverlayRootSnapshot> roots;
    FloatRect containerBounds;
    FloatRect visibleRect;
    double deviceScale { 1 };
    double pageScale { 1 };
    FindOverlayTileGrid grid;
    IntRect visibleTiles;
    IntRect coverage;
    bool keepsRectsNearVisibleRect { false };
    Vector<FindOverlayRootPlaneTarget> rootPlaneTargets;
};

struct FindOverlayRasterJob {
    FindOverlayRasterGeneration generation;
    FindOverlayTilePlaneIdentifier planeIdentifier;
    IntPoint tileIndex;
    FindOverlayTileKey key;
    Vector<FloatRect> unitMatchRects;
    IntSize size;
    bool isRootPlane { false };
};

struct FindOverlayRasterResult {
    FindOverlayRasterGeneration generation;
    FindOverlayTilePlaneIdentifier planeIdentifier;
    IntPoint tileIndex;
    FindOverlayTileKey key;
    std::unique_ptr<FindOverlaySurface> surface;
    bool isRootPlane { false };
};

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlaySurface);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlayTile);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlayTilePlane);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FindOverlayUpdateInputs);

static std::unique_ptr<FindOverlaySurface> paintTile(const FindOverlayRasterJob& job)
{
    ASSERT(!isMainRunLoop());
    return paintSurface(job.size, [&](GraphicsContext& context) {
        context.scale(narrowPrecisionToFloat(job.key.scale));
        context.translate(-job.key.tileRect.x(), -job.key.tileRect.y());
        paintFindOverlay(context, enclosingIntRect(job.key.unitRect), job.unitMatchRects);
        for (auto& rect : borrow(job.key.clearRects))
            context.clearRect(rect);
    });
}

static bool hasSameTilesAndHoles(const FindOverlayUpdateInputs& previous, const FindOverlayUpdateInputs& inputs)
{
    return previous.roots == inputs.roots
        && previous.containerBounds == inputs.containerBounds
        && previous.grid == inputs.grid
        && previous.visibleTiles == inputs.visibleTiles
        && previous.coverage == inputs.coverage
        && (!previous.keepsRectsNearVisibleRect || previous.visibleRect == inputs.visibleRect)
        && std::ranges::equal(previous.rootPlaneTargets, inputs.rootPlaneTargets, [](auto& previousTarget, auto& target) {
            return previousTarget.frameID == target.frameID && previousTarget.clipRect == target.clipRect;
        });
}

static std::optional<FloatPoint> rootOriginIfOnlyTranslated(const FindOverlayRootSnapshot& root)
{
    if (root.isMainFrameRoot || !root.transformToContainer)
        return std::nullopt;
    auto& transform { *root.transformToContainer };
    if (!areNearlyEqual(FloatPoint(transform.a(), transform.b()), { 1, 0 }) || !areNearlyEqual(FloatPoint(transform.c(), transform.d()), { 0, 1 }))
        return std::nullopt;
    FloatPoint origin { narrowPrecisionToFloat(transform.e()), narrowPrecisionToFloat(transform.f()) };
    if (root.originCorrection)
        origin.move(*root.originCorrection);
    return origin;
}

// A root plane would dim over the holes of a descendant root.
static bool containsOtherRoot(FrameIdentifier rootFrameID, const Vector<FindOverlayRootSnapshot>& roots)
{
    for (auto& root : borrow(roots)) {
        RefPtr frame { WebFrameProxy::webFrame(root.frameID) };
        for (RefPtr ancestor = frame ? frame->parentFrame() : nullptr; ancestor; ancestor = ancestor->parentFrame()) {
            if (ancestor->rootFrame()->frameID() == rootFrameID)
                return true;
        }
    }
    return false;
}

// A root plane would dim over the holes or the root plane of another root with an intersecting clip.
static bool meetsOtherRoot(const FindOverlayRootSnapshot& root, const Vector<FindOverlayRootSnapshot>& roots)
{
    return root.layerClipRect && roots.containsIf([&](auto& otherRoot) {
        return otherRoot.frameID != root.frameID && otherRoot.layerClipRect && otherRoot.layerClipRect->intersects(*root.layerClipRect);
    });
}

RemoteLayerTreeFindOverlay::RemoteLayerTreeFindOverlay(RemoteLayerTreeDrawingAreaProxyMac& drawingArea)
    : m_drawingArea(drawingArea)
    , m_rootMotionTimer(RunLoop::mainSingleton(), "RemoteLayerTreeFindOverlay::RootMotionTimer"_s, this, &RemoteLayerTreeFindOverlay::setNeedsUpdate)
    , m_rasterResultsTimer(RunLoop::mainSingleton(), "RemoteLayerTreeFindOverlay::RasterResultsTimer"_s, this, &RemoteLayerTreeFindOverlay::setNeedsRasterResultsUpdate)
{
}

// Leave the container in the layer tree so that the old layer tree keeps showing the overlay during a process swap.
RemoteLayerTreeFindOverlay::~RemoteLayerTreeFindOverlay()
{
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

void RemoteLayerTreeFindOverlay::ensureContainerLayer()
{
    if (m_containerLayer)
        return;

    m_containerLayer = adoptNS([[WKFindOverlayLayer alloc] init]);
    configureLayer(m_containerLayer.get(), @"Find overlay");
    [m_containerLayer setOpacity:0];

    // The container fades in from transparent, so the dim and tile layers can stay empty until the dim surface is painted.
    m_isPaintingDimSurface = true;
    rasterQueue()->dispatch([weakThis = WeakPtr { *this }] mutable {
        auto surface { paintSurface({ 1, 1 }, [](GraphicsContext& context) {
            paintFindOverlay(context, { 0, 0, 1, 1 }, { });
        }) };
        RunLoop::mainSingleton().dispatch([weakThis = WTF::move(weakThis), surface = WTF::move(surface)] mutable {
            if (CheckedPtr checkedThis = weakThis)
                checkedThis->didPaintDimSurface(WTF::move(surface));
        });
    });
}

void RemoteLayerTreeFindOverlay::didPaintDimSurface(std::unique_ptr<FindOverlaySurface>&& surface)
{
    m_isPaintingDimSurface = false;
    m_dimSurface = WTF::move(surface);
    if (m_dimSurface) {
        for (auto& layer : borrow(m_dimLayers))
            setLayerContents(layer.get(), m_dimSurface->layerContents());
        Vector<FindOverlayTilePlane*> allPlanes { m_mainPlane.get(), m_incomingMainPlane.get() };
        for (auto& plane : borrow(m_rootPlanes))
            allPlanes.append(plane.get());
        for (auto& plane : borrow(m_incomingRootPlanes))
            allPlanes.append(plane.get());
        for (auto* plane : borrow(allPlanes)) {
            if (!plane)
                continue;
            for (auto& tile : plane->tiles.values()) {
                if (tile->layer && !tile->surface)
                    setLayerContents(tile->layer.get(), m_dimSurface->layerContents());
            }
        }
    }
    callStatisticsCompletionHandlersIfIdle();
}

bool RemoteLayerTreeFindOverlay::containerLayerIsInUse() const
{
    return m_isShown || [m_containerLayer animationForKey:fadeAnimationKey];
}

// Hit testing on the scrolling thread ignores the find overlay's layers because those layers have no RemoteLayerTreeNode.
void RemoteLayerTreeFindOverlay::attachContainerLayer(CALayer *rootContentsLayer)
{
    // Insert the container below the main frame's document overlays so that those overlays are not dimmed.
    RetainPtr<CALayer> documentOverlayRootLayer;
    if (m_documentOverlayRootLayerID) {
        documentOverlayRootLayer = m_drawingArea->remoteLayerTreeHost().layerForID(m_documentOverlayRootLayerID.asOptional());
        if ([documentOverlayRootLayer superlayer] != rootContentsLayer)
            documentOverlayRootLayer = nullptr;
    }

    RetainPtr sublayers { [rootContentsLayer sublayers] };
    if (documentOverlayRootLayer) {
        NSUInteger index { [sublayers indexOfObject:documentOverlayRootLayer.get()] };
        if (!index || [sublayers objectAtIndex:index - 1] != m_containerLayer.get())
            [rootContentsLayer insertSublayer:m_containerLayer.get() below:documentOverlayRootLayer.get()];
    } else if ([sublayers lastObject] != m_containerLayer.get())
        [rootContentsLayer addSublayer:m_containerLayer.get()];

    CGRect frame { [rootContentsLayer bounds] };
    if (!CGRectEqualToRect([m_containerLayer frame], frame))
        [m_containerLayer setFrame:frame];
}

void RemoteLayerTreeFindOverlay::setRootContentsLayerID(std::optional<PlatformLayerIdentifier> layerID, std::optional<PlatformLayerIdentifier> documentOverlayRootLayerID)
{
    if (!layerID)
        return;

    // A fade out must not dim a new main frame document.
    bool rootContentsLayerChanged { m_rootContentsLayerID && *m_rootContentsLayerID != *layerID };
    m_rootContentsLayerID = *layerID;
    m_documentOverlayRootLayerID = documentOverlayRootLayerID;
    if (rootContentsLayerChanged && !m_isShown && [m_containerLayer animationForKey:fadeAnimationKey]) {
        [m_containerLayer removeAnimationForKey:fadeAnimationKey];
        fadeOutDidFinish();
    }
    if (std::exchange(m_hasPendingShow, false)) {
        show();
        return;
    }
    if (!m_containerLayer || !containerLayerIsInUse())
        return;

    if (RetainPtr rootContentsLayer = this->rootContentsLayer())
        attachContainerLayer(rootContentsLayer.get());
}

void RemoteLayerTreeFindOverlay::reset()
{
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
    [m_containerLayer removeFromSuperlayer];
    removeTiles();
}

void RemoteLayerTreeFindOverlay::matchRectsDidChange(FrameIdentifier rootFrameID)
{
    if (!m_isShown)
        m_rootsThatSentMatchRectsSinceHide.add(rootFrameID);
}

void RemoteLayerTreeFindOverlay::show()
{
    if (m_isShown)
        return;

    // After a navigation to another process, the find reply can come before the first layer tree commit.
    if (!m_rootContentsLayerID) {
        m_hasPendingShow = true;
        return;
    }

    m_isShown = true;
    ensureContainerLayer();
    if (RetainPtr rootContentsLayer = this->rootContentsLayer())
        attachContainerLayer(rootContentsLayer.get());
    animateOpacity(1);
    setNeedsUpdate();
}

void RemoteLayerTreeFindOverlay::hide()
{
    m_hasPendingShow = false;
    m_rootsThatSentMatchRectsSinceHide.clear();
    if (!m_isShown)
        return;

    m_isShown = false;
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
        if (!hasMatchRects(*frame) || frame->process().coreProcessIdentifier() != processIdentifier)
            continue;
        frame->clearFindOverlayMatchRects();
        didClearMatchRects = true;
    }
    if (didClearMatchRects)
        setNeedsUpdate();
}

// Start each fade where the timing function gives the current opacity so that the opacity does not jump.
void RemoteLayerTreeFindOverlay::animateOpacity(float targetOpacity)
{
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
        [animation setDelegate:adoptNS([[WKFindOverlayFadeOutDelegate alloc] initWithFindOverlay:*this]).get()];
    [m_containerLayer addAnimation:animation.get() forKey:fadeAnimationKey];
}

// The fade out also ends when Core Animation removes the fade early, as when the view leaves the window.
void RemoteLayerTreeFindOverlay::fadeOutAnimationDidStop(bool finished)
{
    if (finished || ![m_containerLayer animationForKey:fadeAnimationKey])
        fadeOutDidFinish();
}

void RemoteLayerTreeFindOverlay::fadeOutDidFinish()
{
    if (m_isShown || !std::exchange(m_hasPendingFadeOut, false))
        return;

    [m_containerLayer removeFromSuperlayer];
    removeTiles();
    updateDimLayers();

    // A busy process may not have handled the request that hid the overlay, so clear the rects stored before that request.
    // Remote child origins stay because the web process may not send them again.
    RefPtr page { m_drawingArea->page() };
    for (RefPtr frame = page ? page->mainFrame() : nullptr; frame; frame = frame->traverseNext().frame) {
        if (!m_rootsThatSentMatchRectsSinceHide.contains(frame->frameID()))
            frame->clearFindOverlayMatchRects();
    }
    m_rootsThatSentMatchRectsSinceHide.clear();
}

void RemoteLayerTreeFindOverlay::setNeedsUpdate()
{
    if (m_hasScheduledUpdate || !m_isShown)
        return;

    m_hasScheduledUpdate = true;
    // A pre-commit handler added after the pre-commit phase starts would not run in this transaction.
    auto phase { [CATransaction currentPhase] };
    if (phase == kCATransactionPhaseNull || phase == kCATransactionPhasePreLayout) {
        addPreCommitHandler();
        return;
    }

    RunLoop::mainSingleton().dispatch([weakThis = WeakPtr { *this }] {
        if (CheckedPtr checkedThis = weakThis)
            checkedThis->addPreCommitHandler();
    });
}

void RemoteLayerTreeFindOverlay::visibilityDidChange()
{
    updateTileSurfaceVolatility();
    setNeedsUpdate();
}

void RemoteLayerTreeFindOverlay::statisticsForTesting(CompletionHandler<void(Statistics&&)>&& completionHandler)
{
    if (!isIdleForTesting()) {
        m_statisticsCompletionHandlers.append(WTF::move(completionHandler));
        return;
    }

    auto statistics { m_statistics };
    statistics.layerQueriesUnderLock = m_layerQueriesUnderLock;
    statistics.heldRasterResults = m_heldRasterResults.size();
    statistics.dimLayers = m_dimLayers.size();
    statistics.rootPlanes = m_rootPlanes.size();
    bool showsDimSurface { !m_dimLayers.isEmpty() };
    if (m_mainPlane)
        statistics.rasterScale = m_mainPlane->grid.scale;
    Vector<FindOverlayTilePlane*> shownPlanes;
    if (m_mainPlane)
        shownPlanes.append(m_mainPlane.get());
    for (auto& plane : borrow(m_rootPlanes))
        shownPlanes.append(plane.get());
    for (auto* plane : borrow(shownPlanes)) {
        for (auto& tile : plane->tiles.values()) {
            if (tile->surface) {
                ++statistics.paintedTiles;
                statistics.backingBytes += tile->surface->totalBytes();
            }
            if (![tile->layer superlayer])
                continue;
            ++statistics.tileLayers;
            if (m_dimSurface && [tile->layer contents] == m_dimSurface->layerContents())
                showsDimSurface = true;
        }
    }
    if (showsDimSurface && m_dimSurface && [m_containerLayer superlayer])
        statistics.backingBytes += m_dimSurface->totalBytes();
    completionHandler(WTF::move(statistics));
}

Vector<FloatRect> RemoteLayerTreeFindOverlay::holeRectsForTesting() const
{
    return m_mainPlane ? m_mainPlane->holeRects : Vector<FloatRect> { };
}

Vector<Vector<FloatRect>> RemoteLayerTreeFindOverlay::rootPlaneHoleRectsForTesting() const
{
    return m_rootPlanes.map([](auto& plane) {
        return plane->holeRects.map([&](auto& rect) {
            return FloatRect { rect.location() + toFloatSize(plane->tileOriginInContainer), rect.size() };
        });
    });
}

bool RemoteLayerTreeFindOverlay::isIdleForTesting() const
{
    if (m_hasScheduledUpdate || m_hasScheduledRasterResultsUpdate || m_isPaintingDimSurface)
        return false;
    // A job stays in flight while a test holds its result.
    if (m_rasterJobsInFlight)
        return m_rasterJobsInFlight == m_heldRasterResults.size();
    if (!m_isShown)
        return true;
    if (m_incomingMainPlane || !m_incomingRootPlanes.isEmpty())
        return false;
    for (auto* plane : planes()) {
        for (auto& [tileIndex, tile] : plane->tiles) {
            if (tile->readyKey || canStartRaster(*plane, tileIndex))
                return false;
        }
    }
    return true;
}

void RemoteLayerTreeFindOverlay::callStatisticsCompletionHandlersIfIdle()
{
    if (m_statisticsCompletionHandlers.isEmpty() || !isIdleForTesting())
        return;
    for (auto& completionHandler : std::exchange(m_statisticsCompletionHandlers, { }))
        statisticsForTesting(WTF::move(completionHandler));
}

void RemoteLayerTreeFindOverlay::addPreCommitHandler()
{
    // Create an implicit transaction so that the handler runs even when no layer changed.
    [CATransaction activate];
    [CATransaction addCommitHandler:makeBlockPtr([weakThis = WeakPtr { *this }] {
        if (CheckedPtr checkedThis = weakThis)
            checkedThis->update();
    }).get() forPhase:kCATransactionPhasePreCommit];
}

void RemoteLayerTreeFindOverlay::update()
{
    m_hasScheduledUpdate = false;
    auto callStatisticsCompletionHandlers { makeScopeExit([checkedThis = CheckedPtr { this }] {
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

    attachContainerLayer(rootContentsLayer.get());
    updateTileSurfaceVolatility();

    auto& host { drawingArea->remoteLayerTreeHost() };
    RetainPtr rootLayer { host.rootLayer() };
    // The drawing area detaches the root layer while it hides the page content.
    if (!rootLayer)
        return;

    RefPtr scrollingCoordinator { page->scrollingCoordinatorProxy() };
    if (!scrollingCoordinator)
        return;

    FindOverlayUpdateInputs inputs { .containerBounds = [m_containerLayer bounds], .deviceScale = page->deviceScaleFactor() };
    double pageScale { 1 };
    {
        // Pre-commit handlers run before Core Animation takes its transaction lock, so taking the scrolling tree lock here matches the scrolling thread's lock order.
        Locker locker { scrollingCoordinator->scrollingTreeLock() };

        CALayer *containerLayer { m_containerLayer.get() };
        RetainPtr mainFrameClipLayer { host.layerForID(drawingArea->mainFrameClipLayerID()) };
        inputs.visibleRect = mainFrameClipLayer ? FloatRect { [containerLayer convertRect:[mainFrameClipLayer bounds] fromLayer:mainFrameClipLayer.get()] } : inputs.containerBounds;
        if (mainFrameClipLayer)
            ++m_layerQueriesUnderLock;

        // With delegated page scaling the page scale is a transform above the root contents layer.
        ++m_layerQueriesUnderLock;
        double scale { [containerLayer convertRect:CGRectMake(0, 0, 1, 1) toLayer:rootLayer.get()].size.width };
        if (std::isfinite(scale) && scale > 0)
            pageScale = scale;
        if (auto exposedRect = page->viewExposedRect())
            inputs.visibleRect.intersect(FloatRect { [containerLayer convertRect:*exposedRect fromLayer:rootLayer.get()] });

        inputs.roots = snapshotRoots(rootContentsLayer.get(), inputs.visibleRect);
    }

    // The tiles stretch with the page while the page scale changes.
    auto* mainPlane { m_incomingMainPlane ? m_incomingMainPlane.get() : m_mainPlane.get() };
    inputs.pageScale = drawingArea->isChangingPageScale() && mainPlane ? mainPlane->grid.pageScale : pageScale;
    inputs.grid = makeTileGrid(inputs.containerBounds.size(), inputs.deviceScale, inputs.pageScale);
    FloatRect visibleRect { intersection(inputs.visibleRect, inputs.containerBounds) };
    if (tilesAreBoundedByView(inputs.grid, inputs.containerBounds.size(), visibleRect.size(), drawingArea->size()))
        inputs.visibleTiles = inputs.grid.tilesMeeting(visibleRect);
    if (!inputs.visibleTiles.isEmpty()) {
        inputs.coverage = inputs.visibleTiles;
        inputs.coverage.inflateY(1);
        if (inputs.containerBounds.width() > inputs.visibleRect.width())
            inputs.coverage.inflateX(1);
        inputs.coverage.intersect({ 0, 0, static_cast<int>(inputs.grid.x.tileCount()), static_cast<int>(inputs.grid.y.tileCount()) });
    }

    applyRasterResults();
    updateRootMotions(inputs);
    chooseRootPlanes(inputs);
    bool mainPlaneIsUpToDate { m_lastUpdateInputs && hasSameTilesAndHoles(*m_lastUpdateInputs, inputs) };
    if (mainPlaneIsUpToDate)
        ++m_statistics.skippedUpdates;
    else {
        ++m_statistics.mappingPasses;
        updateMainPlane(inputs);
    }
    updateRootPlanes(inputs);
    if (!mainPlaneIsUpToDate)
        m_lastUpdateInputs = makeUnique<FindOverlayUpdateInputs>(WTF::move(inputs));
    swapInIncomingPlanesIfReady();
    if (!mainPlaneIsUpToDate)
        updateDimLayers();
    scheduleRasters();
}

Vector<FindOverlayRootSnapshot> RemoteLayerTreeFindOverlay::snapshotRoots(CALayer *rootContentsLayer, const FloatRect& visibleRect) const
{
    Ref drawingArea { m_drawingArea };
    RefPtr page { drawingArea->page() };
    if (!page)
        return { };

    auto& host { drawingArea->remoteLayerTreeHost() };
    CALayer *containerLayer { m_containerLayer.get() };
    Vector<FindOverlayRootSnapshot> roots;
    OriginCorrections originCorrections;
    for (RefPtr frame = page->mainFrame(); frame; frame = frame->traverseNext().frame) {
        auto& findOverlayData { frame->findOverlayData() };
        if (!findOverlayData || findOverlayData->matchRects.isEmpty())
            continue;

        RetainPtr layer { host.layerForID(findOverlayData->rootContentsLayerID) };
        if (!layer)
            continue;

        // Like the web process painter, round out and clip the holes of roots other than the main frame.
        FindOverlayRootSnapshot root { .frameID = frame->frameID(), .generation = frame->findOverlayDataGeneration(), .isMainFrameRoot = layer.get() == rootContentsLayer };
        if (!root.isMainFrameRoot) {
            root.layerClipRect = clipRectForRoot(*frame, layer.get(), rootContentsLayer, FloatRect::infiniteRect(), originCorrections);
            if (!root.layerClipRect)
                continue;
            root.clipRect = intersection(*root.layerClipRect, visibleRect);
            root.originCorrection = originCorrection(*frame, originCorrections);
        }

        root.transformToContainer = affineTransformToContainer(layer.get(), rootContentsLayer, containerLayer);
        m_layerQueriesUnderLock += 3;
        if (!root.transformToContainer) {
            root.rectsMappedUnderLock = findOverlayData->matchRects.map([&](auto& rect) -> FloatRect {
                return [containerLayer convertRect:rect fromLayer:layer.get()];
            });
            m_layerQueriesUnderLock += findOverlayData->matchRects.size();
        }
        roots.append(WTF::move(root));
    }
    return roots;
}

RetainPtr<CALayer> RemoteLayerTreeFindOverlay::hostedRootLayer(const WebFrameProxy& rootFrame) const
{
    Ref drawingArea { m_drawingArea };
    auto& host { drawingArea->remoteLayerTreeHost() };
    return host.layerForID(host.hostedLayerID(rootFrame.layerHostingContextIdentifier()));
}

// Layout rounding and pixel snapping of layers differ by less than a point per frame level, so a larger difference means the hosted layer moved after the origin was sent.
std::optional<FloatSize> RemoteLayerTreeFindOverlay::originCorrection(WebFrameProxy& rootFrame, OriginCorrections& originCorrections) const
{
    if (auto iterator { originCorrections.find(rootFrame.frameID()) }; iterator != originCorrections.end())
        return iterator->value;

    auto correction { [&] -> std::optional<FloatSize> {
        RefPtr parentFrame { rootFrame.parentFrame() };
        if (!parentFrame)
            return FloatSize { };

        Ref parentRootFrame { parentFrame->rootFrame() };
        auto& parentFindOverlayData { parentRootFrame->findOverlayData() };
        if (!parentFindOverlayData)
            return std::nullopt;
        auto layoutOrigin { parentFindOverlayData->remoteChildOrigins.getOptional(rootFrame.frameID()) };
        if (!layoutOrigin)
            return std::nullopt;

        Ref drawingArea { m_drawingArea };
        RetainPtr parentRootContentsLayer { drawingArea->remoteLayerTreeHost().layerForID(parentFindOverlayData->rootContentsLayerID) };
        RetainPtr hostedLayer { hostedRootLayer(rootFrame) };
        if (!parentRootContentsLayer || !hostedLayer || !isDescendantOrSelf(hostedLayer.get(), parentRootContentsLayer.get()))
            return std::nullopt;

        CALayer *containerLayer { m_containerLayer.get() };
        auto hostedLayerOrigin { originIfOnlyTranslated(hostedLayer.get(), containerLayer) };
        m_layerQueriesUnderLock += 3;
        if (!hostedLayerOrigin)
            return std::nullopt;

        unsigned frameLevels { 1 };
        for (RefPtr frame { parentFrame }; frame && frame != parentRootFrame.ptr(); frame = frame->parentFrame())
            ++frameLevels;
        FloatSize ownCorrection { FloatPoint { *layoutOrigin } - FloatPoint { [parentRootContentsLayer convertPoint:CGPointZero fromLayer:hostedLayer.get()] } };
        ++m_layerQueriesUnderLock;
        if (std::abs(ownCorrection.width()) >= frameLevels || std::abs(ownCorrection.height()) >= frameLevels)
            return std::nullopt;

        FloatPoint layoutOriginInContainer { [containerLayer convertPoint:*layoutOrigin fromLayer:parentRootContentsLayer.get()] };
        ++m_layerQueriesUnderLock;
        layoutOriginInContainer.move(originCorrection(parentRootFrame, originCorrections).value_or(FloatSize { }));
        return layoutOriginInContainer - *hostedLayerOrigin;
    }() };
    originCorrections.add(rootFrame.frameID(), correction);
    return correction;
}

// Snap moved clips as layout does. A clip at a hosted layer's origin (such as an iframe's content box) moves with that layer's root frame.
std::optional<FloatRect> RemoteLayerTreeFindOverlay::clipRectForRoot(WebFrameProxy& rootFrame, CALayer *layer, CALayer *rootContentsLayer, const FloatRect& visibleRect, OriginCorrections& originCorrections) const
{
    CALayer *containerLayer { m_containerLayer.get() };
    FloatRect clipRect { visibleRect };
    RefPtr clippingRootFrame { &rootFrame };
    RetainPtr clippingRootHostedLayer { hostedRootLayer(rootFrame) };
    auto clippingRootCorrection { originCorrection(rootFrame, originCorrections) };
    std::optional<FloatPoint> hostedChildOrigin;
    std::optional<FloatSize> hostedChildCorrection;
    CALayer *ancestor { layer };
    for (; ancestor && ancestor != rootContentsLayer; ancestor = [ancestor superlayer]) {
        if ([ancestor masksToBounds]) {
            FloatRect ancestorClipRect { [containerLayer convertRect:[ancestor bounds] fromLayer:ancestor] };
            ++m_layerQueriesUnderLock;
            bool clipsToHostedChild { hostedChildOrigin && areNearlyEqual(ancestorClipRect.location(), *hostedChildOrigin) };
            if (auto correction { clipsToHostedChild ? hostedChildCorrection : clippingRootCorrection }) {
                ancestorClipRect.move(*correction);
                ancestorClipRect = snappedIntRect(LayoutRect { ancestorClipRect });
            }
            clipRect.intersect(ancestorClipRect);
        }

        RefPtr parentFrame { clippingRootFrame->parentFrame() };
        if (ancestor != clippingRootHostedLayer.get() || !parentFrame)
            continue;
        hostedChildOrigin = FloatPoint { [containerLayer convertPoint:CGPointZero fromLayer:ancestor] };
        ++m_layerQueriesUnderLock;
        hostedChildCorrection = clippingRootCorrection;
        clippingRootFrame = parentFrame->rootFrame();
        clippingRootHostedLayer = hostedRootLayer(*clippingRootFrame);
        clippingRootCorrection = originCorrection(*clippingRootFrame, originCorrections);
    }
    if (!ancestor)
        return std::nullopt;
    return clipRect;
}

Vector<FloatRect> RemoteLayerTreeFindOverlay::mapMatchRects(FindOverlayUpdateInputs& inputs, const FloatRect& matchSearchRect, const FindOverlayTilePlane& plane) const
{
    Vector<FloatRect> matchRects;
    for (auto& root : borrow(inputs.roots)) {
        if (plane.rootPlaneClips.containsIf([&](auto& clip) { return clip.frameID == root.frameID; }))
            continue;
        RefPtr frame { WebFrameProxy::webFrame(root.frameID) };
        if (!frame)
            continue;
        auto& findOverlayData { frame->findOverlayData() };
        if (!findOverlayData)
            continue;

        auto addRect { [&root, &matchSearchRect, &matchRects](FloatRect mappedRect) {
            if (root.originCorrection)
                mappedRect.move(*root.originCorrection);
            if (!hasFiniteCoordinates(mappedRect))
                return;
            if (root.clipRect) {
                mappedRect = enclosingIntRect(mappedRect);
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
        if (root.originCorrection)
            matchSearchRectInContainer.move(-*root.originCorrection);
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

    inputs.keepsRectsNearVisibleRect = true;
    RemoteLayerTreeTransaction::FindOverlayData::removeMatchRectsFarthestFrom(inputs.visibleRect, matchRects);
    return matchRects;
}

static FloatRect matchSearchRectForTiles(const FindOverlayTileGrid& grid, const IntRect& tiles)
{
    auto units { grid.unitsOfTiles(tiles) };
    if (units.isEmpty())
        return { };
    return findOverlayMatchSearchRect(enclosingIntRect(unionRect(grid.unitRect(units.minXMinYCorner()), grid.unitRect(units.maxXMaxYCorner() - IntSize { 1, 1 }))));
}

void RemoteLayerTreeFindOverlay::updateRootMotions(const FindOverlayUpdateInputs& inputs)
{
    auto now { MonotonicTime::now() };
    HashSet<FrameIdentifier> movableRoots;
    for (auto& root : borrow(inputs.roots)) {
        auto origin { rootOriginIfOnlyTranslated(root) };
        if (!origin || !root.layerClipRect)
            continue;
        movableRoots.add(root.frameID);
        FloatRect clipRect { intersection(*root.layerClipRect, inputs.containerBounds) };
        auto addResult { m_rootMotions.add(root.frameID, RootMotion { *origin, clipRect, root.generation }) };
        auto& motion { addResult.iterator->value };
        if (addResult.isNewEntry)
            continue;
        if (motion.clipRect != clipRect) {
            motion = { *origin, clipRect, root.generation };
            continue;
        }
        bool hasSameFindOverlayData { motion.generation == root.generation };
        motion.generation = root.generation;
        if (motion.origin == *origin)
            continue;
        motion.origin = *origin;
        motion.lastMoveTime = now;
        if (!hasSameFindOverlayData)
            continue;
        motion.isMoving |= now - motion.lastSelfScrollTime <= rootMotionInterval;
        motion.lastSelfScrollTime = now;
    }
    m_rootMotions.removeIf([&](auto& entry) {
        return !movableRoots.contains(entry.key);
    });

    std::optional<MonotonicTime> nextStopTime;
    for (auto& motion : m_rootMotions.values()) {
        if (motion.isMoving && now - motion.lastMoveTime > rootMotionInterval)
            motion.isMoving = false;
        if (motion.isMoving)
            nextStopTime = std::min(nextStopTime.value_or(MonotonicTime::infinity()), motion.lastMoveTime + rootMotionInterval);
    }
    if (nextStopTime)
        m_rootMotionTimer.startOneShot(*nextStopTime - now + 1_ms);
    else
        m_rootMotionTimer.stop();
}

// No raster starts while the page scale changes, so the root planes keep their clips.
void RemoteLayerTreeFindOverlay::chooseRootPlanes(FindOverlayUpdateInputs& inputs)
{
    if (!m_mainPlane || !m_mainPlane->grid.hasSameTiling(inputs.grid))
        return;

    bool isChangingPageScale { m_drawingArea->isChangingPageScale() };
    FloatRect coverageRect { intersection(inputs.grid.rectOfTiles(inputs.coverage), inputs.containerBounds) };
    for (auto& root : borrow(inputs.roots)) {
        auto origin { rootOriginIfOnlyTranslated(root) };
        if (!origin)
            continue;

        std::optional<FloatRect> clipRect;
        if (isChangingPageScale) {
            size_t index { m_mainPlane->rootPlaneClips.findIf([&](auto& clip) {
                return clip.frameID == root.frameID;
            }) };
            if (index != notFound)
                clipRect = m_mainPlane->rootPlaneClips[index].clipRect;
        } else if (auto iterator = m_rootMotions.find(root.frameID); iterator != m_rootMotions.end() && iterator->value.isMoving && !containsOtherRoot(root.frameID, inputs.roots) && !meetsOtherRoot(root, inputs.roots))
            clipRect = snapToDevicePixels(intersection(iterator->value.clipRect, coverageRect), inputs.grid.scale);
        if (!clipRect || clipRect->isEmpty())
            continue;
        auto snappedOrigin { snapToDevicePixels(*origin, inputs.grid.scale) };
        if (!rootPlaneGridRect(inputs.grid.pageScale).contains(FloatRect { clipRect->location() - toFloatSize(snappedOrigin), clipRect->size() }))
            continue;
        inputs.rootPlaneTargets.append({ root.frameID, *clipRect, snappedOrigin, FindOverlayRootRectRounding::forOrigin(*origin, snappedOrigin) });
    }

    // The main plane draws no holes for a root in a root plane, so leave the root's position out of the inputs.
    for (auto& root : borrow(inputs.roots)) {
        if (inputs.rootPlaneTargets.containsIf([&](auto& target) { return target.frameID == root.frameID; }))
            root.transformToContainer = AffineTransform { };
    }
}

void RemoteLayerTreeFindOverlay::updateMainPlane(FindOverlayUpdateInputs& inputs)
{
    auto rootPlaneClips { inputs.rootPlaneTargets.map([](auto& target) {
        return FindOverlayRootPlaneClip { target.frameID, target.clipRect };
    }) };
    bool hasSameTiling { m_mainPlane && m_mainPlane->grid.hasSameTiling(inputs.grid) };
    bool hasPaintedTiles { m_mainPlane && std::ranges::any_of(m_mainPlane->tiles.values(), [](auto& tile) {
        return !!tile->surface;
    }) };

    // The tiles at the old scale or of the old root planes stay on screen until the replacement tiles are painted.
    if (!m_mainPlane || (!hasSameTiling && !hasPaintedTiles && m_rootPlanes.isEmpty())) {
        removeTiles();
        m_mainPlane = makeUnique<FindOverlayTilePlane>(FindOverlayTilePlane { .identifier = FindOverlayTilePlaneIdentifier::generate(), .grid = inputs.grid, .isAttached = true });
    } else if (hasSameTiling && m_mainPlane->rootPlaneClips == rootPlaneClips)
        m_incomingMainPlane = nullptr;
    else if (!m_incomingMainPlane || !m_incomingMainPlane->grid.hasSameTiling(inputs.grid)) {
        m_incomingMainPlane = makeUnique<FindOverlayTilePlane>(FindOverlayTilePlane { .identifier = FindOverlayTilePlaneIdentifier::generate(), .grid = inputs.grid });
        ++m_statistics.incomingMainPlanes;
    }

    auto& plane { m_incomingMainPlane ? *m_incomingMainPlane : *m_mainPlane };
    plane.grid = inputs.grid;
    plane.rootPlaneClips = WTF::move(rootPlaneClips);
    FindOverlayTileArea area {
        .coverage = inputs.coverage,
        .visibleTiles = inputs.visibleTiles,
        .visibleRect = intersection(inputs.visibleRect, inputs.containerBounds),
        .clearRects = plane.rootPlaneClips.map([](auto& clip) {
            return clip.clipRect;
        }),
    };
    updateTilePlane(plane, WTF::move(area), mapMatchRects(inputs, matchSearchRectForTiles(inputs.grid, inputs.coverage), plane));
}

void RemoteLayerTreeFindOverlay::updateRootPlanes(const FindOverlayUpdateInputs& inputs)
{
    if (!m_incomingMainPlane)
        m_incomingRootPlanes.clear();
    else {
        m_incomingRootPlanes.removeAllMatching([&](auto& plane) {
            return !m_incomingMainPlane->rootPlaneClips.contains(*plane->root);
        });
    }

    for (auto& target : borrow(inputs.rootPlaneTargets)) {
        FindOverlayRootPlaneClip root { target.frameID, target.clipRect };
        auto hasRoot { [&root](auto& plane) {
            return *plane->root == root;
        } };
        if (size_t index { m_rootPlanes.findIf(hasRoot) }; index != notFound) {
            updateRootPlane(*borrow(m_rootPlanes)[index], target.origin, target.rounding, inputs);
            continue;
        }
        if (!m_incomingMainPlane)
            continue;
        size_t index { m_incomingRootPlanes.findIf(hasRoot) };
        if (index == notFound) {
            auto grid { makeRootPlaneGrid(inputs.grid.scale, inputs.grid.pageScale) };
            double tileOrigin { -std::ceil(rootPlaneMargin / grid.y.unitLength) * grid.y.unitLength };
            index = m_incomingRootPlanes.size();
            m_incomingRootPlanes.append(makeUnique<FindOverlayTilePlane>(FindOverlayTilePlane { .identifier = FindOverlayTilePlaneIdentifier::generate(), .grid = grid, .root = root, .tileOriginInRoot = FloatSize { narrowPrecisionToFloat(tileOrigin), narrowPrecisionToFloat(tileOrigin) } }));
        }
        updateRootPlane(*borrow(m_incomingRootPlanes)[index], target.origin, target.rounding, inputs);
    }

    // A root plane being replaced keeps following its root until the swap.
    for (auto& plane : borrow(m_rootPlanes)) {
        auto& frameID { plane->root->frameID };
        if (inputs.rootPlaneTargets.containsIf([&](auto& target) { return target.frameID == frameID && target.clipRect == plane->root->clipRect; }))
            continue;
        size_t targetIndex { inputs.rootPlaneTargets.findIf([&](auto& target) {
            return target.frameID == frameID;
        }) };
        if (targetIndex != notFound) {
            auto& target { inputs.rootPlaneTargets[targetIndex] };
            updateRootPlane(*plane, target.origin, target.rounding, inputs);
            continue;
        }
        size_t index { inputs.roots.findIf([&](auto& root) {
            return root.frameID == frameID;
        }) };
        if (index == notFound)
            continue;
        if (auto origin = rootOriginIfOnlyTranslated(inputs.roots[index])) {
            auto snappedOrigin { snapToDevicePixels(*origin, plane->grid.scale) };
            updateRootPlane(*plane, snappedOrigin, FindOverlayRootRectRounding::forOrigin(*origin, snappedOrigin), inputs);
        }
    }
}

// A root's match rects do not change while the root scrolls itself, so moving the root plane is enough.
void RemoteLayerTreeFindOverlay::updateRootPlane(FindOverlayTilePlane& plane, const FloatPoint& rootOrigin, const FindOverlayRootRectRounding& rounding, const FindOverlayUpdateInputs& inputs)
{
    if (!plane.clipLayer) {
        plane.clipLayer = adoptNS([[CALayer alloc] init]);
        configureLayer(plane.clipLayer.get(), @"Find overlay plane");
        [plane.clipLayer setMasksToBounds:YES];
    }

    auto& clipRect { plane.root->clipRect };
    plane.tileOriginInContainer = rootOrigin + plane.tileOriginInRoot;
    CALayer *clipLayer { plane.clipLayer.get() };
    FloatPoint position { clipRect.location() };
    FloatRect bounds { clipRect.location() - toFloatSize(plane.tileOriginInContainer), clipRect.size() };
    if (!CGPointEqualToPoint([clipLayer position], position))
        [clipLayer setPosition:position];
    if (!CGRectEqualToRect([clipLayer bounds], bounds))
        [clipLayer setBounds:bounds];

    FloatRect clipRectInPlane { clipRect };
    clipRectInPlane.moveBy(-plane.tileOriginInContainer);
    FloatRect visibleRectInPlane { intersection(clipRect, inputs.visibleRect) };
    visibleRectInPlane.moveBy(-plane.tileOriginInContainer);
    FindOverlayTileArea area { plane.grid.tilesMeeting(clipRectInPlane), plane.grid.tilesMeeting(visibleRectInPlane), visibleRectInPlane, { } };

    RefPtr frame { WebFrameProxy::webFrame(plane.root->frameID) };
    FindOverlayDataGeneration generation { frame ? frame->findOverlayDataGeneration() : FindOverlayDataGeneration { } };
    if (plane.area && plane.area->coverage == area.coverage && plane.area->visibleTiles == area.visibleTiles && plane.rootGeneration == generation && plane.rootRectRounding == rounding)
        return;
    plane.rootGeneration = generation;
    plane.rootRectRounding = rounding;

    Vector<FloatRect> matchRects;
    if (frame && frame->findOverlayData()) {
        auto matchSearchRect { matchSearchRectForTiles(plane.grid, area.coverage) };
        for (auto& matchRect : borrow(frame->findOverlayData()->matchRects)) {
            auto rect { rounding.holeRect(matchRect) };
            rect.move(-plane.tileOriginInRoot);
            if (rect.intersects(matchSearchRect))
                matchRects.append(rect);
        }
    }
    updateTilePlane(plane, WTF::move(area), WTF::move(matchRects));
}

void RemoteLayerTreeFindOverlay::updateTilePlane(FindOverlayTilePlane& plane, FindOverlayTileArea&& area, Vector<FloatRect>&& matchRects)
{
    auto& grid { plane.grid };
    auto& visibleRect { area.visibleRect };
    plane.coverage = area.coverage;

    // Paint each unit with the match rects that the web process would use for a tile with the same rect.
    HashMap<IntPoint, Vector<FloatRect>> unitMatchRects;
    auto coverageUnits { grid.unitsOfTiles(area.coverage) };
    for (auto& rect : borrow(matchRects)) {
        // One more pixel covers the rounding out of each unit's rect.
        FloatRect candidateRect { findOverlayMatchSearchRect(enclosingIntRect(rect)) };
        candidateRect.inflate(1);
        auto unitIndices { intersection(grid.unitsMeeting(candidateRect), coverageUnits) };
        for (int y = unitIndices.y(); y < unitIndices.maxY(); ++y) {
            for (int x = unitIndices.x(); x < unitIndices.maxX(); ++x) {
                if (rect.intersects(findOverlayMatchSearchRect(enclosingIntRect(grid.unitRect({ x, y })))))
                    unitMatchRects.add({ x, y }, Vector<FloatRect> { }).iterator->value.append(rect);
            }
        }
    }

    // PathUtilities joins touching rects into one path, so a tile gets every rect of each touching group that reaches the tile.
    auto reachesTile { [](const FloatRect& matchRect, const FloatRect& tileRect) {
        return findOverlayMatchDecorationRect(matchRect).intersects(tileRect);
    } };
    HashMap<IntPoint, Vector<FloatRect>> tileMatchRects;
    for (auto& [unitIndex, rects] : unitMatchRects) {
        auto unitTiles { intersection(grid.tilesOfUnit(unitIndex), area.coverage) };
        if (rects.size() > PathUtilities::maximumShrinkWrappedRectCount) {
            for (auto& rect : borrow(rects)) {
                auto tiles { intersection(grid.tilesMeeting(findOverlayMatchDecorationRect(rect)), unitTiles) };
                for (int y = tiles.y(); y < tiles.maxY(); ++y) {
                    for (int x = tiles.x(); x < tiles.maxX(); ++x) {
                        if (reachesTile(rect, grid.tileRect({ x, y })))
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
        for (int y = unitTiles.y(); y < unitTiles.maxY(); ++y) {
            for (int x = unitTiles.x(); x < unitTiles.maxX(); ++x) {
                FloatRect tileRect { grid.tileRect({ x, y }) };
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

    for (auto& tile : plane.tiles.values()) {
        tile->isInCoverage = false;
        tile->isVisible = false;
        tile->wantedKey = std::nullopt;
    }

    Vector<IntPoint> decoratedTiles;
    for (int y = area.coverage.y(); y < area.coverage.maxY(); ++y) {
        for (int x = area.coverage.x(); x < area.coverage.maxX(); ++x) {
            IntPoint tileIndex { x, y };
            auto& tile { plane.tiles.ensure(tileIndex, [] {
                return makeUniqueRef<FindOverlayTile>();
            }).iterator->value.get() };
            FloatRect tileRect { grid.tileRect(tileIndex) };
            tile.isInCoverage = true;
            tile.isVisible = area.visibleTiles.contains(tileIndex);
            tile.distanceToVisibleRect = distanceSquared(tileRect, visibleRect);

            auto rects { tileMatchRects.take(tileIndex) };
            // A tile that meets a root plane's clip is painted because the dim surface would dim the clip twice.
            Vector<FloatRect> clearRects;
            for (auto& clearRect : borrow(area.clearRects)) {
                if (clearRect.intersects(tileRect))
                    clearRects.append(clearRect);
            }
            if (rects.isEmpty() && clearRects.isEmpty())
                continue;

            auto unitIndex { grid.unitForTile(tileIndex) };
            auto unitRects { unitMatchRects.find(unitIndex) };
            bool drawsEachRect { unitRects != unitMatchRects.end() && unitRects->value.size() > PathUtilities::maximumShrinkWrappedRectCount };
            tile.wantedKey = FindOverlayTileKey { grid.scale, grid.unitRect(unitIndex), tileRect, drawsEachRect, WTF::move(rects), WTF::move(clearRects) };
            decoratedTiles.append(tileIndex);
        }
    }

    std::ranges::stable_sort(decoratedTiles, { }, [&](auto& tileIndex) {
        auto& tile { plane.tiles.find(tileIndex)->value.get() };
        return std::pair { !tile.isVisible, tile.distanceToVisibleRect };
    });
    uint64_t budget { budgetBytes(plane) };
    uint64_t usedBytes { 0 };
    for (auto& tileIndex : borrow(decoratedTiles)) {
        auto& tile { plane.tiles.find(tileIndex)->value.get() };
        uint64_t bytes { allocationBytes(grid.tileSurfaceSize(tileIndex)) };
        if (!tile.isVisible && tile.wantedKey->clearRects.isEmpty() && usedBytes + bytes > budget) {
            tile.wantedKey = std::nullopt;
            continue;
        }
        usedBytes += bytes;
    }

    Vector<IntPoint> tilesOutsideCoverage;
    for (auto& [tileIndex, tile] : plane.tiles) {
        if (!tile->isInCoverage) {
            tile->distanceToVisibleRect = distanceSquared(grid.tileRect(tileIndex), visibleRect);
            tilesOutsideCoverage.append(tileIndex);
        }
    }
    std::ranges::stable_sort(tilesOutsideCoverage, { }, [&](auto& tileIndex) {
        return plane.tiles.find(tileIndex)->value->distanceToVisibleRect;
    });
    for (auto& tileIndex : borrow(tilesOutsideCoverage)) {
        auto iterator { plane.tiles.find(tileIndex) };
        [iterator->value->layer removeFromSuperlayer];
        uint64_t bytes { iterator->value->surface ? iterator->value->surface->totalBytes() : 0 };
        if (!bytes || iterator->value->paintedKey->tileRect != grid.tileRect(tileIndex) || usedBytes + bytes > budget) {
            plane.tiles.remove(iterator);
            continue;
        }
        usedBytes += bytes;
    }

    for (auto& [tileIndex, tile] : plane.tiles) {
        if (!tile->isInCoverage)
            continue;
        if (!tile->wantedKey || (tile->paintedKey && tile->paintedKey->tileRect != tile->wantedKey->tileRect && tile->wantedKey->clearRects.isEmpty())) {
            tile->paintedKey = std::nullopt;
            tile->surface = nullptr;
        }
        updateTileLayer(plane, tileIndex);
    }

    plane.unitMatchRects = WTF::move(unitMatchRects);
    plane.holeRects = WTF::move(matchRects);
    plane.usedBytes = usedBytes;
    plane.area = WTF::move(area);
}

void RemoteLayerTreeFindOverlay::updateTileLayer(FindOverlayTilePlane& plane, const IntPoint& tileIndex)
{
    auto& tile { plane.tiles.find(tileIndex)->value.get() };
    if (!tile.layer) {
        tile.layer = adoptNS([[CALayer alloc] init]);
        configureLayer(tile.layer.get(), @"Find overlay tile");
    }

    FloatRect tileRect { plane.grid.tileRect(tileIndex) };
    CALayer *layer { tile.layer.get() };
    if (tile.surface) {
        // The surface covers whole device pixels, so a tile at the edge of the container can reach slightly past the container.
        FloatSize size { tile.surface->size() };
        size.scale(1 / plane.grid.scale);
        FloatRect frame { tileRect.location(), size };
        setLayerContents(layer, tile.surface->layerContents());
        if ([layer contentsScale] != plane.grid.scale)
            [layer setContentsScale:plane.grid.scale];
        if (![[layer magnificationFilter] isEqualToString:kCAFilterLinear])
            [layer setMagnificationFilter:kCAFilterLinear];
        if (!CGRectEqualToRect([layer frame], frame))
            [layer setFrame:frame];
    } else {
        if (m_dimSurface)
            setLayerContents(layer, m_dimSurface->layerContents());
        if ([layer contentsScale] != 1)
            [layer setContentsScale:1];
        if (![[layer magnificationFilter] isEqualToString:kCAFilterNearest])
            [layer setMagnificationFilter:kCAFilterNearest];
        if (!CGRectEqualToRect([layer frame], tileRect))
            [layer setFrame:tileRect];
    }

    // A root plane's clip layer joins the container only when the plane is shown.
    CALayer *parentLayer { plane.root ? plane.clipLayer.get() : plane.isAttached ? m_containerLayer.get() : nil };
    if (parentLayer && [layer superlayer] != parentLayer)
        [parentLayer addSublayer:layer];
}

void RemoteLayerTreeFindOverlay::setLayerContents(CALayer *layer, id contents)
{
    if ([layer contents] == contents)
        return;
    [layer setContents:contents];
    ++m_statistics.contentsUpdates;
}

Vector<FindOverlayTilePlane*> RemoteLayerTreeFindOverlay::planes() const
{
    Vector<FindOverlayTilePlane*> planes;
    if (auto* mainPlane = m_incomingMainPlane ? m_incomingMainPlane.get() : m_mainPlane.get())
        planes.append(mainPlane);
    for (auto& plane : borrow(m_rootPlanes))
        planes.append(plane.get());
    for (auto& plane : borrow(m_incomingRootPlanes))
        planes.append(plane.get());
    return planes;
}

FindOverlayTilePlane* RemoteLayerTreeFindOverlay::planeWithIdentifier(FindOverlayTilePlaneIdentifier identifier)
{
    if (m_mainPlane && m_mainPlane->identifier == identifier)
        return m_mainPlane.get();
    for (auto* plane : planes()) {
        if (plane->identifier == identifier)
            return plane;
    }
    return nullptr;
}

bool RemoteLayerTreeFindOverlay::canTakeSurfaceFromMainPlane(const FindOverlayTilePlane& plane, const IntPoint& tileIndex) const
{
    if (&plane != m_incomingMainPlane.get() || !m_mainPlane || m_mainPlane->grid != plane.grid)
        return false;
    auto& tile { plane.tiles.find(tileIndex)->value.get() };
    auto iterator { m_mainPlane->tiles.find(tileIndex) };
    return tile.wantedKey && iterator != m_mainPlane->tiles.end() && iterator->value->surface && iterator->value->paintedKey == tile.wantedKey;
}

bool RemoteLayerTreeFindOverlay::tileWaitsForRaster(const FindOverlayTilePlane& plane, const IntPoint& tileIndex) const
{
    auto& tile { plane.tiles.find(tileIndex)->value.get() };
    return tile.wantedKey && tile.paintedKey != tile.wantedKey && tile.readyKey != tile.wantedKey && !canTakeSurfaceFromMainPlane(plane, tileIndex);
}

bool RemoteLayerTreeFindOverlay::tileNeedsRaster(const FindOverlayTilePlane& plane, const IntPoint& tileIndex) const
{
    return !plane.tiles.find(tileIndex)->value->rasterKey && tileWaitsForRaster(plane, tileIndex);
}

bool RemoteLayerTreeFindOverlay::canStartRaster(const FindOverlayTilePlane& plane, const IntPoint& tileIndex) const
{
    return tileNeedsRaster(plane, tileIndex) && !m_drawingArea->isChangingPageScale();
}

void RemoteLayerTreeFindOverlay::scheduleRasters()
{
    if (!m_isShown || m_rasterJobsInFlight >= maximumRasterJobsInFlight || m_drawingArea->isChangingPageScale())
        return;

    struct Candidate {
        FindOverlayTilePlane* plane;
        IntPoint tileIndex;
        std::pair<bool, float> priority;
    };
    Vector<Candidate> candidates;
    for (auto* plane : planes()) {
        for (auto& [tileIndex, tile] : plane->tiles) {
            if (tileNeedsRaster(*plane, tileIndex))
                candidates.append({ plane, tileIndex, { !tile->isVisible, tile->distanceToVisibleRect } });
        }
    }
    size_t jobCount { std::min<size_t>(candidates.size(), maximumRasterJobsInFlight - m_rasterJobsInFlight) };
    std::ranges::partial_sort(candidates, std::next(candidates.begin(), jobCount), { }, &Candidate::priority);

    for (auto& candidate : borrow(candidates)->span().first(jobCount)) {
        auto& plane { *candidate.plane };
        auto& tile { plane.tiles.find(candidate.tileIndex)->value.get() };
        tile.rasterKey = tile.wantedKey;
        FindOverlayRasterJob job { m_rasterGeneration, plane.identifier, candidate.tileIndex, *tile.wantedKey, plane.unitMatchRects.get(plane.grid.unitForTile(candidate.tileIndex)), plane.grid.tileSurfaceSize(candidate.tileIndex), !!plane.root };
        ++m_rasterJobsInFlight;
        rasterQueue()->dispatch([weakThis = WeakPtr { *this }, job = WTF::move(job)] mutable {
            auto surface { paintTile(job) };
            RunLoop::mainSingleton().dispatch([weakThis = WTF::move(weakThis), result = FindOverlayRasterResult { job.generation, job.planeIdentifier, job.tileIndex, WTF::move(job.key), WTF::move(surface), job.isRootPlane }] mutable {
                if (CheckedPtr checkedThis = weakThis)
                    checkedThis->didRasterizeTile(WTF::move(result));
            });
        });
    }
}

// An older raster with other match rects can stand in until the wanted raster is ready.
static bool canShowInstead(const FindOverlayTileKey& paintedKey, const FindOverlayTileKey& wantedKey)
{
    return paintedKey.scale == wantedKey.scale && paintedKey.tileRect == wantedKey.tileRect && paintedKey.unitRect == wantedKey.unitRect && paintedKey.clearRects == wantedKey.clearRects;
}

bool RemoteLayerTreeFindOverlay::hasVisibleTileWaitingForRaster() const
{
    for (auto* plane : planes()) {
        for (auto& [tileIndex, tile] : plane->tiles) {
            if (tile->isVisible && tileWaitsForRaster(*plane, tileIndex))
                return true;
        }
    }
    return false;
}

void RemoteLayerTreeFindOverlay::didRasterizeTile(FindOverlayRasterResult&& result)
{
    if (m_holdsRasterResultsForTesting) {
        m_heldRasterResults.append(WTF::move(result));
        callStatisticsCompletionHandlersIfIdle();
        return;
    }

    --m_rasterJobsInFlight;
    ++m_statistics.rasterCount;
    if (result.isRootPlane)
        ++m_statistics.rootPlaneRasterCount;
    if (m_tileSurfacesAreVolatile && result.surface)
        result.surface->ioSurface->setVolatile(true);

    bool isReady { false };
    bool isVisible { false };
    if (auto* plane = result.generation == m_rasterGeneration ? planeWithIdentifier(result.planeIdentifier) : nullptr) {
        if (auto iterator = plane->tiles.find(result.tileIndex); iterator != plane->tiles.end() && iterator->value->rasterKey == result.key) {
            iterator->value->rasterKey = std::nullopt;
            if (m_isShown && iterator->value->wantedKey && canShowInstead(result.key, *iterator->value->wantedKey)) {
                iterator->value->readyKey = WTF::move(result.key);
                iterator->value->readySurface = WTF::move(result.surface);
                isReady = true;
                isVisible = iterator->value->isVisible;
            }
        }
    }
    if (isReady) {
        if (isVisible && !hasVisibleTileWaitingForRaster())
            setNeedsRasterResultsUpdate();
        else if (!m_hasScheduledUpdate && !m_hasScheduledRasterResultsUpdate && !m_rasterResultsTimer.isActive())
            m_rasterResultsTimer.startOneShot(rasterResultsDelay);
    } else
        ++m_statistics.droppedRasterResults;

    scheduleRasters();
    callStatisticsCompletionHandlersIfIdle();
}

// Raster results arrive and the timer fires outside a Core Animation commit, so the pre-commit handler can be added at once.
void RemoteLayerTreeFindOverlay::setNeedsRasterResultsUpdate()
{
    if (!m_isShown || m_hasScheduledUpdate || m_hasScheduledRasterResultsUpdate)
        return;

    m_hasScheduledRasterResultsUpdate = true;
    [CATransaction activate];
    [CATransaction addCommitHandler:makeBlockPtr([weakThis = WeakPtr { *this }] {
        if (CheckedPtr checkedThis = weakThis)
            checkedThis->updateRasterResults();
    }).get() forPhase:kCATransactionPhasePreCommit];
}

// Unlike update(), does not read the layer tree because finished rasters only change tile contents.
void RemoteLayerTreeFindOverlay::updateRasterResults()
{
    if (!std::exchange(m_hasScheduledRasterResultsUpdate, false) || !m_isShown)
        return;

    applyRasterResults();
    swapInIncomingPlanesIfReady();
    scheduleRasters();
    callStatisticsCompletionHandlersIfIdle();
}

void RemoteLayerTreeFindOverlay::setHoldsRasterResultsForTesting(bool holdsRasterResults)
{
    m_holdsRasterResultsForTesting = holdsRasterResults;
    if (holdsRasterResults)
        return;
    for (auto& result : std::exchange(m_heldRasterResults, { }))
        didRasterizeTile(WTF::move(result));
}

// Each tile has at most one raster in flight, so a raster result is newer than what the tile shows.
void RemoteLayerTreeFindOverlay::applyRasterResults()
{
    m_rasterResultsTimer.stop();
    auto allPlanes { planes() };
    if (m_incomingMainPlane && m_mainPlane)
        allPlanes.append(m_mainPlane.get());
    for (auto* plane : borrow(allPlanes)) {
        for (auto& [tileIndex, tile] : plane->tiles) {
            auto readyKey { std::exchange(tile->readyKey, std::nullopt) };
            auto readySurface { std::exchange(tile->readySurface, nullptr) };
            if (!readyKey || !tile->wantedKey || !canShowInstead(*readyKey, *tile->wantedKey) || tile->paintedKey == tile->wantedKey)
                continue;
            tile->paintedKey = WTF::move(readyKey);
            tile->surface = WTF::move(readySurface);
            if (tile->isInCoverage)
                updateTileLayer(*plane, tileIndex);
        }
    }
}

// One transaction swaps the main plane and the root planes so that no part of the page is dimmed twice or not at all.
void RemoteLayerTreeFindOverlay::swapInIncomingPlanesIfReady()
{
    if (!m_incomingMainPlane)
        return;
    auto isPainted { [](const FindOverlayTile& tile) {
        return tile.wantedKey && tile.paintedKey && canShowInstead(*tile.paintedKey, *tile.wantedKey);
    } };
    for (auto& [tileIndex, tile] : m_incomingMainPlane->tiles) {
        if (!tile->wantedKey || isPainted(tile.get()) || (!tile->isVisible && tile->wantedKey->clearRects.isEmpty()) || canTakeSurfaceFromMainPlane(*m_incomingMainPlane, tileIndex))
            continue;
        return;
    }
    for (auto& plane : m_incomingRootPlanes) {
        for (auto& tile : plane->tiles.values()) {
            if (tile->isVisible && tile->wantedKey && !isPainted(tile.get()))
                return;
        }
    }
    bool changesScale { m_mainPlane && !m_mainPlane->grid.hasSameTiling(m_incomingMainPlane->grid) };

    for (auto& [tileIndex, tile] : m_incomingMainPlane->tiles) {
        if (!isPainted(tile.get()) && canTakeSurfaceFromMainPlane(*m_incomingMainPlane, tileIndex)) {
            auto& mainPlaneTile { m_mainPlane->tiles.find(tileIndex)->value.get() };
            tile->paintedKey = std::exchange(mainPlaneTile.paintedKey, std::nullopt);
            tile->surface = WTF::move(mainPlaneTile.surface);
        }
    }
    for (auto& tile : m_mainPlane->tiles.values())
        [tile->layer removeFromSuperlayer];
    m_mainPlane = std::exchange(m_incomingMainPlane, nullptr);
    m_mainPlane->isAttached = true;
    for (auto& [tileIndex, tile] : m_mainPlane->tiles) {
        if (tile->isInCoverage)
            updateTileLayer(*m_mainPlane, tileIndex);
    }

    Vector<std::unique_ptr<FindOverlayTilePlane>> rootPlanes;
    for (auto& plane : borrow(m_rootPlanes)) {
        if (m_mainPlane->rootPlaneClips.contains(*plane->root)) {
            rootPlanes.append(WTF::move(plane));
            continue;
        }
        [plane->clipLayer removeFromSuperlayer];
        ++m_statistics.planeDemotions;
    }
    for (auto& plane : std::exchange(m_incomingRootPlanes, { })) {
        plane->isAttached = true;
        [m_containerLayer addSublayer:plane->clipLayer.get()];
        ++m_statistics.planePromotions;
        rootPlanes.append(WTF::move(plane));
    }
    m_rootPlanes = WTF::move(rootPlanes);
    updateDimLayers();

    // The tiles at the old scale no longer use the budget, so update again.
    if (changesScale) {
        m_lastUpdateInputs = nullptr;
        setNeedsUpdate();
    }
}

// Match the web process which makes the front buffers of layers in its layer tree volatile only when the web process suspends.
void RemoteLayerTreeFindOverlay::updateTileSurfaceVolatility()
{
    Ref<DrawingAreaProxy> drawingArea { m_drawingArea };
    RefPtr page { drawingArea->page() };
    setTileSurfacesVolatile(page && !page->isViewVisible() && !drawingArea->hasVisibleContent());
}

void RemoteLayerTreeFindOverlay::setTileSurfacesVolatile(bool isVolatile)
{
    if (m_tileSurfacesAreVolatile == isVolatile)
        return;

    m_tileSurfacesAreVolatile = isVolatile;
    auto allPlanes { planes() };
    if (m_incomingMainPlane && m_mainPlane)
        allPlanes.append(m_mainPlane.get());
    for (auto* plane : borrow(allPlanes)) {
        for (auto& [tileIndex, tile] : plane->tiles) {
            if (tile->readySurface && tile->readySurface->ioSurface->setVolatile(isVolatile) == SetNonVolatileResult::Empty) {
                tile->readyKey = std::nullopt;
                tile->readySurface = nullptr;
            }
            if (tile->surface && tile->surface->ioSurface->setVolatile(isVolatile) == SetNonVolatileResult::Empty) {
                tile->paintedKey = std::nullopt;
                tile->surface = nullptr;
                if (tile->isInCoverage)
                    updateTileLayer(*plane, tileIndex);
            }
        }
    }
}

void RemoteLayerTreeFindOverlay::removeTiles()
{
    m_rasterGeneration.increment();
    for (auto* plane : { m_mainPlane.get(), m_incomingMainPlane.get() }) {
        if (!plane)
            continue;
        for (auto& tile : plane->tiles.values())
            [tile->layer removeFromSuperlayer];
    }
    for (auto& plane : borrow(m_rootPlanes))
        [plane->clipLayer removeFromSuperlayer];
    m_statistics.planeDemotions += m_rootPlanes.size();
    m_mainPlane = nullptr;
    m_incomingMainPlane = nullptr;
    m_rootPlanes.clear();
    m_incomingRootPlanes.clear();
    m_rootMotions.clear();
    m_rootMotionTimer.stop();
    m_lastUpdateInputs = nullptr;
}

// chooseRootPlanes() cuts root plane clips to the main plane's coverage which no dim layer meets.
void RemoteLayerTreeFindOverlay::updateDimLayers()
{
    if (!m_containerLayer)
        return;

    FloatRect bounds { [m_containerLayer bounds] };
    FloatRect coveredRect { m_mainPlane ? intersection(m_mainPlane->grid.rectOfTiles(m_mainPlane->coverage), bounds) : FloatRect { } };
    Vector<FloatRect, 4> dimRects { coveredRect.isEmpty() ? Vector<FloatRect, 4> { bounds } : rectsAround(bounds, coveredRect) };

    while (m_dimLayers.size() > dimRects.size())
        [m_dimLayers.takeLast() removeFromSuperlayer];
    while (m_dimLayers.size() < dimRects.size()) {
        RetainPtr layer { adoptNS([[CALayer alloc] init]) };
        configureLayer(layer.get(), @"Find overlay dim");
        [layer setMagnificationFilter:kCAFilterNearest];
        if (m_dimSurface)
            setLayerContents(layer.get(), m_dimSurface->layerContents());
        [m_containerLayer addSublayer:layer.get()];
        m_dimLayers.append(WTF::move(layer));
    }
    for (size_t i = 0; i < dimRects.size(); ++i) {
        if (!CGRectEqualToRect([m_dimLayers[i] frame], dimRects[i]))
            [m_dimLayers[i] setFrame:dimRects[i]];
    }
}

uint64_t RemoteLayerTreeFindOverlay::budgetBytes() const
{
    Ref drawingArea { m_drawingArea };
    RefPtr page { drawingArea->page() };
    double deviceScale { page ? page->deviceScaleFactor() : 1 };
    FloatSize viewSize { drawingArea->size() };
    if (auto exposedRect = page ? page->viewExposedRect() : std::nullopt)
        viewSize = intersection(FloatRect { { }, viewSize }, *exposedRect).size();
    return static_cast<uint64_t>(2 * viewSize.width() * viewSize.height() * deviceScale * deviceScale * 4);
}

uint64_t RemoteLayerTreeFindOverlay::budgetBytes(const FindOverlayTilePlane& plane) const
{
    uint64_t budget { budgetBytes() };
    auto planesSharingBudget { planes() };
    if (m_incomingMainPlane && m_mainPlane && !m_mainPlane->grid.hasSameTiling(m_incomingMainPlane->grid))
        planesSharingBudget.append(m_mainPlane.get());
    for (auto* otherPlane : planesSharingBudget) {
        if (otherPlane != &plane)
            budget -= std::min(budget, otherPlane->usedBytes);
    }
    return budget;
}

} // namespace WebKit

#endif // PLATFORM(MAC)
