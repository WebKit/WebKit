/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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
#import "WebProcess.h"

#import "AccessibilitySupportSPI.h"
#import "AdditionalFonts.h"
#import "ArgumentCodersCocoa.h"
#import "CoreIPCAuditToken.h"
#import "DefaultWebBrowserChecks.h"
#import "LegacyCustomProtocolManager.h"
#import "LogInitialization.h"
#import "Logging.h"
#import "NetworkConnectionToWebProcessMessages.h"
#import "NetworkProcessConnection.h"
#import "ProcessAssertion.h"
#import "SandboxExtension.h"
#import "SandboxInitializationParameters.h"
#import "SharedBufferReference.h"
#import "StreamClientConnection.h"
#import "WKAPICast.h"
#import "WKBrowsingContextHandleInternal.h"
#import "WKFullKeyboardAccessWatcher.h"
#import "WKWebProcessPlugInBrowserContextControllerInternal.h"
#import "WebFrame.h"
#import "WebInspectorBackend.h"
#import "WebKitFrameworkBundle.h"
#import "WebPage.h"
#import "WebPageGroupProxy.h"
#import "WebPreferencesDefaultValues.h"
#import "WebProcessCreationParameters.h"
#import "WebProcessDataStoreParameters.h"
#import "WebProcessMessages.h"
#import "WebProcessProxyMessages.h"
#import "WebScriptSourceProfiler.h"
#import "WebSleepDisablerClient.h"
#import "WebSystemSoundDelegate.h"
#import "WebsiteDataStoreParameters.h"
#import <CoreMedia/CMFormatDescription.h>
#import <JavaScriptCore/ConfigFile.h>
#import <JavaScriptCore/Options.h>
#import <WebCore/AVAssetMIMETypeCache.h>
#import <WebCore/MediaSourceTypeSupportedCache.h>
#import <algorithm>
#import <pal/spi/cf/VideoToolboxSPI.h>
#import <pal/spi/cg/ImageIOSPI.h>

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
#import <WebCore/AXIsolatedObject.h>
#import <WebCore/AXIsolatedTree.h>
#endif
#import <WebCore/AXObjectCache.h>
#import <WebCore/CPUMonitor.h>
#import <WebCore/DisplayRefreshMonitorManager.h>
#import <WebCore/Document.h>
#import <WebCore/DocumentView.h>
#import <WebCore/FocusController.h>
#import <WebCore/FontCache.h>
#import <WebCore/FontCacheCoreText.h>
#import <WebCore/FontCascade.h>
#import <WebCore/GCRootedContainers.h>
#import <WebCore/HistoryController.h>
#import <WebCore/HistoryItem.h>
#import <WebCore/IOSurface.h>
#import <WebCore/Image.h>
#import <WebCore/ImageDecoderCG.h>
#import <WebCore/LocalFrame.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/LocalizedDeviceModel.h>
#import <WebCore/LocalizedStrings.h>
#import <WebCore/LogInitialization.h>
#import <WebCore/MainThreadSharedTimer.h>
#import <WebCore/MemoryRelease.h>
#import <WebCore/NSScrollerImpDetails.h>
#import <WebCore/Page.h>
#import <WebCore/PageGroup.h>
#import <WebCore/PerformanceLogging.h>
#import <WebCore/PictureInPictureSupport.h>
#import <WebCore/PlatformMediaSessionManager.h>
#import <WebCore/PlatformScreen.h>
#import <WebCore/ProcessCapabilities.h>
#import <WebCore/PublicSuffixStore.h>
#import <WebCore/SWContextManager.h>
#import <WebCore/SystemBattery.h>
#import <WebCore/SystemSoundManager.h>
#import <WebCore/UTIUtilities.h>
#import <WebCore/WebMAudioUtilitiesCocoa.h>
#import <algorithm>
#import <dispatch/dispatch.h>
#import <mach/mach.h>
#import <malloc/malloc.h>
#import <objc/runtime.h>
#import <pal/spi/cf/CFNetworkSPI.h>
#import <pal/spi/cf/CFUtilitiesSPI.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <pal/spi/cocoa/AVFoundationSPI.h>
#import <pal/spi/cocoa/CoreServicesSPI.h>
#import <pal/spi/cocoa/DataDetectorsCoreSPI.h>
#import <pal/spi/cocoa/LaunchServicesSPI.h>
#import <pal/spi/cocoa/NSAccessibilitySPI.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <pal/spi/cocoa/pthreadSPI.h>
#import <pal/spi/mac/NSApplicationSPI.h>
#import <stdio.h>
#import <wtf/AvailableMemory.h>
#import <wtf/BlockObjCExceptions.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/FileHandle.h>
#import <wtf/FileSystem.h>
#import <wtf/Language.h>
#import <wtf/LogInitialization.h>
#import <wtf/MachSendRight.h>
#import <wtf/MemoryPressureHandler.h>
#import <wtf/ProcessPrivilege.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/SoftLinking.h>
#import <wtf/cf/NotificationCenterCF.h>
#import <wtf/cocoa/Entitlements.h>
#import <wtf/cocoa/NSURLExtras.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/darwin/WeakLinking.h>
#import <wtf/spi/darwin/SandboxSPI.h>
#import <wtf/text/MakeString.h>

#if ENABLE(REMOTE_INSPECTOR)
#import <JavaScriptCore/RemoteInspector.h>
#endif

#if PLATFORM(IOS_FAMILY)
#import "UIKitSPI.h"
#import <WebCore/RenderThemeIOS.h>
#import <wtf/spi/darwin/MemoryStatusSPI.h>
#endif

#if PLATFORM(IOS_FAMILY)
#import "RunningBoardServicesSPI.h"
#import "WKAccessibilityWebPageObjectIOS.h"
#import <MobileCoreServices/MobileCoreServices.h>
#import <UIKit/UIAccessibility.h>
#import <pal/spi/ios/GraphicsServicesSPI.h>
#import <pal/system/ios/UserInterfaceIdiom.h>
#endif

#if PLATFORM(IOS_FAMILY) && USE(APPLE_INTERNAL_SDK)
#import <AXRuntime/AXDefines.h>
#import <AXRuntime/AXNotificationConstants.h>
#endif

#if PLATFORM(IOS_FAMILY) && !USE(APPLE_INTERNAL_SDK)
#define kAXPidStatusChangedNotification 0
#endif

#if PLATFORM(MAC)
#import "AppKitSPI.h"
#import "WKAccessibilityWebPageObjectMac.h"
#import <Security/SecStaticCode.h>
#import <WebCore/ScrollbarThemeMac.h>
#import <pal/spi/cf/CoreTextSPI.h>
#import <pal/spi/mac/NSScrollerImpSPI.h>
#endif

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
#import <pal/spi/mac/HIServicesSPI.h>
#endif

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
#import "WebCaptionPreferencesDelegate.h"
#import <WebCore/CaptionUserPreferencesMediaAF.h>
#endif

#if ENABLE(NOTIFY_BLOCKING)
#import <notify.h>
#endif


#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
#import <pal/spi/ios/DataDetectorsUISoftLink.h>
#endif

#import <WebCore/MediaAccessibilitySoftLink.h>
#import <pal/cf/VideoToolboxSoftLink.h>
#import <pal/cocoa/AVFoundationSoftLink.h>
#import <pal/cocoa/DataDetectorsCoreSoftLink.h>
#import <pal/cocoa/MediaToolboxSoftLink.h>

#define RELEASE_LOG_SESSION_ID (m_sessionID ? m_sessionID->toUInt64() : 0)
#define WEBPROCESS_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [sessionID=%" PRIu64 "] WebProcess::" fmt, this, RELEASE_LOG_SESSION_ID, ##__VA_ARGS__)
#define WEBPROCESS_RELEASE_LOG_FORWARDABLE(channel, fmt, ...) RELEASE_LOG_FORWARDABLE(channel, fmt, RELEASE_LOG_SESSION_ID, ##__VA_ARGS__)
#define WEBPROCESS_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [sessionID=%" PRIu64 "] WebProcess::" fmt, this, RELEASE_LOG_SESSION_ID, ##__VA_ARGS__)
#define WEBPROCESS_RELEASE_LOG_ERROR_WITH_THIS(thisPtr, channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [sessionID=%" PRIu64 "] WebProcess::" fmt, thisPtr, thisPtr->m_sessionID ? thisPtr->m_sessionID->toUInt64() : 0, ##__VA_ARGS__)

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
SOFT_LINK_FRAMEWORK_IN_UMBRELLA(ApplicationServices, HIServices)
SOFT_LINK_FUNCTION_MAY_FAIL_FOR_SOURCE(WebKit, HIServices, _AXSetAuditTokenIsAuthenticatedCallback, void, (AXAuditTokenIsAuthenticatedCallback callback), (callback))
#endif

#if HAVE(IMAGEIO_CODEC_COMPARISON_TELEMETRY_HANDLER) && defined(CGIMAGESOURCESETCODECCOMPARISONTELEMETRYHANDLER_SUPPORTED)
WTF_WEAK_LINK_FORCE_IMPORT(CGImageSourceSetCodecComparisonTelemetryHandler);
#endif

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebProcessCocoaAdditionsBefore.mm>)
#import <WebKitAdditions/WebProcessCocoaAdditionsBefore.mm>
#endif

