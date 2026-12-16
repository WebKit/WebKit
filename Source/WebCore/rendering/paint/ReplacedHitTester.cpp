/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2000 Dirk Mueller (mueller@kde.org)
 *           (C) 2000 Simon Hausmann <hausmann@kde.org>
 *           (C) 2000 Stefan Schimanski (1Stein@gmx.de)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2018 Google Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011-2012. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#include "config.h"
#include "ReplacedHitTester.h"

#include "BoxHitTester.h"
#include "DisplayIteratorBox.h"
#include "Document.h"
#include "HTMLAreaElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLImageElement.h"
#include "HTMLMapElement.h"
#include "HitTestLocation.h"
#include "HitTestRequest.h"
#include "HitTestResult.h"
#include "ImageMap.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "PaintDispatcher.h"
#include "PluginViewBase.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderEmbeddedObject.h"
#include "RenderImage.h"
#include "RenderReplaced.h"
#include "RenderTreeUpdaterElementState.h"
#include "RenderWidgetInlines.h"
#include "Scrollbar.h"

namespace WebCore {
namespace Paint {

bool ReplacedHitTester::hitTest(const DisplayIterator::ReplacedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef replaced = box.renderer();
    if (CheckedPtr embeddedObject = dynamicDowncast<RenderEmbeddedObject>(replaced))
        return hitTestEmbeddedObject(box, request, result, locationInContainer, origin, action);
    if (CheckedPtr widget = dynamicDowncast<RenderWidget>(replaced))
        return hitTestWidget(box, request, result, locationInContainer, origin, action);
    if (CheckedPtr image = dynamicDowncast<RenderImage>(replaced))
        return hitTestImage(box, request, result, locationInContainer, origin, action);
    return hitTestBox(box, request, result, locationInContainer, origin, action);
}

bool ReplacedHitTester::hitTestBox(const DisplayIterator::ReplacedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    return BoxHitTester::hitTest(box, request, result, locationInContainer, origin, action);
}

#if ASSERT_ENABLED
static bool imageMapIsCurrent(const RenderImage& image)
{
    RefPtr imageElement = dynamicDowncast<HTMLImageElement>(image.element());
    if (!imageElement || image.document().needsStyleRecalc())
        return true;
    RefPtr mapElement = imageElement->associatedMapElement();
    RefPtr imageMap = image.imageMap();
    if (!mapElement != !imageMap)
        return false;
    if (mapElement && *imageMap != mapElement->createImageMap().get())
        return false;
    return RenderTreeUpdater::ElementState::imageMapFocusRing(*imageElement, imageMap.get()) == image.imageMapFocusRing();
}
#endif

bool ReplacedHitTester::hitTestImage(const DisplayIterator::ReplacedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction hitTestAction)
{
    CheckedRef image = downcast<RenderImage>(box.renderer());
    HitTestResult tempResult(result.hitTestLocation());
    bool inside = hitTestBox(box, request, tempResult, locationInContainer, origin, hitTestAction);

    if (tempResult.innerNode() && image->element()) {
        ASSERT(imageMapIsCurrent(image));
        if (RefPtr imageMap = image->imageMap()) {
            LayoutRect contentBox = image->contentBoxRect();
            float scaleFactor = 1 / image->style().usedZoom();
            LayoutPoint mapLocation = locationInContainer.point() - toLayoutSize(origin) - toLayoutSize(contentBox.location());
            mapLocation.scale(scaleFactor);

            if (RefPtr area = imageMap->areaAt(mapLocation)) {
                tempResult.setInnerNode(area.get());
                tempResult.setURLElement(area.get());
                tempResult.setInnerNonSharedNode(protect(image->element()));
            }
        }
    }

    if (!inside && request.resultIsElementList())
        result.append(tempResult, request);
    if (inside)
        result = tempResult;
    return inside;
}

bool ReplacedHitTester::hitTestEmbeddedObject(const DisplayIterator::ReplacedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction hitTestAction)
{
    CheckedRef embeddedObject = downcast<RenderEmbeddedObject>(box.renderer());
    if (!hitTestWidget(box, request, result, locationInContainer, origin, hitTestAction))
        return false;

    if (!is<PluginViewBase>(embeddedObject->widget()))
        return true;

    Ref view = downcast<PluginViewBase>(*embeddedObject->widget());
    IntPoint roundedPoint = locationInContainer.roundedPoint();

    if (RefPtr horizontalScrollbar = view->horizontalScrollbar()) {
        if (horizontalScrollbar->shouldParticipateInHitTesting() && horizontalScrollbar->frameRect().contains(roundedPoint)) {
            result.setScrollbar(WTF::move(horizontalScrollbar));
            return true;
        }
    }

    if (RefPtr verticalScrollbar = view->verticalScrollbar()) {
        if (verticalScrollbar->shouldParticipateInHitTesting() && verticalScrollbar->frameRect().contains(roundedPoint)) {
            result.setScrollbar(WTF::move(verticalScrollbar));
            return true;
        }
    }

    return true;
}

bool ReplacedHitTester::hitTestWidget(const DisplayIterator::ReplacedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef renderWidget = downcast<RenderWidget>(box.renderer());
    auto shouldHitTestChildFrameContent = request.allowsChildFrameContent() || (request.allowsVisibleChildFrameContent() && renderWidget->visibleToHitTesting(request));
    RefPtr childFrameView = dynamicDowncast<LocalFrameView>(renderWidget->widget());
    auto visibleWidgetRect = intersection(renderWidget->replacedContentPaintRect(), renderWidget->contentBoxRect());
    auto childFrameContentIsVisibleAtLocation = [&] {
        if (request.ignoreClipping())
            return true;
        auto rect = visibleWidgetRect;
        rect.moveBy(origin);
        return locationInContainer.intersects(rect);
    };
    if (shouldHitTestChildFrameContent && childFrameView && childFrameView->renderView() && childFrameContentIsVisibleAtLocation()) {
        LayoutPoint contentOffset = renderWidget->widgetContentLocation() - toIntSize(childFrameView->scrollPosition());
        HitTestLocation newHitTestLocation(locationInContainer, -origin - contentOffset);
        HitTestRequest newHitTestRequest(request.type() | HitTestRequest::Type::ChildFrameHitTest);
        HitTestResult childFrameResult(newHitTestLocation);

        RefPtr document = childFrameView->frame().document();
        if (!document)
            return false;
        bool isInsideChildFrame = document->hitTest(newHitTestRequest, newHitTestLocation, childFrameResult);

        if (request.resultIsElementList())
            result.append(childFrameResult, request);
        else if (isInsideChildFrame)
            result = childFrameResult;

        if (isInsideChildFrame)
            return true;
    }

    bool hadResult = result.innerNode();
    bool inside = hitTestBox(box, request, result, locationInContainer, origin, action);

    // Check to see if we are really over the widget itself (and not just in the border/padding area or the part of
    // the content box that 'object-fit' and 'object-position' leave uncovered).
    if ((inside || result.isRectBasedTest()) && !hadResult && result.innerNode() == &renderWidget->frameOwnerElement())
        result.setIsOverWidget(visibleWidgetRect.contains(result.localPoint()));
    return inside;
}

} // namespace Paint
} // namespace WebCore
