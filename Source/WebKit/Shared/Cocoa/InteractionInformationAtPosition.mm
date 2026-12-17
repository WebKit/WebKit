/*
 * Copyright (C) 2014-2018 Apple Inc. All rights reserved.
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
#import "InteractionInformationAtPosition.h"

#if PLATFORM(COCOA)

#import "ArgumentCodersCocoa.h"
#import <wtf/cocoa/VectorCocoa.h>
#import <pal/cocoa/DataDetectorsCoreSoftLink.h>

namespace WebKit {

InteractionInformationAtPosition::InteractionInformationAtPosition(
    InteractionInformationRequest&& request,
    bool canBeValid,
    std::optional<bool> hitNodeOrWindowHasDoubleClickListener,
    Selectability&& selectability,
    bool isSelected,
    bool isOverSelectableText,
    bool prefersDraggingOverTextSelection,
    bool isDHTMLDraggable,
    bool isColorInput,
    bool isRangeInput,
    bool isARIASlider,
    bool isCustomSlider,
    bool isPointerDrivenCanvas,
    bool hasDirectionalResizeCursor,
    bool hasGrabCursor,
    bool isInResizeControl,
    bool isHoverActivatedByClick,
    bool isOverVideo,
    bool isNearMarkedText,
#if PLATFORM(IOS_FAMILY)
    bool touchCalloutEnabled,
#endif
    bool isLink,
    bool isImage,
#if PLATFORM(IOS_FAMILY)
    bool hasSaveableImage,
#endif
#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    bool isInteractiveModel,
#endif
    bool isAttachment,
    bool isAnimatedImage,
    bool isAnimating,
    bool isPausedVideo,
    bool isElement,
    bool isContentEditable,
    bool isOverEditableContent,
    Markable<WebCore::ScrollingNodeID>&& containerScrollingNodeID,
#if ENABLE(DATA_DETECTION)
    bool isDataDetectorLink,
#endif
    bool preventTextInteraction,
    bool elementContainsImageOverlay,
    bool isImageOverlayText,
#if ENABLE(SPATIAL_IMAGE_DETECTION)
    bool isSpatialImage,
#endif
    bool isInPlugin,
#if PLATFORM(IOS_FAMILY)
    bool needsPointerTouchCompatibilityQuirk,
#endif
    bool shouldTreatLongClickAsSecondaryClickQuirk,
    WebCore::FloatPoint&& adjustedPointForNodeRespondingToClickEvents,
    std::optional<WebCore::IntPoint>&& nearbySliderInteractionLocation,
    URL&& url,
    URL&& imageURL,
    URL&& modelURL,
    String&& imageMIMEType,
    String&& title,
    String&& idAttribute,
    WebCore::IntRect&& bounds,
#if PLATFORM(MACCATALYST)
    WebCore::IntRect&& caretRect,
#endif
    RefPtr<WebCore::ShareableBitmap>&& image,
    String&& textBefore,
    String&& textAfter,
    CursorContext&& cursorContext,
    RefPtr<WebCore::TextIndicator>&& textIndicator,
#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
    String&& dataDetectorIdentifier,
    Vector<RetainPtr<DDScannerResult>>&& dataDetectorResults,
    WebCore::IntRect&& dataDetectorBounds,
#endif
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    Vector<WebCore::ElementAnimationContext>&& animationsAtPoint,
#endif
    std::optional<WebCore::ElementContext>&& elementContext,
    std::optional<WebCore::ElementContext>&& hostImageOrVideoElementContext
)
    : request(WTF::move(request))
    , canBeValid(canBeValid)
    , hitNodeOrWindowHasDoubleClickListener(hitNodeOrWindowHasDoubleClickListener)
    , selectability(selectability)
    , isSelected(isSelected)
    , isOverSelectableText(isOverSelectableText)
    , prefersDraggingOverTextSelection(prefersDraggingOverTextSelection)
    , isDHTMLDraggable(isDHTMLDraggable)
    , isColorInput(isColorInput)
    , isRangeInput(isRangeInput)
    , isARIASlider(isARIASlider)
    , isCustomSlider(isCustomSlider)
    , isPointerDrivenCanvas(isPointerDrivenCanvas)
    , hasDirectionalResizeCursor(hasDirectionalResizeCursor)
    , hasGrabCursor(hasGrabCursor)
    , isInResizeControl(isInResizeControl)
    , isHoverActivatedByClick(isHoverActivatedByClick)
    , isOverVideo(isOverVideo)
    , isNearMarkedText(isNearMarkedText)
#if PLATFORM(IOS_FAMILY)
    , touchCalloutEnabled(touchCalloutEnabled)
#endif
    , isLink(isLink)
    , isImage(isImage)
#if PLATFORM(IOS_FAMILY)
    , hasSaveableImage(hasSaveableImage)
#endif
#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    , isInteractiveModel(isInteractiveModel)
#endif
    , isAttachment(isAttachment)
    , isAnimatedImage(isAnimatedImage)
    , isAnimating(isAnimating)
    , isPausedVideo(isPausedVideo)
    , isElement(isElement)
    , isContentEditable(isContentEditable)
    , isOverEditableContent(isOverEditableContent)
    , containerScrollingNodeID(WTF::move(containerScrollingNodeID))
#if ENABLE(DATA_DETECTION)
    , isDataDetectorLink(isDataDetectorLink)
#endif
    , preventTextInteraction(preventTextInteraction)
    , elementContainsImageOverlay(elementContainsImageOverlay)
    , isImageOverlayText(isImageOverlayText)
#if ENABLE(SPATIAL_IMAGE_DETECTION)
    , isSpatialImage(isSpatialImage)
#endif
    , isInPlugin(isInPlugin)
#if PLATFORM(IOS_FAMILY)
    , needsPointerTouchCompatibilityQuirk(needsPointerTouchCompatibilityQuirk)
#endif
    , shouldTreatLongClickAsSecondaryClickQuirk(shouldTreatLongClickAsSecondaryClickQuirk)
    , adjustedPointForNodeRespondingToClickEvents(WTF::move(adjustedPointForNodeRespondingToClickEvents))
    , nearbySliderInteractionLocation(WTF::move(nearbySliderInteractionLocation))
    , url(WTF::move(url))
    , imageURL(WTF::move(imageURL))
    , modelURL(WTF::move(modelURL))
    , imageMIMEType(WTF::move(imageMIMEType))
    , title(WTF::move(title))
    , idAttribute(WTF::move(idAttribute))
    , bounds(WTF::move(bounds))
#if PLATFORM(MACCATALYST)
    , caretRect(WTF::move(caretRect))
#endif
    , image(WTF::move(image))
    , textBefore(WTF::move(textBefore))
    , textAfter(WTF::move(textAfter))
    , cursorContext(WTF::move(cursorContext))
    , textIndicator(WTF::move(textIndicator))
#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
    , dataDetectorIdentifier(WTF::move(dataDetectorIdentifier))
    , dataDetectorResults(createNSArray(WTF::move(dataDetectorResults), [](RetainPtr<DDScannerResult>&& result) { return result.get(); }))
    , dataDetectorBounds(WTF::move(dataDetectorBounds))
#endif
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    , animationsAtPoint(WTF::move(animationsAtPoint))
#endif
    , elementContext(WTF::move(elementContext))
    , hostImageOrVideoElementContext(WTF::move(hostImageOrVideoElementContext))
{
}

void InteractionInformationAtPosition::mergeCompatibleOptionalInformation(const InteractionInformationAtPosition& oldInformation)
{
    if (oldInformation.request.point != request.point)
        return;

    if (oldInformation.request.includeSnapshot && !request.includeSnapshot)
        image = oldInformation.image;

    if (oldInformation.request.includeLinkIndicator && !request.includeLinkIndicator)
        textIndicator = oldInformation.textIndicator;
}

#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
Vector<RetainPtr<DDScannerResult>> InteractionInformationAtPosition::serializableDataDetectorResults() const
{
    return makeVector(dataDetectorResults.get(), [](DDScannerResult *result) {
        return std::optional(RetainPtr<DDScannerResult>(result));
    });
}
#endif // ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)

}

#endif // PLATFORM(COCOA)