namespace WebKit {
using namespace WebCore;

#if PLATFORM(MAC)
static const Seconds cpuMonitoringInterval { 8_min };
static const double serviceWorkerCPULimit { 0.5 }; // 50% average CPU usage over 8 minutes.
#endif

void WebProcess::platformSetCacheModel(CacheModel)
{
}

void WebProcess::bindAccessibilityFrameWithData(WebCore::FrameIdentifier frameID, std::span<const uint8_t> data)
{
    if (!m_accessibilityRemoteFrameTokenCache)
        lazyInitialize(m_accessibilityRemoteFrameTokenCache, adoptNS([[NSMutableDictionary alloc] init]));

    auto frameInt = frameID.toUInt64();
    [m_accessibilityRemoteFrameTokenCache setObject:toNSData(data).get() forKey:@(frameInt)];
}

id WebProcess::accessibilityFocusedUIElement()
{
    auto retrieveFocusedUIElementFromMainThread = [] () -> id {
        auto result = Accessibility::retrieveValueFromMainThreadWithTimeout([] () -> RetainPtr<id> {
            RefPtr page = WebProcess::singleton().focusedWebPage();
            if (!page || !page->accessibilityRemoteObject())
                return nil;
#if PLATFORM(MAC)
            RefPtr corePage = page->corePage();
            if (RefPtr focusedFrame = corePage ? corePage->focusController().localFocusedFrame() : nullptr) {
                Ref rootFrame = focusedFrame->rootFrame();
                return [[protect(page->accessibilityRemoteObjectForFrame(*focusedFrame)) accessibilityRootObjectWrapper:rootFrame.ptr()] accessibilityFocusedUIElement];
            }
#endif
            return [protect(page->accessibilityRemoteObject()) accessibilityFocusedUIElement];
        }, Accessibility::InteractiveTimeout);

        return result.value ? (*result.value).autorelease() : nil;
    };

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (!isMainRunLoop()) {
        RefPtr<AXIsolatedTree> fallbackTree = nullptr;
        // Avoid hitting the main thread by getting the focused object from the focused isolated tree.
        auto tree = findAXTree([&fallbackTree] (AXTreePtr tree) -> bool {
            bool foundValidTree = false;
            switchOn(tree,
                [&] (RefPtr<AXIsolatedTree>& typedTree) {
#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
                    if (typedTree && typedTree->focusedNode()) {
#else
                    if (typedTree) {
#endif
                        OptionSet<ActivityState> state = typedTree->pageActivityState();
                        if (state.containsAll({ ActivityState::IsVisible, ActivityState::IsFocused, ActivityState::WindowIsActive }))
                            foundValidTree = true;
                        else if (state.containsAll({ ActivityState::IsVisible, ActivityState::WindowIsActive })) {
                            // When initially loading a page, or when VoiceOver switches from another app back to web
                            // content, it's possible for the is-focused state to not be synced to the accessibility
                            // thread in time for the first accessibilityFocusedUIElement request. If this tree is at
                            // least visible and active, let's assume it will gain official focused status soon and
                            // use it as a fallback if we don't find some other focused tree.
                            fallbackTree = typedTree;
                        }
                    }
                }
                , [] (auto&) { }
            );
            return foundValidTree;
        });
        auto* isolatedTree = std::get_if<RefPtr<AXIsolatedTree>>(&tree);
        if (!isolatedTree && fallbackTree)
            isolatedTree = &fallbackTree;

        if (!isolatedTree) {
            // There is no isolated tree that has focus. This may be because none has been created yet, or because the one previously focused is being destroyed.
            // In any case, get the focus from the main thread.
            return retrieveFocusedUIElementFromMainThread();
        }

        RefPtr object = (*isolatedTree)->focusedNode();
        RetainPtr platformElement = object ? object->platformElement() : nil;
        if (platformElement) {
            ALLOW_DEPRECATED_DECLARATIONS_BEGIN
            if (RetainPtr associatedParent = [platformElement accessibilityAttributeValue:@"_AXAssociatedPluginParent"])
                platformElement = WTF::move(associatedParent);
            ALLOW_DEPRECATED_DECLARATIONS_END
        }
        return platformElement.autorelease();
    }
#endif

    return retrieveFocusedUIElementFromMainThread();
}

#if USE(APPKIT)
static id NSApplicationAccessibilityFocusedUIElement(NSApplication*, SEL)
{
    return WebProcess::accessibilityFocusedUIElement();
}

#if ENABLE(SET_WEBCONTENT_PROCESS_INFORMATION_IN_NETWORK_PROCESS)
static void preventAppKitFromContactingLaunchServices(NSApplication*, SEL)
{
    // WebKit prohibits communication with Launch Services after entering the sandbox. This method override
    // prevents AppKit from attempting to update application information with Launch Services from the WebContent process.
}
#endif
#endif

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
static std::atomic<bool> allowAllAXAuthenticationForTesting { false };

void WebProcess::setAllowAXAuthenticationForTesting(bool allow)
{
    allowAllAXAuthenticationForTesting = allow;
}

// The decision is opaque to WebKit: it's handed to HIServices, so WebKitAdditions defines its values.
static uint32_t axAuthenticationDecision(bool allowed)
{
#if ENABLE(AX_ENHANCED_AUTHENTICATION)
    return axAuthenticationDecisionForAllowedAdditions(allowed);
#else
    return allowed;
#endif
}

static bool axAuthenticationDecisionIsAllowed(uint32_t decision)
{
#if ENABLE(AX_ENHANCED_AUTHENTICATION)
    return axAuthenticationDecisionIsAllowedAdditions(decision);
#else
    return decision == axAuthenticationDecision(true);
#endif
}

static uint32_t requestAXAuthenticationDecision(audit_token_t requester)
{
    if (allowAllAXAuthenticationForTesting) [[unlikely]]
        return axAuthenticationDecision(true);

    uint32_t decision = axAuthenticationDecision(false);
    // IPC must be done on the main runloop, so dispatch it to avoid crashes when the secondary AX thread handles this callback.
    callOnMainRunLoopAndWait([&decision, requester] {
        auto sendResult = protect(WebProcess::singleton().parentProcessConnection())->sendSync(Messages::WebProcessProxy::RequestAXAuthenticationDecision(requester), 0);
        std::tie(decision) = sendResult.takeReplyOr(axAuthenticationDecision(false));
    });
    return decision;
}

static Boolean isAXAuthenticatedCallback(audit_token_t auditToken)
{
    return axAuthenticationDecisionIsAllowed(requestAXAuthenticationDecision(auditToken));
}
#endif

enum class VideoDecoderBehavior : uint8_t {
    AvoidHardware               = 1 << 0,
    AvoidIOSurface              = 1 << 1,
    EnableCommonVideoDecoders   = 1 << 2,
    EnableHEIC                  = 1 << 3,
    EnableAVIF                  = 1 << 4,
};

static void setVideoDecoderBehaviors(OptionSet<VideoDecoderBehavior> videoDecoderBehavior)
{
    if (!(PAL::isVideoToolboxFrameworkAvailable() && PAL::canLoad_VideoToolbox_VTRestrictVideoDecoders()))
        return;

    const Vector allowedCodecTypeList = [&] {
        Vector<CMVideoCodecType> allowedCodecTypeList;

        if (videoDecoderBehavior.contains(VideoDecoderBehavior::EnableCommonVideoDecoders)) {
            allowedCodecTypeList.append(kCMVideoCodecType_H263);
            allowedCodecTypeList.append(kCMVideoCodecType_H264);
            allowedCodecTypeList.append(kCMVideoCodecType_MPEG4Video);
        }

        if (videoDecoderBehavior.contains(VideoDecoderBehavior::EnableHEIC)) {
            allowedCodecTypeList.append(kCMVideoCodecType_HEVC);
            allowedCodecTypeList.append(kCMVideoCodecType_HEVCWithAlpha);
        }

#if HAVE(AVIF)
        if (videoDecoderBehavior.contains(VideoDecoderBehavior::EnableAVIF))
            allowedCodecTypeList.append(kCMVideoCodecType_AV1);
#endif

        return allowedCodecTypeList;
    }();

    unsigned flags = 0;

    if (videoDecoderBehavior.contains(VideoDecoderBehavior::AvoidHardware))
        flags |= kVTRestrictions_RunVideoDecodersInProcess | kVTRestrictions_AvoidHardwareDecoders | kVTRestrictions_AvoidHardwarePixelTransfer;

    if (videoDecoderBehavior.contains(VideoDecoderBehavior::AvoidIOSurface))
        flags |= kVTRestrictions_AvoidIOSurfaceBackings;

#if ENABLE(TRUSTD_BLOCKING_IN_WEBCONTENT)
    flags |= kVTRestrictions_RegisterLimitedSystemDecodersWithoutValidation;
#endif

    PAL::softLinkVideoToolboxVTRestrictVideoDecoders(flags, allowedCodecTypeList.span().data(), allowedCodecTypeList.size());
}

#if HAVE(IMAGEIO_CODEC_COMPARISON_TELEMETRY_HANDLER) && defined(CGIMAGESOURCESETCODECCOMPARISONTELEMETRYHANDLER_SUPPORTED)
using CodecComparisonTelemetryValue = Variant<bool, int64_t, double, String>;
using CodecComparisonTelemetryPayload = Vector<KeyValuePair<String, CodecComparisonTelemetryValue>>;

static std::optional<CodecComparisonTelemetryValue> codecComparisonTelemetryValue(CFTypeRef value)
{
    auto typeID = CFGetTypeID(value);
    if (typeID == CFBooleanGetTypeID())
        return CodecComparisonTelemetryValue { static_cast<bool>(CFBooleanGetValue(static_cast<CFBooleanRef>(value))) };

    if (typeID == CFNumberGetTypeID()) {
        auto number = static_cast<CFNumberRef>(value);
        if (CFNumberIsFloatType(number)) {
            double doubleValue = 0;
            if (!CFNumberGetValue(number, kCFNumberDoubleType, &doubleValue))
                return std::nullopt;
            return CodecComparisonTelemetryValue { doubleValue };
        }
        int64_t integerValue = 0;
        if (!CFNumberGetValue(number, kCFNumberSInt64Type, &integerValue))
            return std::nullopt;
        return CodecComparisonTelemetryValue { integerValue };
    }

    if (typeID == CFStringGetTypeID())
        return CodecComparisonTelemetryValue { String(static_cast<CFStringRef>(value)) };

    return std::nullopt;
}

// Installs a handler with ImageIO that intercepts and forwards ImageIO's codec comparison telemetry
// to the Networking process, which sends it to CoreAnalytics.
static void installImageIOCodecComparisonTelemetryHandler()
{
    // FIXME: Older ImageIO builds lack this symbol. Remove this check and the weak import after 2027-01-18.
    if (!CGImageSourceSetCodecComparisonTelemetryHandler)
        return;

    CGImageSourceSetCodecComparisonTelemetryHandler(^(CFStringRef eventName, CFDictionaryRef payload) {
        if (!eventName || !payload)
            return;

        CodecComparisonTelemetryPayload entries;
        entries.reserveInitialCapacity(static_cast<size_t>(CFDictionaryGetCount(payload)));
        CFDictionaryApplyFunction(payload, [](const void* key, const void* value, void* context) {
            if (!key || !value || CFGetTypeID(key) != CFStringGetTypeID())
                return;
            if (auto telemetryValue = codecComparisonTelemetryValue(value)) {
                auto& passedEntries = *static_cast<CodecComparisonTelemetryPayload*>(context);
                passedEntries.append({ String(static_cast<CFStringRef>(key)), WTF::move(*telemetryValue) });
            }
        }, &entries);

        RunLoop::mainSingleton().dispatch([eventName = String(eventName), entries = WTF::move(entries)] mutable {
            // Telemetry is not worth a synchronous round trip to establish a connection, so drop the event if there isn't one.
            RefPtr networkProcessConnection = WebProcess::singleton().existingNetworkProcessConnection();
            if (!networkProcessConnection) {
                RELEASE_LOG_ERROR(Images, "ImageIO codec comparison telemetry handler: Dropping event %{public}s because there is no Network process connection", eventName);
                return;
            }
            networkProcessConnection->connection().send(Messages::NetworkConnectionToWebProcess::SendImageIOCodecComparisonTelemetry(WTF::move(eventName), WTF::move(entries)), 0);
        });
    });
}
#endif // HAVE(IMAGEIO_CODEC_COMPARISON_TELEMETRY_HANDLER) && defined(CGIMAGESOURCESETCODECCOMPARISONTELEMETRYHANDLER_SUPPORTED)

void WebProcess::platformInitializeWebProcess(WebProcessCreationParameters& parameters)
{
#if ENABLE(SCRIPT_SOURCE_PROFILING)
    if (parameters.isScriptSourceProfilingEnabled) {
        installWebScriptSourceProfiler();
        RELEASE_LOG(Process, "WebProcess::platformInitializeWebProcess: installed the script source profiler");
    }
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    // Set JSC options early, before any VM creation
    if (parameters.shouldEnableWebAssemblyDebugger) [[unlikely]] {
        JSC::Options::AllowUnfinalizedAccessScope scope;
        JSC::Options::enableWasmDebugger() = true;
        JSC::Options::notifyOptionsChanged();
    }
#endif

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    initializeLogForwarding(parameters.isDebugLoggingEnabled);
#endif

#if ENABLE(NOTIFY_BLOCKING)
    for (const auto& [name, state] : borrow(parameters.notifyState))
        setNotifyState(name, state);
#endif

    RELEASE_LOG_FORWARDABLE(Process, PlatformInitializeWebProcess);

    if (mach_port_t taskNamePort = MACH_PORT_NULL; task_name_for_pid(mach_task_self(), getpid(), &taskNamePort) == KERN_SUCCESS)
        parentProcessConnection()->send(Messages::WebProcessProxy::SetTaskNamePort(MachSendRight::adopt(taskNamePort)), 0);

#if PLATFORM(IOS_FAMILY) && ENABLE(UIPROCESS_PERIODIC_MEMORY_MONITOR)
    parentProcessConnection()->send(Messages::WebProcessProxy::DidComputeAvailableMemory(WTF::availableMemory()), 0);
#endif

#if USE(EXTENSIONKIT)
    // Workaround for crash seen when running tests. See rdar://118186487.
    unsetenv("BSServiceDomains");
#endif

    applyProcessCreationParameters(WTF::move(parameters.auxiliaryProcessParameters));

    setQOS(parameters.latencyQOS, parameters.throughputQOS);

#if HAVE(CATALYST_USER_INTERFACE_IDIOM_AND_SCALE_FACTOR)
    auto [overrideUserInterfaceIdiom, overrideScaleFactor] = parameters.overrideUserInterfaceIdiomAndScale;
    _UIApplicationCatalystRequestViewServiceIdiomAndScaleFactor(static_cast<UIUserInterfaceIdiom>(overrideUserInterfaceIdiom), overrideScaleFactor);
#endif

    m_uiProcessBundleIdentifier = parameters.uiProcessBundleIdentifier;

#if ENABLE(SANDBOX_EXTENSIONS)
    SandboxExtension::consumePermanently(parameters.uiProcessBundleResourcePathExtensionHandle);
#if PLATFORM(COCOA) && ENABLE(REMOTE_INSPECTOR)
    Inspector::RemoteInspector::setNeedMachSandboxExtension(!SandboxExtension::consumePermanently(parameters.enableRemoteWebInspectorExtensionHandles));
#endif
#endif

#if HAVE(VIDEO_RESTRICTED_DECODING)
#if (PLATFORM(MAC) || PLATFORM(MACCATALYST)) && !ENABLE(TRUSTD_BLOCKING_IN_WEBCONTENT)
    OSObjectPtr<dispatch_semaphore_t> codeCheckSemaphore;
    if (SandboxExtension::consumePermanently(parameters.trustdExtensionHandle)) {
        // Open up a Mach connection to trustd by doing a code check validation on the main bundle.
        // This is required since launchd will be blocked after process launch, which prevents new Mach connections to be created.
        // FIXME: remove this once <rdar://90127163> is fixed.
        // Dispatch this work on a thread to avoid blocking the main thread. We will wait for this to complete at the end of this method.
        codeCheckSemaphore = adoptOSObject(dispatch_semaphore_create(0));
        dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_USER_INTERACTIVE, 0), [codeCheckSemaphore = codeCheckSemaphore] {
            auto bundleURL = adoptCF(CFBundleCopyBundleURL(RetainPtr { CFBundleGetMainBundle() }.get()));
            SecStaticCodeRef code = nullptr;
            if (bundleURL)
                SecStaticCodeCreateWithPath(bundleURL.get(), kSecCSDefaultFlags, &code);
            if (code) {
                SecStaticCodeCheckValidity(code, kSecCSDoNotValidateResources | kSecCSDoNotValidateExecutable, nullptr);
                CFRelease(code);
            }
            dispatch_semaphore_signal(codeCheckSemaphore.get());
        });
    }
#endif // PLATFORM(MAC)
    OptionSet<VideoDecoderBehavior> videoDecoderBehavior;
    
