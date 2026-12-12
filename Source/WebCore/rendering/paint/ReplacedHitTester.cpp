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
#include "RenderChildIterator.h"
#include "RenderElementStyleInlines.h"
#include "RenderEmbeddedObject.h"
#include "RenderHTMLCanvas.h"
#include "RenderImage.h"
#include "RenderReplaced.h"
#include "RenderTreeUpdaterElementState.h"
#include "RenderWidgetInlines.h"
#include "Scrollbar.h"

namespace WebCore {
namespace Paint {

bool ReplacedHitTester::hitTest(const RenderReplaced& replaced, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    if (CheckedPtr embeddedObject = dynamicDowncast<RenderEmbeddedObject>(replaced))
        return hitTestEmbeddedObject(*embeddedObject, request, result, locationInContainer, accumulatedOffset, action);
    if (CheckedPtr widget = dynamicDowncast<RenderWidget>(replaced))
        return hitTestWidget(*widget, request, result, locationInContainer, accumulatedOffset, action);
    if (CheckedPtr image = dynamicDowncast<RenderImage>(replaced))
        return hitTestImage(*image, request, result, locationInContainer, accumulatedOffset, action);
    if (CheckedPtr canvas = dynamicDowncast<RenderHTMLCanvas>(replaced))
        return hitTestCanvas(*canvas, request, result, locationInContainer, accumulatedOffset, action);
    return hitTestBox(replaced, request, result, locationInContainer, accumulatedOffset, action);
}

bool ReplacedHitTester::hitTestBox(const RenderReplaced& replaced, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    return BoxHitTester::hitTest(replaced, request, result, locationInContainer, accumulatedOffset, action);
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

bool ReplacedHitTester::hitTestImage(const RenderImage& image, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction hitTestAction)
{
    HitTestResult tempResult(result.hitTestLocation());
    bool inside = hitTestBox(image, request, tempResult, locationInContainer, accumulatedOffset, hitTestAction);

    if (tempResult.innerNode() && image.element()) {
        ASSERT(imageMapIsCurrent(image));
        if (RefPtr imageMap = image.imageMap()) {
            LayoutRect contentBox = image.contentBoxRect();
            float scaleFactor = 1 / image.style().usedZoom();
            LayoutPoint mapLocation = locationInContainer.point() - toLayoutSize(accumulatedOffset) - image.locationOffset() - toLayoutSize(contentBox.location());
            mapLocation.scale(scaleFactor);

            if (RefPtr area = imageMap->areaAt(mapLocation)) {
                tempResult.setInnerNode(area.get());
                tempResult.setURLElement(area.get());
                tempResult.setInnerNonSharedNode(protect(image.element()));
            }
        }
    }

    if (!inside && request.resultIsElementList())
        result.append(tempResult, request);
    if (inside)
        result = tempResult;
    return inside;
}

bool ReplacedHitTester::hitTestCanvas(const RenderHTMLCanvas& canvas, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction hitTestAction)
{
    if (CheckedPtr innerRenderer = canvas.innerRenderer()) {
        ASSERT(canvas.canHaveChildren());

        for (CheckedRef child : childrenOfType<RenderBox>(*innerRenderer)) {
            if (Paint::hitTest(child.get(), request, result, locationInContainer, accumulatedOffset, hitTestAction))
                return true;
        }
    }

    return hitTestBox(canvas, request, result, locationInContainer, accumulatedOffset, hitTestAction);
}

bool ReplacedHitTester::hitTestEmbeddedObject(const RenderEmbeddedObject& embeddedObject, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction hitTestAction)
{
    if (!hitTestWidget(embeddedObject, request, result, locationInContainer, accumulatedOffset, hitTestAction))
        return false;

    if (!is<PluginViewBase>(embeddedObject.widget()))
        return true;

    Ref view = downcast<PluginViewBase>(*embeddedObject.widget());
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

bool ReplacedHitTester::hitTestWidget(const RenderWidget& renderWidget, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    auto shouldHitTestChildFrameContent = request.allowsChildFrameContent() || (request.allowsVisibleChildFrameContent() && renderWidget.visibleToHitTesting(request));
    RefPtr childFrameView = dynamicDowncast<LocalFrameView>(renderWidget.widget());
    auto visibleWidgetRect = intersection(renderWidget.replacedContentPaintRect(), renderWidget.contentBoxRect());
    auto childFrameContentIsVisibleAtLocation = [&] {
        if (request.ignoreClipping())
            return true;
        auto rect = visibleWidgetRect;
        rect.moveBy(accumulatedOffset + renderWidget.location());
        return locationInContainer.intersects(rect);
    };
    if (shouldHitTestChildFrameContent && childFrameView && childFrameView->renderView() && childFrameContentIsVisibleAtLocation()) {
        LayoutPoint adjustedLocation = accumulatedOffset + renderWidget.location();
        LayoutPoint contentOffset = renderWidget.widgetContentLocation() - toIntSize(childFrameView->scrollPosition());
        HitTestLocation newHitTestLocation(locationInContainer, -adjustedLocation - contentOffset);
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
    bool inside = hitTestBox(renderWidget, request, result, locationInContainer, accumulatedOffset, action);

    // Check to see if we are really over the widget itself (and not just in the border/padding area or the part of
    // the content box that 'object-fit' and 'object-position' leave uncovered).
    if ((inside || result.isRectBasedTest()) && !hadResult && result.innerNode() == &renderWidget.frameOwnerElement())
        result.setIsOverWidget(visibleWidgetRect.contains(result.localPoint()));
    return inside;
}

} // namespace Paint
} // namespace WebCore
