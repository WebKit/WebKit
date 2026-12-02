/*
 * Copyright (C) 2014, 2021 Apple Inc. All rights reserved.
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
#import "WKInspectorHighlightView.h"

#if PLATFORM(IOS_FAMILY)

#import <QuartzCore/CATransaction.h>
#import <WebCore/FloatQuad.h>
#import <WebCore/FloatRect.h>
#import <WebCore/GeometryUtilities.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/GraphicsContextStateSaver.h>
#import <wtf/Borrow.h>
#import <wtf/cocoa/VectorCocoa.h>

@implementation WKInspectorHighlightView

- (instancetype)initWithFrame:(CGRect)frame
{
    if (!(self = [super initWithFrame:frame]))
        return nil;
    _layers = adoptNS([[NSMutableArray alloc] init]);
    self.opaque = NO;
    self.userInteractionEnabled = NO;
    return self;
}

- (void)dealloc
{
    [self _removeAllLayers];
    [super dealloc];
}

- (void)_removeAllLayers
{
    for (RetainPtr layer : makeVector<RetainPtr<CAShapeLayer>>(_layers.get()))
        [layer removeFromSuperlayer];
    [_layers removeAllObjects];
}

- (void)_createLayers:(NSUInteger)numLayers
{
    if ([_layers count] == numLayers)
        return;

    for (NSUInteger i = 0; i < numLayers; ++i) {
        auto layer = adoptNS([[CAShapeLayer alloc] init]);
        layer.get().position = CGPointMake(-self.frame.origin.x, -self.frame.origin.y);
        [_layers addObject:layer.get()];
        [self.layer addSublayer:layer.get()];
    }
}

static bool findIntersectionOnLineBetweenPoints(const WebCore::FloatPoint& p1, const WebCore::FloatPoint& p2, const WebCore::FloatPoint& d1, const WebCore::FloatPoint& d2, WebCore::FloatPoint& intersection) 
{
    // Do the lines intersect?
    auto intersectionPoint = findIntersection(p1, p2, d1, d2);
    if (!intersectionPoint)
        return false;
    WebCore::FloatPoint temporaryIntersectionPoint = *intersectionPoint;

    // Is the intersection between the two points on the line?
    if (p1.x() >= p2.x()) {
        if (temporaryIntersectionPoint.x() > p1.x() || temporaryIntersectionPoint.x() < p2.x())
            return false;
    } else {
        if (temporaryIntersectionPoint.x() > p2.x() || temporaryIntersectionPoint.x() < p1.x())
            return false;
    }
    if (p1.y() >= p2.y()) {
        if (temporaryIntersectionPoint.y() > p1.y() || temporaryIntersectionPoint.y() < p2.y())
            return false;
    } else {
        if (temporaryIntersectionPoint.y() > p2.y() || temporaryIntersectionPoint.y() < p1.y())
            return false;
    }

    intersection = temporaryIntersectionPoint;
    return true;
}

// This quad intersection works because the two quads are known to be at the same
// rotation and clockwise-ness.
static WebCore::FloatQuad quadIntersection(WebCore::FloatQuad bounds, WebCore::FloatQuad toClamp)
{
    // Resulting points.
    WebCore::FloatPoint p1, p2, p3, p4;
    bool containsPoint1 = false;
    bool containsPoint2 = false;
    bool containsPoint3 = false;
    bool containsPoint4 = false;
    bool intersectForPoint1 = false;
    bool intersectForPoint2 = false;
    bool intersectForPoint3 = false;
    bool intersectForPoint4 = false;

    // Top / bottom vertical clamping.
    if (bounds.containsPoint(toClamp.p1())) {
        containsPoint1 = true;
        p1 = toClamp.p1();
    } else if (!(intersectForPoint1 = findIntersectionOnLineBetweenPoints(bounds.p1(), bounds.p2(), toClamp.p1(), toClamp.p4(), p1)))
        p1 = toClamp.p1();

    if (bounds.containsPoint(toClamp.p2())) {
        containsPoint2 = true;
        p2 = toClamp.p2();
    } else if (!(intersectForPoint2 = findIntersectionOnLineBetweenPoints(bounds.p1(), bounds.p2(), toClamp.p2(), toClamp.p3(), p2)))
        p2 = toClamp.p2();

    if (bounds.containsPoint(toClamp.p3())) {
        containsPoint3 = true;
        p3 = toClamp.p3();
    } else if (!(intersectForPoint3 = findIntersectionOnLineBetweenPoints(bounds.p4(), bounds.p3(), toClamp.p2(), toClamp.p3(), p3)))
        p3 = toClamp.p3();

    if (bounds.containsPoint(toClamp.p4())) {
        containsPoint4 = true;
        p4 = toClamp.p4();
    } else if (!(intersectForPoint4 = findIntersectionOnLineBetweenPoints(bounds.p4(), bounds.p3(), toClamp.p1(), toClamp.p4(), p4)))
        p4 = toClamp.p4();

    // If only one of the points intersected on either the top or bottom line then we
    // can clamp the other point on that line to the corner of the bounds.
    if (!containsPoint1 && intersectForPoint2 && !intersectForPoint1) {
        containsPoint1 = true;
        p1 = bounds.p1();
    } else if (!containsPoint2 && intersectForPoint1 && !intersectForPoint2) {
        containsPoint2 = true;
        p2 = bounds.p2();
    }
    if (!containsPoint4 && intersectForPoint3 && !intersectForPoint4) {
        containsPoint4 = true;
        p4 = bounds.p4();
    } else if (!containsPoint3 && intersectForPoint4 && !intersectForPoint3) {
        containsPoint3 = true;
        p3 = bounds.p3();
    }

    // Now we only need to perform horizontal clamping for unadjusted points.
    if (!containsPoint2 && !intersectForPoint2)
        findIntersectionOnLineBetweenPoints(bounds.p2(), bounds.p3(), p1, p2, p2);
    if (!containsPoint3 && !intersectForPoint3)
        findIntersectionOnLineBetweenPoints(bounds.p2(), bounds.p3(), p4, p3, p3);
    if (!containsPoint1 && !intersectForPoint1)
        findIntersectionOnLineBetweenPoints(bounds.p1(), bounds.p4(), p1, p2, p1);
    if (!containsPoint4 && !intersectForPoint4)
        findIntersectionOnLineBetweenPoints(bounds.p1(), bounds.p4(), p4, p3, p4);

    return WebCore::FloatQuad(p1, p2, p3, p4);
}

static void layerPathWithHole(CAShapeLayer *layer, const WebCore::FloatQuad& outerQuad, const WebCore::FloatQuad& holeQuad)
{
    // Nothing to show.
    if (outerQuad == holeQuad || holeQuad.containsQuad(outerQuad)) {
        layer.path = NULL;
        return;
    }

    // If there is a negative margin / padding then the outer box might not
    // fully contain the hole box. In such cases we recalculate the hole to
    // be the intersection of the two quads.
    WebCore::FloatQuad innerHole;
    if (outerQuad.containsQuad(holeQuad))
        innerHole = holeQuad;
    else
        innerHole = quadIntersection(outerQuad, holeQuad);

    // Clockwise inside rect (hole), Counter-Clockwise outside rect (fill).
    auto path = adoptCF(CGPathCreateMutable());
    CGPathMoveToPoint(path.get(), 0, innerHole.p1().x(), innerHole.p1().y());
    CGPathAddLineToPoint(path.get(), 0, innerHole.p2().x(), innerHole.p2().y());
    CGPathAddLineToPoint(path.get(), 0, innerHole.p3().x(), innerHole.p3().y());
    CGPathAddLineToPoint(path.get(), 0, innerHole.p4().x(), innerHole.p4().y());
    CGPathMoveToPoint(path.get(), 0, outerQuad.p1().x(), outerQuad.p1().y());
    CGPathAddLineToPoint(path.get(), 0, outerQuad.p4().x(), outerQuad.p4().y());
    CGPathAddLineToPoint(path.get(), 0, outerQuad.p3().x(), outerQuad.p3().y());
    CGPathAddLineToPoint(path.get(), 0, outerQuad.p2().x(), outerQuad.p2().y());
    layer.path = path.get();
}

static void layerPath(CAShapeLayer *layer, const WebCore::FloatQuad& outerQuad)
{
    auto path = adoptCF(CGPathCreateMutable());
    CGPathMoveToPoint(path.get(), 0, outerQuad.p1().x(), outerQuad.p1().y());
    CGPathAddLineToPoint(path.get(), 0, outerQuad.p4().x(), outerQuad.p4().y());
    CGPathAddLineToPoint(path.get(), 0, outerQuad.p3().x(), outerQuad.p3().y());
    CGPathAddLineToPoint(path.get(), 0, outerQuad.p2().x(), outerQuad.p2().y());
    CGPathCloseSubpath(path.get());
    layer.path = path.get();
}

- (void)_layoutForNodeHighlight:(const WebCore::InspectorOverlay::Highlight&)highlight offset:(unsigned)offset
{
    ASSERT([_layers count] >= offset + 4);
    ASSERT(highlight.quads.size() >= offset + 4);
    if ([_layers count] < offset + 4 || highlight.quads.size() < offset + 4)
        return;

    CAShapeLayer *marginLayer = [_layers objectAtIndex:offset];
    CAShapeLayer *borderLayer = [_layers objectAtIndex:offset + 1];
    CAShapeLayer *paddingLayer = [_layers objectAtIndex:offset + 2];
    CAShapeLayer *contentLayer = [_layers objectAtIndex:offset + 3];

    WebCore::FloatQuad marginQuad = highlight.quads[offset];
    WebCore::FloatQuad borderQuad = highlight.quads[offset + 1];
    WebCore::FloatQuad paddingQuad = highlight.quads[offset + 2];
    WebCore::FloatQuad contentQuad = highlight.quads[offset + 3];

    marginLayer.fillColor = cachedCGColor(highlight.marginColor).get();
    borderLayer.fillColor = cachedCGColor(highlight.borderColor).get();
    paddingLayer.fillColor = cachedCGColor(highlight.paddingColor).get();
    contentLayer.fillColor = cachedCGColor(highlight.contentColor).get();

    layerPathWithHole(marginLayer, marginQuad, borderQuad);
    layerPathWithHole(borderLayer, borderQuad, paddingQuad);
    layerPathWithHole(paddingLayer, paddingQuad, contentQuad);
    layerPath(contentLayer, contentQuad);
}

- (void)_layoutForNodeListHighlight:(const WebCore::InspectorOverlay::Highlight&)highlight
{
    if (!highlight.quads.size())
        return;

    unsigned nodeCount = highlight.quads.size() / 4;
    [self _createLayers:nodeCount * 4];

    for (unsigned i = 0; i < nodeCount; ++i)
        [self _layoutForNodeHighlight:highlight offset:i * 4];
}

- (void)_layoutForRectsHighlight:(const WebCore::InspectorOverlay::Highlight&)highlight
{
    NSUInteger numLayers = highlight.quads.size();
    if (!numLayers)
        return;

    [self _createLayers:numLayers];

    auto contentColor = cachedCGColor(highlight.contentColor);
    for (NSUInteger i = 0; i < numLayers; ++i) {
        CAShapeLayer *layer = [_layers objectAtIndex:i];
        layer.fillColor = contentColor.get();
        layerPath(layer, borrow(highlight.quads)[i]);
    }
}

- (void)drawRect:(CGRect)dirtyRect
{
    [super drawRect:dirtyRect];

    if (!_highlight)
        return;

    auto context = WebCore::GraphicsContextCG(protect(UIGraphicsGetCurrentContext()));
    context.clip({ dirtyRect });
    context.translate(-self.frame.origin.x, -self.frame.origin.y);

    for (auto gridHighlightOverlay : _highlight->gridHighlightOverlays)
        WebCore::InspectorOverlay::drawGridOverlay(context, gridHighlightOverlay);

    for (auto flexHighlightOverlay : _highlight->flexHighlightOverlays)
        WebCore::InspectorOverlay::drawFlexOverlay(context, flexHighlightOverlay);

    if (auto rulerData = _highlight->rulerData; rulerData && _zoomScale > 0 && std::isfinite(_zoomScale)) {
        WebCore::FloatRect viewportRect { self.frame };
        auto viewportSize = viewportRect.size();
        viewportSize.scale(_zoomScale);
        WebCore::InspectorOverlay::RulerViewport viewport { viewportSize, viewportRect.size(), { }, viewportRect.location(), _zoomScale };

        auto toViewportCoordinates = [&](WebCore::FloatRect& bounds) {
            bounds.move(-viewportRect.x(), -viewportRect.y());
            bounds.scale(_zoomScale);
        };
        toViewportCoordinates(rulerData->bounds);
        auto boundsForGuides = borrow(rulerData->boundsForGuides);
        for (auto& bounds : boundsForGuides)
            toViewportCoordinates(bounds);

        // The scroll view scales the content view. Draw rulers in view units so the
        // bands, labels, and guide strokes remain the same size as the page zooms.
        WebCore::GraphicsContextStateSaver stateSaver(context);
        context.translate(viewportRect.x(), viewportRect.y());
        context.scale(1 / _zoomScale);
        WebCore::InspectorOverlay::drawBounds(context, boundsForGuides->span(), viewport);
        WebCore::InspectorOverlay::drawRulers(context, *rulerData, viewport, WebCore::Path { });
    }
}

- (void)updateDeviceScale:(double)deviceScale zoomScale:(float)zoomScale frame:(const WebCore::FloatRect&)frame
{
    auto contentScale = deviceScale * zoomScale;
    if (_zoomScale == zoomScale && self.contentScaleFactor == contentScale && CGRectEqualToRect(self.frame, frame))
        return;

    _zoomScale = zoomScale;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    self.contentScaleFactor = contentScale;
    self.frame = frame;

    CGPoint layerPosition = CGPointMake(-self.frame.origin.x, -self.frame.origin.y);
    for (RetainPtr layer : makeVector<RetainPtr<CAShapeLayer>>(_layers.get()))
        layer.get().position = layerPosition;
    [CATransaction commit];

    if (_highlight && (_highlight->rulerData || !_highlight->gridHighlightOverlays.isEmpty() || !_highlight->flexHighlightOverlays.isEmpty()))
        [self setNeedsDisplay];
}

- (void)update:(const WebCore::InspectorOverlay::Highlight&)highlight deviceScale:(double)deviceScale zoomScale:(float)zoomScale frame:(const WebCore::FloatRect&)frame
{
    [self _removeAllLayers];

    _highlight = highlight;

    [self updateDeviceScale:deviceScale zoomScale:zoomScale frame:frame];

    if (highlight.type == WebCore::InspectorOverlay::Highlight::Type::Node || highlight.type == WebCore::InspectorOverlay::Highlight::Type::NodeList)
        [self _layoutForNodeListHighlight:highlight];
    else if (highlight.type == WebCore::InspectorOverlay::Highlight::Type::Rects)
        [self _layoutForRectsHighlight:highlight];

    [self setNeedsDisplay];
}

@end

#endif