    if (parameters.enableDecodingHEIC) {
        ProcessCapabilities::setHEICDecodingEnabled(true);
        videoDecoderBehavior.add(VideoDecoderBehavior::EnableHEIC);
    }

    if (parameters.enableDecodingAVIF) {
        ProcessCapabilities::setAVIFDecodingEnabled(true);
        videoDecoderBehavior.add(VideoDecoderBehavior::EnableAVIF);
    }

#if USE(CG)
    if (parameters.enableDecodingHEIC || parameters.enableDecodingAVIF) {
        static bool restricted { false };
        if (!std::exchange(restricted, true)) {
            OSStatus ok = CGImageSourceEnableRestrictedDecoding();
            ASSERT_UNUSED(ok, ok == noErr);
        }
    }
#endif

    if (videoDecoderBehavior) {
        videoDecoderBehavior.add({ VideoDecoderBehavior::AvoidIOSurface, VideoDecoderBehavior::AvoidHardware });
        setVideoDecoderBehaviors(videoDecoderBehavior);
    }
#endif // HAVE(VIDEO_RESTRICTED_DECODING)

#if HAVE(IMAGEIO_CODEC_COMPARISON_TELEMETRY_HANDLER) && defined(CGIMAGESOURCESETCODECCOMPARISONTELEMETRYHANDLER_SUPPORTED)
    // ImageIO requires this handler to be set before the first decode.
    installImageIOCodecComparisonTelemetryHandler();
#endif

    // Disable NSURLCache.
    auto urlCache = adoptNS([[NSURLCache alloc] initWithMemoryCapacity:0 diskCapacity:0 diskPath:nil]);
    [NSURLCache setSharedURLCache:urlCache.get()];

#if PLATFORM(MAC)
    WebCore::FontCache::setFontAllowlist(parameters.fontAllowList);
#endif

    WebCore::registerMemoryReleaseNotifyCallbacks();
    MemoryPressureHandler::ReliefLogger::setLoggingEnabled(parameters.shouldEnableMemoryPressureReliefLogging);

    setEnhancedAccessibility(parameters.accessibilityEnhancedUserInterfaceEnabled);

#if PLATFORM(IOS_FAMILY)
    setCurrentUserInterfaceIdiom(parameters.currentUserInterfaceIdiom);
    setLocalizedDeviceModel(parameters.localizedDeviceModel);
    if (setContentSizeCategory(parameters.contentSizeCategory))
        Page::invalidateAllFontCaches();
#if ENABLE(VIDEO_PRESENTATION_MODE)
    setSupportsPictureInPicture(parameters.supportsPictureInPicture);
#endif
#endif

#if USE(APPKIT)
    // We don't need to talk to the Dock.
    [NSApplication _preventDockConnections];

    [[NSUserDefaults standardUserDefaults] registerDefaults:@{
        @"NSApplicationCrashOnExceptions": @YES,
        @"ApplePersistence": @(-1) // Number -1 means NO + no logging to log and console. See <rdar://7749927>.
    }];

    // rdar://9118639 accessibilityFocusedUIElement in NSApplication defaults to use the keyWindow. Since there's
    // no window in WK2, NSApplication needs to use the focused page's focused element.
    Method methodToPatch = class_getInstanceMethod([NSApplication class], @selector(accessibilityFocusedUIElement));
    method_setImplementation(methodToPatch, (IMP)NSApplicationAccessibilityFocusedUIElement);

    auto method = class_getInstanceMethod([NSApplication class], @selector(_updateCanQuitQuietlyAndSafely));
    method_setImplementation(method, (IMP)preventAppKitFromContactingLaunchServices);
#endif

#if (PLATFORM(MAC) || PLATFORM(MACCATALYST)) && !ENABLE(LAUNCHSERVICES_SANDBOX_EXTENSION_BLOCKING)
    if (parameters.launchServicesExtensionHandle) {
        RefPtr sandboxExtension = SandboxExtension::create(WTF::move(*parameters.launchServicesExtensionHandle));
        m_launchServicesExtension = sandboxExtension;
        if (sandboxExtension) {
            bool ok = sandboxExtension->consume();
            ASSERT_UNUSED(ok, ok);
        }
    }

    // Register the application. This will also check in with Launch Services.
    _RegisterApplication(nullptr, nullptr);
#if PLATFORM(MACCATALYST)
    revokeLaunchServicesSandboxExtension();
#endif
#endif

#if PLATFORM(MAC)
    // Update process name while holding the Launch Services sandbox extension
    updateProcessName(IsInProcessInitialization::Yes);

#if !ENABLE(LAUNCHSERVICES_SANDBOX_EXTENSION_BLOCKING)
    // Disable relaunch on login. This is also done from -[NSApplication init] by dispatching -[NSApplication disableRelaunchOnLogin] on a non-main thread.
    // This will be in a race with the closing of the Launch Services connection, so call it synchronously here.
    // The cost of calling this should be small, and it is not expected to have any impact on performance.
    _LSSetApplicationInformationItem(kLSDefaultSessionID, RetainPtr { _LSGetCurrentApplicationASN() }.get(), _kLSPersistenceSuppressRelaunchAtLoginKey, kCFBooleanTrue, nullptr);
#endif

