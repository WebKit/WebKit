/*
 * Copyright (C) 2018-2025 Apple Inc. All rights reserved.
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
#include "WebPreferencesDefaultValues.h"

#include <WebCore/SettingsBase.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(APPLETV)
#include <pal/system/ios/Device.h>
#endif

#if PLATFORM(COCOA)
#include "DefaultWebBrowserChecks.h"
#include "NetworkSoftLink.h"
#include <wtf/NumberOfCores.h>
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#if PLATFORM(IOS_FAMILY)
#import <pal/system/ios/Device.h>
#import <pal/system/ios/UserInterfaceIdiom.h>
#endif
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR) || HAVE(DIGITAL_CREDENTIALS_UI)
#import "WebProcess.h"
#import <wtf/cocoa/Entitlements.h>
#endif

#if USE(LIBWEBRTC)
#include <WebCore/LibWebRTCProvider.h>
#endif

#if USE(APPLE_INTERNAL_SDK)
#include <WebKitAdditions/WebPreferencesDefaultValuesAdditions.h>
#endif

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/DeprecatedGlobalSettingsAdditions.cpp>)
#include <WebKitAdditions/DeprecatedGlobalSettingsAdditions.cpp>
#endif

namespace WebKit {

#if PLATFORM(IOS_FAMILY)

bool defaultPassiveTouchListenersAsDefaultOnDocument()
{
    static bool result = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DefaultsToPassiveTouchListenersOnDocument);
    return result;
}

bool defaultShouldPrintBackgrounds()
{
    static bool result = !linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DefaultsToExcludingBackgroundsWhenPrinting);
    return result;
}

#endif

#if ENABLE(FULLSCREEN_API)

SUPPRESS_NODELETE bool defaultVideoFullscreenRequiresElementFullscreen()
{
#if PLATFORM(APPLETV)
    if (PAL::deviceClassIsHomeView())
        return true;
#endif

#if PLATFORM(IOS_FAMILY)
    if (PAL::currentUserInterfaceIdiomIsVision())
        return true;
#endif

    return false;
}

#endif

#if PLATFORM(MAC)

bool defaultPassiveWheelListenersAsDefaultOnDocument()
{
    static bool result = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DefaultsToPassiveWheelListenersOnDocument);
    return result;
}

bool defaultWheelEventGesturesBecomeNonBlocking()
{
    static bool result = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::AllowsWheelEventGesturesToBecomeNonBlocking);
    return result;
}

bool defaultAppleMailPaginationQuirkEnabled()
{
    return WTF::MacApplication::isAppleMail();
}

#endif

#if ENABLE(MEDIA_STREAM)
bool defaultCaptureAudioInGPUProcessEnabled()
{
#if ENABLE(GPU_PROCESS_BY_DEFAULT)
    return true;
#else
    return false;
#endif
}

SUPPRESS_NODELETE bool defaultManageCaptureStatusBarInGPUProcessEnabled()
{
#if PLATFORM(IOS_FAMILY)
    // FIXME: Enable by default for all applications.
    return !WTF::IOSApplication::isMobileSafari() && !WTF::IOSApplication::isSafariViewService();
#else
    return false;
#endif
}

SUPPRESS_NODELETE double defaultInactiveMediaCaptureStreamRepromptWithoutUserGestureIntervalInMinutes()
{
    constexpr double inactiveMediaCaptureStreamRepromptIntervalForDesktop = 10;

#if PLATFORM(IOS_FAMILY)
    constexpr double inactiveMediaCaptureStreamRepromptIntervalForiOS = 1;
    if (!PAL::currentUserInterfaceIdiomIsDesktop())
        return inactiveMediaCaptureStreamRepromptIntervalForiOS;
#endif

    return inactiveMediaCaptureStreamRepromptIntervalForDesktop;
}

#endif // ENABLE(MEDIA_STREAM)

#if ENABLE(MEDIA_SOURCE)
bool defaultManagedMediaSourceEnabled()
{
#if PLATFORM(COCOA) || PLATFORM(GTK) || PLATFORM(WPE)
    return true;
#else
    return false;
#endif
}

bool defaultMediaSourcePrefersDecompressionSession()
{
#if CPU(X86_64) || CPU(X86)
    return false;
#else
    return true;
#endif
}
#endif

#if ENABLE(MEDIA_SOURCE) && ENABLE(WIRELESS_PLAYBACK_TARGET)
bool defaultManagedMediaSourceNeedsAirPlay()
{
#if PLATFORM(IOS_FAMILY) || PLATFORM(MAC)
    return true;
#else
    return false;
#endif
}
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
bool defaultMediaSessionCoordinatorEnabled()
{
    static bool enabled = [] {
        if (isInWebProcess())
            return WebProcess::singleton().parentProcessHasEntitlement("com.apple.developer.group-session.urlactivity"_s);
        return WTF::processHasEntitlement("com.apple.developer.group-session.urlactivity"_s);
    }();
    return enabled;
}
#endif

bool defaultRunningBoardThrottlingEnabled()
{
#if PLATFORM(MAC)
    static bool newSDK = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::RunningBoardThrottling);
    return newSDK;
#else
    return false;
#endif
}

bool defaultShouldDropNearSuspendedAssertionAfterDelay()
{
#if PLATFORM(COCOA)
    static bool newSDK = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::FullySuspendsBackgroundContent);
    return newSDK;
#else
    return false;
#endif
}

bool defaultShouldTakeNearSuspendedAssertion()
{
#if PLATFORM(COCOA)
    static bool newSDK = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::FullySuspendsBackgroundContentImmediately);
    return !newSDK;
#else
    return true;
#endif
}

bool defaultLinearMediaPlayerEnabled()
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    return PAL::currentUserInterfaceIdiomIsVision();
#else
    return false;
#endif
}

bool defaultShowModalDialogEnabled()
{
#if PLATFORM(COCOA)
    static bool newSDK = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::NoShowModalDialog);
    return !newSDK;
#else
    return false;
#endif
}

bool defaultUnloadEventEnabled()
{
#if PLATFORM(COCOA)
    static bool newSDK = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::NoUnloadEvent);
    return !newSDK;
#else
    return true;
#endif
}

#if ENABLE(GAMEPAD)
bool defaultGamepadVibrationActuatorEnabled()
{
#if HAVE(WIDE_GAMECONTROLLER_SUPPORT) || ENABLE(WPE_PLATFORM) || PLATFORM(GTK)
    return true;
#else
    return false;
#endif
}
#endif

#if ENABLE(WEB_AUTHN)
SUPPRESS_NODELETE bool defaultDigitalCredentialsEnabled()
{
#if HAVE(DIGITAL_CREDENTIALS_UI)
    static bool enabled = [] {
        auto entitlementChecker = [inWebProcess = isInWebProcess()](auto entitlement) {
            if (inWebProcess)
                return WebProcess::singleton().parentProcessHasEntitlement(entitlement);
            return WTF::processHasEntitlement(entitlement);
        };
        return entitlementChecker("com.apple.developer.web-browser"_s) || entitlementChecker("com.apple.developer.identity-document-services.web-presentment-controller"_s);
    }();
    return enabled;
#else
    return false;
#endif
}
#endif

SUPPRESS_NODELETE bool defaultShouldEnableScreenOrientationAPI()
{
#if PLATFORM(MAC)
    return true;
#elif PLATFORM(IOS_FAMILY)
    static bool shouldEnableScreenOrientationAPI = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::ScreenOrientationAPIEnabled) || WTF::IOSApplication::isHoYoLAB();
    return shouldEnableScreenOrientationAPI;
#else
    return false;
#endif
}

SUPPRESS_NODELETE unsigned defaultMaximumNestedInlineFormattingContextCount()
{
#if PLATFORM(IOS)
    // Mail renders messages from clients that nest markup pathologically, in processes with small stacks.
    if (WTF::IOSApplication::isMaild() || WTF::IOSApplication::isMobileMail())
        return 100;
#endif
    return WebCore::SettingsBase::defaultMaximumRenderTreeDepth;
}

#if USE(LIBWEBRTC)
bool defaultPeerConnectionEnabledAvailable()
{
    // This helper function avoid an expensive header include in WebPreferences.h
    return WebCore::WebRTCProvider::webRTCAvailable();
}
#endif

bool defaultWebRTCSocketsServiceClassEnabled()
{
#if ENABLE(WEBRTC_SOCKETS_SERVICECLASS_ENABLED)
    return true;
#else
    return false;
#endif
}

bool defaultPopoverAttributeEnabled()
{
#if PLATFORM(COCOA)
    static bool newSDK = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::PopoverAttributeEnabled);
    return newSDK;
#else
    return true;
#endif
}

bool defaultUseGPUProcessForDOMRenderingEnabled()
{
#if USE(GRAPHICS_LAYER_WC)
    return true;
#endif

    return false;
}

#if ENABLE(DEVICE_ORIENTATION)
SUPPRESS_NODELETE bool defaultDeviceOrientationPermissionAPIEnabled()
{
#if PLATFORM(IOS_FAMILY)
    return linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::SupportsDeviceOrientationAndMotionPermissionAPI);
#else
    return false;
#endif
}
#endif

#if PLATFORM(APPLETV)
bool defaultRequiresPageVisibilityForVideoToBeNowPlaying()
{
    return PAL::deviceClassIsHomeView();
}
#endif

bool defaultRequiresUserGestureToStartAudiblePlaybackWhenHidden()
{
    return true;
}

bool defaultCookieStoreAPIEnabled()
{
#if ENABLE(COOKIE_STORE_API_BY_DEFAULT)
    return true;
#else
    return false;
#endif
}

#if !PLATFORM(COCOA)
bool defaultCompressionDictionaryEnabled()
{
#if HAVE(SOUP_COMPRESSION_DICTIONARY_SUPPORT)
    return true;
#else
    return false;
#endif
}
#endif

#if ENABLE(CONTENT_EXTENSIONS)
bool defaultIFrameResourceMonitoringEnabled()
{
#if PLATFORM(COCOA)
    return isFullWebBrowserOrRunningTest();
#else
    return false;
#endif
}
#endif

bool defaultSearchInputResultsAttributeEnabled()
{
#if PLATFORM(COCOA)
    static bool result = !isFullWebBrowserOrRunningTest()
        && !linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DisableNonStandardSearchInputResultsAttribute);
    return result;
#else
    return false;
#endif
}

bool defaultSiteIsolationEnabled()
{
#if PLATFORM(MAC) || PLATFORM(IOS)
    if (isRunningTest(applicationBundleIdentifier()))
        return true;
#endif
#if ENABLE(SITE_ISOLATION_BY_DEFAULT)
#if PLATFORM(MAC)
    if (WTF::MacApplication::isSafariWebApp())
        return true;
#elif PLATFORM(IOS_FAMILY)
    if (WTF::IOSApplication::isAppleWebApp())
        return true;
#endif
    return isFullWebBrowserOrRunningTest();
#else
    return false;
#endif
}

#if HAVE(SPATIAL_AUDIO_EXPERIENCE)
bool defaultPreferSpatialAudioExperience()
{
#if defined(WEB_PREFERENCES_PREFER_SPATIAL_AUDIO_EXPERIENCE_ADDITIONS)
    WEB_PREFERENCES_PREFER_SPATIAL_AUDIO_EXPERIENCE_ADDITIONS;
#endif

    return false;
}
#endif

bool defaultRTCEncodedStreamsQuirkEnabled()
{
#if PLATFORM(MAC)
    return true;
#else
    return false;
#endif
}

#if PLATFORM(COCOA)
bool isSafariOrWebApp()
{
#if PLATFORM(MAC)
    return WTF::MacApplication::isSafari();
#else
    return WTF::IOSApplication::isMobileSafari() || WTF::IOSApplication::isSafariViewService() || WTF::IOSApplication::isAppleWebApp();
#endif
}
#endif

bool defaultMutationEventsEnabled()
{
#if PLATFORM(COCOA)
    return (WTF::CocoaApplication::isAppleApplication() && !isSafariOrWebApp() && !isRunningTest(applicationBundleIdentifier())) || !linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::MutationEventsDisabledByDefault);
#else
    return false;
#endif
}

bool defaultTrustedTypesEnabled()
{
#if PLATFORM(COCOA)
    return linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::EnableTrustedTypesByDefault);
#else
    return true;
#endif
}

SUPPRESS_NODELETE bool defaultGetBoundingClientRectZoomedEnabled()
{
#if PLATFORM(IOS_FAMILY)
    return linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::GetBoundingClientRectZoomed);
#else
    return true;
#endif
}

SUPPRESS_NODELETE bool defaultFacebookLiveRecordingQuirkEnabled()
{
#if PLATFORM(MAC)
    return true;
#elif PLATFORM(IOS)
    return !PAL::deviceClassIsSmallScreen();
#else
    return false;
#endif
}

bool defaultFontFaceSetConstructorEnabled()
{
#if PLATFORM(COCOA)
    static bool newSDK = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::NoFontFaceSetConstructor);
    return !newSDK;
#else
    return false;
#endif
}

#if !PLATFORM(COCOA)
bool defaultContentInsetBackgroundFillEnabled()
{
    return false;
}
#endif

#if !PLATFORM(COCOA)
bool defaultTopContentInsetBackgroundCanChangeAfterScrolling()
{
    return false;
}
#endif

#if !PLATFORM(COCOA)
bool defaultIOSurfaceLosslessCompressionEnabled()
{
    return false;
}
#endif

bool defaultScrollbarColorEnabled()
{
#if HAVE(APPKIT_SCROLLBAR_COLOR_SPI) || HAVE(UIKIT_SCROLLBAR_COLOR_SPI) || PLATFORM(WPE) || PLATFORM(GTK)
    return true;
#else
    return false;
#endif
}

bool defaultAllowMultipleCommitLayerTreePending()
{
#if ENABLE(ALLOW_MULTIPLE_COMMIT_LAYER_TREE_PENDING)
    return true;
#else
    return false;
#endif
}

#if !PLATFORM(COCOA) && ENABLE(VIDEO)
bool defaultCaptionDisplaySettingsEnabled()
{
    return false;
}
#endif

#if ENABLE(MEDIA_STREAM)
bool defaultShouldEnableScreenCapture()
{
#if USE(APPLE_INTERNAL_SDK)
    return defaultShouldEnableScreenCaptureFromAdditions();
#endif

#if USE(GSTREAMER) || PLATFORM(MAC)
    return true;
#endif

    return false;
}
#endif

bool defaultWebTransportEnabled()
{
#if HAVE(WEBTRANSPORT_WITHOUT_SOFT_LINKING)
    return true;
#elif HAVE(WEBTRANSPORT)
    // WebTransport implementations before the availability of all these
    // functions were experimental and so incomplete that we shouldn't expose
    // them to the web. This makes it so TahoeE+ has WebTransport, even if a
    // TahoeA SDK was used to build WebKit.
    static bool hasEverythingNeeded =
        canLoad_Network_nw_parameters_create_webtransport_http()
        && canLoad_Network_nw_protocol_copy_webtransport_definition()
        && canLoad_Network_nw_webtransport_create_options()
        && canLoad_Network_nw_webtransport_options_set_is_unidirectional()
        && canLoad_Network_nw_webtransport_options_set_is_datagram()
        && canLoad_Network_nw_webtransport_options_add_connect_request_header()
        && canLoad_Network_nw_webtransport_options_set_allow_joining_before_ready()
        && canLoad_Network_nw_webtransport_options_set_initial_max_streams_uni()
        && canLoad_Network_nw_webtransport_options_set_initial_max_streams_bidi()
        && canLoad_Network_nw_webtransport_metadata_get_is_peer_initiated()
        && canLoad_Network_nw_webtransport_metadata_get_is_unidirectional()
        && canLoad_Network_nw_webtransport_metadata_get_session_error_code()
        && canLoad_Network_nw_webtransport_metadata_set_session_error_code()
        && canLoad_Network_nw_webtransport_metadata_get_session_error_message()
        && canLoad_Network_nw_webtransport_metadata_set_session_error_message()
        && canLoad_Network_nw_webtransport_metadata_get_session_closed()
        && canLoad_Network_nw_webtransport_metadata_set_remote_drain_handler()
        && canLoad_Network_nw_webtransport_metadata_copy_connect_response()
        && canLoad_Network_nw_webtransport_metadata_get_transport_mode()
        && canLoad_Network_nw_webtransport_metadata_set_remote_receive_error_handler()
        && canLoad_Network_nw_webtransport_metadata_set_remote_send_error_handler()
        && canLoad_Network_nw_connection_abort_reads()
        && canLoad_Network_nw_connection_abort_writes()
        && canLoad_Network_nw_http_fields_access_value_by_name();
    return hasEverythingNeeded;
#else
    return false;
#endif
}

bool defaultExemptAllowlistedCookiesFromItp()
{
#if ENABLE(EXEMPT_ALLOWLISTED_STORAGE_FROM_ITP)
    return true;
#else
    return false;
#endif
}

} // namespace WebKit
