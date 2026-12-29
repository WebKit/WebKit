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
#import "PositionInformationForWebPage.h"

#if PLATFORM(COCOA)

#import "InteractionInformationAtPosition.h"
#import "InteractionInformationRequest.h"
#import "PluginView.h"
#import "WebPage.h"
#import <WebCore/AccessibilityObject.h>
#import <WebCore/ContainerNodeInlines.h>
#import <WebCore/DataDetection.h>
#import <WebCore/DataDetectionResultsStorage.h>
#import <WebCore/Document.h>
#import <WebCore/DocumentQuirks.h>
#import <WebCore/Editor.h>
#import <WebCore/Element.h>
#import <WebCore/ElementChildIteratorInlines.h>
#import <WebCore/ElementInlines.h>
#import <WebCore/EventHandler.h>
#import <WebCore/EventNames.h>
#import <WebCore/EventTargetInlines.h>
#import <WebCore/FocusController.h>
#import <WebCore/FrameDestructionObserverInlines.h>
#import <WebCore/HTMLAnchorElement.h>
#import <WebCore/HTMLAttachmentElement.h>
#import <WebCore/HTMLCanvasElement.h>
#import <WebCore/HTMLElement.h>
#import <WebCore/HTMLImageElement.h>
#import <WebCore/HTMLInputElement.h>
#import <WebCore/HTMLModelElement.h>
#import <WebCore/HTMLPlugInElement.h>
#import <WebCore/HTMLSelectElement.h>
#import <WebCore/HTMLTextAreaElement.h>
#import <WebCore/HTMLVideoElement.h>
#import <WebCore/HitTestLocation.h>
#import <WebCore/HitTestRequest.h>
#import <WebCore/HitTestResult.h>
#import <WebCore/ImageOverlay.h>
#import <WebCore/LocalDOMWindow.h>
#import <WebCore/LocalFrameInlines.h>
#import <WebCore/Model.h>
#import <WebCore/NodeDocument.h>
#import <WebCore/NodeInlines.h>
#import <WebCore/Page.h>
#import <WebCore/PlatformScreen.h>
#import <WebCore/Quirks.h>
#import <WebCore/RemoteFrame.h>
#import <WebCore/RemoteFrameGeometryTransformer.h>
#import <WebCore/RemoteFrameView.h>
#import <WebCore/RenderBlockFlow.h>
#import <WebCore/RenderBoxInlines.h>
#import <WebCore/RenderImage.h>
#import <WebCore/RenderLayer.h>
#import <WebCore/RenderObjectDocument.h>
#import <WebCore/RenderObjectInlines.h>
#import <WebCore/RenderObjectStyle.h>
#import <WebCore/RenderVideo.h>
#import <WebCore/RenderVideoInlines.h>
#import <WebCore/RenderView.h>
#import <WebCore/ScrollingCoordinator.h>
#import <WebCore/TypedElementDescendantIteratorInlines.h>
#import <WebCore/VisibleUnits.h>
#import <wtf/text/StringToIntegerConversion.h>

#if ENABLE(SPATIAL_PORTAL) && ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)
#import <WebCore/SpatialPortalController.h>
#endif