    // App nap must be manually enabled when not running the NSApplication run loop.
    __CFRunLoopSetOptionsReason(__CFRunLoopOptionsEnableAppNap, CFSTR("Finished checkin as application - enable app nap"));

#if ENABLE(INITIALIZE_NSAPPLICATION_ON_DEMAND)
    _RegisterApplication(nullptr, nullptr);
#else
    // Initialize the shared application so method calls using `NSApp` are not no-ops.
    [NSApplication sharedApplication];
#endif // ENABLE(INITIALIZE_NSAPPLICATION_ON_DEMAND)
#endif // PLATFORM(MAC)

#if !ENABLE(CFPREFS_DIRECT_MODE)
    WTF::listenForLanguageChangeNotifications();
#endif

#if TARGET_OS_IPHONE
    // Priority decay on iOS 9 is impacting page load time so we fix the priority of the WebProcess' main thread (rdar://problem/22003112).
    pthread_set_fixedpriority_self();
#endif

    ASSERT(parentProcessConnection());
    if (!parameters.mediaMIMETypes.isEmpty())
        setMediaMIMETypes(parameters.mediaMIMETypes);
    else {
        AVAssetMIMETypeCache::singleton().setCacheMIMETypesCallback([connection = protect(parentProcessConnection())](const Vector<String>& types) {
            connection->send(Messages::WebProcessProxy::CacheMediaMIMETypes(types), 0);
        });
    }
    ASSERT(parentProcessConnection());

#if ENABLE(MEDIA_SOURCE)
    if (!parameters.mediaSourceTypesSupported.isEmpty())
        MediaSourceTypeSupportedCache::singleton().initialize(WTF::move(parameters.mediaSourceTypesSupported));

    MediaSourceTypeSupportedCache::singleton().setCacheUpdateCallback([connection = protect(parentProcessConnection())](const String& type, bool isSupported) {
        connection->send(Messages::WebProcessProxy::CacheMediaSourceTypeSupported(type, isSupported), 0);
    });
#endif

    WebCore::PlatformScreen::updateSingletonProperties(WTF::move(parameters.screenProperties));

#if PLATFORM(MAC)
    scrollerStylePreferenceChanged(parameters.useOverlayScrollbars);
#endif

#if HAVE(TEXT_SCALE_FACTOR)
    setTextScaleFactor(parameters.textScaleFactor);
#endif

#if PLATFORM(VISION)
    SandboxExtension::consumePermanently(parameters.metalCacheDirectoryExtensionHandles);
#endif

    setSystemHasBattery(parameters.systemHasBattery);
#if PLATFORM(MAC)
    setSystemHasAC(parameters.systemHasAC);
#endif

#if PLATFORM(IOS_FAMILY)
    RenderThemeIOS::setCSSValueToSystemColorMap(WTF::move(parameters.cssValueToSystemColorMap));
    RenderThemeIOS::setFocusRingColor(parameters.focusRingColor);
#endif

    WebCore::sleepDisablerClient() = makeUnique<WebSleepDisablerClient>();

#if PLATFORM(MAC) && !ENABLE(HARDWARE_JPEG)
    if (PAL::isMediaToolboxFrameworkAvailable() && PAL::canLoad_MediaToolbox_FigPhotoDecompressionSetHardwareCutoff())
        PAL::softLinkMediaToolboxFigPhotoDecompressionSetHardwareCutoff(kPALFigPhotoContainerFormat_JFIF, INT_MAX);
#endif

    SystemSoundManager::singleton().setSystemSoundDelegate(makeUnique<WebSystemSoundDelegate>());

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
    WebCore::CaptionUserPreferencesMediaAF::setCaptionPreferencesDelegate(makeUnique<WebCaptionPreferencesDelegate>());
#endif

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    bool installedAuthenticationCallback = false;
#if ENABLE(AX_ENHANCED_AUTHENTICATION)
    installedAuthenticationCallback = installAXAuthenticationDecisionCallbackAdditions(requestAXAuthenticationDecision);
#endif
    if (!installedAuthenticationCallback && canLoad_HIServices__AXSetAuditTokenIsAuthenticatedCallback())
        softLink_HIServices__AXSetAuditTokenIsAuthenticatedCallback(isAXAuthenticatedCallback);
#endif

#if HAVE(IOSURFACE)
    WebCore::IOSurface::setMaximumSize(parameters.maximumIOSurfaceSize);
    WebCore::IOSurface::setBytesPerRowAlignment(parameters.bytesPerRowIOSurfaceAlignment);
#endif

    accessibilityPreferencesDidChange(parameters.accessibilityPreferences);
#if PLATFORM(IOS_FAMILY)
    _AXSApplicationAccessibilitySetEnabled(parameters.applicationAccessibilityEnabled);
#endif

    disableURLSchemeCheckInDataDetectors();

#if ENABLE(QUICKLOOK_SANDBOX_RESTRICTIONS)
    if (auto auditToken = protect(parentProcessConnection())->getAuditToken()) {
        bool parentCanSetStateFlags = WTF::hasEntitlementValueInArray(auditToken.value(), "com.apple.private.security.enable-state-flags"_s, "EnableQuickLookSandboxResources"_s);
        if (parentCanSetStateFlags) {
            auto auditToken = auditTokenForSelf();
            bool status = sandbox_enable_state_flag("ParentProcessCanEnableQuickLookStateFlag", auditToken.value());
            WEBPROCESS_RELEASE_LOG(Sandbox, "Enabling ParentProcessCanEnableQuickLookStateFlag state flag, status = %d", status);
        }
    }
#endif

#if HAVE(LIQUID_GLASS)
    setLiquidGlassEnabled(parameters.isLiquidGlassEnabled);
#endif

#if HAVE(VIDEO_RESTRICTED_DECODING) && (PLATFORM(MAC) || PLATFORM(MACCATALYST)) && !ENABLE(TRUSTD_BLOCKING_IN_WEBCONTENT)
    if (codeCheckSemaphore)
        dispatch_semaphore_wait(codeCheckSemaphore.get(), DISPATCH_TIME_FOREVER);
#endif

#if ENABLE(CLOSE_WEBCONTENT_XPC_CONNECTION_POST_LAUNCH)
    xpc_connection_cancel(protect(parentProcessConnection()->xpcConnection()));
#endif

    if (getenv("WEBKIT_PAUSE_WEB_PROCESS_ON_LAUNCH"))
        WTF::sleep(5_s);
}

void WebProcess::platformSetWebsiteDataStoreParameters(WebProcessDataStoreParameters&& parameters)
{
#if ENABLE(SANDBOX_EXTENSIONS)
#if !ENABLE(GPU_PROCESS)
    SandboxExtension::consumePermanently(parameters.mediaCacheDirectoryExtensionHandle);
#endif
    SandboxExtension::consumePermanently(parameters.mediaKeyStorageDirectoryExtensionHandle);
    SandboxExtension::consumePermanently(parameters.javaScriptConfigurationDirectoryExtensionHandle);
#endif
#if PLATFORM(IOS_FAMILY)
#if !USE(EXTENSIONKIT)
    SandboxExtension::consumePermanently(parameters.containerTemporaryDirectoryExtensionHandle);
#endif // !USE(EXTENSIONKIT)
#if ENABLE(LLVM_PROFILE_GENERATION)
    WebKit::initializeLLVMProfiling();
    WebCore::initializeLLVMProfiling();
    JSC::initializeLLVMProfiling();
#endif // ENABLE(LLVM_PROFILE_GENERATION)
#endif // PLATFORM(IOS_FAMILY)

    if (!parameters.javaScriptConfigurationDirectory.isEmpty()) {
        auto javaScriptConfigFile = makeString(parameters.javaScriptConfigurationDirectory, "/JSC.config"_s);
        JSC::processConfigFile(makeUTF8CString(javaScriptConfigFile).data(), "com.apple.WebKit.WebContent"_s, makeUTF8CString(m_uiProcessBundleIdentifier));
    }
}

void WebProcess::initializeProcessName(const AuxiliaryProcessInitializationParameters& parameters)
{
#if PLATFORM(MAC)
    m_uiProcessName = parameters.uiProcessName;
#else
    UNUSED_PARAM(parameters);
#endif
}

void WebProcess::blockIOKit()
{
#if HAVE(SANDBOX_STATE_FLAGS) && !ENABLE(WEBCONTENT_GPU_SANDBOX_EXTENSIONS_BLOCKING)
    if (auto auditToken = auditTokenForSelf())
        sandbox_enable_state_flag("BlockIOKitInWebContentSandbox", *auditToken);
#endif
    ProcessCapabilities::setHardwareAcceleratedDecodingDisabled(true);
    ProcessCapabilities::setCanUseAcceleratedBuffers(false);
    static bool disabled { false };
    if (!std::exchange(disabled, true)) {
        OSStatus ok = CGImageSourceDisableHardwareDecoding();
        ASSERT_UNUSED(ok, ok == noErr);
    }
}

std::optional<audit_token_t> WebProcess::auditTokenForSelf()
{
    if (m_auditTokenForSelf)
        return m_auditTokenForSelf;

    audit_token_t auditToken = { 0 };
    mach_msg_type_number_t info_size = TASK_AUDIT_TOKEN_COUNT;
    kern_return_t kr = task_info(mach_task_self(), TASK_AUDIT_TOKEN, reinterpret_cast<integer_t *>(&auditToken), &info_size);
    if (kr != KERN_SUCCESS) {
        WEBPROCESS_RELEASE_LOG_ERROR(Process, "Unable to get audit token for self. Error: %{public}s (%x)", mach_error_string(kr), kr);
        return std::nullopt;
    }
    m_auditTokenForSelf = auditToken;
    return m_auditTokenForSelf;
}

void WebProcess::updateProcessName(IsInProcessInitialization isInProcessInitialization)
{
#if PLATFORM(MAC)
    RetainPtr<NSString> applicationName;
    switch (m_processType) {
    case ProcessType::Inspector:
        SUPPRESS_UNRETAINED_ARG applicationName = adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"%@ Web Inspector", "Visible name of Web Inspector's web process. The argument is the application name."), m_uiProcessName.createNSString().get()]).get();
        break;
    case ProcessType::ServiceWorker:
        SUPPRESS_UNRETAINED_ARG applicationName = adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"%@ Service Worker (%@)", "Visible name of Service Worker process. The argument is the application name."), m_uiProcessName.createNSString().get(), m_registrableDomain.string().createNSString().get()]).get();
        break;
    case ProcessType::PrewarmedWebContent:
        SUPPRESS_UNRETAINED_ARG applicationName = adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"%@ Web Content (Prewarmed)", "Visible name of the web process. The argument is the application name."), m_uiProcessName.createNSString().get()]).get();
        break;
    case ProcessType::CachedWebContent:
        SUPPRESS_UNRETAINED_ARG applicationName = adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"%@ Web Content (Cached)", "Visible name of the web process. The argument is the application name."), m_uiProcessName.createNSString().get()]).get();
        break;
    case ProcessType::WebContent:
        SUPPRESS_UNRETAINED_ARG applicationName = adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"%@ Web Content", "Visible name of the web process. The argument is the application name."), m_uiProcessName.createNSString().get()]).get();
        break;
    }

