/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2005-2025 Samuel Weinig (sam@webkit.org)
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2015-2019 Google Inc. All rights reserved.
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
#include "BoxHitTester.h"

#include "BorderShapePainter.h"
#include "ContainerNodeInlines.h"
#include "DisplayIteratorBox.h"
#include "Document.h"
#include "HitTestLocation.h"
#include "HitTestResult.h"
#include "LegacyRenderSVGResourceClipper.h"
#include "PaintContentsClip.h"
#include "PaintDispatcher.h"
#include "RenderBlock.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderObjectInlines.h"
#include "RenderSVGResourceClipper.h"
#include "SVGClipPathElement.h"
#include "SVGElementTypeHelpers.h"
#include "StyleBasicShape.h"

namespace WebCore {
namespace Paint {

bool BoxHitTester::hitTest(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef renderer = box.renderer();
    ASSERT(!is<RenderBlock>(renderer));

    // Check kids first.
    for (auto child = DisplayIterator::lastChildFor(renderer); child; child.traversePreviousSibling()) {
        if (!child->renderer().hasLayer() && Paint::hitTest(*child, request, result, locationInContainer, origin + child->offsetInParent(), action)) {
            renderer->updateHitTestResult(result, locationInContainer.point() - toLayoutSize(origin));
            return true;
        }
    }

    // Check our bounds next. For &box purpose always assume that we can only be hit in the
    // foreground phase (which is true for replaced elements like images).
    LayoutRect borderRect = box.borderBoxRect();
    borderRect.moveBy(origin);
    auto boundsRect = hitTestableBorderBounds(box, borderRect);
    if (renderer->visibleToHitTesting(request) && action == HitTestAction::Foreground && locationInContainer.intersects(boundsRect)) {
        if (!hitTestVisualOverflow(box, locationInContainer, origin))
            return false;

        if (!hitTestClipPath(box, locationInContainer, origin))
            return false;

        if (!hitTestBorderContour(box, locationInContainer, origin))
            return false;

        renderer->updateHitTestResult(result, locationInContainer.point() - toLayoutSize(origin));
        if (result.addNodeToListBasedTestResult(protect(renderer->nodeForHitTest()).get(), request, locationInContainer, boundsRect) == HitTestProgress::Stop)
            return true;
    }

    return false;
}

bool BoxHitTester::hitTestVisualOverflow(const DisplayIterator::UnfragmentedBox& box, const HitTestLocation& hitTestLocation, const LayoutPoint& origin)
{
    if (box.renderer().isRenderView())
        return true;

    auto overflowRect = box.visualOverflowRect();
    overflowRect.moveBy(origin);
    return hitTestLocation.intersects(overflowRect);
}

bool BoxHitTester::hitTestClipPath(const DisplayIterator::UnfragmentedBox& box, const HitTestLocation& hitTestLocation, const LayoutPoint& origin)
{
    CheckedRef renderer = box.renderer();
    auto hitTestLocationInLocalCoordinates = hitTestLocation.point() - toLayoutSize(origin);

    auto hitsClipContent = [&](Element& element) -> bool {
        if (CheckedPtr clipper = dynamicDowncast<RenderSVGResourceClipper>(element.renderer()))
            return clipper->hitTestClipContent( FloatRect { box.borderBoxRect() }, hitTestLocationInLocalCoordinates);
        CheckedRef clipper = downcast<LegacyRenderSVGResourceClipper>(*element.renderer());
        return clipper->hitTestClipContent( FloatRect { box.borderBoxRect() }, FloatPoint { hitTestLocationInLocalCoordinates });
    };

    return WTF::switchOn(renderer->style().clipPath(),
        [&](const Style::BasicShapePath& clipPath) {
            return Style::path(clipPath.shape(), renderer->referenceBoxRect(clipPath.referenceBox()), renderer->style().usedZoomForLength()).contains(hitTestLocationInLocalCoordinates, Style::windRule(clipPath.shape()));
        },
        [&](const Style::ReferencePath& clipPath) {
            RefPtr element = protect(renderer->document())->getElementById(clipPath.fragment());
            return !is<SVGClipPathElement>(element) || !element->renderer() || hitsClipContent(*element);
        },
        [&](const Style::BoxPath&) {
            return true;
        },
        [&](const CSS::Keyword::None&) {
            return true;
        }
    );
}

bool BoxHitTester::hitTestContentsClipShape(const DisplayIterator::UnfragmentedBox& box, const HitTestLocation& hitTestLocation, const LayoutPoint& origin)
{
    CheckedRef renderer = box.renderer();
    auto usedStyle = renderer->usedStyle();
    if (!usedStyle.hasBorderShape())
        return true;

    auto borderShape = BorderShapePainter::shapeForBorderRect(usedStyle, LayoutRect(origin, box.borderBoxSize()));
    return borderShape.hitTestInnerShape(hitTestLocation, renderer->documentState().deviceScaleFactor);
}

LayoutRect BoxHitTester::hitTestableBorderBounds(const DisplayIterator::UnfragmentedBox& box, const LayoutRect& borderRect)
{
    CheckedRef renderer = box.renderer();
    auto usedStyle = renderer->usedStyle();
    if (!usedStyle.hasBorderShape())
        return borderRect;

    auto borderShape = BorderShapePainter::shapeForBorderRect(usedStyle, borderRect);
    auto bounds = borderRect;
    bounds.unite(enclosingLayoutRect(borderShape.outerShapeBounds(renderer->documentState().deviceScaleFactor)));
    return bounds;
}

bool BoxHitTester::hitTestBorderContour(const DisplayIterator::UnfragmentedBox& box, const HitTestLocation& hitTestLocation, const LayoutPoint& origin)
{
    CheckedRef renderer = box.renderer();
    if (renderer->isRenderView() || !renderer->usedStyle().hasBorderRadiusOrBorderShape())
        return true;

    LayoutRect borderRect = box.borderBoxRect();
    borderRect.moveBy(origin);

    auto borderShape = BorderShapePainter::shapeForBorderRect(renderer->usedStyle(), borderRect);
    return borderShape.shapeIntersectsHitTestLocation(hitTestLocation, renderer->documentState().deviceScaleFactor);
}

} // namespace Paint
} // namespace WebCore
