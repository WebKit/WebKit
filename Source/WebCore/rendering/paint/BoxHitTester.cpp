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
#include "Document.h"
#include "HitTestLocation.h"
#include "HitTestResult.h"
#include "LegacyRenderSVGResourceClipper.h"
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

bool BoxHitTester::hitTest(RenderBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    ASSERT(!is<RenderBlock>(box));

    LayoutPoint adjustedLocation = accumulatedOffset + box.location();

    // Check kids first.
    for (CheckedPtr child = box.lastChild(); child; child = child->previousSibling()) {
        CheckedPtr childBox = dynamicDowncast<RenderBox>(*child);
        if (childBox && !childBox->hasLayer() && Paint::hitTest(*childBox, request, result, locationInContainer, adjustedLocation, action)) {
            box.updateHitTestResult(result, locationInContainer.point() - toLayoutSize(adjustedLocation));
            return true;
        }
    }

    // Check our bounds next. For &box purpose always assume that we can only be hit in the
    // foreground phase (which is true for replaced elements like images).
    LayoutRect boundsRect = box.borderBoxRect();
    boundsRect.moveBy(adjustedLocation);
    if (box.visibleToHitTesting(request) && action == HitTestAction::Foreground && locationInContainer.intersects(boundsRect)) {
        if (!hitTestVisualOverflow(box, locationInContainer, accumulatedOffset))
            return false;

        if (!hitTestClipPath(box, locationInContainer, accumulatedOffset))
            return false;

        if (!hitTestBorderRadius(box, locationInContainer, accumulatedOffset))
            return false;

        box.updateHitTestResult(result, locationInContainer.point() - toLayoutSize(adjustedLocation));
        if (result.addNodeToListBasedTestResult(protect(box.nodeForHitTest()).get(), request, locationInContainer, boundsRect) == HitTestProgress::Stop)
            return true;
    }

    return false;
}

bool BoxHitTester::hitTestVisualOverflow(const RenderBox& box, const HitTestLocation& hitTestLocation, const LayoutPoint& accumulatedOffset)
{
    if (box.isRenderView())
        return true;

    LayoutPoint adjustedLocation = accumulatedOffset + box.location();
    LayoutRect overflowBox = box.visualOverflowRect();
    box.blockStartRelativeToPhysical(overflowBox);
    overflowBox.moveBy(adjustedLocation);
    return hitTestLocation.intersects(overflowBox);
}

bool BoxHitTester::hitTestClipPath(const RenderBox& box, const HitTestLocation& hitTestLocation, const LayoutPoint& accumulatedOffset)
{
    auto offsetFromHitTestRoot = toLayoutSize(accumulatedOffset + box.location());
    auto hitTestLocationInLocalCoordinates = hitTestLocation.point() - offsetFromHitTestRoot;

    auto hitsClipContent = [&](Element& element) -> bool {
        if (CheckedPtr clipper = dynamicDowncast<RenderSVGResourceClipper>(element.renderer()))
            return clipper->hitTestClipContent( FloatRect { box.borderBoxRect() }, hitTestLocationInLocalCoordinates);
        CheckedRef clipper = downcast<LegacyRenderSVGResourceClipper>(*element.renderer());
        return clipper->hitTestClipContent( FloatRect { box.borderBoxRect() }, FloatPoint { hitTestLocationInLocalCoordinates });
    };

    return WTF::switchOn(box.style().clipPath(),
        [&](const Style::BasicShapePath& clipPath) {
            return Style::path(clipPath.shape(), box.referenceBoxRect(clipPath.referenceBox()), box.style().usedZoomForLength()).contains(hitTestLocationInLocalCoordinates, Style::windRule(clipPath.shape()));
        },
        [&](const Style::ReferencePath& clipPath) {
            RefPtr element = protect(box.document())->getElementById(clipPath.fragment());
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

bool BoxHitTester::hitTestBorderRadius(const RenderBox& box, const HitTestLocation& hitTestLocation, const LayoutPoint& accumulatedOffset)
{
    // FIXME: Hit test against border-shape (https://webkit.org/b/334259).
    if (box.isRenderView() || !box.usedStyle().hasBorderRadius())
        return true;

    LayoutPoint adjustedLocation = accumulatedOffset + box.location();
    LayoutRect borderRect = box.borderBoxRect();
    borderRect.moveBy(adjustedLocation);

    auto borderShape = BorderShapePainter::shapeForBorderRect(box.usedStyle(), borderRect);
    return borderShape.shapeIntersectsHitTestLocation(hitTestLocation, box.document().deviceScaleFactor());
}

} // namespace Paint
} // namespace WebCore