#if ENABLE(SET_WEBCONTENT_PROCESS_INFORMATION_IN_NETWORK_PROCESS)
    // During WebProcess initialization, we are still able to talk to LaunchServices to set the process name so there is no need to go
    // via the NetworkProcess. Prewarmed WebProcesses also do not have a network process connection until they are actually used by
    // a page, and the print process never has one.

    String displayName = applicationName.get();
    if (m_sessionID && !m_isPrintProcess) {
        auto auditToken = auditTokenForSelf();
        if (!auditToken)
            return;
        protect(ensureNetworkProcessConnection())->connection().send(Messages::NetworkConnectionToWebProcess::UpdateActivePages(displayName, { }, *auditToken), 0);
        return;
    }
#if ENABLE(LAUNCHSERVICES_SANDBOX_EXTENSION_BLOCKING)
    m_pendingDisplayName = WTF::move(displayName);
    return;
#endif
#endif // ENABLE(SET_WEBCONTENT_PROCESS_INFORMATION_IN_NETWORK_PROCESS)

#if !ENABLE(LAUNCHSERVICES_SANDBOX_EXTENSION_BLOCKING)
    // Note that it is important for _RegisterApplication() to have been called before setting the display name.
    auto error = _LSSetApplicationInformationItem(kLSDefaultSessionID, RetainPtr { _LSGetCurrentApplicationASN() }.get(), _kLSDisplayNameKey, (CFStringRef)applicationName.get(), nullptr);
    ASSERT(!error);
    if (error) {
        WEBPROCESS_RELEASE_LOG_ERROR(Process, "updateProcessName: Failed to set the display name of the WebContent process, error code=%ld", static_cast<long>(error));
        return;
    }
#if ASSERT_ENABLED
    // It is possible for _LSSetApplicationInformationItem() to return 0 and yet fail to set the display name so we make sure the display name has actually been set.
    String actualApplicationName = adoptCF((CFStringRef)_LSCopyApplicationInformationItem(kLSDefaultSessionID, RetainPtr { _LSGetCurrentApplicationASN() }.get(), _kLSDisplayNameKey)).get();
    ASSERT(!actualApplicationName.isEmpty());
#endif
#endif
#else
    UNUSED_PARAM(isInProcessInitialization);
#endif // PLATFORM(MAC)
}

#if PLATFORM(IOS_FAMILY)
static NSString *webProcessLoaderAccessibilityBundlePath()
{
    RetainPtr path = (__bridge NSString *)GSSystemRootDirectory();
#if PLATFORM(MACCATALYST)
    path = [path stringByAppendingPathComponent:@"System/iOSSupport"];
#endif
    return [path stringByAppendingPathComponent:@"System/Library/AccessibilityBundles/WebProcessLoader.axbundle"];
}

static NSString *webProcessAccessibilityBundlePath()
{
    RetainPtr path = (__bridge NSString *)GSSystemRootDirectory();
#if PLATFORM(MACCATALYST)
    path = [path stringByAppendingPathComponent:@"System/iOSSupport"];
#endif
    return [path stringByAppendingPathComponent:@"System/Library/AccessibilityBundles/WebProcess.axbundle"];
}
#endif

static void registerWithAccessibility()
{
#if USE(APPKIT)
    [NSAccessibilityRemoteUIElement setRemoteUIApp:YES];
#endif

#if PLATFORM(IOS_FAMILY)
    RetainPtr bundlePath = webProcessLoaderAccessibilityBundlePath();
    NSError *error = nil;
    if (![[NSBundle bundleWithPath:bundlePath.get()] loadAndReturnError:&error])
        LOG_ERROR("Failed to load accessibility bundle at %@: %@", bundlePath.get(), error);

    // This code will eagerly start the in-process AX server.
    // This enables us to revoke the Mach bootstrap sandbox extension.
    RetainPtr webProcessAXBundlePath = webProcessAccessibilityBundlePath();
    RetainPtr bundle = [NSBundle bundleWithPath:webProcessAXBundlePath.get()];
    error = nil;
    if ([bundle loadAndReturnError:&error]) {
        BEGIN_BLOCK_OBJC_EXCEPTIONS
        [[bundle principalClass] valueForKey:@"accessibilityInitializeBundle"];
        END_BLOCK_OBJC_EXCEPTIONS
    } else
        LOG_ERROR("Failed to load accessibility bundle at %@: %@", webProcessAXBundlePath.get(), error);
#endif
}

#if USE(OS_STATE)

RetainPtr<NSDictionary> WebProcess::additionalStateForDiagnosticReport() const
{
    auto stateDictionary = adoptNS([[NSMutableDictionary alloc] init]);
    {
        auto memoryUsageStats = adoptNS([[NSMutableDictionary alloc] init]);
        for (auto& [key, value] : PerformanceLogging::memoryUsageStatistics(ShouldIncludeExpensiveComputations::Yes)) {
            auto keyString = adoptNS([[NSString alloc] initWithUTF8String:key]);
            [memoryUsageStats setObject:@(value) forKey:keyString.get()];
        }
        [stateDictionary setObject:memoryUsageStats.get() forKey:@"Memory Usage Stats"];
    }
    {
        auto jsObjectCounts = adoptNS([[NSMutableDictionary alloc] init]);
        for (auto& it : PerformanceLogging::javaScriptObjectCounts()) {
            auto keyString = adoptNS([[NSString alloc] initWithUTF8String:it.key]);
            [jsObjectCounts setObject:@(it.value) forKey:keyString.get()];
        }
        [stateDictionary setObject:jsObjectCounts.get() forKey:@"JavaScript Object Counts"];
    }
    auto pageLoadTimes = createNSArray(borrow(m_pageMap).values(), [](auto& page) -> id {
        if (page->usesEphemeralSession())
            return nil;

        return [NSDate dateWithTimeIntervalSince1970:page->loadCommitTime().secondsSinceEpoch().seconds()];
    });
    auto websamStateDescription = MemoryPressureHandler::processStateDescription().createNSString();
    [stateDictionary setObject:websamStateDescription.get() forKey:@"Websam State"];

    // Adding an empty array to the process state may provide an
    // indication of the existance of private sessions, which we'd like
    // to hide, so don't add empty arrays.
    if ([pageLoadTimes count])
        [stateDictionary setObject:pageLoadTimes.get() forKey:@"Page Load Times"];

    // --- Possibly add other state here as other entries in the dictionary. ---
    return stateDictionary;
}

#endif // USE(OS_STATE)

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
#if ENABLE(STREAMING_IPC_IN_LOG_FORWARDING)
void WebProcess::sendCreateLogStreamToParent(IPC::Connection& parentConnection, IPC::StreamServerConnectionHandle&& handle, LogStreamIdentifier identifier, CompletionHandler<void()>&& completionHandler)
{
    parentConnection.sendWithAsyncReply(Messages::WebProcessProxy::CreateLogStream(WTF::move(handle), identifier), WTF::move(completionHandler));
}
#else
void WebProcess::sendCreateLogStreamToParent(IPC::Connection& parentConnection, LogStreamIdentifier identifier, CompletionHandler<void()>&& completionHandler)
{
    parentConnection.sendWithAsyncReply(Messages::WebProcessProxy::CreateLogStream(identifier), WTF::move(completionHandler));
}
#endif

#endif

void WebProcess::platformInitializeProcess(const AuxiliaryProcessInitializationParameters& parameters)
{
    WebCore::PublicSuffixStore::singleton().enablePublicSuffixCache();

#if PLATFORM(MAC)
    // Deny the WebContent process access to the WindowServer.
    // This call will not succeed if there are open WindowServer connections at this point.
    auto retval = CGSSetDenyWindowServerConnections(true);
    RELEASE_ASSERT(retval == kCGErrorSuccess);
#if ENABLE(LAUNCHSERVICES_SANDBOX_EXTENSION_BLOCKING)
    setApplicationIsDaemon();
#endif
    MainThreadSharedTimer::shouldSetupPowerObserver() = false;
#endif // PLATFORM(MAC)

    if (parameters.extraInitializationData.get<HashTranslatorASCIILiteral>("inspector-process"_s) == "1"_s)
        m_processType = ProcessType::Inspector;
    else if (parameters.extraInitializationData.get<HashTranslatorASCIILiteral>("service-worker-process"_s) == "1"_s) {
        m_processType = ProcessType::ServiceWorker;
#if PLATFORM(MAC)
        m_registrableDomain = RegistrableDomain::uncheckedCreateFromRegistrableDomainString(parameters.extraInitializationData.get<HashTranslatorASCIILiteral>("registrable-domain"_s));
#endif
    }
    else if (parameters.extraInitializationData.get<HashTranslatorASCIILiteral>("is-prewarmed"_s) == "1"_s)
        m_processType = ProcessType::PrewarmedWebContent;
    else
        m_processType = ProcessType::WebContent;

#if USE(OS_STATE)
    registerWithStateDumper("WebContent state"_s);
#endif

#if HAVE(APP_SSO) || PLATFORM(MACCATALYST)
    [NSURLSession _disableAppSSO];
#endif

#if HAVE(CSCHECKFIXDISABLE)
    // _CSCheckFixDisable() needs to be called before checking in with Launch Services. The WebContent process is checking in
    // with Launch Services in WebProcess::platformInitializeWebProcess when calling +[NSApplication _accessibilityInitialize].
    _CSCheckFixDisable();
#endif
}

#if USE(APPKIT)
void WebProcess::stopRunLoop()
{
    AuxiliaryProcess::stopNSRunLoop();
}
#endif

void WebProcess::platformTerminate()
{
    AVAssetMIMETypeCache::singleton().setCacheMIMETypesCallback(nullptr);
}

RetainPtr<CFDataRef> WebProcess::sourceApplicationAuditData() const
{
#if USE(SOURCE_APPLICATION_AUDIT_DATA)
    ASSERT(parentProcessConnection());
    if (!parentProcessConnection())
        return nullptr;
    std::optional<audit_token_t> auditToken = protect(parentProcessConnection())->getAuditToken();
    if (!auditToken)
        return nullptr;
    return adoptCF(CFDataCreate(nullptr, (const UInt8*)&*auditToken, sizeof(*auditToken)));
#else
    return nullptr;
#endif
}

void WebProcess::initializeSandbox(const AuxiliaryProcessInitializationParameters& parameters, SandboxInitializationParameters& sandboxParameters)
{
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)

#if ENABLE(AUDIO_DECODER_REGISTRATION)
    registerOpusDecoderIfNeeded();
    registerVorbisDecoderIfNeeded();
#endif

    RetainPtr webKitBundle = webKitFrameworkBundle();

