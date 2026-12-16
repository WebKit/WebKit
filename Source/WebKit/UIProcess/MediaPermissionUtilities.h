/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#include "MediaPermissionPromptCustomization.h"
#include <WebCore/SecurityOriginData.h>
#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
#include <WebCore/CaptureDevice.h>
#endif
#include <wtf/CompletionHandler.h>
#include <wtf/Function.h>
#include <wtf/Vector.h>

#if PLATFORM(COCOA)
OBJC_CLASS NSString;
#endif

namespace WebCore {
enum class AccuracyMode : bool;
class SecurityOrigin;
}

namespace WebKit {

class WebPageProxy;

enum class MediaPermissionType : uint8_t {
    Audio = 1 << 0,
    Video = 1 << 1
};

enum class MediaPermissionResult {
    Denied,
    Granted,
    Unknown
};

enum class MediaPermissionReason {
    Camera,
    CameraAndMicrophone,
    Microphone,
    DeviceOrientation,
    Geolocation,
    SpeechRecognition,
    ScreenCapture
};

#if PLATFORM(COCOA)
bool checkSandboxRequirementForType(MediaPermissionType);
bool checkUsageDescriptionStringForType(MediaPermissionType);
bool checkUsageDescriptionStringForSpeechRecognition();

RetainPtr<NSString> applicationVisibleNameFromOrigin(const WebCore::SecurityOriginData&);
RetainPtr<NSString> applicationVisibleName();

struct PermissionPromptRequest {
    MediaPermissionReason reason;
    WebCore::SecurityOriginData origin;
    MediaPermissionPromptCustomization customization;
};

void alertForPermission(WebPageProxy&, PermissionPromptRequest&&, CompletionHandler<void(MediaPermissionPromptResult&&)>&&);
void alertForPermission(WebPageProxy&, MediaPermissionReason, const WebCore::SecurityOriginData&, CompletionHandler<void(bool)>&&);
void alertForGeolocationPermission(WebPageProxy&, const WebCore::SecurityOriginData&, WebCore::AccuracyMode requestedAccuracyMode, CompletionHandler<void(std::optional<WebCore::AccuracyMode>)>&&);

#if PLATFORM(IOS_FAMILY)
bool appHasPreciseLocationPermission();
RetainPtr<NSString> appDisplayName();
#endif

void requestAVCaptureAccessForType(MediaPermissionType, CompletionHandler<void(bool authorized)>&&);
MediaPermissionResult checkAVCaptureAccessForType(MediaPermissionType);
#endif

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
using CapturePreviewDeviceListUpdater = Function<void(Vector<WebCore::CaptureDevice>&& videoDevices, Vector<WebCore::CaptureDevice>&& audioDevices)>;
using CapturePreviewPromptDismisser = Function<void()>;
using CapturePreviewRestarter = Function<void()>;

struct CapturePreviewPromptRequest {
    MediaPermissionReason reason;
    WebCore::SecurityOriginData origin;
    Vector<WebCore::CaptureDevice> eligibleVideoDevices;
    Vector<WebCore::CaptureDevice> eligibleAudioDevices;
    MediaPermissionPromptCustomization customization;
};

struct CapturePreviewPromptHandles {
    CapturePreviewDeviceListUpdater deviceListUpdater;
    CapturePreviewPromptDismisser promptDismisser;
    CapturePreviewRestarter previewRestarter;
};

CapturePreviewPromptHandles alertForPermissionWithCapturePreview(WebPageProxy&, CapturePreviewPromptRequest&&, CompletionHandler<void(MediaPermissionPromptResult&&)>&&);
CapturePreviewPromptHandles alertForPermissionForTesting(WebPageProxy&, CapturePreviewPromptRequest&&, bool showsPreview, CompletionHandler<void(MediaPermissionPromptResult&&)>&&);
#endif

#if HAVE(SPEECHRECOGNIZER)
void requestSpeechRecognitionAccess(CompletionHandler<void(bool authorized)>&&);
MediaPermissionResult checkSpeechRecognitionServiceAccess();
bool checkSpeechRecognitionServiceAvailability(const String& localeIdentifier);
#endif

} // namespace WebKit