namespace WebKit {

static void focusedElementPositionInformation(WebPage& page, const WebCore::LocalFrame& localRoot, WebCore::Element& focusedElement, const InteractionInformationRequest& request, InteractionInformationAtPosition& info)
{
    RefPtr frame = page.corePage()->focusController().focusedOrMainFrame();
    if (!frame || &frame->rootFrame() != &localRoot || !frame->editor().hasComposition())
        return;

    const uint32_t kHitAreaWidth = 66;
    const uint32_t kHitAreaHeight = 66;
    Ref view = *frame->view();
    WebCore::IntPoint adjustedPoint(view->rootViewToContents(request.point));
    WebCore::IntPoint constrainedPoint = WebPage::constrainPoint(adjustedPoint, *frame, focusedElement);
    WebCore::VisiblePosition position = frame->visiblePositionForPoint(constrainedPoint);

    auto compositionRange = protect(frame->editor())->compositionRange();
    if (!compositionRange)
        return;

    auto startPosition = makeDeprecatedLegacyPosition(compositionRange->start);
    auto endPosition = makeDeprecatedLegacyPosition(compositionRange->end);
    if (position < startPosition)
        position = startPosition;
    else if (position > endPosition)
        position = endPosition;
    WebCore::IntRect caretRect = view->contentsToRootView(position.absoluteCaretBounds());
    float deltaX = std::abs(caretRect.x() + (caretRect.width() / 2) - request.point.x());
    float deltaYFromTheTop = std::abs(caretRect.y() - request.point.y());
    float deltaYFromTheBottom = std::abs(caretRect.y() + caretRect.height() - request.point.y());

    info.isNearMarkedText = !(deltaX > kHitAreaWidth || deltaYFromTheTop > kHitAreaHeight || deltaYFromTheBottom > kHitAreaHeight);
}

static void linkIndicatorPositionInformation(WebPage& page, WebCore::Element& linkElement, const InteractionInformationRequest& request, InteractionInformationAtPosition& info)
{
    if (!request.includeLinkIndicator)
        return;

    auto linkRange = makeRangeSelectingNodeContents(linkElement);
    float deviceScaleFactor = page.corePage()->deviceScaleFactor();
    const float marginInPoints = request.linkIndicatorShouldHaveLegacyMargins ? 4 : 0;

    constexpr OptionSet<WebCore::TextIndicatorOption> textIndicatorOptions {
        WebCore::TextIndicatorOption::TightlyFitContent,
        WebCore::TextIndicatorOption::RespectTextColor,
        WebCore::TextIndicatorOption::PaintBackgrounds,
        WebCore::TextIndicatorOption::UseBoundingRectAndPaintAllContentForComplexRanges,
        WebCore::TextIndicatorOption::IncludeMarginIfRangeMatchesSelection,
        WebCore::TextIndicatorOption::ComputeEstimatedBackgroundColor
    };
    auto textIndicator = WebCore::TextIndicator::createWithRange(linkRange, textIndicatorOptions, WebCore::TextIndicatorPresentationTransition::None, WebCore::FloatSize(marginInPoints * deviceScaleFactor, marginInPoints * deviceScaleFactor));

    info.textIndicator = WTF::move(textIndicator);
}

#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)

static void dataDetectorLinkPositionInformation(WebCore::Element& element, InteractionInformationAtPosition& info)
{
    if (!WebCore::DataDetection::isDataDetectorLink(element))
        return;

    info.isDataDetectorLink = true;
    info.dataDetectorBounds = info.bounds;
    const int dataDetectionExtendedContextLength = 350;
    info.dataDetectorIdentifier = WebCore::DataDetection::dataDetectorIdentifier(element);
    if (auto* results = element.document().frame()->dataDetectionResultsIfExists())
        info.dataDetectorResults = results->documentLevelResults();

    if (!WebCore::DataDetection::requiresExtendedContext(element))
        return;

    auto range = WebCore::makeRangeSelectingNodeContents(element);
    info.textBefore = plainTextForDisplay(WebCore::rangeExpandedByCharactersInDirectionAtWordBoundary(makeDeprecatedLegacyPosition(range.start),
        dataDetectionExtendedContextLength, WebCore::SelectionDirection::Backward));
    info.textAfter = plainTextForDisplay(WebCore::rangeExpandedByCharactersInDirectionAtWordBoundary(makeDeprecatedLegacyPosition(range.end),
        dataDetectionExtendedContextLength, WebCore::SelectionDirection::Forward));
}

static void dataDetectorImageOverlayPositionInformation(const WebCore::HTMLElement& overlayHost, const InteractionInformationRequest& request, InteractionInformationAtPosition& info)
{
    RefPtr frame = overlayHost.document().frame();
    if (!frame)
        return;

    auto elementAndBounds = WebCore::DataDetection::findDataDetectionResultElementInImageOverlay(request.point, overlayHost);
    if (!elementAndBounds)
        return;

    auto [foundElement, elementBounds] = *elementAndBounds;
    auto identifierValue = parseInteger<uint64_t>(foundElement->attributeWithoutSynchronization(WebCore::HTMLNames::x_apple_data_detectors_resultAttr));
    if (!identifierValue || !*identifierValue)
        return;

    auto identifier = ObjectIdentifier<WebCore::ImageOverlayDataDetectionResultIdentifierType>(*identifierValue);

    auto* dataDetectionResults = frame->dataDetectionResultsIfExists();
    if (!dataDetectionResults)
        return;

    auto dataDetectionResult = retainPtr(dataDetectionResults->imageOverlayDataDetectionResult(identifier));
    if (!dataDetectionResult)
        return;

    info.dataDetectorBounds = WTF::move(elementBounds);
    info.dataDetectorResults = @[ dataDetectionResult.get() ];
}

#endif // ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)

static std::optional<std::pair<WebCore::RenderImage&, WebCore::Image&>> imageRendererAndImage(WebCore::Element& element)
{
    CheckedPtr renderImage = dynamicDowncast<WebCore::RenderImage>(element.renderer());
    if (!renderImage)
        return std::nullopt;

    RefPtr cachedImage = renderImage->cachedImage();
    if (!cachedImage || !cachedImage->canRender())
        return std::nullopt;

    auto imageSize = renderImage->concreteObjectSizeForPositionInformation().size();
    if (imageSize.width() <= 1 || imageSize.height() <= 1)
        return std::nullopt;

    return { { *renderImage, *cachedImage->image() } };
}

static WebCore::FloatSize platformBitmapSizeCap(const WebCore::LocalFrame& localRoot)
{
#if PLATFORM(IOS_FAMILY)
    UNUSED_PARAM(localRoot);
    return WebCore::screenSize();
#else
    return WebCore::screenRect(protect(localRoot.view())).size();
#endif
}

static void videoPositionInformation(WebPage& page, WebCore::HTMLVideoElement& element, const InteractionInformationRequest& request, InteractionInformationAtPosition& info)
{
    info.elementContainsImageOverlay = WebCore::ImageOverlay::hasOverlay(element);

    if (!element.paused())
        return;

    CheckedPtr renderVideo = element.renderer();
    if (!renderVideo)
        return;

    info.isPausedVideo = true;

    if (request.includeImageData)
        info.image = element.bitmapImageForCurrentTimeSync();

    info.hostImageOrVideoElementContext = page.contextForElement(element);
}

static RefPtr<WebCore::HTMLVideoElement> hostVideoElementIgnoringImageOverlay(WebCore::Node& node)
{
    if (WebCore::ImageOverlay::isInsideOverlay(node))
        return { };

    if (auto* video = dynamicDowncast<WebCore::HTMLVideoElement>(node))
        return video;

    return dynamicDowncast<WebCore::HTMLVideoElement>(node.shadowHost());
}

static void imagePositionInformation(WebPage& page, const WebCore::LocalFrame& localRoot, WebCore::Element& element, const InteractionInformationRequest& request, InteractionInformationAtPosition& info)
{
    auto rendererAndImage = imageRendererAndImage(element);
    if (!rendererAndImage)
        return;

    auto& [renderImage, image] = *rendererAndImage;
    info.isImage = true;
#if PLATFORM(IOS_FAMILY)
    // UIImageDataWriteToSavedPhotosAlbum works with resource data, and thus only for bitmap images.
    info.hasSaveableImage = image.isBitmapImage() && image.hasSomethingToDraw();
#endif
    info.imageURL = page.applyLinkDecorationFiltering(protect(element.document())->encodingParseURL(protect(renderImage.cachedImage())->url().string()), WebCore::LinkDecorationFilteringTrigger::Unspecified);
    info.imageMIMEType = image.mimeType();
    info.isAnimatedImage = image.isAnimated();
    info.isAnimating = image.isAnimating();
    RefPtr htmlElement = dynamicDowncast<WebCore::HTMLElement>(element);
    info.elementContainsImageOverlay = htmlElement && WebCore::ImageOverlay::hasOverlay(*htmlElement);
#if ENABLE(SPATIAL_IMAGE_DETECTION)
    info.isSpatialImage = image.isSpatial();
#endif

    if (request.includeSnapshot || request.includeImageData)
        info.image = renderImage.createShareableBitmapForPositionInformation(platformBitmapSizeCap(localRoot) * page.corePage()->deviceScaleFactor());

    info.hostImageOrVideoElementContext = page.contextForElement(element);
}

static void boundsPositionInformation(WebCore::RenderObject& renderer, InteractionInformationAtPosition& info)
{
    if (CheckedPtr renderImage = dynamicDowncast<WebCore::RenderImage>(renderer))
        info.bounds = renderImage->absoluteContentQuad().enclosingBoundingBox();
    else
        info.bounds = renderer.absoluteBoundingBoxRect();

    if (!renderer.document().frame()->isMainFrame()) {
        RefPtr view = renderer.document().frame()->view();
        info.bounds = view->contentsToRootView(info.bounds);
    }
}

static void elementPositionInformation(WebPage& page, const WebCore::LocalFrame& localRoot, WebCore::Element& element, const InteractionInformationRequest& request, const WebCore::Node* innerNonSharedNode, InteractionInformationAtPosition& info)
{
    Ref document = element.document();
    RefPtr<WebCore::Element> linkElement;
    if (element.renderer() && element.renderer()->isRenderImage())
        linkElement = WebPage::containingLinkAnchorElement(element);
    else if (element.isLink())
        linkElement = &element;

    info.isElement = true;
    info.idAttribute = element.getIdAttribute();
    info.isImageOverlayText = WebCore::ImageOverlay::isOverlayText(innerNonSharedNode);

    info.title = element.attributeWithoutSynchronization(WebCore::HTMLNames::titleAttr).string();
    if (linkElement && info.title.isEmpty())
        info.title = element.innerText();
#if PLATFORM(IOS_FAMILY)
    if (element.renderer())
        info.touchCalloutEnabled = element.renderer()->style().touchCallout() == WebCore::Style::WebkitTouchCallout::Default;
#endif

    if (linkElement && !info.isImageOverlayText) {
        info.isLink = true;
        info.url = page.applyLinkDecorationFiltering(document->encodingParseURL(linkElement->getAttribute(WebCore::HTMLNames::hrefAttr)), WebCore::LinkDecorationFilteringTrigger::Unspecified);

        linkIndicatorPositionInformation(page, *linkElement, request, info);
#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
        dataDetectorLinkPositionInformation(element, info);
#endif
    }

    RefPtr elementForScrollTesting = linkElement ? linkElement.get() : &element;
    if (CheckedPtr renderer = elementForScrollTesting->renderer()) {
        if (RefPtr scrollingCoordinator = page.scrollingCoordinator())
            info.containerScrollingNodeID = scrollingCoordinator->scrollableContainerNodeID(*renderer);
    }

#if PLATFORM(IOS_FAMILY)
    info.needsPointerTouchCompatibilityQuirk = document->quirks().needsPointerTouchCompatibility(element);
#endif

    if (CheckedPtr renderer = element.renderer()) {
        bool shouldCollectImagePositionInformation = renderer->isRenderImage();
        if (shouldCollectImagePositionInformation && info.isImageOverlayText) {
            shouldCollectImagePositionInformation = false;
            if (request.includeImageData) {
                if (auto rendererAndImage = imageRendererAndImage(element)) {
                    auto& [renderImage, image] = *rendererAndImage;
                    info.imageURL = page.applyLinkDecorationFiltering(document->encodingParseURL(protect(renderImage.cachedImage())->url().string()), WebCore::LinkDecorationFilteringTrigger::Unspecified);
                    info.imageMIMEType = image.mimeType();
                    info.image = renderImage.createShareableBitmapForPositionInformation(platformBitmapSizeCap(localRoot) * page.corePage()->deviceScaleFactor());
                }
            }
        }
        if (shouldCollectImagePositionInformation) {
            if (auto video = hostVideoElementIgnoringImageOverlay(element))
                videoPositionInformation(page, *video, request, info);
            else
                imagePositionInformation(page, localRoot, element, request, info);
        }
        boundsPositionInformation(*renderer, info);
    }

    info.elementContext = page.contextForElement(element);
}

static bool isRangeInput(const RefPtr<WebCore::Node>& node)
{
    RefPtr input = dynamicDowncast<WebCore::HTMLInputElement>(node);
    return input && input->isRangeControl() && !input->isDisabledFormControl();
}

#if HAVE(APPKIT_GESTURES_SUPPORT)
static bool isARIASlider(const WebCore::Element& element)
{
    const auto ariaRole = element.attributeWithoutSynchronization(WebCore::HTMLNames::roleAttr);
    return WebCore::AccessibilityObject::ariaRoleToWebCoreRole(ariaRole) == WebCore::AccessibilityRole::Slider;
}

static bool isVisuallyHidden(const WebCore::Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return false;

    auto visibleRect = WebCore::snappedIntRect(renderer->absoluteClippedOverflowRectForRepaint());
    if (visibleRect.width() <= 1 || visibleRect.height() <= 1)
        return true;

    return !visibleRect.intersects(protect(renderer->view())->documentRect());
}

static bool isCustomSlider(WebCore::Node& hitNode, WebCore::HTMLVideoElement& video)
{
    static constexpr unsigned maximumAncestorDepth = 3;

    // Ignore built-in media controls.
    if (hitNode.isInUserAgentShadowTree())
        return false;

    unsigned depth = 0;
    for (RefPtr ancestor = hitNode.parentElementInComposedTree(); ancestor && depth < maximumAncestorDepth; ancestor = ancestor->parentElementInComposedTree(), ++depth) {
        for (Ref descendant : WebCore::descendantsOfType<WebCore::Element>(*ancestor)) {
            if ((isRangeInput(descendant.ptr()) || isARIASlider(descendant)) && isVisuallyHidden(descendant))
                return true;
        }

        if (ancestor->isShadowIncludingInclusiveAncestorOf(video))
            break;
    }

    return false;
}

// A canvas that fills a document which cannot scroll and listens for presses, like a game or a 3D
// viewer, likely steers with pointer moves even though it does not opt out of panning with touch-action.
static bool isPointerDrivenCanvas(WebCore::Node& hitNode)
{
    static constexpr float minimumViewportCoverage = 0.75;

    RefPtr canvas = dynamicDowncast<WebCore::HTMLCanvasElement>(hitNode);
    if (!canvas)
        return false;

    CheckedPtr renderer = canvas->renderer();
    RefPtr frameView = canvas->document().view();
    if (!renderer || !frameView || frameView->isScrollable())
        return false;

    auto visibleRect = frameView->visibleContentRect();
    auto canvasRect = intersection(renderer->absoluteBoundingBoxRect(), visibleRect);
    auto area = [](const WebCore::IntRect& rect) {
        return static_cast<float>(rect.width()) * rect.height();
    };
    if (visibleRect.isEmpty() || area(canvasRect) < minimumViewportCoverage * area(visibleRect))
        return false;

    auto listensForPresses = [](const WebCore::EventTarget& target) {
        return target.hasEventListeners(WebCore::eventNames().pointerdownEvent) || target.hasEventListeners(WebCore::eventNames().mousedownEvent);
    };

    for (RefPtr<WebCore::Element> element = canvas; element; element = element->parentElementInComposedTree()) {
        if (listensForPresses(*element))
            return true;
    }

    Ref document = canvas->document();
    if (listensForPresses(document))
        return true;

    RefPtr window = document->window();
    return window && listensForPresses(*window);
}

static constexpr float minimumComfortableDimension = 48;
static constexpr float hitAreaExpansion = 12.5;
static constexpr unsigned maximumARIASliderDepthBelowTrack = 3;

static WebCore::FloatPoint pointAdjustedIntoRect(WebCore::FloatPoint point, const WebCore::FloatRect& rect)
{
    auto adjustedCoordinate = [](float coordinate, float minimum, float maximum) {
        if (maximum - minimum >= minimumComfortableDimension)
            return coordinate;
        return coordinate >= minimum && coordinate < maximum ? coordinate : (minimum + maximum) / 2;
    };

    return {
        adjustedCoordinate(point.x(), rect.x(), rect.maxX()),
        adjustedCoordinate(point.y(), rect.y(), rect.maxY())
    };
}

static RefPtr<WebCore::Element> ariaSliderAtOrBelow(WebCore::Element& element, unsigned remainingDepth)
{
    if (isARIASlider(element))
        return &element;

    if (!remainingDepth)
        return nullptr;

    for (Ref child : WebCore::childrenOfType<WebCore::Element>(element)) {
        if (RefPtr slider = ariaSliderAtOrBelow(child, remainingDepth - 1))
            return slider;
    }

    return nullptr;
}

// Touching a slider track jumps the thumb there and starts a drag. It is difficult for touches to reliably hit
// tracks that are styled to be thin, c.f. the sliders in Adobe Photoshop Editor (rdar://186965160).
//
// The expansion follows SliderThumbElement::handleTouchStart() and reuses its constants, which
// match UISlider heuristics. That expands the thumb alone, whereas this covers the whole track.
//
// FIXME: Consider expanding this to other content that influences `prefersInteraction` in the
// gesture controller's _panShouldBeginAtLocation:?
static void nearbySliderPositionInformation(WebCore::LocalFrame& frame, WebCore::LocalFrameView& frameView, const WebCore::IntPoint& contentsPoint, InteractionInformationAtPosition& info)
{
    RefPtr document = frame.document();
    if (!document)
        return;

    WebCore::LayoutRect searchRect { contentsPoint, WebCore::LayoutSize { } };
    searchRect.inflate(WebCore::LayoutUnit { hitAreaExpansion });

    constexpr OptionSet searchHitType {
        WebCore::HitTestRequest::Type::ReadOnly,
        WebCore::HitTestRequest::Type::Active,
        WebCore::HitTestRequest::Type::AllowVisibleChildFrameContentOnly,
        WebCore::HitTestRequest::Type::DisallowUserAgentShadowContent,
        WebCore::HitTestRequest::Type::CollectMultipleElements,
        WebCore::HitTestRequest::Type::IncludeAllElementsUnderPoint,
    };

    WebCore::HitTestLocation location { searchRect };
    WebCore::HitTestResult result { location };
    document->hitTest(WebCore::HitTestRequest { searchHitType }, location, result);

    auto searchPoint = WebCore::FloatPoint { contentsPoint };

    RefPtr<WebCore::Node> nearestControl;
    bool nearestControlIsRangeInput = false;
    WebCore::FloatRect nearestBounds;
    float nearestDistance = std::numeric_limits<float>::max();

    for (Ref node : result.listBasedTestResult()) {
        CheckedPtr renderer = node->renderer();
        if (!renderer)
            continue;

        // Only controls too small to be hit reliably are expanded; anything already comfortably
        // sized is left to answer for itself, so the search cannot reach past a control that was
        // genuinely missed.
        auto bounds = WebCore::FloatRect { renderer->absoluteBoundingBoxRect(true) };
        bool isThin = bounds.width() < minimumComfortableDimension || bounds.height() < minimumComfortableDimension;

        bool nodeIsRangeInput = isRangeInput(node.ptr());
        RefPtr<WebCore::Element> ariaSlider;
        // Some sites (TikTok for example) label only the filled portion of a slider as an ARIA slider, not the whole track.
        // So, also accept thin elements that contain an ARIA slider close beneath them.
        if (RefPtr element = dynamicDowncast<WebCore::Element>(node); element && isThin && !nodeIsRangeInput)
            ariaSlider = ariaSliderAtOrBelow(*element, maximumARIASliderDepthBelowTrack);

        if (!nodeIsRangeInput && !ariaSlider)
            continue;

        auto hitArea = bounds;
        if (isThin)
            hitArea.inflate(hitAreaExpansion);

        if (!hitArea.contains(searchPoint))
            continue;

        // Aim directly at the slider in the skinny direction, but along the container in the longer dimension,
        // to minimize the distance that we drag the touch away from its origin.
        auto targetBounds = bounds;
        if (CheckedPtr sliderRenderer = ariaSlider ? ariaSlider->renderer() : nullptr) {
            auto sliderBounds = WebCore::FloatRect { sliderRenderer->absoluteBoundingBoxRect(true) };
            if (bounds.width() >= bounds.height())
                targetBounds = { bounds.x(), sliderBounds.y(), bounds.width(), sliderBounds.height() };
            else
                targetBounds = { sliderBounds.x(), bounds.y(), sliderBounds.width(), bounds.height() };
        }

        auto distance = WebCore::FloatSize {
            std::max(0.0f, std::max(targetBounds.x() - searchPoint.x(), searchPoint.x() - targetBounds.maxX())),
            std::max(0.0f, std::max(targetBounds.y() - searchPoint.y(), searchPoint.y() - targetBounds.maxY()))
        }.diagonalLength();

        if (distance >= nearestDistance)
            continue;

        nearestControl = node.ptr();
        nearestControlIsRangeInput = nodeIsRangeInput;
        nearestBounds = targetBounds;
        nearestDistance = distance;
    }

    if (!nearestControl)
        return;

    if (nearestControlIsRangeInput)
        info.isRangeInput = true;
    else
        info.isARIASlider = true;
    info.nearbySliderInteractionLocation = WebCore::roundedIntPoint(frameView.contentsToRootView(pointAdjustedIntoRect(searchPoint, nearestBounds)));
}
#endif

static void selectionPositionInformation(WebPage& page, WebCore::LocalFrame& localRoot, const InteractionInformationRequest& request, InteractionInformationAtPosition& info)
{
    // `request.point` is in the root-view coordinate space.

    RefPtr frameView = localRoot.view();
    if (!frameView)
        return;

    auto contentsPoint = frameView->rootViewToContents(request.point);

    constexpr OptionSet hitType {
        WebCore::HitTestRequest::Type::ReadOnly,
        WebCore::HitTestRequest::Type::Active,
        WebCore::HitTestRequest::Type::AllowVisibleChildFrameContentOnly
    };
    WebCore::HitTestResult result = localRoot.eventHandler().hitTestResultAtPoint(contentsPoint, hitType);
    RefPtr hitNode = result.innerNode();

    // Hit test could return HTMLHtmlElement that has no renderer, if the body is smaller than the document.
    if (!hitNode || !hitNode->renderer())
        return;

    CheckedPtr renderer = hitNode->renderer();

    info.selectability = ([&] {
        if (renderer->style().usedUserSelect() == WebCore::UserSelect::None)
            return InteractionInformationAtPosition::Selectability::UnselectableDueToUserSelectNoneOrQuirk;

        if (RefPtr element = dynamicDowncast<WebCore::Element>(*hitNode)) {
            if (WebPage::isAssistableElement(*element))
                return InteractionInformationAtPosition::Selectability::UnselectableDueToFocusableElement;

            if (hostVideoElementIgnoringImageOverlay(*hitNode))
                return InteractionInformationAtPosition::Selectability::UnselectableDueToMediaControls;
        }

        if (protect(hitNode->document())->quirks().shouldAvoidStartingSelectionOnMouseDownOverPointerCursor(*hitNode))
            return InteractionInformationAtPosition::Selectability::UnselectableDueToUserSelectNoneOrQuirk;

        return InteractionInformationAtPosition::Selectability::Selectable;
    })();
#if HAVE(APPKIT_GESTURES_SUPPORT)
    info.shouldTreatLongClickAsSecondaryClickQuirk = protect(hitNode->document())->quirks().shouldTreatLongClickAsSecondaryClick(*hitNode);
#endif
    info.isSelected = result.isSelected();
    info.isOverEditableContent = hitNode->isContentEditable();

    info.isOverSelectableText = info.isSelectable() && renderer->isRenderText() && hitNode->canStartSelection();

    if (info.isLink || info.isImage)
        return;

    boundsPositionInformation(*renderer, info);

    if (RefPtr element = dynamicDowncast<WebCore::Element>(*hitNode))
        info.idAttribute = element->getIdAttribute();

    if (RefPtr attachment = dynamicDowncast<WebCore::HTMLAttachmentElement>(*hitNode)) {
        info.isAttachment = true;
        info.title = attachment->attachmentTitle();
        linkIndicatorPositionInformation(page, *attachment, request, info);
        if (attachment->file())
            info.url = URL::fileURLWithFileSystemPath(attachment->file()->path());
    }

    for (RefPtr currentNode = hitNode; currentNode; currentNode = currentNode->parentOrShadowHostNode()) {
        CheckedPtr renderer = currentNode->renderer();
        if (!renderer)
            continue;

        CheckedRef style = renderer->style();
        if (style->userDrag() == WebCore::UserDrag::Element)
            info.isDHTMLDraggable = true;
        if (style->usedUserSelect() == WebCore::UserSelect::None && style->userDrag() == WebCore::UserDrag::Element)
            info.prefersDraggingOverTextSelection = true;

        if (!info.isColorInput) {
            if (RefPtr input = dynamicDowncast<WebCore::HTMLInputElement>(currentNode); input && input->isColorControl() && !input->isDisabledFormControl())
                info.isColorInput = true;
        }

        if (!info.isRangeInput)
            info.isRangeInput = isRangeInput(currentNode);

        if (info.prefersDraggingOverTextSelection || info.isDHTMLDraggable || info.isColorInput || info.isRangeInput)
            break;
    }

#if HAVE(APPKIT_GESTURES_SUPPORT)
    switch (renderer->style().cursorType()) {
    case WebCore::CursorType::EWResize:
    case WebCore::CursorType::NSResize:
    case WebCore::CursorType::ColumnResize:
    case WebCore::CursorType::RowResize:
        info.hasDirectionalResizeCursor = true;
        break;
    case WebCore::CursorType::Grab:
    case WebCore::CursorType::Grabbing:
    case WebCore::CursorType::Move:
    case WebCore::CursorType::AllScroll:
        info.hasGrabCursor = true;
        break;
    default:
        break;
    }

    if (CheckedPtr layerRenderer = dynamicDowncast<WebCore::RenderLayerModelObject>(renderer); layerRenderer && layerRenderer->hasLayer())
        info.isInResizeControl = protect(layerRenderer->layer())->isPointInResizeControl(WebCore::roundedIntPoint(result.localPoint()));

    constexpr auto allElementsHitType = hitType | OptionSet {
        WebCore::HitTestRequest::Type::CollectMultipleElements,
        WebCore::HitTestRequest::Type::IncludeAllElementsUnderPoint,
    };
    const auto allElementsResult = localRoot.eventHandler().hitTestResultAtPoint(contentsPoint, allElementsHitType);
    RefPtr<WebCore::HTMLVideoElement> videoUnderPoint;
    for (Ref node : allElementsResult.listBasedTestResult()) {
        if (!videoUnderPoint) {
            videoUnderPoint = hostVideoElementIgnoringImageOverlay(node.get());
            info.isOverVideo = !!videoUnderPoint;
        }

        if (!info.isRangeInput && !info.isARIASlider) {
            if (const RefPtr element = dynamicDowncast<WebCore::Element>(node))
                info.isARIASlider = isARIASlider(*element);
        }

        if (info.isOverVideo && (info.isRangeInput || info.isARIASlider))
            break;
    }

    if (videoUnderPoint && !info.isRangeInput && !info.isARIASlider)
        info.isCustomSlider = isCustomSlider(*hitNode, *videoUnderPoint);

    info.isPointerDrivenCanvas = isPointerDrivenCanvas(*hitNode);

    if (request.inputSource == WebEventInputSource::Touch)
        nearbySliderPositionInformation(localRoot, *frameView, contentsPoint, info);
#endif // HAVE(APPKIT_GESTURES_SUPPORT)

#if PLATFORM(MACCATALYST)
    bool isInsideFixedPosition;
    WebCore::VisiblePosition caretPosition(renderer->visiblePositionForPoint(contentsPoint, WebCore::HitTestSource::User));
    info.caretRect = frameView->contentsToRootView(caretPosition.absoluteCaretBounds(&isInsideFixedPosition));
#endif

#if ENABLE(MODEL_PROCESS)
    if (is<WebCore::HTMLModelElement>(*hitNode))
        info.prefersDraggingOverTextSelection = true;
#endif
}

static void textInteractionPositionInformation(WebCore::LocalFrame& localRoot, const WebCore::HTMLInputElement& input, const InteractionInformationRequest& request, InteractionInformationAtPosition& info)
{
    // `request.point` is in the root-view coordinate space.
    ASSERT(localRoot.isRootFrame());

    if (!input.list())
        return;

    constexpr OptionSet<WebCore::HitTestRequest::Type> hitType { WebCore::HitTestRequest::Type::ReadOnly, WebCore::HitTestRequest::Type::Active, WebCore::HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    RefPtr frameView = localRoot.view();
    if (!frameView)
        return;

    WebCore::HitTestResult result = localRoot.eventHandler().hitTestResultAtPoint(frameView->rootViewToContents(request.point), hitType);
    if (result.innerNode() == input.dataListButtonElement())
        info.preventTextInteraction = true;
}

static bool canForceCaretForPosition(const WebCore::VisiblePosition& position)
{
    RefPtr node = position.deepEquivalent().anchorNode();
    if (!node)
        return false;

    CheckedPtr renderer = node->renderer();
    CheckedPtr style = renderer ? &renderer->style() : nullptr;
    auto cursorType = style ? style->cursorType() : WebCore::CursorType::Auto;

    if (cursorType == WebCore::CursorType::Text)
        return true;

    if (cursorType != WebCore::CursorType::Auto)
        return false;

    if (node->hasEditableStyle())
        return true;

    if (!renderer)
        return false;

    return renderer->isRenderText() && node->canStartSelection();
}

static CursorContext cursorContext(const WebCore::HitTestResult& hitTestResult, const InteractionInformationRequest& request)
{
    CursorContext context;
    RefPtr frame = hitTestResult.innerNodeFrame();
    if (!frame)
        return context;

    // FIXME: Do we really need to set the cursor here if `includeCursorContext` is not set?
    context.cursor = frame->eventHandler().selectCursor(hitTestResult, false);

    if (!request.includeCursorContext)
        return context;

    RefPtr view = frame->view();
    if (!view)
        return context;

    RefPtr node = hitTestResult.innerNode();
    if (!node)
        return context;

    CheckedPtr renderer = node->renderer();
    if (!renderer)
        return context;

    while (renderer && !is<WebCore::RenderBlockFlow>(*renderer))
        renderer = renderer->parent();

    if (!renderer)
        return context;

    // FIXME: We should be able to retrieve this geometry information without
    // forcing the text to fall out of Simple Line Layout.
    CheckedRef blockFlow = downcast<WebCore::RenderBlockFlow>(*renderer);
    auto position = frame->visiblePositionForPoint(view->rootViewToContents(request.point));
    auto lineRect = position.absoluteSelectionBoundsForLine();
    bool isEditable = node->hasEditableStyle();

    if (isEditable)
        lineRect.setWidth(blockFlow->contentBoxWidth());

    context.isVerticalWritingMode = !renderer->isHorizontalWritingMode();
    context.lineCaretExtent = view->contentsToRootView(lineRect);

    auto cursorTypeIs = [](const auto& maybeCursor, auto type) {
        return maybeCursor.transform([type](const auto& cursor) {
            return cursor.type() == type;
        }).value_or(false);
    };

    bool lineContainsRequestPoint = context.lineCaretExtent.contains(request.point);
    // Force an I-beam cursor if the page didn't request a hand, and we're inside the bounds of the line.
    if (lineContainsRequestPoint && !cursorTypeIs(context.cursor, WebCore::Cursor::Type::Hand) && canForceCaretForPosition(position))
        context.cursor = WebCore::Cursor::fromType(WebCore::Cursor::Type::IBeam);

    if (!lineContainsRequestPoint && cursorTypeIs(context.cursor, WebCore::Cursor::Type::IBeam)) {
        auto approximateLineRectInContentCoordinates = renderer->absoluteBoundingBoxRect();
        approximateLineRectInContentCoordinates.setHeight(protect(renderer->style())->usedLineHeight());
        context.lineCaretExtent = view->contentsToRootView(approximateLineRectInContentCoordinates);
        if (!context.lineCaretExtent.contains(request.point) || !isEditable)
            context.lineCaretExtent.setY(request.point.y() - context.lineCaretExtent.height() / 2);
    }

    auto nodeShouldNotUseIBeam = ^(WebCore::Node* node) {
        if (!node)
            return false;
        WebCore::RenderObject *renderer = node->renderer();
        if (!renderer)
            return false;
        return is<WebCore::RenderReplaced>(*renderer);
    };

    const auto& deepPosition = position.deepEquivalent();
    context.shouldNotUseIBeamInEditableContent = nodeShouldNotUseIBeam(node) || nodeShouldNotUseIBeam(protect(deepPosition.computeNodeBeforePosition())) || nodeShouldNotUseIBeam(protect(deepPosition.computeNodeAfterPosition()));
    return context;
}

static void animationPositionInformation(WebPage& page, const InteractionInformationRequest& request, const WebCore::HitTestResult& hitTestResult, InteractionInformationAtPosition& info)
{
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    if (!request.gatherAnimations)
        return;

    for (const auto& node : hitTestResult.listBasedTestResult()) {
        RefPtr element = dynamicDowncast<WebCore::Element>(node.ptr());
        if (!element)
            continue;

        auto rendererAndImage = imageRendererAndImage(*element);
        if (!rendererAndImage)
            continue;

        Ref image = rendererAndImage->second;
        if (!image->isAnimated())
            continue;

        if (auto elementContext = page.contextForElement(*element))
            info.animationsAtPoint.append({ WTF::move(*elementContext), image->isAnimating() });
    }
#else
    UNUSED_PARAM(page);
    UNUSED_PARAM(request);
    UNUSED_PARAM(info);
#endif // ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
}

std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventDataForHitTestResult(const WebCore::HitTestResult& hitTestResult, WebCore::LocalFrameView& localRootView, const WebCore::IntPoint& pointInRootView)
{
    if (!hitTestResult.isOverWidget())
        return std::nullopt;

    RefPtr remoteFrame = dynamicDowncast<WebCore::RemoteFrame>(WebCore::EventHandler::subframeForTargetNode(protect(hitTestResult.targetNode()).get()));
    RefPtr remoteFrameView = remoteFrame ? remoteFrame->view() : nullptr;
    if (!remoteFrameView)
        return std::nullopt;

    WebCore::RemoteFrameGeometryTransformer transformer(remoteFrameView.releaseNonNull(), Ref { localRootView }, remoteFrame->frameID());
    return WebCore::RemoteUserInputEventData { remoteFrame->frameID(), transformer.transformToRemoteFrameCoordinates(WebCore::DoublePoint { pointInRootView }) };
}

Variant<InteractionInformationAtPosition, WebCore::RemoteUserInputEventData> positionInformationForWebPage(WebPage& page, WebCore::LocalFrame& localRoot, const InteractionInformationRequest& request)
{
    // `request.point` is in `localRoot`'s root-view coordinate space.
    ASSERT(localRoot.isRootFrame());

    InteractionInformationAtPosition info;
    info.request = request;

    WebCore::FloatPoint adjustedPoint;
    RefPtr localRootView = localRoot.view();
    if (!localRootView)
        return info;

    RefPtr nodeRespondingToClickEvents = localRoot.nodeRespondingToClickEvents(request.point, adjustedPoint);

    info.isContentEditable = nodeRespondingToClickEvents && nodeRespondingToClickEvents->isContentEditable();
    info.adjustedPointForNodeRespondingToClickEvents = adjustedPoint;

    if (request.includeHasDoubleClickHandler)
        info.hitNodeOrWindowHasDoubleClickListener = localRoot.nodeRespondingToDoubleClickEvent(request.point, adjustedPoint) || localRoot.windowWithDoubleClickEventListener();

    auto hitTestRequestTypes = OptionSet<WebCore::HitTestRequest::Type> {
        WebCore::HitTestRequest::Type::ReadOnly,
        WebCore::HitTestRequest::Type::AllowFrameScrollbars,
        WebCore::HitTestRequest::Type::AllowVisibleChildFrameContentOnly,
    };

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    if (request.gatherAnimations) {
        hitTestRequestTypes.add(WebCore::HitTestRequest::Type::IncludeAllElementsUnderPoint);
        hitTestRequestTypes.add(WebCore::HitTestRequest::Type::CollectMultipleElements);
    }
#endif // ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)

    auto& eventHandler = localRoot.eventHandler();

    auto hitTestPoint = localRootView->rootViewToContents(request.point);
    auto hitTestResult = eventHandler.hitTestResultAtPoint(hitTestPoint, hitTestRequestTypes);

    if (auto remoteUserInputEventData = remoteUserInputEventDataForHitTestResult(hitTestResult, *localRootView, request.point))
        return *remoteUserInputEventData;

#if ENABLE(PDF_PLUGIN)
    RefPtr pluginView = hitTestResult.isOverWidget() ? WebPage::pluginViewForFrame(WTF::protect(hitTestResult.innerNodeFrame())) : nullptr;
#endif

    info.cursorContext = [&] {
        if (request.includeCursorContext) {
#if ENABLE(PDF_PLUGIN) && PLATFORM(IOS_FAMILY)
            if (pluginView)
                return pluginView->cursorContext(request.point);
#endif
        }
        return cursorContext(hitTestResult, request);
    }();

    if (page.focusedElement())
        focusedElementPositionInformation(page, localRoot, *page.focusedElement(), request, info);

    RefPtr hitTestNode = hitTestResult.innerNonSharedNode();

#if ENABLE(MODEL_ELEMENT)
    // If the hit lands on a draggable <model>, let the model take precedence over any ancestor
    // <a rel="ar">. Without this, nodeRespondingToClickEvents walks up to the anchor (because
    // <model> has no inherent click listeners), which would mark this as a link and trigger the
    // link preview/context-menu interaction instead of the model's drag gesture on visionOS.
    if (RefPtr modelElement = dynamicDowncast<WebCore::HTMLModelElement>(hitTestNode); modelElement && modelElement->supportsDragging() && modelElement->model())
        nodeRespondingToClickEvents = WTF::move(modelElement);
#endif

    if (RefPtr element = dynamicDowncast<WebCore::Element>(nodeRespondingToClickEvents)) {
        elementPositionInformation(page, localRoot, *element, request, hitTestNode.get(), info);

        if (info.isLink && !info.isImage && request.includeSnapshot)
            info.image = page.shareableBitmapSnapshotForNode(*element);
    }

#if HAVE(APPKIT_GESTURES_SUPPORT) && ENABLE(TWO_PHASE_CLICKS)
    if (hitTestNode)
        info.isHoverActivatedByClick = page.isHoverActivatedByClick(*hitTestNode, request.point);
#endif

#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
    auto hitTestedImageOverlayHost = ([&]() -> RefPtr<WebCore::HTMLElement> {
        if (!hitTestNode || !info.isImageOverlayText)
            return nullptr;

        RefPtr htmlElement = dynamicDowncast<WebCore::HTMLElement>(hitTestNode->shadowHost());
        if (!htmlElement || !WebCore::ImageOverlay::hasOverlay(*htmlElement))
            return nullptr;

        return htmlElement;
    })();

    if (hitTestedImageOverlayHost)
        dataDetectorImageOverlayPositionInformation(*hitTestedImageOverlayHost, request, info);
#endif // ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)

    if (!info.isImage && request.includeImageData && hitTestNode) {
        if (auto video = hostVideoElementIgnoringImageOverlay(*hitTestNode))
            videoPositionInformation(page, *video, request, info);
        else if (RefPtr img = dynamicDowncast<WebCore::HTMLImageElement>(hitTestNode))
            imagePositionInformation(page, localRoot, *img, request, info);
    }

    animationPositionInformation(page, request, hitTestResult, info);
    selectionPositionInformation(page, localRoot, request, info);

    // Prevent the callout bar from showing when tapping on the datalist button.
    if (RefPtr input = dynamicDowncast<WebCore::HTMLInputElement>(nodeRespondingToClickEvents))
        textInteractionPositionInformation(localRoot, *input, request, info);

#if ENABLE(MODEL_PROCESS)
    if (RefPtr modelElement = dynamicDowncast<WebCore::HTMLModelElement>(hitTestNode)) {
        info.isInteractiveModel = modelElement->model() && modelElement->supportsStageModeInteraction();
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        if (info.isInteractiveModel && modelElement->isPresentedInVolumetricScene())
            info.isInteractiveModel = false;
#endif
    }
#elif ENABLE(MODEL_ELEMENT_STAGE_MODE)
    // There is no stage mode session in this configuration. Instead, the orbit is driven by mouse events
    // forwarded by HTMLModelElement to the model player. This behavior is gated behind `isInteractive`.
    if (RefPtr modelElement = dynamicDowncast<WebCore::HTMLModelElement>(hitTestNode))
        info.isInteractiveModel = modelElement->model() && modelElement->isInteractive();
#endif

#if ENABLE(SPATIAL_PORTAL) && ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)
    if (!info.isInteractiveModel) {
        RefPtr element = dynamicDowncast<WebCore::Element>(hitTestNode);
        info.isInteractiveModel = !!WebCore::SpatialPortalController::interactiveControllerForHitTestedElement(element);
    }
#endif

#if ENABLE(MODEL_ELEMENT)
    if (RefPtr modelElement = dynamicDowncast<WebCore::HTMLModelElement>(hitTestNode); modelElement && !modelElement->currentSrc().isEmpty())
        info.modelURL = modelElement->currentSrc();
#endif

#if ENABLE(PDF_PLUGIN) && PLATFORM(IOS_FAMILY)
    if (pluginView) {
        if (auto&& [url, bounds, textIndicator] = pluginView->linkDataAtPoint(request.point); !url.isEmpty()) {
            info.isLink = true;
            info.url = WTF::move(url);
            info.bounds = enclosingIntRect(bounds);
            info.textIndicator = WTF::move(textIndicator);
        }
        info.isInPlugin = true;
    }
#endif // ENABLE(PDF_PLUGIN) && PLATFORM(IOS_FAMILY)

#if ENABLE(PDF_PLUGIN) && HAVE(APPKIT_GESTURES_SUPPORT) && ENABLE(TWO_PHASE_CLICKS)
    if (RefPtr pluginElement = dynamicDowncast<WebCore::HTMLPlugInElement>(hitTestNode)) {
        if (RefPtr pluginView = dynamicDowncast<PluginView>(pluginElement->pluginWidget(WebCore::HTMLPlugInElement::PluginLoadingPolicy::DoNotLoad)))
            info.isOverSelectableText = info.isSelectable() && pluginView->hasSelectableTextAtPoint(request.point);
    }
#endif

    return info;
}

};

#endif // PLATFORM(COCOA)
