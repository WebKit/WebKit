/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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
#import "GPUProcess.h"

#if ENABLE(GPU_PROCESS) && PLATFORM(COCOA)

#import "GPUConnectionToWebProcess.h"
#import "GPUProcessCreationParameters.h"
#import "Logging.h"
#import "RemoteRenderingBackend.h"
#import "VisibleDomain.h"
#import <WebCore/AV1UtilitiesCocoa.h>
#import <WebCore/LocalizedStrings.h>
#import <WebCore/RealtimeMediaSourceCenter.h>
#import <WebCore/VP9UtilitiesCocoa.h>
#import <pal/spi/cocoa/AVFoundationSPI.h>
#import <pal/spi/cocoa/MetalSPI.h>
#import <wtf/Borrow.h>
#import <wtf/RetainPtr.h>
#import <wtf/cocoa/SpanCocoa.h>

#include <pal/spi/cocoa/LaunchServicesSPI.h>
#include <wtf/OSObjectPtr.h>

#if PLATFORM(VISION) && ENABLE(MODEL_PROCESS) && HAVE(CORE_RE)
#include "CoreIPCAuditToken.h"
#include "SharedFileHandle.h"
#include "WKSharedSimulationConnectionHelper.h"
#endif

#if USE(EXTENSIONKIT)
#import "WKProcessExtension.h"
#endif

#if ENABLE(VIDEO_TARGET)
#import "VideoReceiverEndpointManager.h"
#import "VideoReceiverEndpointMessage.h"
#endif

#if HAVE(SYSTEM_STATUS)
#import "SystemStatusSPI.h"
#import <pal/ios/SystemStatusSoftLink.h>
#endif

#import "TCCSoftLink.h"
#import <pal/cocoa/AVFoundationSoftLink.h>