#if CPU(ARM64)
    sandboxParameters.setOverrideSandboxProfilePath(makeString(String([webKitBundle resourcePath]), "/com.apple.WebProcess.sb"_s));
#else
    sandboxParameters.setOverrideSandboxProfilePath(makeString(String([webKitBundle resourcePath]), "/com.apple.WebProcess.x86.sb"_s));
#endif

    AuxiliaryProcess::initializeSandbox(parameters, sandboxParameters);
#elif ENABLE(SIMULATOR_SANDBOX)
    RetainPtr webKitBundle = webKitFrameworkBundle();
    String path = makeString(String([webKitBundle bundlePath]), "/com.apple.WebKit.WebContent.simulator"_s);
    auto handle = FileSystem::openFile(path.impl(), FileSystem::FileOpenMode::Read, FileSystem::FileAccessPermission::All, { FileSystem::FileLockMode::Exclusive, FileSystem::FileLockMode::Nonblocking });
    if (auto data = handle.readAll()) {
        int rv = sandbox_apply_bytecode(data->mutableSpan().data(), data->size(), nullptr);
        RELEASE_ASSERT(!rv);
    }
#endif
}

#if PLATFORM(MAC)

static NSURL *origin(WebPage& page)
{
    auto rootFrameOriginString = page.rootFrameOriginString();
    // +[NSURL URLWithString:] returns nil when its argument is malformed. It's unclear when we would have a malformed URL here,
    // but it happens in practice according to <rdar://problem/14173389>. Leaving an assertion in to catch a reproducible case.
    ASSERT([NSURL URLWithString:rootFrameOriginString.createNSString().get()]);
    return [NSURL URLWithString:rootFrameOriginString.createNSString().get()];
}

static Vector<String> activePagesOrigins(const HashMap<PageIdentifier, Ref<WebPage>>& pageMap)
{
    Vector<String> origins;
    for (Ref page : borrow(pageMap).values()) {
        if (page->usesEphemeralSession())
            continue;

        RetainPtr originAsURL = origin(page);
        if (!originAsURL)
            continue;

        origins.append(WTF::userVisibleString(originAsURL.get()));
    }
    return origins;
}
#endif

void WebProcess::getProcessDisplayName(CompletionHandler<void(String&&)>&& completionHandler)
{
#if PLATFORM(MAC)
    auto auditToken = auditTokenForSelf();
    if (!auditToken)
        return completionHandler({ });
    protect(ensureNetworkProcessConnection())->connection().sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::GetProcessDisplayName(*auditToken), WTF::move(completionHandler));
#else
    completionHandler({ });
#endif
}

void WebProcess::updateActivePages(const String& overrideDisplayName)
{
#if PLATFORM(MAC)
#if ENABLE(SET_WEBCONTENT_PROCESS_INFORMATION_IN_NETWORK_PROCESS)
    auto auditToken = auditTokenForSelf();
    if (!auditToken)
        return;
    protect(ensureNetworkProcessConnection())->connection().send(Messages::NetworkConnectionToWebProcess::UpdateActivePages(overrideDisplayName, activePagesOrigins(m_pageMap), *auditToken), 0);
#else
    if (!overrideDisplayName) {
        RunLoop::mainSingleton().dispatch([activeOrigins = activePagesOrigins(m_pageMap)] {
            _LSSetApplicationInformationItem(kLSDefaultSessionID, RetainPtr { _LSGetCurrentApplicationASN() }.get(), CFSTR("LSActivePageUserVisibleOriginsKey"), (__bridge CFArrayRef)createNSArray(activeOrigins).get(), nullptr);
        });
    } else {
        RunLoop::mainSingleton().dispatch([name = overrideDisplayName.createCFString()] {
            _LSSetApplicationInformationItem(kLSDefaultSessionID, RetainPtr { _LSGetCurrentApplicationASN() }.get(), _kLSDisplayNameKey, name.get(), nullptr);
        });
    }
#endif
#endif
}

void WebProcess::getActivePagesOriginsForTesting(CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
#if PLATFORM(MAC)
    completionHandler(activePagesOrigins(m_pageMap));
#else
    completionHandler({ });
#endif
}

void WebProcess::updateCPULimit()
{
#if PLATFORM(MAC)
    std::optional<double> cpuLimit;
    if (m_processType == ProcessType::ServiceWorker)
        cpuLimit = serviceWorkerCPULimit;
    else {
        // Use the largest limit among all pages in this process.
        for (auto& page : m_pageMap.values()) {
            auto pageCPULimit = page->cpuLimit();
            if (!pageCPULimit) {
                cpuLimit = std::nullopt;
                break;
            }
            if (!cpuLimit || pageCPULimit > cpuLimit.value())
                cpuLimit = pageCPULimit;
        }
    }

    if (m_cpuLimit == cpuLimit)
        return;

    m_cpuLimit = cpuLimit;
    updateCPUMonitorState(CPUMonitorUpdateReason::LimitHasChanged);
#endif
}

void WebProcess::updateCPUMonitorState(CPUMonitorUpdateReason reason)
{
#if PLATFORM(MAC)
    if (!m_cpuLimit) {
        if (CheckedPtr cpuMonitor = m_cpuMonitor.get())
            cpuMonitor->setCPULimit(std::nullopt);
        return;
    }

    if (!m_cpuMonitor) {
        lazyInitialize(m_cpuMonitor, makeUnique<CPUMonitor>(cpuMonitoringInterval, [weakThis = WeakPtr { *this }](double cpuUsage) {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            if (protectedThis->m_processType == ProcessType::ServiceWorker)
                WEBPROCESS_RELEASE_LOG_ERROR_WITH_THIS(protectedThis.get(), ProcessSuspension, "updateCPUMonitorState: Service worker process exceeded CPU limit of %.1f%% (was using %.1f%%)", protectedThis->m_cpuLimit.value() * 100, cpuUsage * 100);
            else
                WEBPROCESS_RELEASE_LOG_ERROR_WITH_THIS(protectedThis.get(), ProcessSuspension, "updateCPUMonitorState: WebProcess exceeded CPU limit of %.1f%% (was using %.1f%%) hasVisiblePages? %d", protectedThis->m_cpuLimit.value() * 100, cpuUsage * 100, protectedThis->hasVisibleWebPage());
            protect(protectedThis->parentProcessConnection())->send(Messages::WebProcessProxy::DidExceedCPULimit(), 0);
        }));
    } else if (reason == CPUMonitorUpdateReason::VisibilityHasChanged) {
        // If the visibility has changed, stop the CPU monitor before setting its limit. This is needed because the CPU usage can vary wildly based on visibility and we would
        // not want to report that a process has exceeded its background CPU limit even though most of the CPU time was used while the process was visible.
        CheckedRef { *m_cpuMonitor }->setCPULimit(std::nullopt);
    }
    CheckedRef { *m_cpuMonitor }->setCPULimit(m_cpuLimit);
#else
    UNUSED_PARAM(reason);
#endif
}

void WebProcess::destroyRenderingResources()
{
#if !RELEASE_LOG_DISABLED
    MonotonicTime startTime = MonotonicTime::now();
#endif
    CABackingStoreCollectBlocking();
#if !RELEASE_LOG_DISABLED
    MonotonicTime endTime = MonotonicTime::now();
#endif
    WEBPROCESS_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebProcessDestroyRenderingResources, (endTime - startTime).milliseconds());
}

void WebProcess::releaseSystemMallocMemory()
{
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_BACKGROUND, 0), ^{
#if !RELEASE_LOG_DISABLED
        MonotonicTime startTime = MonotonicTime::now();
#endif
        malloc_zone_pressure_relief(NULL, 0);
#if !RELEASE_LOG_DISABLED
        MonotonicTime endTime = MonotonicTime::now();
#endif
        WEBPROCESS_RELEASE_LOG(ProcessSuspension, "releaseSystemMallocMemory: took %.2fms", (endTime - startTime).milliseconds());
    });
#endif
}

#if PLATFORM(IOS_FAMILY)

void WebProcess::userInterfaceIdiomDidChange(PAL::UserInterfaceIdiom idiom)
{
    PAL::setCurrentUserInterfaceIdiom(idiom);
}

bool WebProcess::shouldFreezeOnSuspension() const
{
    switch (m_processType) {
    case ProcessType::Inspector:
    case ProcessType::ServiceWorker:
    case ProcessType::PrewarmedWebContent:
    case ProcessType::CachedWebContent:
        return false;
    case ProcessType::WebContent:
        break;
    }

    for (auto& page : m_pageMap.values()) {
        if (!page->isSuspended())
            return true;
    }

    // Since all of the pages in this process were suspended, we should not bother freezing it.
    return false;
}

void WebProcess::updateFreezerStatus()
{
    bool isFreezable = shouldFreezeOnSuspension();
    auto result = memorystatus_control(MEMORYSTATUS_CMD_SET_PROCESS_IS_FREEZABLE, getpid(), isFreezable ? 1 : 0, nullptr, 0);
    if (result)
        WEBPROCESS_RELEASE_LOG_ERROR(ProcessSuspension, "updateFreezerStatus: isFreezable=%d, error=%d", isFreezable, result);
    else
        WEBPROCESS_RELEASE_LOG(ProcessSuspension, "updateFreezerStatus: isFreezable=%d, success", isFreezable);
}

#endif

#if PLATFORM(MAC)
void WebProcess::scrollerStylePreferenceChanged(bool useOverlayScrollbars)
{
    ScrollerStyle::setUseOverlayScrollbars(useOverlayScrollbars);

    ScrollbarTheme& theme = ScrollbarTheme::theme();
    if (theme.isMockTheme())
        return;

    downcast<ScrollbarThemeMac>(theme).preferencesChanged();
    
    for (auto& page : borrow(m_pageMap).values()) {
        RefPtr corePage = page->corePage();
        if (!corePage)
            continue;
        corePage->forEachLocalFrame([](LocalFrame& frame) {
            if (RefPtr frameView = frame.view())
                frameView->scrollbarStyleDidChange();
        });
    }

    NSScrollerStyle style = useOverlayScrollbars ? NSScrollerStyleOverlay : NSScrollerStyleLegacy;
    [NSScrollerImpPair _updateAllScrollerImpPairsForNewRecommendedScrollerStyle:style];
}

#endif

#if HAVE(TEXT_SCALE_FACTOR)
void WebProcess::setTextScaleFactor(std::optional<float> textScaleFactor)
{
    if (textScaleFactor == WebCore::textScaleFactor())
        return;
    WebCore::setTextScaleFactor(textScaleFactor);
    GCRootedVector<Document*> documents;
    for (auto& weakDocument : Document::allDocuments()) {
        if (auto* document = weakDocument.get())
            documents.append(document);
    }
    for (auto* document : documents) {
        if (document->textScaleMeta() == TextScaleMeta::Scale)
            document->updateStyleAfterChangeInEnvironment();
    }
}
#endif

