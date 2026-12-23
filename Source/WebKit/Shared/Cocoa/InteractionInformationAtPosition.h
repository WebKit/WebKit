/*
 * Copyright (C) 2014 Apple Inc. All rights reserved.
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

#pragma once

#include <wtf/Platform.h>

#if PLATFORM(COCOA)

#include "CursorContext.h"
#include "InteractionInformationRequest.h"
#include "WebKitSharedExportMacros.h"
#include <WebCore/ElementAnimationContext.h>
#include <WebCore/ElementContext.h>
#include <WebCore/IntPoint.h>
#include <WebCore/ScrollTypes.h>
#include <WebCore/SelectionGeometry.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/TextIndicator.h>
#include <wtf/URL.h>
#include <wtf/text/WTFString.h>

OBJC_CLASS NSArray;
OBJC_CLASS DDScannerResult;

namespace WebKit {

struct InteractionInformationAtPosition {
    static InteractionInformationAtPosition invalidInformation()
    {
        InteractionInformationAtPosition response;
        response.canBeValid = false;
        return response;
    }

    enum class Selectability : uint8_t {
        Selectable,
        UnselectableDueToFocusableElement,
        UnselectableDueToUserSelectNoneOrQuirk,
        UnselectableDueToMediaControls,
    };

    InteractionInformationAtPosition() = default;
    InteractionInformationAtPosition(
        InteractionInformationRequest&&,
        bool canBeValid,
        std::optional<bool> hitNodeOrWindowHasDoubleClickListener,
        Selectability&&,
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
        URL&&,
        URL&& imageURL,
        URL&& modelURL,
        String&& imageMIMEType,
        String&& title,
        String&& idAttribute,
        WebCore::IntRect&& bounds,
#if PLATFORM(MACCATALYST)
        WebCore::IntRect&& caretRect,
#endif
        RefPtr<WebCore::ShareableBitmap>&&,
        String&& textBefore,
        String&& textAfter,
        CursorContext&&,
        RefPtr<WebCore::TextIndicator>&&,
#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
        String&& dataDetectorIdentifier,
        Vector<RetainPtr<DDScannerResult>>&&,
        WebCore::IntRect&& dataDetectorBounds,
#endif
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
        Vector<WebCore::ElementAnimationContext>&& animationsAtPoint,
#endif
        std::optional<WebCore::ElementContext>&&,
        std::optional<WebCore::ElementContext>&& hostImageOrVideoElementContext
);

    InteractionInformationRequest request;

    bool canBeValid { true };
    std::optional<bool> hitNodeOrWindowHasDoubleClickListener;

    Selectability selectability { Selectability::Selectable };

    bool isSelected { false };
    bool isOverSelectableText { false };
    bool prefersDraggingOverTextSelection { false };
    bool isDHTMLDraggable { false };
    bool isColorInput { false };
    bool isRangeInput { false };
    bool isARIASlider { false };
    bool isCustomSlider { false };
    bool isPointerDrivenCanvas { false };

    // `cursor` at the hit node is an axis-specific resize cursor (`ew-resize`, `ns-resize`, `col-resize`, `row-resize`).
    // Web content uses this to mark something that is manipulated by dragging along that axis -- a slider, for example.
    bool hasDirectionalResizeCursor { false };

    // `cursor` at the hit node says that it can be dragged in any direction (`grab`, `grabbing`, `move`, `all-scroll`).
    // Web content uses this to mark something that is moved by dragging it -- a map, for example.
    bool hasGrabCursor { false };

    bool isInResizeControl { false };

    bool isHoverActivatedByClick { false };

    bool isOverVideo { false };

    bool isNearMarkedText { false };
#if PLATFORM(IOS_FAMILY)
    bool touchCalloutEnabled { true };
#endif
    bool isLink { false };
    bool isImage { false };
#if PLATFORM(IOS_FAMILY)
    bool hasSaveableImage { false };
#endif
#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    bool isInteractiveModel { false };
#endif
    bool isAttachment { false };
    bool isAnimatedImage { false };
    bool isAnimating { false };
    bool isPausedVideo { false };
    bool isElement { false };
    bool isContentEditable { false };
    bool isOverEditableContent { false };
    Markable<WebCore::ScrollingNodeID> containerScrollingNodeID;
#if ENABLE(DATA_DETECTION)
    bool isDataDetectorLink { false };
#endif
    bool preventTextInteraction { false };
    bool elementContainsImageOverlay { false };
    bool isImageOverlayText { false };
#if ENABLE(SPATIAL_IMAGE_DETECTION)
    bool isSpatialImage { false };
#endif
    bool isInPlugin { false };
#if PLATFORM(IOS_FAMILY)
    bool needsPointerTouchCompatibilityQuirk { false };
#endif
    bool shouldTreatLongClickAsSecondaryClickQuirk { false };
    WebCore::FloatPoint adjustedPointForNodeRespondingToClickEvents;

    // Where a touch near a slider that is too thin to reliably hit should interact with it instead, in root view coordinates.
    std::optional<WebCore::IntPoint> nearbySliderInteractionLocation;

    URL url;
    URL imageURL;
    URL modelURL;
    String imageMIMEType;
    String title;
    String idAttribute;
    WebCore::IntRect bounds;
#if PLATFORM(MACCATALYST)
    WebCore::IntRect caretRect;
#endif
    RefPtr<WebCore::ShareableBitmap> image;
    String textBefore;
    String textAfter;

    CursorContext cursorContext;

    RefPtr<WebCore::TextIndicator> textIndicator;
#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
    String dataDetectorIdentifier;
    RetainPtr<NSArray> dataDetectorResults;
    WebCore::IntRect dataDetectorBounds;
#endif

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    Vector<WebCore::ElementAnimationContext> animationsAtPoint;
#endif

    std::optional<WebCore::ElementContext> elementContext;
    std::optional<WebCore::ElementContext> hostImageOrVideoElementContext;

    // Copy compatible optional bits forward (for example, if we have a InteractionInformationAtPosition
    // with snapshots in it, and perform another request for the same point without requesting the snapshots,
    // we can fetch the cheap information and copy the snapshots into the new response).
    WEBKIT_SHARED_EXPORT void mergeCompatibleOptionalInformation(const InteractionInformationAtPosition& oldInformation);

    bool isSelectable() const { return selectability == Selectability::Selectable; }

    // A focusable element can still hold selectable text: a `contenteditable` host the hit landed on
    // directly, or a text form control, whose value lives in a shadow tree.
    bool isFocusableWithSelectableText() const
    {
        return selectability == Selectability::UnselectableDueToFocusableElement && isOverEditableContent;
    }
#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
    Vector<RetainPtr<DDScannerResult>> serializableDataDetectorResults() const;
#endif
};

} // namespace WebKit

#endif // PLATFORM(COCOA)