namespace WebKit {
using namespace WebCore;

#if USE(OS_STATE)

RetainPtr<NSDictionary> GPUProcess::additionalStateForDiagnosticReport() const
{
    auto stateDictionary = adoptNS([[NSMutableDictionary alloc] initWithCapacity:1]);
    if (!m_webProcessConnections.isEmpty()) {
        auto webProcessConnectionInfo = adoptNS([[NSMutableDictionary alloc] initWithCapacity:m_webProcessConnections.size()]);
        for (auto& identifierAndConnection : borrow(m_webProcessConnections)) {
            auto& [webProcessIdentifier, connection] = identifierAndConnection;
            auto& backendMap = connection->remoteRenderingBackendMap();
            if (backendMap.isEmpty())
                continue;

            auto stateInfo = adoptNS([[NSMutableDictionary alloc] initWithCapacity:backendMap.size()]);
            // FIXME: Log some additional diagnostic state on RemoteRenderingBackend.
            [webProcessConnectionInfo setObject:stateInfo.get() forKey:createNSString(webProcessIdentifier.loggingString()).get()];
        }

        if ([webProcessConnectionInfo count])
            [stateDictionary setObject:webProcessConnectionInfo.get() forKey:@"RemoteRenderingBackend states"];
    }
    return stateDictionary;
}

#endif // USE(OS_STATE)

#if ENABLE(CFPREFS_DIRECT_MODE)
void GPUProcess::dispatchSimulatedNotificationsForPreferenceChange(const String& key)
{
}
#endif // ENABLE(CFPREFS_DIRECT_MODE)

#if ENABLE(MEDIA_STREAM)
void GPUProcess::ensureAVCaptureServerConnection()
{
    RELEASE_LOG(WebRTC, "GPUProcess::ensureAVCaptureServerConnection: Entering.");
#if HAVE(AVCAPTUREDEVICE) && HAVE(AVSAMPLEBUFFERVIDEOOUTPUT)
    RetainPtr deviceClass = PAL::getAVCaptureDeviceClassSingleton();
    if ([deviceClass respondsToSelector:@selector(ensureServerConnection)]) {
        RELEASE_LOG(WebRTC, "GPUProcess::ensureAVCaptureServerConnection: Calling [AVCaptureDevice ensureServerConnection]");
        [deviceClass ensureServerConnection];
    }
#endif
}
#endif

void GPUProcess::platformInitializeGPUProcess(GPUProcessCreationParameters& parameters)
{
#if PLATFORM(MAC)
    auto launchServicesExtension = SandboxExtension::create(WTF::move(parameters.launchServicesExtensionHandle));
    if (launchServicesExtension) {
        bool ok = launchServicesExtension->consume();
        ASSERT_UNUSED(ok, ok);
    }

    // It is important to check in with launch services before setting the process name.
    launchServicesCheckIn();

    // Update process name while holding the Launch Services sandbox extension
    updateProcessName();

    // Close connection to launch services.
    _LSSetApplicationLaunchServicesServerConnectionStatus(kLSServerConnectionStatusDoNotConnectToServerMask | kLSServerConnectionStatusReleaseNotificationsMask, nullptr);

    if (launchServicesExtension)
        launchServicesExtension->revoke();
#endif // PLATFORM(MAC)

    if (parameters.enableMetalDebugDeviceForTesting) {
        RELEASE_LOG(Process, "%p - GPUProcess::platformInitializeGPUProcess: enabling Metal debug device", this);
        setenv("MTL_DEBUG_LAYER", "1", 1);
    }

    if (parameters.enableMetalShaderValidationForTesting) {
        RELEASE_LOG(Process, "%p - GPUProcess::platformInitializeGPUProcess: enabling Metal shader validation", this);
        setenv("MTL_SHADER_VALIDATION", "1", 1);
        setenv("MTL_SHADER_VALIDATION_ABORT_ON_FAULT", "1", 1);
        setenv("MTL_SHADER_VALIDATION_REPORT_TO_STDERR", "1", 1);
        setenv("MTL_SHADER_VALIDATION_GPUOPT_ENABLE_RUNTIME_STACKTRACE", "0", 1);
    }

#if ENABLE(VP9)
    if (parameters.hasVP9HardwareDecoder)
        setVP9HardwareDecoderAvailableInProcess(*parameters.hasVP9HardwareDecoder);
#endif
#if ENABLE(AV1)
    if (parameters.hasAV1HardwareDecoder)
        setAV1HardwareDecoderAvailable(*parameters.hasAV1HardwareDecoder);
#endif

#if USE(SANDBOX_EXTENSIONS_FOR_CACHE_AND_TEMP_DIRECTORY_ACCESS) && USE(EXTENSIONKIT)
    MTLSetShaderCachePath(parameters.containerCachesDirectory.createNSString().get());
#endif

#if USE(EXTENSIONKIT)
    if (WKProcessExtension.sharedInstance)
        [WKProcessExtension.sharedInstance lockdownSandbox:@"2.0"];
#endif

    increaseFileDescriptorLimit();
}

#if USE(EXTENSIONKIT)
void GPUProcess::resolveBookmarkDataForCacheDirectory(std::span<const uint8_t> bookmarkData)
{
    RetainPtr bookmark = toNSData(bookmarkData);
    BOOL bookmarkIsStale = NO;
    NSError* error = nil;
    [NSURL URLByResolvingBookmarkData:bookmark.get() options:NSURLBookmarkResolutionWithoutUI relativeToURL:nil bookmarkDataIsStale:&bookmarkIsStale error:&error];
}
#endif

#if PLATFORM(VISION) && ENABLE(MODEL_PROCESS)
#if HAVE(CORE_RE)
void GPUProcess::requestSharedSimulationConnection(CoreIPCAuditToken&& modelProcessAuditToken, CompletionHandler<void(std::optional<IPC::SharedFileHandle>)>&& completionHandler)
{
    Ref<WKSharedSimulationConnectionHelper> sharedSimulationConnectionHelper = adoptRef(*new WKSharedSimulationConnectionHelper);
    sharedSimulationConnectionHelper->requestSharedSimulationConnectionForAuditToken(modelProcessAuditToken.auditToken(), [sharedSimulationConnectionHelper, completionHandler = WTF::move(completionHandler)] (RetainPtr<NSFileHandle> sharedSimulationConnection, RetainPtr<id> appService) mutable {
        if (!sharedSimulationConnection) {
            RELEASE_LOG_ERROR(ModelElement, "GPUProcess: Shared simulation join request failed");
            completionHandler(std::nullopt);
            return;
        }

        RELEASE_LOG(ModelElement, "GPUProcess: Shared simulation join request succeeded");
        completionHandler(IPC::SharedFileHandle::create(FileSystem::FileHandle::adopt([sharedSimulationConnection fileDescriptor])));
    });
}
#endif

#if HAVE(TASK_IDENTITY_TOKEN)
void GPUProcess::createMemoryAttributionIDForTask(WebCore::ProcessIdentity processIdentity, CompletionHandler<void(const std::optional<String>&)>&& completionHandler)
{
#if HAVE(CORE_RE)
    Ref<WKSharedSimulationConnectionHelper> sharedSimulationConnectionHelper = adoptRef(*new WKSharedSimulationConnectionHelper);
    sharedSimulationConnectionHelper->createMemoryAttributionIDForTask(processIdentity.taskIdToken(), [sharedSimulationConnectionHelper, completionHandler = WTF::move(completionHandler)] (RetainPtr<NSString> attributionTaskID, RetainPtr<id> appService) mutable {
        if (!attributionTaskID) {
            RELEASE_LOG_ERROR(ModelElement, "GPUProcess: Memory attribution ID request failed");
            completionHandler(std::nullopt);
            return;
        }

        RELEASE_LOG(ModelElement, "GPUProcess: Memory attribution ID request succeeded");
        completionHandler(String(attributionTaskID.get()));
    });
#else
    UNUSED_PARAM(processIdentity);
    completionHandler(std::nullopt);
#endif
}

void GPUProcess::unregisterMemoryAttributionID(const String& attributionID, CompletionHandler<void()>&& completionHandler)
{
#if HAVE(CORE_RE)
    Ref<WKSharedSimulationConnectionHelper> sharedSimulationConnectionHelper = adoptRef(*new WKSharedSimulationConnectionHelper);
    sharedSimulationConnectionHelper->unregisterMemoryAttributionID(attributionID.createNSString().get(), [sharedSimulationConnectionHelper, completionHandler = WTF::move(completionHandler)] (RetainPtr<id> appService) mutable {
        if (appService)
            RELEASE_LOG(ModelElement, "GPUProcess: Memory attribution ID unregistration succeeded");
        else
            RELEASE_LOG(ModelElement, "GPUProcess: Memory attribution ID unregistration failed");
        completionHandler();
    });
#else
    UNUSED_PARAM(attributionID);
    completionHandler();
#endif
}
#endif
#endif

#if ENABLE(VIDEO_TARGET)
void GPUProcess::handleXPCEndpointMessage(id message, const String& messageName)
{
    if (messageName == VideoReceiverEndpointMessage::messageName()) {
        auto endpointMessage = VideoReceiverEndpointMessage::decode(message);
        if (!endpointMessage.processIdentifier())
            return;

        if (RefPtr connection = webProcessConnection(*endpointMessage.processIdentifier()))
            connection->videoReceiverEndpointManager().handleVideoReceiverEndpointMessage(endpointMessage);
        return;
    }

    if (messageName == VideoReceiverSwapEndpointsMessage::messageName()) {
        auto endpointMessage = VideoReceiverSwapEndpointsMessage::decode(message);
        if (!endpointMessage.processIdentifier())
            return;

        if (RefPtr connection = webProcessConnection(*endpointMessage.processIdentifier()))
            connection->videoReceiverEndpointManager().handleVideoReceiverSwapEndpointsMessage(endpointMessage);
    }
}
#endif

void GPUProcess::postWillTakeSnapshotNotification(CompletionHandler<void()>&& completionHandler)
{
    [CATransaction begin];
    [CATransaction setDisableActions:YES];

    [NSNotificationCenter.defaultCenter postNotificationName:@"CoreMediaPleaseHideTheDRMFallbackForAWhile" object:nil];

    [CATransaction commit];
    completionHandler();
}

void GPUProcess::registerFonts(Vector<SandboxExtension::Handle>&& sandboxExtensionsMoveIn)
{
    const auto sandboxExtensions = WTF::move(sandboxExtensionsMoveIn);
    for (auto& sandboxExtension : sandboxExtensions)
        SandboxExtension::consumePermanently(sandboxExtension);
}

#if ENABLE(MEDIA_STREAM)
bool GPUProcess::setCaptureAttributionString(const WebCore::SecurityOriginData& captureOrigin)
{
#if HAVE(SYSTEM_STATUS)
    if (![PAL::getSTDynamicActivityAttributionPublisherClassSingleton() respondsToSelector:@selector(setCurrentAttributionStringWithFormat:auditToken:)]
        && ![PAL::getSTDynamicActivityAttributionPublisherClassSingleton() respondsToSelector:@selector(setCurrentAttributionWebsiteString:auditToken:)]) {
        return true;
    }

    auto auditToken = protect(parentProcessConnection())->getAuditToken();
    if (!auditToken)
        return false;

    RetainPtr visibleName = applicationVisibleNameFromOrigin(captureOrigin);
    if (!visibleName)
        visibleName = applicationVisibleName().createNSString();

    if ([PAL::getSTDynamicActivityAttributionPublisherClassSingleton() respondsToSelector:@selector(setCurrentAttributionWebsiteString:auditToken:)])
        [PAL::getSTDynamicActivityAttributionPublisherClassSingleton() setCurrentAttributionWebsiteString:visibleName.get() auditToken:auditToken.value()];
    else {
        SUPPRESS_UNRETAINED_ARG RetainPtr formatString = adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"%@ in %%@", "The domain and application using the camera and/or microphone. The first argument is domain, the second is the application name (iOS only)."), visibleName.get()]);
        [PAL::getSTDynamicActivityAttributionPublisherClassSingleton() setCurrentAttributionStringWithFormat:formatString.get() auditToken:auditToken.value()];
    }