#if PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
static float currentBacklightLevel()
{
    return WebProcess::singleton().backlightLevel();
}

void WebProcess::backlightLevelDidChange(float backlightLevel)
{
    m_backlightLevel = backlightLevel;

    static std::once_flag onceFlag;
    std::call_once(
        onceFlag,
        [] {
            Method methodToPatch = class_getInstanceMethod([UIDevice class], @selector(_backlightLevel));
            method_setImplementation(methodToPatch, reinterpret_cast<IMP>(currentBacklightLevel));
        });
}
#endif

void WebProcess::accessibilityPreferencesDidChange(const AccessibilityPreferences& preferences)
{
#if HAVE(PER_APP_ACCESSIBILITY_PREFERENCES)
    auto appID = CFSTR("com.apple.WebKit.WebContent");
    auto reduceMotionEnabled = fromWebKitAXValueState(preferences.reduceMotionEnabled);
    if (_AXSReduceMotionEnabledApp(appID) != reduceMotionEnabled)
        _AXSSetReduceMotionEnabledApp(reduceMotionEnabled, appID);
    auto increaseButtonLegibility = fromWebKitAXValueState(preferences.increaseButtonLegibility);
    if (_AXSIncreaseButtonLegibilityApp(appID) != increaseButtonLegibility)
        _AXSSetIncreaseButtonLegibilityApp(increaseButtonLegibility, appID);
    auto enhanceTextLegibility = fromWebKitAXValueState(preferences.enhanceTextLegibility);
    if (_AXSEnhanceTextLegibilityEnabledApp(appID) != enhanceTextLegibility)
        _AXSSetEnhanceTextLegibilityEnabledApp(enhanceTextLegibility, appID);
    auto darkenSystemColors = fromWebKitAXValueState(preferences.darkenSystemColors);
    if (_AXDarkenSystemColorsApp(appID) != darkenSystemColors)
        _AXSSetDarkenSystemColorsApp(darkenSystemColors, appID);
    auto invertColorsEnabled = fromWebKitAXValueState(preferences.invertColorsEnabled);
    if (_AXSInvertColorsEnabledApp(appID) != invertColorsEnabled)
        _AXSInvertColorsSetEnabledApp(invertColorsEnabled, appID);
#endif
    setOverrideEnhanceTextLegibility(preferences.enhanceTextLegibilityOverall);
    Page::invalidateAllFontCaches();
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    m_imageAnimationEnabled = preferences.imageAnimationEnabled;
#endif
#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
    m_videoAutoplayPreviewsEnabled = preferences.videoAutoplayPreviewsEnabled;
#endif
#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    m_prefersNonBlinkingCursor = preferences.prefersNonBlinkingCursor;
#endif
    updatePageAccessibilitySettings();
}

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
void WebProcess::setMediaAccessibilityPreferences(WebCore::CaptionUserPreferences::CaptionDisplayMode captionDisplayMode, const Vector<String>& preferredLanguages)
{
    WebCore::CaptionUserPreferencesMediaAF::setCachedCaptionDisplayMode(captionDisplayMode);
    WebCore::CaptionUserPreferencesMediaAF::setCachedPreferredLanguages(preferredLanguages);

    for (auto& pageGroup : borrow(m_pageGroupMap).values()) {
        if (RefPtr captionPreferences = pageGroup->corePageGroup()->captionPreferences())
            captionPreferences->captionPreferencesChanged();
    }
}

void WebProcess::setMediaAccessibilityPreferredLanguages(const Vector<String>& preferredLanguages)
{
    WebCore::CaptionUserPreferencesMediaAF::setCachedPreferredLanguages(preferredLanguages);

    for (auto& pageGroup : borrow(m_pageGroupMap).values()) {
        if (RefPtr captionPreferences = pageGroup->corePageGroup()->captionPreferences())
            captionPreferences->captionPreferencesChanged();
    }
}

void WebProcess::setMediaAccessibilityPreferredCaptionDisplayMode(WebCore::CaptionUserPreferences::CaptionDisplayMode captionDisplayMode)
{
    WebCore::CaptionUserPreferencesMediaAF::setCachedCaptionDisplayMode(captionDisplayMode);

    for (auto& pageGroup : borrow(m_pageGroupMap).values()) {
        if (RefPtr captionPreferences = pageGroup->corePageGroup()->captionPreferences())
            captionPreferences->captionPreferencesChanged();
    }
}
#endif

void WebProcess::updatePageAccessibilitySettings()
{
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL) || ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL) || ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    for (Ref page : borrow(m_pageMap).values()) {
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
        page->updateImageAnimationEnabled();
#endif
#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
        page->updateVideoAutoplayPreviewsEnabled();
#endif

#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
        page->updatePrefersNonBlinkingCursor();
#endif
    }
#endif // ENABLE(ACCESSIBILITY_ANIMATION_CONTROL) || ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL) || ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
}

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
void WebProcess::colorPreferencesDidChange()
{
    CFNotificationCenterPostNotification(CFNotificationCenterGetLocalCenterSingleton(), CFSTR("NSColorLocalPreferencesChangedNotification"), nullptr, nullptr, true);
}
#endif

#if ENABLE(REMOTE_INSPECTOR)
void WebProcess::enableRemoteWebInspector()
{
    Inspector::RemoteInspector::singleton();
}
#endif

void WebProcess::setMediaMIMETypes(const Vector<String> types)
{
    auto& cache = AVAssetMIMETypeCache::singleton();
    if (cache.isEmpty())
        cache.addSupportedTypes(types);
}

#if ENABLE(CFPREFS_DIRECT_MODE)

#if USE(APPKIT)
static const WTF::String& userAccentColorPreferenceKey()
{
    static NeverDestroyed<WTF::String> userAccentColorPreferenceKey(MAKE_STATIC_STRING_IMPL("AppleAccentColor"));
    return userAccentColorPreferenceKey;
}

static const WTF::String& userHighlightColorPreferenceKey()
{
    static NeverDestroyed<WTF::String> userHighlightColorPreferenceKey(MAKE_STATIC_STRING_IMPL("AppleHighlightColor"));
    return userHighlightColorPreferenceKey;
}
#endif

static const WTF::String& captionProfilePreferenceKey()
{
    static NeverDestroyed<WTF::String> key(MAKE_STATIC_STRING_IMPL("MACaptionActiveProfile"));
    return key;
}

void WebProcess::dispatchSimulatedNotificationsForPreferenceChange(const String& key)
{
#if USE(APPKIT)
    // Ordinarily, other parts of the system ensure that this notification is posted after this default is changed.
    // However, since we synchronize defaults to the Web Content process using a mechanism not known to the rest
    // of the system, we must re-post the notification in the Web Content process after updating the default.
    
    if (key == userAccentColorPreferenceKey()) {
        RetainPtr notificationCenter = [NSNotificationCenter defaultCenter];
        [notificationCenter postNotificationName:@"kCUINotificationAquaColorVariantChanged" object:nil];
        [notificationCenter postNotificationName:@"NSSystemColorsWillChangeNotification" object:nil];
        [notificationCenter postNotificationName:NSSystemColorsDidChangeNotification object:nil];
    } else if (key == userHighlightColorPreferenceKey()) {
        RetainPtr notificationCenter = [NSNotificationCenter defaultCenter];
        [notificationCenter postNotificationName:@"NSSystemColorsWillChangeNotification" object:nil];
        [notificationCenter postNotificationName:NSSystemColorsDidChangeNotification object:nil];
    } else if (key == increaseContrastPreferenceKey()) {
        RetainPtr notificationCenter = [[NSWorkspace sharedWorkspace] notificationCenter];
        [notificationCenter postNotificationName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification object:nil];
    }
#endif
    if (key == captionProfilePreferenceKey())
        CFNotificationCenterPostNotification(CFNotificationCenterGetLocalCenterSingleton(), kMACaptionAppearanceSettingsChangedNotification, nullptr, nullptr, true);
}

void WebProcess::handlePreferenceChange(const String& domain, const String& key, id value)
{
    if (key == "AppleLanguages"_s) {
        // We need to set AppleLanguages for the volatile domain, similarly to what we do in XPCServiceMain.mm.
        RetainPtr<NSDictionary> existingArguments = [[NSUserDefaults standardUserDefaults] volatileDomainForName:NSArgumentDomain];
        RetainPtr<NSMutableDictionary> newArguments = adoptNS([existingArguments mutableCopy]);
        [newArguments setValue:value forKey:@"AppleLanguages"];
        [[NSUserDefaults standardUserDefaults] setVolatileDomain:newArguments.get() forName:NSArgumentDomain];

        WTF::languageDidChange();
    }

    AuxiliaryProcess::handlePreferenceChange(domain, key, value);
}

void WebProcess::accessibilitySettingsDidChange()
{
    for (Ref page : borrow(m_pageMap).values())
        page->accessibilitySettingsDidChange();
}
#endif

void WebProcess::grantAccessToAssetServices(Vector<WebKit::SandboxExtensionHandle>&& assetServicesHandles)
{
    if (m_assetServicesExtensions.size())
        return;
    for (auto& handle : borrow(assetServicesHandles)) {
        auto extension = SandboxExtension::create(WTF::move(handle));
        if (!extension)
            continue;
        extension->consume();
        m_assetServicesExtensions.append(extension);
    }
}

void WebProcess::revokeAccessToAssetServices()
{
    for (auto extension : borrow(m_assetServicesExtensions))
        extension->revoke();
    m_assetServicesExtensions.clear();
}

void WebProcess::disableURLSchemeCheckInDataDetectors() const
{
#if HAVE(DDRESULT_DISABLE_URL_SCHEME_CHECKING)
    if (PAL::canLoad_DataDetectorsCore_DDResultDisableURLSchemeChecking())
        PAL::softLinkDataDetectorsCoreDDResultDisableURLSchemeChecking();
#endif
}

#if !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)
void WebProcess::switchFromStaticFontRegistryToUserFontRegistry(Vector<WebKit::SandboxExtensionHandle>&& fontMachExtensionHandles)
{
    SandboxExtension::consumePermanently(fontMachExtensionHandles);
#if HAVE(STATIC_FONT_REGISTRY)
    CTFontManagerEnableAllUserFonts(true);
#endif
}
#endif // !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)

