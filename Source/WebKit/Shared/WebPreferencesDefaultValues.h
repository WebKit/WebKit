/*
 * Copyright (C) 2010-2020 Apple Inc. All rights reserved.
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

#include "WebKitSharedExportMacros.h"
#include <wtf/Forward.h>

#if PLATFORM(IOS_FAMILY)
#define EXPERIMENTAL_FULLSCREEN_API_HIDDEN false
#else
#define EXPERIMENTAL_FULLSCREEN_API_HIDDEN true
#endif

// FIXME: https://bugs.webkit.org/show_bug.cgi?id=269475 - this should not be needed
#if defined(ENABLE_WEBGPU_BY_DEFAULT) && ENABLE_WEBGPU_BY_DEFAULT
#define Webgpu_feature_status Stable
#else
#define Webgpu_feature_status Unstable
#endif

#if defined(ENABLE_WEBGPU_BY_DEFAULT) && ENABLE_WEBGPU_BY_DEFAULT && defined(HAVE_SUPPORT_HDR_DISPLAY) && HAVE_SUPPORT_HDR_DISPLAY
#define Webgpuhdr_feature_status Stable
#else
#define Webgpuhdr_feature_status Preview
#endif

#if defined(ENABLE_SUPPORT_HDR_DISPLAY_BY_DEFAULT) && ENABLE_SUPPORT_HDR_DISPLAY_BY_DEFAULT && defined(HAVE_SUPPORT_HDR_DISPLAY) && HAVE_SUPPORT_HDR_DISPLAY
#define Supporthdrdisplay_feature_status Stable
#else
#define Supporthdrdisplay_feature_status Testable
#endif

#if defined(ENABLE_HDR_2D_CANVAS_BY_DEFAULT) && ENABLE_HDR_2D_CANVAS_BY_DEFAULT && defined(HAVE_SUPPORT_HDR_DISPLAY) && HAVE_SUPPORT_HDR_DISPLAY
#define Supporthdr2dcanvas_feature_status Stable
#else
#define Supporthdr2dcanvas_feature_status Testable
#endif

#if defined(ENABLE_WEBXR_LAYERS) && ENABLE_WEBXR_LAYERS && USE(OPENXR)
#define Webxr_layers_feature_status Testable
#else
#define Webxr_layers_feature_status Unstable
#endif

#if defined(ENABLE_WEBXR_WEBGPU) && ENABLE_WEBXR_WEBGPU && PLATFORM(VISION)
#define Webgpu_webxr_feature_status Stable
#elif defined(ENABLE_WEBXR_WEBGPU) && ENABLE_WEBXR_WEBGPU
#define Webgpu_webxr_feature_status Testable
#else
#define Webgpu_webxr_feature_status Unstable
#endif

#if defined(ENABLE_WEBXR) && ENABLE_WEBXR && PLATFORM(MAC)
#define Webxr_feature_status Preview
#elif defined(ENABLE_WEBXR) && ENABLE_WEBXR
#define Webxr_feature_status Stable
#else
#define Webxr_feature_status Unstable
#endif

#if defined(ENABLE_UNPREFIXED_BACKDROP_FILTER) && ENABLE_UNPREFIXED_BACKDROP_FILTER
#define Backdropfilter_feature_status Stable
#else
#define Backdropfilter_feature_status Testable
#endif

#if defined(ENABLE_LINK_TRACKING_PROTECTION) && ENABLE_LINK_TRACKING_PROTECTION
#define Linktrackingprotection_feature_status Stable
#else
#define Linktrackingprotection_feature_status Preview
#endif

#if defined(ENABLE_MODEL_ELEMENT) && ENABLE_MODEL_ELEMENT && (PLATFORM(VISION) || ENABLE(GPU_PROCESS_MODEL))
#define Modelelement_feature_status Stable
#else
#define Modelelement_feature_status Testable
#endif

#if HAVE(USD_STL)
#define Modelelementstl_feature_status Stable
#else
#define Modelelementstl_feature_status Preview
#endif

#if HAVE(PANORAMA_ENVIRONMENT)
#define Imageelementimmersive_feature_status Stable
#else
#define Imageelementimmersive_feature_status Unstable
#endif

#if defined(ENABLE_UNIFIED_MODEL_RENDERING) && ENABLE_UNIFIED_MODEL_RENDERING
#define Unifiedmodelrendering_feature_status Internal
#else
#define Unifiedmodelrendering_feature_status Unstable
#endif

#if HAVE(ISIMAGEDESCRIPTOR_DOWNLOAD_VARIANT)
#define Attachmentinlineprogress_feature_status Stable
#else
#define Attachmentinlineprogress_feature_status Unstable
#endif

namespace WebKit {

#if HAVE(LIQUID_GLASS)
WEBKIT_SHARED_EXPORT bool isLiquidGlassEnabled();
WEBKIT_SHARED_EXPORT void setLiquidGlassEnabled(bool);
#endif

#if PLATFORM(IOS_FAMILY)
WEBKIT_SHARED_EXPORT bool defaultPassiveTouchListenersAsDefaultOnDocument();
WEBKIT_SHARED_EXPORT bool defaultShouldPrintBackgrounds();
WEBKIT_SHARED_EXPORT bool defaultUseAsyncUIKitInteractions();
WEBKIT_SHARED_EXPORT bool defaultWriteRichTextDataWhenCopyingOrDragging();
WEBKIT_SHARED_EXPORT bool defaultTextAutosizingUsesIdempotentMode();
#endif

#if ENABLE(FULLSCREEN_API)
NODELETE WEBKIT_SHARED_EXPORT bool defaultVideoFullscreenRequiresElementFullscreen();
#endif

#if PLATFORM(MAC)
WEBKIT_SHARED_EXPORT bool defaultScrollAnimatorEnabled();
WEBKIT_SHARED_EXPORT bool defaultPassiveWheelListenersAsDefaultOnDocument();
WEBKIT_SHARED_EXPORT bool defaultWheelEventGesturesBecomeNonBlocking();
WEBKIT_SHARED_EXPORT bool defaultAppleMailPaginationQuirkEnabled();
WEBKIT_SHARED_EXPORT bool defaultTextInputClientSelectionUpdatesEnabled();
#endif

#if ENABLE(MEDIA_STREAM)
NODELETE WEBKIT_SHARED_EXPORT bool defaultCaptureAudioInGPUProcessEnabled();
NODELETE WEBKIT_SHARED_EXPORT bool defaultManageCaptureStatusBarInGPUProcessEnabled();
NODELETE WEBKIT_SHARED_EXPORT double defaultInactiveMediaCaptureStreamRepromptWithoutUserGestureIntervalInMinutes();
#endif

#if ENABLE(MEDIA_SOURCE) && PLATFORM(IOS_FAMILY)
WEBKIT_SHARED_EXPORT bool defaultMediaSourceEnabled();
#endif

#if ENABLE(MEDIA_SOURCE)
NODELETE WEBKIT_SHARED_EXPORT bool defaultManagedMediaSourceEnabled();
NODELETE WEBKIT_SHARED_EXPORT bool defaultMediaSourcePrefersDecompressionSession();
#if ENABLE(WIRELESS_PLAYBACK_TARGET)
NODELETE WEBKIT_SHARED_EXPORT bool defaultManagedMediaSourceNeedsAirPlay();
#endif
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
WEBKIT_SHARED_EXPORT bool defaultMediaSessionCoordinatorEnabled();
#endif

#if ENABLE(IMAGE_ANALYSIS)
WEBKIT_SHARED_EXPORT bool defaultTextRecognitionInVideosEnabled();
WEBKIT_SHARED_EXPORT bool defaultVisualTranslationEnabled();
WEBKIT_SHARED_EXPORT bool defaultRemoveBackgroundEnabled();
#endif

#if ENABLE(GAMEPAD)
NODELETE WEBKIT_SHARED_EXPORT bool defaultGamepadVibrationActuatorEnabled();
#endif

#if ENABLE(WEB_AUTHN)
NODELETE WEBKIT_SHARED_EXPORT bool defaultDigitalCredentialsEnabled();
#endif

#if ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
WEBKIT_SHARED_EXPORT bool uiProcessMayPresentDigitalCredentials();
#endif

#if ENABLE(APPLE_PAY) && PLATFORM(APPLETV)
WEBKIT_SHARED_EXPORT bool defaultApplePayEnabled();
#endif

#if HAVE(AVEXPERIENCECONTROLLER)
WEBKIT_SHARED_EXPORT bool defaultAVExperienceControllerFullscreenEnabled();
#endif

#if PLATFORM(IOS_FAMILY)
WEBKIT_SHARED_EXPORT bool defaultAutomaticLiveResizeEnabled();
WEBKIT_SHARED_EXPORT bool defaultAutomaticallyAdjustsViewScaleUsingMinimumEffectiveDeviceWidth();
double defaultLayoutViewportHeightExpansionFactor();
WEBKIT_SHARED_EXPORT bool defaultVisuallyContiguousBidiTextSelectionEnabled();
WEBKIT_SHARED_EXPORT bool defaultBidiContentAwarePasteEnabled();
#endif

#if PLATFORM(COCOA)
WEBKIT_SHARED_EXPORT bool defaultExtendedProofreadingEnabled();
#endif

#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
WEBKIT_SHARED_EXPORT bool defaultApplePayDelegatedWebCheckoutEnabled();
#endif

WEBKIT_SHARED_EXPORT bool defaultRunningBoardThrottlingEnabled();
WEBKIT_SHARED_EXPORT bool defaultShouldDropNearSuspendedAssertionAfterDelay();
WEBKIT_SHARED_EXPORT bool defaultShouldTakeNearSuspendedAssertion();
WEBKIT_SHARED_EXPORT bool defaultShowModalDialogEnabled();
NODELETE WEBKIT_SHARED_EXPORT bool defaultLinearMediaPlayerEnabled();
WEBKIT_SHARED_EXPORT bool defaultUnloadEventEnabled();

NODELETE WEBKIT_SHARED_EXPORT bool defaultShouldEnableScreenOrientationAPI();
WEBKIT_SHARED_EXPORT bool defaultPopoverAttributeEnabled();
bool defaultUseGPUProcessForDOMRenderingEnabled();
NODELETE WEBKIT_SHARED_EXPORT unsigned defaultMaximumNestedInlineFormattingContextCount();

#if USE(LIBWEBRTC)
WEBKIT_SHARED_EXPORT bool defaultPeerConnectionEnabledAvailable();
#endif
NODELETE WEBKIT_SHARED_EXPORT bool defaultWebRTCSocketsServiceClassEnabled();

#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)
NODELETE WEBKIT_SHARED_EXPORT bool defaultHorizontalBannerViewOverlaysEnabled();
#endif

#if ENABLE(DEVICE_ORIENTATION)
NODELETE WEBKIT_SHARED_EXPORT bool defaultDeviceOrientationPermissionAPIEnabled();
#endif

#if PLATFORM(APPLETV)
WEBKIT_SHARED_EXPORT bool defaultRequiresPageVisibilityForVideoToBeNowPlaying();
#endif

NODELETE WEBKIT_SHARED_EXPORT bool defaultRequiresUserGestureToStartAudiblePlaybackWhenHidden();

NODELETE WEBKIT_SHARED_EXPORT bool defaultCookieStoreAPIEnabled();

WEBKIT_SHARED_EXPORT bool defaultCompressionDictionaryEnabled();

WEBKIT_SHARED_EXPORT bool defaultContentInsetBackgroundFillEnabled();
NODELETE WEBKIT_SHARED_EXPORT bool defaultTopContentInsetBackgroundCanChangeAfterScrolling();

#if ENABLE(SCREEN_TIME)
WEBKIT_SHARED_EXPORT bool defaultScreenTimeEnabled();
#endif

#if ENABLE(CONTENT_EXTENSIONS)
WEBKIT_SHARED_EXPORT bool defaultIFrameResourceMonitoringEnabled();
#endif

WEBKIT_SHARED_EXPORT bool defaultSearchInputResultsAttributeEnabled();
WEBKIT_SHARED_EXPORT bool defaultSiteIsolationEnabled();

#if HAVE(SPATIAL_AUDIO_EXPERIENCE)
WEBKIT_SHARED_EXPORT bool defaultPreferSpatialAudioExperience();
#endif

NODELETE WEBKIT_SHARED_EXPORT bool defaultRTCEncodedStreamsQuirkEnabled();

WEBKIT_SHARED_EXPORT bool defaultMutationEventsEnabled();

#if PLATFORM(COCOA)
WEBKIT_SHARED_EXPORT bool isSafariOrWebApp();
#endif

WEBKIT_SHARED_EXPORT bool defaultTrustedTypesEnabled();

NODELETE WEBKIT_SHARED_EXPORT bool defaultGetBoundingClientRectZoomedEnabled();
NODELETE WEBKIT_SHARED_EXPORT bool defaultFacebookLiveRecordingQuirkEnabled();
WEBKIT_SHARED_EXPORT bool defaultFontFaceSetConstructorEnabled();

#if HAVE(MATERIAL_HOSTING)
WEBKIT_SHARED_EXPORT bool defaultHostedBlurMaterialInMediaControlsEnabled();
#endif

WEBKIT_SHARED_EXPORT bool defaultIOSurfaceLosslessCompressionEnabled();

#if ENABLE(UNIFIED_PDF)
WEBKIT_SHARED_EXPORT bool defaultUnifiedPDFEnabled();
#endif

NODELETE WEBKIT_SHARED_EXPORT bool defaultScrollbarColorEnabled();

NODELETE bool defaultAllowMultipleCommitLayerTreePending();

#if ENABLE(VIDEO)
WEBKIT_SHARED_EXPORT bool defaultCaptionDisplaySettingsEnabled();
#endif

#if ENABLE(PHONE_NUMBER_POSSESSION)
WEBKIT_SHARED_EXPORT bool defaultPhoneNumberPossessionEnabled();
#endif

#if ENABLE(MEDIA_STREAM)
NODELETE WEBKIT_SHARED_EXPORT bool defaultShouldEnableScreenCapture();
#endif

#if ENABLE(CONTENT_CHANGE_OBSERVER)
WEBKIT_SHARED_EXPORT bool defaultContentChangeObserverEnabled();
#endif

#if HAVE(WEBCONTENTRESTRICTIONS_ASK_TO)
NODELETE WEBKIT_SHARED_EXPORT bool defaultWebContentRestrictionsAskToEnabled();
#endif

WEBKIT_SHARED_EXPORT bool defaultWebTransportEnabled();

WEBKIT_SHARED_EXPORT bool defaultExemptAllowlistedCookiesFromItp();

} // namespace WebKit