#else
    UNUSED_PARAM(captureOrigin);
#endif

    return true;
}
#endif // ENABLE(MEDIA_STREAM)

#if ENABLE(MEDIA_STREAM) && ENABLE(APP_PRIVACY_REPORT) && !PLATFORM(MACCATALYST)
bool GPUProcess::setCaptureTCCIdentity(const String& fallbackBundleIdentifier)
{
    auto auditToken = protect(parentProcessConnection())->getAuditToken();
    if (!auditToken) {
        RELEASE_LOG_ERROR(WebRTC, "setCaptureTCCIdentity: getAuditToken returned null");
        return false;
    }

    NSError *error = nil;
    RetainPtr bundleProxy = [LSBundleProxy bundleProxyWithAuditToken:*auditToken error:&error];
    RELEASE_LOG_ERROR_IF(error, WebRTC, "setCaptureTCCIdentity: -[LSBundleProxy bundleProxyWithAuditToken:error:] failed with error %s", [[error localizedDescription] UTF8String]);

    String bundleIdentifier = [bundleProxy bundleIdentifier];
    if (bundleIdentifier.isNull())
        bundleIdentifier = fallbackBundleIdentifier;

    if (bundleIdentifier.isNull()) {
        RELEASE_LOG_ERROR(WebRTC, "setCaptureTCCIdentity: unable to get the bundle identifier");
        return false;
    }

    // FIXME: Adopting is needed here but static analysis is not able to tell.
    SUPPRESS_RETAINPTR_CTOR_ADOPT OSObjectPtr identity = adoptOSObject(tcc_identity_create(TCC_IDENTITY_CODE_BUNDLE_ID, makeUTF8CString(bundleIdentifier).legacyCStringPointer()));
    if (!identity) {
        RELEASE_LOG_ERROR(WebRTC, "setCaptureTCCIdentity: tcc_identity_create returned null");
        return false;
    }

    WebCore::RealtimeMediaSourceCenter::singleton().setIdentity(WTF::move(identity));
    return true;
}
#endif

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && PLATFORM(COCOA)