void WebProcess::setScreenProperties(WebCore::ScreenProperties&& properties)
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    // Contents formats for testing are only ever set in this process, so the UI process's properties never include them.
    properties.screenContentsFormatsForTesting = WebCore::PlatformScreen::singleton()->screenContentsFormatsForTesting();

    auto propertiesWithStyleAffectingOnly = [](auto properties) {
        for (auto& value : properties.screenDataMap.values()) {
            value.suppressEDR = false;
            value.currentEDRHeadroom = 1;
            value.maxEDRHeadroom = 1;
        }
        return properties;
    };
    bool affectsStyle = propertiesWithStyleAffectingOnly(properties) != propertiesWithStyleAffectingOnly(WebCore::PlatformScreen::singleton()->screenProperties());
#else
    constexpr bool affectsStyle = true;
#endif

    WebCore::PlatformScreen::updateSingletonProperties(WTF::move(properties));
    for (Ref page : borrow(m_pageMap).values())
        page->screenPropertiesDidChange(affectsStyle);
#if PLATFORM(MAC)
    updatePageScreenProperties();
#endif
}

#if PLATFORM(MAC)
void WebProcess::updatePageScreenProperties()
{
#if !HAVE(AVPLAYER_VIDEORANGEOVERRIDE)
    // Only override HDR support at the MediaToolbox level if AVPlayer.videoRangeOverride support is
    // not present, as the MediaToolbox override functionality is both duplicative and process global.
    if (hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer)) {
        setShouldOverrideScreenSupportsHighDynamicRange(false, false);
        return;
    }

    bool allPagesAreOnHDRScreens = std::ranges::all_of(m_pageMap.values(), [](auto& page) {
        return page && screenSupportsHighDynamicRange(page->localMainFrameView());
    });
    setShouldOverrideScreenSupportsHighDynamicRange(true, allPagesAreOnHDRScreens);
#endif
}
#endif

void WebProcess::unblockServicesRequiredByAccessibility(Vector<SandboxExtension::Handle>&& handles)
{
    const Vector extensions = WTF::compactMap(WTF::move(handles), [](SandboxExtension::Handle&& handle) -> RefPtr<SandboxExtension> {
        auto extension = SandboxExtension::create(WTF::move(handle));
        if (extension)
            extension->consume();
        return extension;
    });

    registerWithAccessibility();

    for (auto& extension : extensions)
        extension->revoke();
}

#if PLATFORM(MAC)
void WebProcess::powerSourceDidChange(bool hasAC)
{
    setSystemHasAC(hasAC);
}
#endif

void WebProcess::simulateMemoryPressureForTesting(bool isCritical)
{
    // End each simulation right away so that the next event is not ignored.
    if (isCritical) {
        MemoryPressureHandler::singleton().beginSimulatedMemoryPressure();
        MemoryPressureHandler::singleton().endSimulatedMemoryPressure();
    } else {
        MemoryPressureHandler::singleton().beginSimulatedMemoryWarning();
        MemoryPressureHandler::singleton().endSimulatedMemoryWarning();
    }
}

void WebProcess::willWriteToPasteboardAsynchronously(const String& pasteboardName)
{
    m_pendingPasteboardWriteCounts.add(pasteboardName);
}

void WebProcess::didWriteToPasteboardAsynchronously(const String& pasteboardName)
{
    m_pendingPasteboardWriteCounts.remove(pasteboardName);
}

void WebProcess::waitForPendingPasteboardWritesToFinish(const String& pasteboardName)
{
    while (m_pendingPasteboardWriteCounts.contains(pasteboardName)) {
        if (protect(parentProcessConnection())->waitForAndDispatchImmediately<Messages::WebProcess::DidWriteToPasteboardAsynchronously>(0, 1_s, IPC::WaitForOption::InterruptWaitingIfSyncMessageArrives) != IPC::Error::NoError) {
            m_pendingPasteboardWriteCounts.removeAll(pasteboardName);
            break;
        }
    }
}

#if PLATFORM(MAC)
void WebProcess::systemWillPowerOn()
{
    MainThreadSharedTimer::restartSharedTimer();
}

void WebProcess::systemWillSleep()
{
    for (Ref page : borrow(m_pageMap).values())
        page->processSystemWillSleep();
}

void WebProcess::systemDidWake()
{
    for (Ref page : borrow(m_pageMap).values())
        page->processSystemDidWake();
}
#endif

#if PLATFORM(MAC)
void WebProcess::openDirectoryCacheInvalidated(SandboxExtension::Handle&& handle, SandboxExtension::Handle&& machBootstrapHandle)
{
    auto cacheInvalidationHandler = [handle = WTF::move(handle), machBootstrapHandle = WTF::move(machBootstrapHandle)] () mutable {
        auto bootstrapExtension = SandboxExtension::create(WTF::move(machBootstrapHandle));

        if (bootstrapExtension)
            bootstrapExtension->consume();

        AuxiliaryProcess::openDirectoryCacheInvalidated(WTF::move(handle));

        if (bootstrapExtension)
            bootstrapExtension->revoke();
    };

    dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_UTILITY, 0), makeBlockPtr(WTF::move(cacheInvalidationHandler)).get());
}
#endif

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
void WebProcess::revokeLaunchServicesSandboxExtension()
{
    if (RefPtr launchServicesExtension = m_launchServicesExtension) {
        launchServicesExtension->revoke();
        m_launchServicesExtension = nullptr;
    }
}
#endif

#if ENABLE(NOTIFY_BLOCKING)
void WebProcess::postNotification(const String& message, std::optional<uint64_t> state)
{
    if (state)
        setNotifyState(message, state.value());
    notify_post(makeUTF8CString(message).legacyCStringPointer());
}

void WebProcess::postObserverNotification(const String& message)
{
    [[NSNotificationCenter defaultCenter] postNotificationName:message.createNSString().get() object:nil];
}

void WebProcess::setNotifyState(const String& name, uint64_t state)
{
    // FIXME: explain why caching the token for a non-zero state value is necessary
    if (!state) {
        if (auto maybeToken = m_notifyTokens.takeOptional(name)) {
            notify_set_state(*maybeToken, 0);
            notify_cancel(*maybeToken);
        }
        return;
    }

    int token = NOTIFY_TOKEN_INVALID;
    int status = NOTIFY_STATUS_OK;
    if (auto maybeToken = m_notifyTokens.getOptional(name))
        token = maybeToken.value();
    else if ((status = notify_register_check(makeUTF8CString(name).legacyCStringPointer(), &token)) == NOTIFY_STATUS_OK)
        m_notifyTokens.set(name, token);

    if (token == NOTIFY_TOKEN_INVALID) {
        WEBPROCESS_RELEASE_LOG_ERROR(Process, "setNotifyState: Couldn't create token for %" PUBLIC_LOG_STRING ": %d", name, status);
        return;
    }

    notify_set_state(token, state);
}

void WebProcess::getNotifyStateForTesting(const String& name, CompletionHandler<void(std::optional<uint64_t>)>&& completionHandler)
{
    int token = NOTIFY_TOKEN_INVALID;
    uint64_t state = 0;

    if (notify_register_check(makeUTF8CString(name).legacyCStringPointer(), &token) != NOTIFY_STATUS_OK)
        completionHandler(std::nullopt);
    else if (notify_get_state(token, &state) != NOTIFY_STATUS_OK)
        completionHandler(std::nullopt);
    else
        completionHandler(state);

    if (token != NOTIFY_TOKEN_INVALID)
        notify_cancel(token);
}

#endif

#if ENABLE(SCRIPT_SOURCE_PROFILING) && ENABLE(IPC_TESTING_API)
void WebProcess::flushScriptSourceProfilerForTesting(CompletionHandler<void()>&& completionHandler)
{
    flushWebScriptSourceProfilerForTesting(WTF::move(completionHandler));
}
#endif

void WebProcess::registerAdditionalFonts(AdditionalFonts&& fonts)
{
    RetainPtr<NSMutableArray> fontURLs = [NSMutableArray array];
    for (auto& fontData : borrow(fonts.fontDataList)) {
        SandboxExtension::consumePermanently(fontData.sandboxExtensionHandle);

        RetainPtr<CFURLRef> cfURL = fontData.fontURL.createCFURL();
        [fontURLs addObject:(__bridge NSURL *)cfURL.get()];
    }

    auto blockPtr = makeBlockPtr([fontURLs](CFArrayRef errors, bool done) {
        RELEASE_LOG(Process, "Register font URLs %@ errors=%@ done=%d", fontURLs.get(), (__bridge id)errors, done);
        return true;
    });

    CTFontManagerRegisterFontURLs((__bridge CFArrayRef)fontURLs.get(), kCTFontManagerScopeProcess, true, blockPtr.get());
}

void WebProcess::registerFontMap(HashMap<String, URL>&& fontMap, HashMap<String, Vector<String>>&& fontFamilyMap, Vector<SandboxExtension::Handle>&& sandboxExtensions)
{
    RELEASE_LOG(Process, "WebProcess::registerFontMap");
    SandboxExtension::consumePermanently(sandboxExtensions);
    Locker locker(userInstalledFontMapLock());
    userInstalledFontMap() = WTF::move(fontMap);
    userInstalledFontFamilyMap() = WTF::move(fontFamilyMap);
}

#if ENABLE(INITIALIZE_ACCESSIBILITY_ON_DEMAND)
void WebProcess::initializeAccessibility(Vector<SandboxExtension::Handle>&& handles)
{
#if ASSERT_ENABLED
    static bool hasInitializedAccessibility = false;
    ASSERT_UNUSED(hasInitializedAccessibility, !hasInitializedAccessibility);
    hasInitializedAccessibility = true;
#endif

    RELEASE_LOG(Process, "WebProcess::initializeAccessibility, pid = %d", getpid());
    const Vector extensions = WTF::compactMap(WTF::move(handles), [](SandboxExtension::Handle&& handle) -> RefPtr<SandboxExtension> {
        auto extension = SandboxExtension::create(WTF::move(handle));
        if (extension)
            extension->consume();
        return extension;
    });

    [NSApplication _accessibilityInitialize];

    // This flag may have been false at process creation (set from
    // WebProcessCreationParameters). Update it now so that any WebPages
    // created later in this process will send their accessibility remote
    // token immediately rather than deferring it. Without this,
    // deferred tokens are permanently lost because this method is
    // only called once per process.
    m_shouldInitializeAccessibility = true;

    // Now that the accessibility server is registered, send any deferred
    // remote tokens so the UI process can resolve the remote elements.
    for (Ref webPage : borrow(m_pageMap).values())
        webPage->sendAccessibilityTokenIfNeeded();

    for (auto& extension : extensions)
        extension->revoke();
}
#endif


} // namespace WebKit

#undef RELEASE_LOG_SESSION_ID
#undef WEBPROCESS_RELEASE_LOG
#undef WEBPROCESS_RELEASE_LOG_ERROR
