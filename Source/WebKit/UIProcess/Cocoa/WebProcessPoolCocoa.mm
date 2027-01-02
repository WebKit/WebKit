/*
 * Copyright (C) 2010-2023 Apple Inc. All rights reserved.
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
#import "WebProcessPool.h"

#import "APINavigation.h"
#import "AccessibilityPreferences.h"
#import "AccessibilitySupportSPI.h"
#import "AdditionalFonts.h"
#import "ArgumentCodersCocoa.h"
#import "CookieStorageUtilsCF.h"
#import "DefaultWebBrowserChecks.h"
#import "ExtensionCapabilityGranter.h"
#import "LegacyCustomProtocolManagerClient.h"
#import "LockdownModeObserver.h"
#import "Logging.h"
#import "MediaCapability.h"
#import "MemoryFootprintMonitor.h"
#import "NetworkProcessCreationParameters.h"
#import "NetworkProcessMessages.h"
#import "NetworkProcessProxy.h"
#import "PreferenceObserver.h"
#import "ProcessThrottler.h"
#import "SandboxExtension.h"
#import "SandboxUtilities.h"
#import "SecurityFlags.h"
#import "TextChecker.h"
#import "WKContentRuleListInternal.h"
#import "WKContentRuleListStoreInternal.h"
#import "WebBackForwardCache.h"
#import "WebCompiledContentRuleList.h"
#import "WebMemoryPressureHandler.h"
#import "WebPageGroup.h"
#import "WebPageMessages.h"
#import "WebPageProxy.h"
#import "WebPreferences.h"
#import "WebPreferencesDefaultValues.h"
#import "WebPreferencesKeys.h"
#import "WebPrivacyContentRuleListController.h"
#import "WebPrivacyHelpers.h"
#import "WebProcessCache.h"
#import "WebProcessCreationParameters.h"
#import "WebProcessMessages.h"
#import "WindowServerConnection.h"
#import "_WKSystemPreferencesInternal.h"
#import <UniformTypeIdentifiers/UTCoreTypes.h>
#import <UniformTypeIdentifiers/UTType.h>
#import <WebCore/Color.h>
#import <WebCore/FontCacheCoreText.h>
#import <WebCore/LocalizedDeviceModel.h>
#import <WebCore/LowPowerModeNotifier.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/PictureInPictureSupport.h>
#import <WebCore/PlatformPasteboard.h>
#import <WebCore/PlatformScreen.h>
#import <WebCore/PowerSourceNotifier.h>
#import <WebCore/SharedBuffer.h>
#import <WebCore/UTIUtilities.h>
#import <objc/runtime.h>
#import <pal/Logging.h>
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/cf/CFNetworkSPI.h>
#import <pal/spi/cf/CFNotificationCenterSPI.h>
#import <pal/spi/cocoa/LaunchServicesSPI.h>
#import <pal/system/ios/UserInterfaceIdiom.h>
#import <sys/param.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/FileSystem.h>
#import <wtf/ProcessPrivilege.h>
#import <wtf/SoftLinking.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cf/NotificationCenterCF.h>
#import <wtf/cf/TypeCastsCF.h>
#import <wtf/cocoa/Entitlements.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/darwin/DispatchOSObject.h>
#import <wtf/spi/cocoa/NSObjCRuntimeSPI.h>
#import <wtf/spi/cocoa/XTSPI.h>
#import <wtf/spi/darwin/OSVariantSPI.h>
#import <wtf/spi/darwin/SandboxSPI.h>
#import <wtf/spi/darwin/dyldSPI.h>
#import <wtf/text/TextStream.h>

#if ENABLE(NOTIFY_BLOCKING) || PLATFORM(MAC)
#include <notify.h>
#endif

#if ENABLE(REMOTE_INSPECTOR)
#import <JavaScriptCore/RemoteInspector.h>
#import <JavaScriptCore/RemoteInspectorConstants.h>
#endif

#if PLATFORM(MAC)
#import "LibAccessibilitySoftLink.h"
#import "WebInspectorPreferenceObserver.h"
#import <notify_keys.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <pal/spi/mac/NSApplicationSPI.h>
#else
#import "UIKitSPI.h"
#endif

#if HAVE(POWERLOG_TASK_MODE_QUERY)
#import <pal/spi/mac/PowerLogSPI.h>
#endif

#if PLATFORM(IOS_FAMILY)
#import <WebCore/RenderThemeIOS.h>
#import <pal/spi/ios/GraphicsServicesSPI.h>
#import <pal/spi/ios/MobileGestaltSPI.h>
#endif

#if PLATFORM(COCOA)
#import <WebCore/SystemBattery.h>
#endif

#if ENABLE(GPU_PROCESS)
#import "GPUProcessMessages.h"
#endif

#if HAVE(MOUSE_DEVICE_OBSERVATION)
#import "WKMouseDeviceObserver.h"
#endif

#if HAVE(STYLUS_DEVICE_OBSERVATION)
#import "WKStylusDeviceObserver.h"
#endif

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
#include <WebCore/CaptionUserPreferencesMediaAF.h>
#include <WebCore/MediaAccessibilitySoftLink.h>
#endif

#import <pal/cf/CoreMediaSoftLink.h>
#import <pal/cocoa/AccessibilitySoftLink.h>
#import <pal/cocoa/MediaToolboxSoftLink.h>
#import <pal/spi/cocoa/AccessibilitySupportSoftLink.h>

static NSString * const WebKitJSCJITEnabledDefaultsKey = @"WebKitJSCJITEnabledDefaultsKey";
static NSString * const WebKitJSCFTLJITEnabledDefaultsKey = @"WebKitJSCFTLJITEnabledDefaultsKey";

#if !PLATFORM(IOS_FAMILY) || PLATFORM(MACCATALYST)
static NSString * const WebKitApplicationDidChangeAccessibilityEnhancedUserInterfaceNotification = @"NSApplicationDidChangeAccessibilityEnhancedUserInterfaceNotification";
static CFStringRef AppleColorPreferencesChangedNotification = CFSTR("AppleColorPreferencesChangedNotification");
#endif

#if PLATFORM(MAC)
static CFStringRef ApplePreferredContentSizeCategoryChangedNotification = CFSTR("ApplePreferredContentSizeCategoryChangedNotification");
#endif

static NSString * const WebKitSuppressMemoryPressureHandlerDefaultsKey = @"WebKitSuppressMemoryPressureHandler";

#if !RELEASE_LOG_DISABLED
static NSString * const WebKitLogCookieInformationDefaultsKey = @"WebKitLogCookieInformation";
#endif

#if HAVE(POWERLOG_TASK_MODE_QUERY) && ENABLE(GPU_PROCESS)
static NSString * const kPLTaskingStartNotificationGlobal = @"kPLTaskingStartNotificationGlobal";
#endif

#if ENABLE(CONTENT_EXTENSIONS)
static NSString * const WebKitResourceMonitorURLsForTestingIdentifier = @"com.apple.WebPrivacy.ResourceMonitorURLsForTesting";
#endif

#if PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
SOFT_LINK_PRIVATE_FRAMEWORK(BackBoardServices)
SOFT_LINK(BackBoardServices, BKSDisplayBrightnessGetCurrent, float, (), ());
#endif

#if PLATFORM(MAC)
SOFT_LINK_LIBRARY_WITH_PATH(libFontRegistry, "/System/Library/Frameworks/ApplicationServices.framework/Frameworks/ATS.framework/Versions/A/Resources/")
SOFT_LINK(libFontRegistry, XTCopyPropertiesForAllFontsWithOptions, CFArrayRef, (CFSetRef propertyKeys, XTScope scope, XTOptions options), (propertyKeys, scope, options));
#endif

#define WEBPROCESSPOOL_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - WebProcessPool::" fmt, this, ##__VA_ARGS__)

@interface WKProcessPoolWeakObserver : NSObject {
    WeakPtr<WebKit::WebProcessPool> m_weakPtr;
}
@property (nonatomic, readonly, direct) RefPtr<WebKit::WebProcessPool> pool;
- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithWeakPtr:(WeakPtr<WebKit::WebProcessPool>&&)weakPtr NS_DESIGNATED_INITIALIZER;
@end

NS_DIRECT_MEMBERS
@implementation WKProcessPoolWeakObserver
- (instancetype)initWithWeakPtr:(WeakPtr<WebKit::WebProcessPool>&&)weakPtr
{
    if ((self = [super init]))
        m_weakPtr = WTF::move(weakPtr);
    return self;
}

- (RefPtr<WebKit::WebProcessPool>)pool
{
    return m_weakPtr.get();
}
@end

namespace WebKit {
using namespace WebCore;

static void registerUserDefaults()
{
    RetainPtr registrationDictionary = adoptNS([[NSMutableDictionary alloc] init]);
    
    [registrationDictionary setObject:@YES forKey:WebKitJSCJITEnabledDefaultsKey];
    [registrationDictionary setObject:@YES forKey:WebKitJSCFTLJITEnabledDefaultsKey];
    [registrationDictionary setObject:@YES forKey:@"WebKitPrefersFullScreenDimming"];

    [[NSUserDefaults standardUserDefaults] registerDefaults:registrationDictionary.get()];
}

NODELETE static std::optional<bool>& cachedLockdownModeEnabledGlobally()
{
    static std::optional<bool> cachedLockdownModeEnabledGlobally;
    return cachedLockdownModeEnabledGlobally;
}

#if PLATFORM(MAC)
NODELETE static NSApplication* NSAppSingleton()
{
    return NSApp;
}
#endif

void WebProcessPool::updateProcessSuppressionState()
{
    bool enabled = processSuppressionEnabled();
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->setProcessSuppressionEnabled(enabled);
}

NSMutableDictionary *WebProcessPool::ensureBundleParameters()
{
    if (!m_bundleParameters)
        lazyInitialize(m_bundleParameters, adoptNS([[NSMutableDictionary alloc] init]));

    return m_bundleParameters.get();
}

static AccessibilityPreferences accessibilityPreferences()
{
    AccessibilityPreferences preferences;

#if HAVE(PER_APP_ACCESSIBILITY_PREFERENCES)
    preferences.reduceMotionEnabled = AXPreferenceHelpers::reduceMotionEnabled();
    preferences.increaseButtonLegibility = AXPreferenceHelpers::increaseButtonLegibility();
    preferences.enhanceTextLegibility = AXPreferenceHelpers::enhanceTextLegibility();
    preferences.darkenSystemColors = AXPreferenceHelpers::darkenSystemColors();
    preferences.invertColorsEnabled = AXPreferenceHelpers::invertColorsEnabled();
#endif
    preferences.enhanceTextLegibilityOverall = AXPreferenceHelpers::enhanceTextLegibilityOverall();
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    preferences.imageAnimationEnabled = AXPreferenceHelpers::imageAnimationEnabled();
#endif
#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
    preferences.videoAutoplayPreviewsEnabled = AXPreferenceHelpers::videoAutoplayPreviewsEnabled();
#endif
#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    preferences.prefersNonBlinkingCursor = AXPreferenceHelpers::prefersNonBlinkingCursor();
#endif
    return preferences;
}

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
void WebProcessPool::setMediaAccessibilityPreferences(WebProcessProxy& process)
{
    static NeverDestroyed<OSObjectPtr<dispatch_queue_t>> mediaAccessibilityQueue = adoptOSObject(dispatch_queue_create("MediaAccessibility queue", serialQueueWithAutoreleasePoolAttrSingleton()));

    dispatch_async(mediaAccessibilityQueue.get().get(), [weakThis = WeakPtr { *this }, weakProcess = WeakPtr { process }] mutable {
        auto captionDisplayMode = WebCore::CaptionUserPreferencesMediaAF::platformCaptionDisplayMode();
        auto preferredLanguages = WebCore::CaptionUserPreferencesMediaAF::platformPreferredLanguages();
        callOnMainRunLoop([weakThis = WTF::move(weakThis), weakProcess = WTF::move(weakProcess), captionDisplayMode, preferredLanguages = WTF::move(preferredLanguages)] {
            RefPtr protectedThis = weakThis.get();
            RefPtr process = weakProcess;
            if (!protectedThis || !process)
                return;

            if (captionDisplayMode != protectedThis->m_captionDisplayMode) {
                protectedThis->m_captionDisplayMode = captionDisplayMode;
                process->send(Messages::WebProcess::SetMediaAccessibilityPreferredCaptionDisplayMode(captionDisplayMode), 0);
            }

            if (preferredLanguages != protectedThis->m_preferredLanguages) {
                protectedThis->m_preferredLanguages = preferredLanguages;
                process->send(Messages::WebProcess::SetMediaAccessibilityPreferredLanguages(preferredLanguages), 0);
            }
        });
    });
}
#endif

#if HAVE(TEXT_SCALE_FACTOR)
static String preferredContentSizeCategory()
{
#if PLATFORM(MAC)
    if (!islibAccessibilityLibraryAvailable() || !canLoad_libAccessibility__AXSCopyPreferredContentSizeCategoryName())
        return { };
    return adoptCF(softLink_libAccessibility__AXSCopyPreferredContentSizeCategoryName()).get();
#else
    return WebCore::contentSizeCategory();
#endif
}

// The factor needs a font lookup, which is slow during app launch, so it runs on a background queue. Only the category
// is read on the main thread. The queue is serial and the results go back through the main run loop, so they stay in order.
void WebProcessPool::updateTextScaleFactor()
{
    static NeverDestroyed<OSObjectPtr<dispatch_queue_t>> textScaleFactorQueue = adoptOSObject(dispatch_queue_create("Text scale factor queue", serialQueueWithAutoreleasePoolAttrSingleton()));

    dispatch_async(textScaleFactorQueue.get().get(), [weakThis = WeakPtr { *this }, contentSizeCategory = preferredContentSizeCategory()] mutable {
        std::optional<float> textScaleFactor;
        if (!contentSizeCategory.isNull())
            textScaleFactor = WebCore::textScaleFactorForContentSizeCategory(contentSizeCategory.createCFString().get());
        callOnMainRunLoop([weakThis = WTF::move(weakThis), textScaleFactor] {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;
            auto oldTextScaleFactor = std::exchange(protectedThis->m_textScaleFactor, textScaleFactor);
            // Web processes use a factor of 1 until they get one, so they need no message if the factor stays 1.
            if (textScaleFactor.value_or(1) != oldTextScaleFactor.value_or(1))
                protectedThis->sendToAllProcesses(Messages::WebProcess::SetTextScaleFactor(textScaleFactor));
        });
    });
}
#endif

static void logProcessPoolState(const WebProcessPool& pool)
{
    for (Ref process : borrow(pool.processes())) {
        WTF::TextStream processDescription;
        processDescription << process;

        RegistrableDomain domain = process->site() ? process->site()->domain() : RegistrableDomain();
        String domainString = domain.isEmpty() ? "unknown"_s : domain.string();

        WTF::TextStream pageURLs;
        const Vector pages = process->pages();
        if (pages.isEmpty())
            pageURLs << "none";
        else {
            bool isFirst = true;
            for (auto& page : pages) {
                pageURLs << (isFirst ? "" : ", ") << page->currentURL();
                isFirst = false;
            }
        }

        RELEASE_LOG(Process, "WebProcessProxy %p - %" PUBLIC_LOG_STRING ", domain: %" PRIVATE_LOG_STRING ", pageURLs: %" SENSITIVE_LOG_STRING, process.ptr(), processDescription.release(), domainString, pageURLs.release());
    }
}

void WebProcessPool::platformInitialize(NeedsGlobalStaticInitialization needsGlobalStaticInitialization)
{
#if PLATFORM(IOS_FAMILY)
    initializeHardwareKeyboardAvailability();
#endif

    registerNotificationObservers();

    if (needsGlobalStaticInitialization == NeedsGlobalStaticInitialization::No)
        return;

    registerUserDefaults();

    // FIXME: This should be able to share code with WebCore's MemoryPressureHandler (and be platform independent).
    // Right now it cannot because WebKit1 and WebKit2 need to be able to coexist in the UI process,
    // and you can only have one WebCore::MemoryPressureHandler.
    if (![[NSUserDefaults standardUserDefaults] boolForKey:@"WebKitSuppressMemoryPressureHandler"]) {
        installMemoryPressureHandler();

#if ENABLE(UIPROCESS_PERIODIC_MEMORY_MONITOR)
        auto& memoryMeasurementMonitor = MemoryFootprintMonitor::singleton();
        auto pollInterval = m_configuration->memoryFootprintPollIntervalForTesting();
        auto memoryLimit = m_configuration->memoryLimitForTesting();
        if (pollInterval || memoryLimit) {
            auto monitorConfiguration = MemoryFootprintMonitor::defaultConfiguration();
            if (pollInterval)
                monitorConfiguration.pollInterval = pollInterval;
            if (memoryLimit) {
                monitorConfiguration.foregroundPageMemoryLimit = memoryLimit;
                monitorConfiguration.backgroundPageMemoryLimit = memoryLimit;
                monitorConfiguration.webProcessMemoryLimit = memoryLimit;
            }
            memoryMeasurementMonitor.setConfigurationForTesting(WTF::move(monitorConfiguration));
        }
        memoryMeasurementMonitor.start();
#endif
    }

#if PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
    dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        if (!_MGCacheValid())
            [adoptNS([[objc_getClass("MobileGestaltHelperProxy") alloc] init]) proxyRebuildCache];
    });
#endif

#if PLATFORM(MAC)
    [WKWebInspectorPreferenceObserver sharedInstance];
#endif

    PAL::registerNotifyCallback("com.apple.WebKit.logProcessState"_s, [] {
        for (const auto& pool : WebProcessPool::allProcessPools())
            logProcessPoolState(pool.get());
    });
}

void WebProcessPool::platformResolvePathsForSandboxExtensions()
{
    m_resolvedPaths.uiProcessBundleResourcePath = resolvePathForSandboxExtension(String { [[NSBundle mainBundle] resourcePath] });
}

void WebProcessPool::cacheMediaSourceTypeSupported(const String& type, bool isSupported)
{
    m_mediaSourceTypesSupported.add(type, isSupported);
}

#if ENABLE(SCRIPT_SOURCE_PROFILING)
static bool& networkProcessWantsScriptSourceProfiling()
{
    static bool answer = [] {
#if defined(ENGINEERING_BUILD) && ENGINEERING_BUILD
        if (os_variant_allows_internal_security_policies("com.apple.WebKit"))
            return [[NSUserDefaults standardUserDefaults] boolForKey:@"WebKitDebugAlwaysProfileScriptSources"];
#endif
        return false;
    }();
    return answer;
}

#if ENABLE(IPC_TESTING_API)
void WebProcessPool::setScriptSourceProfilingAnswerForTesting(bool answer)
{
    networkProcessWantsScriptSourceProfiling() = answer;
}
#endif

static bool scriptSourceProfilingPreferenceForNewProcess(WebPreferences& defaultPageGroupPreferences)
{
    RetainPtr object = [[NSUserDefaults standardUserDefaults] objectForKey:retainPtr([@"WebKitDebug" stringByAppendingString:WebPreferencesKey::scriptSourceProfilingEnabledKey().createNSString().get()]).get()];
    if ([object respondsToSelector:@selector(boolValue)])
        return [object boolValue];
    return defaultPageGroupPreferences.scriptSourceProfilingEnabled();
}

void WebProcessPool::requestScriptSourceProfilingAnswerIfNeeded(WebsiteDataStore* dataStore)
{
    if (!scriptSourceProfilingPreferenceForNewProcess(protect(m_defaultPageGroup->preferences())))
        return;
    if (dataStore && !dataStore->isPersistent())
        return;

    static MonotonicTime lastRequestTime;
    auto now = MonotonicTime::now();
    if (lastRequestTime && now - lastRequestTime < 30_min)
        return;
    RefPtr networkProcess = dataStore ? &dataStore->networkProcess() : NetworkProcessProxy::defaultNetworkProcess().get();
    if (!networkProcess)
        return;
    lastRequestTime = now;
    networkProcess->sendWithAsyncReply(Messages::NetworkProcess::ShouldEnableScriptSourceProfiling(), [](std::optional<bool> answer) {
        if (!answer) {
            lastRequestTime = { };
            RELEASE_LOG(Process, "WebProcessPool: script source profiling: the Network process's answer was cancelled");
            return;
        }
        bool previousAnswer = std::exchange(networkProcessWantsScriptSourceProfiling(), *answer);
        RELEASE_LOG(Process, "WebProcessPool: script source profiling: the Network process answered %d (was %d)", *answer, previousAnswer);
    });
}

bool WebProcessPool::shouldEnableScriptSourceProfiling(const WebProcessProxy& process)
{
    bool preference = scriptSourceProfilingPreferenceForNewProcess(protect(m_defaultPageGroup->preferences()));
    if (!preference)
        return false;

    RefPtr dataStore = process.hasWebsiteDataStore() ? process.websiteDataStore() : nullptr;
    if (dataStore && !dataStore->isPersistent())
        return false;

    requestScriptSourceProfilingAnswerIfNeeded(dataStore.get());
    return networkProcessWantsScriptSourceProfiling();
}
#endif // ENABLE(SCRIPT_SOURCE_PROFILING)

void WebProcessPool::platformInitializeWebProcess(const WebProcessProxy& process, WebProcessCreationParameters& parameters)
{
    parameters.mediaMIMETypes = process.mediaMIMETypes();
    parameters.mediaSourceTypesSupported = m_mediaSourceTypesSupported;

#if ENABLE(SCRIPT_SOURCE_PROFILING)
    parameters.isScriptSourceProfilingEnabled = shouldEnableScriptSourceProfiling(process);
#endif

#if PLATFORM(MAC)
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer));
    parameters.accessibilityEnhancedUserInterfaceEnabled = [[NSAppSingleton() accessibilityAttributeValue:@"AXEnhancedUserInterface"] boolValue];
ALLOW_DEPRECATED_DECLARATIONS_END
#else
    parameters.accessibilityEnhancedUserInterfaceEnabled = false;
#endif

    RetainPtr defaults = [NSUserDefaults standardUserDefaults];

    parameters.shouldEnableJIT = [defaults boolForKey:WebKitJSCJITEnabledDefaultsKey];
    parameters.shouldEnableFTLJIT = [defaults boolForKey:WebKitJSCFTLJITEnabledDefaultsKey];
    parameters.shouldEnableMemoryPressureReliefLogging = [defaults boolForKey:@"LogMemoryJetsamDetails"];
    parameters.shouldSuppressMemoryPressureHandler = [defaults boolForKey:WebKitSuppressMemoryPressureHandlerDefaultsKey];

    // FIXME: This should really be configurable; we shouldn't just blindly allow read access to the UI process bundle.
    parameters.uiProcessBundleResourcePath = m_resolvedPaths.uiProcessBundleResourcePath;
    if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(parameters.uiProcessBundleResourcePath, SandboxExtension::Type::ReadOnly))
        parameters.uiProcessBundleResourcePathExtensionHandle = WTF::move(*handle);

    parameters.uiProcessBundleIdentifier = applicationBundleIdentifierForProcessLaunch();

    parameters.latencyQOS = webProcessLatencyQOS();
    parameters.throughputQOS = webProcessThroughputQOS();

#if PLATFORM(COCOA) && ENABLE(REMOTE_INSPECTOR)
    if (WebProcessProxy::shouldEnableRemoteInspector()) {
        auto handles = SandboxExtension::createHandlesForMachLookup({ "com.apple.webinspector"_s }, process.auditToken());
        parameters.enableRemoteWebInspectorExtensionHandles = WTF::move(handles);

#if ENABLE(GPU_PROCESS)
        if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated()) {
            if (!gpuProcess->hasSentGPUToolsSandboxExtensions()) {
                auto gpuToolsHandle = GPUProcessProxy::createGPUToolsSandboxExtensionHandlesIfNeeded();
                gpuProcess->send(Messages::GPUProcess::UpdateSandboxAccess(WTF::move(gpuToolsHandle)), 0);
            }
        }
#endif
    }
#endif

    parameters.fontAllowList = m_fontAllowList;

    if (m_bundleParameters) {
        auto keyedArchiver = adoptNS([[NSKeyedArchiver alloc] initRequiringSecureCoding:YES]);

        @try {
            [keyedArchiver encodeObject:m_bundleParameters.get() forKey:@"parameters"];
            [keyedArchiver finishEncoding];
        } @catch (NSException *exception) {
            LOG_ERROR("Failed to encode bundle parameters: %@", exception);
        }

        RetainPtr<NSData> data = keyedArchiver.get().encodedData;

        parameters.bundleParameterData = API::Data::createWithoutCopying(data.get());
    }
#if !RELEASE_LOG_DISABLED
    parameters.shouldLogUserInteraction = [defaults boolForKey:WebKitLogCookieInformationDefaultsKey];
#endif

#if PLATFORM(MAC)
    parameters.screenProperties = cachedScreenProperties();
    parameters.useOverlayScrollbars = ([NSScroller preferredScrollerStyle] == NSScrollerStyleOverlay);
#else
    parameters.screenProperties = WebCore::collectScreenProperties();
#endif

#if PLATFORM(VISION)
    auto metalDirectory = WebsiteDataStore::cacheDirectoryInContainerOrHomeDirectory("/Library/Caches/com.apple.WebKit.WebContent/com.apple.metal"_s);
    if (auto metalDirectoryHandle = SandboxExtension::createHandleForReadWriteDirectory(metalDirectory))
        parameters.metalCacheDirectoryExtensionHandles.append(WTF::move(*metalDirectoryHandle));
    auto metalFEDirectory = WebsiteDataStore::cacheDirectoryInContainerOrHomeDirectory("/Library/Caches/com.apple.WebKit.WebContent/com.apple.metalfe"_s);
    if (auto metalFEDirectoryHandle = SandboxExtension::createHandleForReadWriteDirectory(metalFEDirectory))
        parameters.metalCacheDirectoryExtensionHandles.append(WTF::move(*metalFEDirectoryHandle));
    auto gpuArchiverDirectory = WebsiteDataStore::cacheDirectoryInContainerOrHomeDirectory("/Library/Caches/com.apple.WebKit.WebContent/com.apple.gpuarchiver"_s);
    if (auto gpuArchiverDirectoryHandle = SandboxExtension::createHandleForReadWriteDirectory(gpuArchiverDirectory))
        parameters.metalCacheDirectoryExtensionHandles.append(WTF::move(*gpuArchiverDirectoryHandle));
#endif

    parameters.systemHasBattery = systemHasBattery();
#if PLATFORM(MAC)
    parameters.systemHasAC = cachedSystemHasAC().value_or(true);
#endif

#if PLATFORM(IOS_FAMILY)
    parameters.currentUserInterfaceIdiom = PAL::currentUserInterfaceIdiom();
    parameters.supportsPictureInPicture = supportsPictureInPicture();
    parameters.cssValueToSystemColorMap = RenderThemeIOS::cssValueToSystemColorMap();
    parameters.focusRingColor = RenderThemeIOS::systemFocusRingColor();
    parameters.localizedDeviceModel = localizedDeviceModel();
    parameters.contentSizeCategory = contentSizeCategory();
#endif

#if HAVE(TEXT_SCALE_FACTOR)
    parameters.textScaleFactor = m_textScaleFactor;
#endif

#if (PLATFORM(MAC) || PLATFORM(MACCATALYST)) && !ENABLE(LAUNCHSERVICES_SANDBOX_EXTENSION_BLOCKING)
    if (auto launchServicesExtensionHandle = SandboxExtension::createHandleForMachLookup("com.apple.coreservices.launchservicesd"_s, std::nullopt))
        parameters.launchServicesExtensionHandle = WTF::move(*launchServicesExtensionHandle);
#endif

#if HAVE(VIDEO_RESTRICTED_DECODING)
#if (PLATFORM(MAC) || PLATFORM(MACCATALYST)) && !ENABLE(TRUSTD_BLOCKING_IN_WEBCONTENT)
    // FIXME: this will not be needed when rdar://74144544 is fixed.
    if (auto trustdExtensionHandle = SandboxExtension::createHandleForMachLookup("com.apple.trustd.agent"_s, std::nullopt))
        parameters.trustdExtensionHandle = WTF::move(*trustdExtensionHandle);
#endif
    parameters.enableDecodingHEIC = true;
    parameters.enableDecodingAVIF = true;
#endif // HAVE(VIDEO_RESTRICTED_DECODING)

#if PLATFORM(IOS_FAMILY) && ENABLE(CFPREFS_DIRECT_MODE)
    if ([UIApplication sharedApplication]) {
        auto state = [[UIApplication sharedApplication] applicationState];
        if (state == UIApplicationStateActive)
            startObservingPreferenceChanges();
    }
#endif

#if HAVE(CATALYST_USER_INTERFACE_IDIOM_AND_SCALE_FACTOR)
    parameters.overrideUserInterfaceIdiomAndScale = { _UIApplicationCatalystUserInterfaceIdiom(), _UIApplicationCatalystScaleFactor() };
#endif

#if HAVE(MOUSE_DEVICE_OBSERVATION)
    parameters.hasMouseDevice = [[WKMouseDeviceObserver sharedInstance] hasMouseDevice];
#endif

#if HAVE(STYLUS_DEVICE_OBSERVATION)
    parameters.hasStylusDevice = [[WKStylusDeviceObserver sharedInstance] hasStylusDevice];
#endif

#if HAVE(IOSURFACE)
    parameters.maximumIOSurfaceSize = WebCore::IOSurface::maximumSize();
    parameters.bytesPerRowIOSurfaceAlignment = WebCore::IOSurface::bytesPerRowAlignment();
#endif

    parameters.accessibilityPreferences = accessibilityPreferences();
#if PLATFORM(IOS_FAMILY)
    parameters.applicationAccessibilityEnabled = _AXSApplicationAccessibilityEnabled();
#endif

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    // FIXME: Filter by process's site when site isolation is enabled
    parameters.storageAccessUserAgentStringQuirksData = StorageAccessUserAgentStringQuirkController::sharedSingleton().cachedListData();

    for (auto&& entry : StorageAccessPromptQuirkController::sharedSingleton().cachedListData()) {
        if (!entry.triggerPages.isEmpty()) {
            for (auto&& page : borrow(entry.triggerPages))
                parameters.storageAccessPromptQuirksDomains.add(RegistrableDomain { page });
            continue;
        }
        for (auto&& domain : borrow(entry.quirkDomains).keys())
            parameters.storageAccessPromptQuirksDomains.add(domain);
    }

    parameters.scriptTrackingPrivacyRules = ScriptTrackingPrivacyController::sharedSingleton().cachedListData();
#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

#if ENABLE(NOTIFY_BLOCKING)
    parameters.notifyState = WTF::map(m_notifyState, [] (auto&& item) {
        return std::make_pair(item.key, item.value);
    });
#endif

#if ENABLE(INITIALIZE_ACCESSIBILITY_ON_DEMAND)
    parameters.shouldInitializeAccessibility = m_hasReceivedAXRequestInUIProcess;
#endif

#if HAVE(LIQUID_GLASS)
    parameters.isLiquidGlassEnabled = isLiquidGlassEnabled();
#endif

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    parameters.isDebugLoggingEnabled = os_log_debug_enabled(OS_LOG_DEFAULT);
#endif
}

void WebProcessPool::platformInitializeNetworkProcess(NetworkProcessCreationParameters& parameters)
{
    parameters.uiProcessBundleIdentifier = applicationBundleIdentifierForProcessLaunch();

    RetainPtr defaults = [NSUserDefaults standardUserDefaults];

    parameters.networkATSContext = adoptCF(_CFNetworkCopyATSContext());

    parameters.shouldSuppressMemoryPressureHandler = [defaults boolForKey:WebKitSuppressMemoryPressureHandlerDefaultsKey];

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    ASSERT(parameters.uiProcessCookieStorageIdentifier.isEmpty());
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanAccessRawCookies));
    parameters.uiProcessCookieStorageIdentifier = identifyingDataFromCookieStorage([[NSHTTPCookieStorage sharedHTTPCookieStorage] _cookieStorage]);
#endif

    parameters.enablePrivateClickMeasurement = ![defaults objectForKey:WebPreferencesKey::privateClickMeasurementEnabledKey().createNSString().get()] || [defaults boolForKey:WebPreferencesKey::privateClickMeasurementEnabledKey().createNSString().get()];
    parameters.ftpEnabled = [defaults objectForKey:WebPreferencesKey::ftpEnabledKey().createNSString().get()] && [defaults boolForKey:WebPreferencesKey::ftpEnabledKey().createNSString().get()];

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    parameters.storageAccessPromptQuirksData = StorageAccessPromptQuirkController::sharedSingleton().cachedListData();
#endif
#if HAVE(ENHANCED_SECURITY_LINKS)
    parameters.enableEnhancedSecurityLinks = ![defaults objectForKey:WebPreferencesKey::enhancedSecurityLinksEnabledKey().createNSString().get()] || [defaults boolForKey:WebPreferencesKey::enhancedSecurityLinksEnabledKey().createNSString().get()];
#endif

    RELEASE_LOG(Process, "SecurityFlags: radar184485266 is %" PUBLIC_LOG_STRING, SecurityFlags::radar184485266() ? "enforced" : "disabled");

#if HAVE(SECURITY_OVERRIDES)
    parameters.enableSecurityOverrides = ![defaults objectForKey:WebPreferencesKey::securityOverridesEnabledKey().createNSString().get()] || [defaults boolForKey:WebPreferencesKey::securityOverridesEnabledKey().createNSString().get()];
#endif
}

void WebProcessPool::platformInvalidateContext()
{
    unregisterNotificationObservers();
}

#if PLATFORM(IOS_FAMILY)
void WebProcessPool::setJavaScriptConfigurationFileEnabledFromDefaults()
{
    RetainPtr defaults = [NSUserDefaults standardUserDefaults];

    setJavaScriptConfigurationFileEnabled([defaults boolForKey:@"WebKitJavaScriptCoreUseConfigFile"]);
}
#endif

bool WebProcessPool::omitPDFSupport()
{
    // Since this is a "secret default" we don't bother registering it.
    return [[NSUserDefaults standardUserDefaults] boolForKey:@"WebKitOmitPDFSupport"];
}

bool WebProcessPool::processSuppressionEnabled() const
{
    return !m_userObservablePageCounter.value() && !m_processSuppressionDisabledForPageCounter.value();
}

static inline RefPtr<WebProcessPool> extractWebProcessPool(void* observer)
{
    RetainPtr strongObserver { dynamic_objc_cast<WKProcessPoolWeakObserver>(reinterpret_cast<id>(observer)) };
    if (!strongObserver)
        return nullptr;
    return [strongObserver pool];
}

#if PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
float WebProcessPool::displayBrightness()
{
    return BKSDisplayBrightnessGetCurrent();
}

void WebProcessPool::backlightLevelDidChangeCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    auto pool = extractWebProcessPool(observer);
    if (!pool)
        return;
    pool->sendToAllProcesses(Messages::WebProcess::BacklightLevelDidChange(BKSDisplayBrightnessGetCurrent()));
}
#endif

void WebProcessPool::accessibilityPreferencesChangedCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    auto pool = extractWebProcessPool(observer);
    if (!pool)
        return;
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    for (Ref process : borrow(pool->m_processes)) {
        for (Ref page : process->pages())
            page->clearImageAnimationEnabledOverride();
    }
#endif
    pool->sendToAllProcesses(Messages::WebProcess::AccessibilityPreferencesDidChange(accessibilityPreferences()));
}

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
void WebProcessPool::mediaAccessibilityPreferencesChangedCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    auto pool = extractWebProcessPool(observer);
    if (!pool)
        return;
    auto captionDisplayMode = WebCore::CaptionUserPreferencesMediaAF::platformCaptionDisplayMode();
    auto preferredLanguages = WebCore::CaptionUserPreferencesMediaAF::platformPreferredLanguages();
    if (captionDisplayMode != pool->m_captionDisplayMode) {
        pool->m_captionDisplayMode = captionDisplayMode;
        pool->sendToAllProcesses(Messages::WebProcess::SetMediaAccessibilityPreferredCaptionDisplayMode(captionDisplayMode));
    }
    if (preferredLanguages != pool->m_preferredLanguages) {
        pool->m_preferredLanguages = preferredLanguages;
        pool->sendToAllProcesses(Messages::WebProcess::SetMediaAccessibilityPreferredLanguages(preferredLanguages));
    }
}
#endif

#if PLATFORM(MAC)
void WebProcessPool::colorPreferencesDidChangeCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    auto pool = extractWebProcessPool(observer);
    if (!pool)
        return;
    pool->sendToAllProcesses(Messages::WebProcess::ColorPreferencesDidChange());
}

void WebProcessPool::preferredContentSizeCategoryDidChangeCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    auto pool = extractWebProcessPool(observer);
    if (!pool)
        return;
    pool->updateTextScaleFactor();
}
#endif

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
void WebProcessPool::hardwareConsoleStateChanged()
{
    for (Ref process : borrow(m_processes))
        process->hardwareConsoleStateChanged();
}
#endif

#if ENABLE(REMOTE_INSPECTOR) && PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
void WebProcessPool::remoteWebInspectorEnabledCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    auto pool = extractWebProcessPool(observer);
    if (!pool)
        return;
    for (auto& process : borrow(pool->m_processes))
        process->enableRemoteInspectorIfNeeded();
}
#endif

#if PLATFORM(COCOA)
void WebProcessPool::lockdownModeConfigurationUpdateCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    if (auto pool = extractWebProcessPool(observer))
        pool->lockdownModeStateChanged();
}
#endif

#if HAVE(POWERLOG_TASK_MODE_QUERY) && ENABLE(GPU_PROCESS)
void WebProcessPool::powerLogTaskModeStartedCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->enablePowerLogging();
}
#endif

#if PLATFORM(IOS_FAMILY)
void WebProcessPool::hardwareKeyboardAvailabilityChangedCallback(CFNotificationCenterRef, void* observer, CFStringRef, const void*, CFDictionaryRef)
{
    auto pool = extractWebProcessPool(observer);
    if (!pool)
        return;
    auto keyboardState = currentHardwareKeyboardState();
    if (keyboardState == pool->cachedHardwareKeyboardState())
        return;
    pool->setCachedHardwareKeyboardState(keyboardState);
    pool->hardwareKeyboardAvailabilityChanged();
}

void WebProcessPool::hardwareKeyboardAvailabilityChanged()
{
    for (Ref process : borrow(this->processes())) {
        auto pages = process->mainPages();
        for (auto& page : borrow(pages))
            page->hardwareKeyboardAvailabilityChanged(cachedHardwareKeyboardState());
    }
}

void WebProcessPool::initializeHardwareKeyboardAvailability()
{
    dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), makeBlockPtr([weakThis = WeakPtr { *this }]() mutable {
        auto keyboardState = currentHardwareKeyboardState();
        callOnMainRunLoop([weakThis = WTF::move(weakThis), keyboardState] {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            protectedThis->setCachedHardwareKeyboardState(keyboardState);
            protectedThis->hardwareKeyboardAvailabilityChanged();
        });
    }).get());
}
#endif // PLATFORM(IOS_FAMILY)

#if ENABLE(CFPREFS_DIRECT_MODE)
void WebProcessPool::startObservingPreferenceChanges()
{
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
            // Start observing preference changes.
            [WKPreferenceObserver sharedInstance];
        });
    });
}
#endif

void WebProcessPool::addCFNotificationObserver(CFNotificationCallback callback, CFStringRef name, CFNotificationCenterRef center)
{
    auto coalesceBehavior = static_cast<CFNotificationSuspensionBehavior>(CFNotificationSuspensionBehaviorCoalesce | _CFNotificationObserverIsObjC);
    CFNotificationCenterAddObserver(center, (__bridge const void*)m_weakObserver.get(), callback, name, nullptr, coalesceBehavior);
}

void WebProcessPool::removeCFNotificationObserver(CFStringRef name, CFNotificationCenterRef center)
{
    CFNotificationCenterRemoveObserver(center, (__bridge const void*)m_weakObserver.get(), name, nullptr);
}

void WebProcessPool::registerNotificationObservers()
{
    m_weakObserver = adoptNS([[WKProcessPoolWeakObserver alloc] initWithWeakPtr:*this]);

#if ENABLE(NOTIFY_BLOCKING)
#define WK_NOTIFICATION_COMMENT(...)
#define WK_NOTIFICATION(name) name ## _s,
    const Vector<ASCIILiteral> notificationMessages = {
#include "Resources/cocoa/NotificationAllowList/ForwardedNotifications.def"
#if PLATFORM(MAC)
#include "Resources/cocoa/NotificationAllowList/MacForwardedNotifications.def"
#else
#include "Resources/cocoa/NotificationAllowList/EmbeddedForwardedNotifications.def"
#endif
    };
#undef WK_NOTIFICATION
#undef WK_NOTIFICATION_COMMENT

    m_notifyTokens = WTF::compactMap(notificationMessages, [weakThis = WeakPtr { *this }](const ASCIILiteral& message) -> std::optional<int> {
        int notifyToken = 0;
        auto registerStatus = notify_register_dispatch(message, &notifyToken, globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), [weakThis, message](int token) {
            uint64_t state = 0;
            auto status = notify_get_state(token, &state);
            callOnMainRunLoop([weakThis, message, state, status] {
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis)
                    return;
                protectedThis->setNotifyState(message, status, state);
                String messageString(message);
                for (Ref process : borrow(protectedThis->m_processes)) {
                    if (process->auditToken() && !WTF::hasEntitlement(process->auditToken().value(), "com.apple.developer.web-browser-engine.restrict.notifyd"_s))
                        continue;
                    process->send(Messages::WebProcess::PostNotification(messageString, (status == NOTIFY_STATUS_OK) ? std::optional<uint64_t>(state) : std::nullopt), 0);
                }
            });
        });
        if (registerStatus)
            return std::nullopt;

        if (RefPtr protectedThis = weakThis.get()) {
            uint64_t state;
            int stateStatus = notify_get_state(notifyToken, &state);
            protectedThis->setNotifyState(message, stateStatus, state);
        }

        return notifyToken;
    });

    const Vector<RetainPtr<NSString>> nsNotificationMessages = {
        NSProcessInfoPowerStateDidChangeNotification
    };
    m_notificationObservers = WTF::compactMap(nsNotificationMessages, [weakThis = WeakPtr { *this }](const RetainPtr<NSString>& message) -> RetainPtr<NSObject>  {
        RetainPtr observer = [[NSNotificationCenter defaultCenter] addObserverForName:message.get() object:nil queue:[NSOperationQueue currentQueue] usingBlock:[weakThis, message](NSNotification *notification) {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            if (!protectedThis->m_processes.isEmpty()) {
                String messageString(message.get());
                for (Ref process : borrow(protectedThis->m_processes))
                    process->send(Messages::WebProcess::PostObserverNotification(messageString), 0);
            }
        }];
        return observer;
    });
#endif

#if !PLATFORM(IOS_FAMILY)
    m_powerObserver = makeUnique<WebCore::PowerObserver>([weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis)
            protectedThis->sendToAllProcesses(Messages::WebProcess::SystemWillPowerOn());
    });
    m_systemSleepListener = PAL::SystemSleepListener::create(*this);
    // Listen for enhanced accessibility changes and propagate them to the WebProcess.
    lazyInitialize(m_enhancedAccessibilityObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:WebKitApplicationDidChangeAccessibilityEnhancedUserInterfaceNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *note) {
        setEnhancedAccessibility([[retainPtr([note userInfo]) objectForKey:@"AXEnhancedUserInterface"] boolValue]);
    }] });

    lazyInitialize(m_automaticTextReplacementNotificationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSSpellCheckerDidChangeAutomaticTextReplacementNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        TextChecker::didChangeAutomaticTextReplacementEnabled();
        textCheckerStateChanged();
    }] });

    lazyInitialize(m_automaticSpellingCorrectionNotificationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSSpellCheckerDidChangeAutomaticSpellingCorrectionNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        TextChecker::didChangeAutomaticSpellingCorrectionEnabled();
        textCheckerStateChanged();
    }] });

    lazyInitialize(m_automaticQuoteSubstitutionNotificationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSSpellCheckerDidChangeAutomaticQuoteSubstitutionNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        TextChecker::didChangeAutomaticQuoteSubstitutionEnabled();
        textCheckerStateChanged();
    }] });

    lazyInitialize(m_automaticDashSubstitutionNotificationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSSpellCheckerDidChangeAutomaticDashSubstitutionNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        TextChecker::didChangeAutomaticDashSubstitutionEnabled();
        textCheckerStateChanged();
    }] });

    lazyInitialize(m_accessibilityDisplayOptionsNotificationObserver, RetainPtr<NSObject> { [retainPtr([NSWorkspace.sharedWorkspace notificationCenter]) addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        screenPropertiesChanged();
    }] });

    lazyInitialize(m_scrollerStyleNotificationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSPreferredScrollerStyleDidChangeNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        auto scrollbarStyle = [NSScroller preferredScrollerStyle];
        sendToAllProcesses(Messages::WebProcess::ScrollerStylePreferenceChanged(scrollbarStyle));
    }] });

    lazyInitialize(m_activationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidBecomeActiveNotification object:NSAppSingleton() queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
#if ENABLE(CFPREFS_DIRECT_MODE)
        startObservingPreferenceChanges();
#endif
        setApplicationIsActive(true);
    }] });

    lazyInitialize(m_deactivationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidResignActiveNotification object:NSAppSingleton() queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        setApplicationIsActive(false);
    }] });

    lazyInitialize(m_didChangeScreenParametersNotificationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidChangeScreenParametersNotification object:NSAppSingleton() queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        screenPropertiesChanged();
    }] });
#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
    lazyInitialize(m_didBeginSuppressingHighDynamicRange, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationShouldBeginSuppressingHighDynamicRangeContentNotification object:NSAppSingleton() queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        suppressEDR(true);
    }] });
    lazyInitialize(m_didEndSuppressingHighDynamicRange, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationShouldEndSuppressingHighDynamicRangeContentNotification object:NSAppSingleton() queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        suppressEDR(false);
    }] });
#endif

    addCFNotificationObserver(colorPreferencesDidChangeCallback, RetainPtr { AppleColorPreferencesChangedNotification }.get(), CFNotificationCenterGetDistributedCenterSingleton());
    addCFNotificationObserver(preferredContentSizeCategoryDidChangeCallback, RetainPtr { ApplePreferredContentSizeCategoryChangedNotification }.get());

    const char* messages[] = { kNotifyDSCacheInvalidation, kNotifyDSCacheInvalidationGroup, kNotifyDSCacheInvalidationHost, kNotifyDSCacheInvalidationService, kNotifyDSCacheInvalidationUser };
    m_openDirectoryNotifyTokens.reserveInitialCapacity(std::size(messages));
    for (auto* message : messages) {
        int notifyToken;
        notify_register_dispatch(message, &notifyToken, mainDispatchQueueSingleton(), ^(int token) {
            RELEASE_LOG(Notifications, "OpenDirectory invalidated cache");
#if ENABLE(GPU_PROCESS)
            auto handle = SandboxExtension::createHandleForMachLookup("com.apple.system.opendirectoryd.libinfo"_s, std::nullopt);
            if (!handle)
                return;
            if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
                gpuProcess->send(Messages::GPUProcess::OpenDirectoryCacheInvalidated(WTF::move(*handle)), 0);
#endif
            for (Ref process : borrow(m_processes)) {
                if (!process->canSendMessage())
                    continue;
                auto handle = SandboxExtension::createHandleForMachLookup("com.apple.system.opendirectoryd.libinfo"_s, std::nullopt);
                if (!handle)
                    continue;
                auto bootstrapHandle = SandboxExtension::createHandleForMachBootstrapExtension();
                process->send(Messages::WebProcess::OpenDirectoryCacheInvalidated(WTF::move(*handle), WTF::move(bootstrapHandle)), 0);
            }
        });
        m_openDirectoryNotifyTokens.append(notifyToken);
    }
#elif !PLATFORM(MACCATALYST)
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    // FIXME: <https://webkit.org/b/255833> Adopt UIScreenBrightnessDidChangeNotification.
    addCFNotificationObserver(backlightLevelDidChangeCallback, (__bridge CFStringRef)PAL::UIBacklightLevelChangedNotification);
ALLOW_DEPRECATED_DECLARATIONS_END
#if PLATFORM(IOS) || PLATFORM(VISION)
#if ENABLE(REMOTE_INSPECTOR)
    addCFNotificationObserver(remoteWebInspectorEnabledCallback, CFSTR(WIRServiceEnabledNotification));
#endif
#endif // PLATFORM(IOS) || PLATFORM(VISION)
#endif // !PLATFORM(IOS_FAMILY)

#if PLATFORM(IOS_FAMILY)
    RetainPtr notificationName = adoptNS([[NSString alloc] initWithCString:PAL::kGSEventHardwareKeyboardAvailabilityChangedNotification encoding:NSUTF8StringEncoding]);
    addCFNotificationObserver(hardwareKeyboardAvailabilityChangedCallback, (__bridge CFStringRef)notificationName.get(), CFNotificationCenterGetDarwinNotifyCenterSingleton());

    lazyInitialize(m_accessibilityEnabledObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:(__bridge NSString *)PAL::kAXSApplicationAccessibilityEnabledNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *) {
        if (!_AXSApplicationAccessibilityEnabled())
            return;
        for (auto& process : borrow(m_processes))
            process->unblockAccessibilityServerIfNeeded();
    }] });
#if PLATFORM(IOS) || PLATFORM(VISION)
    lazyInitialize(m_contentSizeCategoryObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:UIContentSizeCategoryDidChangeNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *) {
        updateTextScaleFactor();
    }] });
#endif
#if ENABLE(CFPREFS_DIRECT_MODE)
    lazyInitialize(m_activationObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:@"UIApplicationDidBecomeActiveNotification" object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        startObservingPreferenceChanges();
    }] });
#endif
    if (![UIApplication sharedApplication]) {
        lazyInitialize(m_applicationLaunchObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:UIApplicationDidFinishLaunchingNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
            if (PAL::updateCurrentUserInterfaceIdiom())
                sendToAllProcesses(Messages::WebProcess::UserInterfaceIdiomDidChange(PAL::currentUserInterfaceIdiom()));
#if HAVE(TEXT_SCALE_FACTOR)
            // Before the app finishes launching, there is no UIApplication to read the content size category from.
            updateTextScaleFactor();
#endif
        }] });
    }

    // FIXME: <https://webkit.org/b/324999> Remove use of deprecated UIScreen API.
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    lazyInitialize(m_screenDidConnectObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:UIScreenDidConnectNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        screenPropertiesChanged();
    }] });

    lazyInitialize(m_screenDidDisconnectObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:UIScreenDidDisconnectNotification object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        if (RetainPtr screen = dynamic_objc_cast<UIScreen>([notification object])) {
#if HAVE(SUPPORT_HDR_DISPLAY)
            m_currentEDRHeadrooms.remove(WebCore::displayID(screen.get()));
#endif
            WebCore::invalidateDisplayID(screen.get());
        }
        screenPropertiesChanged();
    }] });
ALLOW_DEPRECATED_DECLARATIONS_END
#endif

    lazyInitialize(m_finishedMobileAssetFontDownloadObserver, RetainPtr<NSObject> { [[NSNotificationCenter defaultCenter] addObserverForName:@"FontActivateNotification" object:nil queue:[NSOperationQueue currentQueue] usingBlock:^(NSNotification *notification) {
        RetainPtr fontFamily = dynamic_objc_cast<NSString>(notification.userInfo[@"FontActivateNotificationFontFamilyKey"]);
        if (fontFamily) {
            RetainPtr ctFont = adoptCF(CTFontCreateWithName(bridge_cast(fontFamily.get()), 0.0, nullptr));
            RetainPtr downloaded = adoptCF(static_cast<CFBooleanRef>(CTFontCopyAttribute(ctFont.get(), kCTFontDownloadedAttribute)));
            if (downloaded == kCFBooleanFalse)
                return;
            RetainPtr url = adoptCF(static_cast<CFURLRef>(CTFontCopyAttribute(ctFont.get(), kCTFontURLAttribute)));
            for (Ref process : borrow(m_processes)) {
                if (!process->canSendMessage())
                    continue;
                process->send(Messages::WebProcess::RegisterAdditionalFonts(AdditionalFonts::additionalFonts({ URL(url.get()) }, process->auditToken())), 0);
            }
        }
    }] });

#if PLATFORM(MAC)
    m_powerSourceNotifier = WTF::makeUnique<WebCore::PowerSourceNotifier>([weakThis = WeakPtr { this }] (bool hasAC) {
        if (RefPtr webProcessPool = weakThis.get())
            webProcessPool->sendToAllProcesses(Messages::WebProcess::PowerSourceDidChange(hasAC));
    });
#endif

#if PLATFORM(COCOA)
    addCFNotificationObserver(lockdownModeConfigurationUpdateCallback, (__bridge CFStringRef)WKLockdownModeContainerConfigurationChangedNotification);
#endif

#if HAVE(PER_APP_ACCESSIBILITY_PREFERENCES)
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, PAL::kAXSReduceMotionChangedNotification);
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, PAL::kAXSIncreaseButtonLegibilityNotification);
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, PAL::kAXSEnhanceTextLegibilityChangedNotification);
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, PAL::kAXSDarkenSystemColorsEnabledNotification);
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, PAL::kAXSInvertColorsEnabledNotification);
#endif
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, PAL::get_Accessibility_AXAnimatedImagesEnabledDidChangeNotificationSingleton());
#endif
#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, (__bridge CFStringRef)UIAccessibilityVideoAutoplayStatusDidChangeNotification, CFNotificationCenterGetLocalCenterSingleton());
#endif
#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    addCFNotificationObserver(accessibilityPreferencesChangedCallback, PAL::get_Accessibility_AXPrefersNonBlinkingTextInsertionIndicatorDidChangeNotificationSingleton());
#endif
#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
    addCFNotificationObserver(mediaAccessibilityPreferencesChangedCallback, kMACaptionAppearanceSettingsChangedNotification);
#endif
#if HAVE(POWERLOG_TASK_MODE_QUERY) && ENABLE(GPU_PROCESS)
    addCFNotificationObserver(powerLogTaskModeStartedCallback, (__bridge CFStringRef)kPLTaskingStartNotificationGlobal);
#endif // HAVE(POWERLOG_TASK_MODE_QUERY) && ENABLE(GPU_PROCESS)
#if HAVE(TEXT_SCALE_FACTOR)
    // Compute the factor now, and again when the content size category changes. Web processes that launch
    // before the result arrives use a factor of 1 until the result arrives. The others get it at launch.
    updateTextScaleFactor();
#endif
}

void WebProcessPool::unregisterNotificationObservers()
{
#if ENABLE(NOTIFY_BLOCKING)
    for (auto token : borrow(m_notifyTokens))
        notify_cancel(token);
    for (auto observer : borrow(m_notificationObservers))
        [[NSNotificationCenter defaultCenter] removeObserver:observer.get()];
    m_notifyState.clear();
#endif
#if !PLATFORM(IOS_FAMILY)
    m_powerObserver = nullptr;
    m_systemSleepListener = nullptr;
    [[NSNotificationCenter defaultCenter] removeObserver:m_enhancedAccessibilityObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_automaticTextReplacementNotificationObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_automaticSpellingCorrectionNotificationObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_automaticQuoteSubstitutionNotificationObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_automaticDashSubstitutionNotificationObserver.get()];
    [retainPtr([NSWorkspace.sharedWorkspace notificationCenter]) removeObserver:m_accessibilityDisplayOptionsNotificationObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_scrollerStyleNotificationObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_deactivationObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_didChangeScreenParametersNotificationObserver.get()];
#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
    [[NSNotificationCenter defaultCenter] removeObserver:m_didBeginSuppressingHighDynamicRange.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_didEndSuppressingHighDynamicRange.get()];
#endif
    removeCFNotificationObserver(RetainPtr { AppleColorPreferencesChangedNotification }.get(), CFNotificationCenterGetDistributedCenterSingleton());
    removeCFNotificationObserver(RetainPtr { ApplePreferredContentSizeCategoryChangedNotification }.get());
    for (auto token : borrow(m_openDirectoryNotifyTokens))
        notify_cancel(token);
#elif !PLATFORM(MACCATALYST)
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    // FIXME: <https://webkit.org/b/255833> Adopt UIScreenBrightnessDidChangeNotification.
    removeCFNotificationObserver((__bridge CFStringRef)PAL::UIBacklightLevelChangedNotification);
ALLOW_DEPRECATED_DECLARATIONS_END
#if PLATFORM(IOS) || PLATFORM(VISION)
#if ENABLE(REMOTE_INSPECTOR)
    removeCFNotificationObserver(CFSTR(WIRServiceEnabledNotification));
#endif
#endif // PLATFORM(IOS) || PLATFORM(VISION)
#endif // !PLATFORM(IOS_FAMILY)

#if PLATFORM(IOS_FAMILY)
    [[NSNotificationCenter defaultCenter] removeObserver:m_accessibilityEnabledObserver.get()];
#if PLATFORM(IOS) || PLATFORM(VISION)
    [[NSNotificationCenter defaultCenter] removeObserver:m_contentSizeCategoryObserver];
#endif
    [[NSNotificationCenter defaultCenter] removeObserver:m_applicationLaunchObserver.get()];
    [[NSNotificationCenter defaultCenter] removeObserver:m_screenDidConnectObserver];
    [[NSNotificationCenter defaultCenter] removeObserver:m_screenDidDisconnectObserver];
    RetainPtr notificationName = adoptNS([[NSString alloc] initWithCString:PAL::kGSEventHardwareKeyboardAvailabilityChangedNotification encoding:NSUTF8StringEncoding]);
    removeCFNotificationObserver((__bridge CFStringRef)notificationName.get());
#endif

    [[NSNotificationCenter defaultCenter] removeObserver:m_activationObserver.get()];

#if PLATFORM(MAC)
    m_powerSourceNotifier = nullptr;
#endif

    [[NSNotificationCenter defaultCenter] removeObserver:m_finishedMobileAssetFontDownloadObserver.get()];

#if PLATFORM(COCOA)
    removeCFNotificationObserver((__bridge CFStringRef)WKLockdownModeContainerConfigurationChangedNotification);
#endif

#if HAVE(PER_APP_ACCESSIBILITY_PREFERENCES)
    removeCFNotificationObserver(PAL::kAXSReduceMotionChangedNotification);
    removeCFNotificationObserver(PAL::kAXSIncreaseButtonLegibilityNotification);
    removeCFNotificationObserver(PAL::kAXSEnhanceTextLegibilityChangedNotification);
    removeCFNotificationObserver(PAL::kAXSDarkenSystemColorsEnabledNotification);
    removeCFNotificationObserver(PAL::kAXSInvertColorsEnabledNotification);
#endif
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    removeCFNotificationObserver(PAL::get_Accessibility_AXAnimatedImagesEnabledDidChangeNotificationSingleton());
#endif
#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    removeCFNotificationObserver(PAL::get_Accessibility_AXPrefersNonBlinkingTextInsertionIndicatorDidChangeNotificationSingleton());
#endif
#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
    removeCFNotificationObserver(kMACaptionAppearanceSettingsChangedNotification);
#endif
#if HAVE(POWERLOG_TASK_MODE_QUERY) && ENABLE(GPU_PROCESS)
    removeCFNotificationObserver((__bridge CFStringRef)kPLTaskingStartNotificationGlobal);
#endif
    m_weakObserver = nil;
}

#if ENABLE(NOTIFY_BLOCKING)

void WebProcessPool::setNotifyState(const String& name, int status, uint64_t state)
{
    if (status == NOTIFY_STATUS_OK && state)
        m_notifyState.set(name, state);
    else
        m_notifyState.remove(name);
}

#endif

// FIXME: Deprecated. Left here until a final decision is made.
void WebProcessPool::setCookieStoragePartitioningEnabled(bool enabled)
{
    m_cookieStoragePartitioningEnabled = enabled;
}

void WebProcessPool::clearPermanentCredentialsForProtectionSpace(WebCore::ProtectionSpace&& protectionSpace)
{
    RetainPtr sharedStorage = [NSURLCredentialStorage sharedCredentialStorage];
    RetainPtr space = protectionSpace.nsSpace();
    RetainPtr credentials = [sharedStorage credentialsForProtectionSpace:space.get()];
    for (NSString* user in credentials.get()) {
        RetainPtr<NSURLCredential> credential = credentials.get()[user];
        if (credential.get().persistence == NSURLCredentialPersistencePermanent)
            [sharedStorage removeCredential:retainPtr(credentials.get()[user]).get() forProtectionSpace:space.get()];
    }
}

int networkProcessLatencyQOS()
{
    static const int qos = [[NSUserDefaults standardUserDefaults] integerForKey:@"WebKitNetworkProcessLatencyQOS"];
    return qos;
}

int networkProcessThroughputQOS()
{
    static const int qos = [[NSUserDefaults standardUserDefaults] integerForKey:@"WebKitNetworkProcessThroughputQOS"];
    return qos;
}

int webProcessLatencyQOS()
{
    static const int qos = [[NSUserDefaults standardUserDefaults] integerForKey:@"WebKitWebProcessLatencyQOS"];
    return qos;
}

int webProcessThroughputQOS()
{
    static const int qos = [[NSUserDefaults standardUserDefaults] integerForKey:@"WebKitWebProcessThroughputQOS"];
    return qos;
}

NODELETE static WeakHashSet<LockdownModeObserver>& lockdownModeObservers()
{
    RELEASE_ASSERT(isMainRunLoop());
    static NeverDestroyed<WeakHashSet<LockdownModeObserver>> observers;
    return observers;
}

NODELETE static std::optional<bool>& isLockdownModeEnabledGloballyForTesting()
{
    static NeverDestroyed<std::optional<bool>> enabledForTesting;
    return enabledForTesting;
}

static bool isLockdownModeEnabledBySystemIgnoringCaching()
{
    if (auto& enabledForTesting = isLockdownModeEnabledGloballyForTesting())
        return *enabledForTesting;

    if (![_WKSystemPreferences isCaptivePortalModeEnabled])
        return false;

#if PLATFORM(IOS_FAMILY)
    if (processHasContainer() && [_WKSystemPreferences isCaptivePortalModeIgnored:pathForProcessContainer().createNSString().get()])
        return false;
#endif
    
#if PLATFORM(MAC)
    if (!WTF::MacApplication::isSafari() && !WTF::MacApplication::isMiniBrowser() && !WTF::MacApplication::isCaptiveNetworkAssistant())
        return false;
#endif
    
    return true;
}

void WebProcessPool::lockdownModeStateChanged()
{
    auto isNowEnabled = isLockdownModeEnabledBySystemIgnoringCaching();
    if (cachedLockdownModeEnabledGlobally() != isNowEnabled) {
        lockdownModeObservers().forEach([](Ref<LockdownModeObserver> observer) { observer->willChangeLockdownMode(); });
        cachedLockdownModeEnabledGlobally() = isNowEnabled;
        lockdownModeObservers().forEach([](Ref<LockdownModeObserver> observer) { observer->didChangeLockdownMode(); });
    }

    WEBPROCESSPOOL_RELEASE_LOG(Loading, "WebProcessPool::lockdownModeStateChanged() isNowEnabled=%d", isNowEnabled);

    Vector<Ref<WebPageProxy>> pagesToReload;
    for (Ref process : borrow(m_processes)) {
        bool processHasLockdownModeEnabled = process->lockdownMode() == WebProcessProxy::LockdownMode::Enabled;
        if (processHasLockdownModeEnabled == isNowEnabled)
            continue;

        for (Ref page : process->pages()) {
            // When the Lockdown mode changes globally at system level, we reload every page that relied on the system setting (rather
            // than being explicitly opted in/out by the client app at navigation or PageConfiguration level).
            if (!page->isLockdownModeExplicitlySet())
                pagesToReload.append(WTF::move(page));
        }
    }

    for (Ref page : pagesToReload) {
        WEBPROCESSPOOL_RELEASE_LOG(Loading, "WebProcessPool::lockdownModeStateChanged() Reloading page with pageProxyID=%" PRIu64 " due to Lockdown mode change", page->identifier().toUInt64());
        page->reload({ });
    }
}

void addLockdownModeObserver(LockdownModeObserver& observer)
{
    // Make sure cachedLockdownModeEnabledGlobally() gets initialized so lockdownModeStateChanged() can track changes.
    auto& cachedState = cachedLockdownModeEnabledGlobally();
    if (!cachedState)
        cachedState = isLockdownModeEnabledBySystemIgnoringCaching();

    lockdownModeObservers().add(observer);
}

void removeLockdownModeObserver(LockdownModeObserver& observer)
{
    lockdownModeObservers().remove(observer);
}

bool lockdownModeEnabledBySystem()
{
    auto& cachedState = cachedLockdownModeEnabledGlobally();
    if (!cachedState)
        cachedState = isLockdownModeEnabledBySystemIgnoringCaching();
    return *cachedState;
}

void setLockdownModeEnabledGloballyForTesting(std::optional<bool> enabledForTesting)
{
    if (isLockdownModeEnabledGloballyForTesting() == enabledForTesting)
        return;

    isLockdownModeEnabledGloballyForTesting() = enabledForTesting;

    for (auto& processPool : WebProcessPool::allProcessPools())
        processPool->lockdownModeStateChanged();
}

void WebProcessPool::setHasEnhancedSecurityDefaultOptOutEntitlementForTesting(std::optional<bool> hasEntitlement)
{
    if (!isRunningTest(retainPtr([[NSBundle mainBundle] bundleIdentifier]).get()))
        return;
    m_hasEnhancedSecurityDefaultOptOutEntitlementForTesting = hasEntitlement;
}

void WebProcessPool::setIsSystemApplicationForTesting(bool isSystemApp)
{
    if (!isRunningTest(retainPtr([[NSBundle mainBundle] bundleIdentifier]).get()))
        return;
    m_isSystemApplicationForTesting = isSystemApp;
}

static bool hasEnhancedSecurityDefaultOptOutEntitlement()
{
    static bool hasEntitlement = WTF::processHasEntitlement("com.apple.private.security.webkit.disable-enhanced-security-default"_s);
    return hasEntitlement;
}

bool WebProcessPool::shouldEnableEnhancedSecurityByDefault(const WebPreferences& preferences) const
{
    bool platformDefault = preferences.enhancedSecurityEnabledByDefault();
    bool systemAppsDefault = preferences.enhancedSecurityEnabledByDefaultForSystemApps();
    if (!platformDefault && !systemAppsDefault)
        return false;
    if (m_hasEnhancedSecurityDefaultOptOutEntitlementForTesting ? *m_hasEnhancedSecurityDefaultOptOutEntitlementForTesting : hasEnhancedSecurityDefaultOptOutEntitlement())
        return false;
    return platformDefault || (m_isSystemApplicationForTesting.value_or(isSystemApplication()) && !isSafariOrWebApp());
}

#if PLATFORM(IOS_FAMILY)

void WebProcessPool::applicationIsAboutToSuspend()
{
    WEBPROCESSPOOL_RELEASE_LOG(ProcessSuspension, "applicationIsAboutToSuspend: Terminating non-critical processes");

    m_backForwardCache->pruneToSize(1);
    m_webProcessCache->clear();
}

void WebProcessPool::notifyProcessPoolsApplicationIsAboutToSuspend()
{
    for (auto& processPool : allProcessPools())
        processPool->applicationIsAboutToSuspend();
}

void WebProcessPool::setProcessesShouldSuspend(bool shouldSuspend)
{
    WEBPROCESSPOOL_RELEASE_LOG(ProcessSuspension, "setProcessesShouldSuspend: Processes should suspend %d", shouldSuspend);

    if (m_processesShouldSuspend == shouldSuspend)
        return;

    m_processesShouldSuspend = shouldSuspend;
    for (auto& process : borrow(m_processes))
        protect(process->throttler())->setAllowsActivities(!m_processesShouldSuspend);

    if (m_processesShouldSuspend)
        return;

    // Do this in a second loop after we allow activities on all processes, so that acquiring an
    // activity that spans multiple processes works.
    for (auto& process : borrow(m_processes)) {
        for (Ref page : process->mainPages())
            page->processesDidAllowActivitiesAgain();

#if ENABLE(WEBXR) && !USE(OPENXR)
        for (Ref page : process->pages())
            page->restartXRSessionActivityOnProcessResumeIfNeeded();
#endif
    }
}

#endif

#if ENABLE(CFPREFS_DIRECT_MODE)
void WebProcessPool::notifyPreferencesChanged(const String& domain, const String& key, const std::optional<String>& encodedValue)
{
    for (Ref process : borrow(m_processes))
        process->notifyPreferencesChanged(domain, key, encodedValue);

    if (key == WKLockdownModeEnabledKey)
        lockdownModeStateChanged();
}
#endif // ENABLE(CFPREFS_DIRECT_MODE)

void WebProcessPool::screenPropertiesUpdateTimerFired()
{
    m_lastScreenPropertiesUpdateTime = ApproximateTime::now();

    if (m_screenPropertiesState != ScreenPropertiesState::Idle) {
        m_screenPropertiesState = ScreenPropertiesState::CollectingWithUpdatePending;
        return;
    }

    m_screenPropertiesState = ScreenPropertiesState::Collecting;
    WebCore::collectScreenPropertiesAsync([weakThis = WeakPtr { *this }](WebCore::ScreenProperties&& screenProperties) {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->didCollectScreenProperties(WTF::move(screenProperties));
    });
}

void WebProcessPool::didCollectScreenProperties(WebCore::ScreenProperties&& screenProperties)
{
    ASSERT(m_screenPropertiesState != ScreenPropertiesState::Idle);

    // If we got a screen change notification while collecting screen properties, then we need to
    // schedule another screen properties update to reflect the most recent state.
    bool needsUpdate = m_screenPropertiesState == ScreenPropertiesState::CollectingWithUpdatePending;

    m_screenPropertiesState = ScreenPropertiesState::Idle;

    applyEDRSuppressionIfNeeded(screenProperties);

#if PLATFORM(MAC)
    m_cachedScreenProperties = screenProperties;
#endif

    sendToAllProcesses(Messages::WebProcess::SetScreenProperties(screenProperties));

#if PLATFORM(MAC) && ENABLE(GPU_PROCESS)
    if (RefPtr gpuProcess = this->gpuProcess())
        gpuProcess->setScreenProperties(screenProperties);
#endif

    if (needsUpdate)
        screenPropertiesChanged();
}

void WebProcessPool::applyEDRSuppressionIfNeeded(WebCore::ScreenProperties& screenProperties)
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (!m_suppressEDR)
        return;

    for (auto& properties : screenProperties.screenDataMap.values()) {
        constexpr auto maxSuppressedHeadroom = 1.6f;
        properties.currentEDRHeadroom = std::min(maxSuppressedHeadroom, properties.currentEDRHeadroom);
        properties.suppressEDR = true;
    }
#else
    UNUSED_PARAM(screenProperties);
#endif
}

#if PLATFORM(MAC)
const WebCore::ScreenProperties& WebProcessPool::cachedScreenProperties() LIFETIME_BOUND
{
    if (!m_cachedScreenProperties) {
        auto screenProperties = WebCore::collectScreenProperties();
        applyEDRSuppressionIfNeeded(screenProperties);
        m_cachedScreenProperties = WTF::move(screenProperties);
    }

    return *m_cachedScreenProperties;
}
#endif

void WebProcessPool::screenPropertiesChanged()
{
    static const Seconds debounceInterval = []() -> Seconds {
        if (auto value = dynamic_cf_cast<CFNumberRef>(adoptCF(CFPreferencesCopyAppValue(CFSTR("WebKitDebugScreenPropertiesDebounceInterval"), kCFPreferencesCurrentApplication)))) {
            float floatValue = 0;
            if (CFNumberGetValue(value.get(), kCFNumberFloatType, &floatValue))
                return Seconds(floatValue);
        }
        return 250_ms;
    }();

    if (m_screenPropertiesUpdateTimer.isActive())
        return;

    auto elapsed = ApproximateTime::now() - m_lastScreenPropertiesUpdateTime;
    if (elapsed >= debounceInterval) {
        screenPropertiesUpdateTimerFired();
        return;
    }

    m_screenPropertiesUpdateTimer.startOneShot(debounceInterval - elapsed);
}

#if PLATFORM(MAC)
void WebProcessPool::displayPropertiesChanged(WebCore::PlatformDisplayID displayID, CGDisplayChangeSummaryFlags flags)
{
    if (auto* displayLink = displayLinks().existingDisplayLinkForDisplay(displayID)) {
        if (displayLink->displayPropertiesChanged())
            displayNominalFramesPerSecondDidChange(displayID);
    }

    screenPropertiesChanged();
}

void WebProcessPool::setDisplayNominalFramesPerSecondForTesting(WebCore::PlatformDisplayID displayID, std::optional<WebCore::FramesPerSecond> framesPerSecond)
{
    auto& displayLink = displayLinks().displayLinkForDisplay(displayID);
    bool nominalFramesPerSecondChanged = framesPerSecond ? displayLink.setNominalFramesPerSecondForTesting(*framesPerSecond) : displayLink.displayPropertiesChanged();
    if (nominalFramesPerSecondChanged)
        displayNominalFramesPerSecondDidChange(displayID);
}

void WebProcessPool::displayNominalFramesPerSecondDidChange(WebCore::PlatformDisplayID displayID)
{
    for (Ref process : borrow(m_processes)) {
        for (Ref page : process->mainPages()) {
            if (page->displayID() == displayID)
                page->displayNominalFramesPerSecondDidChange();
        }
    }
}

static void displayReconfigurationCallBack(CGDirectDisplayID displayID, CGDisplayChangeSummaryFlags flags, void *userInfo)
{
    RunLoop::mainSingleton().dispatch([displayID, flags]() {
        for (auto& processPool : WebProcessPool::allProcessPools())
            processPool->displayPropertiesChanged(displayID, flags);
    });
}

void WebProcessPool::registerDisplayConfigurationCallback()
{
    static std::once_flag onceFlag;
    std::call_once(
        onceFlag,
        [] {
            CGDisplayRegisterReconfigurationCallback(displayReconfigurationCallBack, nullptr);
        });
}

static void webProcessPoolHighDynamicRangeDidChangeCallback(CFNotificationCenterRef, void*, CFNotificationName, const void*, CFDictionaryRef)
{
    RunLoop::mainSingleton().dispatch([] {
        for (auto& pool : WebProcessPool::allProcessPools())
            pool->screenPropertiesChanged();
    });
}

void WebProcessPool::registerHighDynamicRangeChangeCallback()
{
    static std::once_flag onceFlag;
    std::call_once(
        onceFlag,
        [] {
        if (!PAL::isMediaToolboxFrameworkAvailable()
            || !PAL::canLoad_MediaToolbox_MTShouldPlayHDRVideo()
            || !PAL::canLoad_MediaToolbox_MT_GetShouldPlayHDRVideoNotificationSingleton())
            return;

        CFNotificationCenterAddObserver(CFNotificationCenterGetLocalCenterSingleton(), nullptr, webProcessPoolHighDynamicRangeDidChangeCallback, PAL::kMTSupportNotification_ShouldPlayHDRVideoChanged, MT_GetShouldPlayHDRVideoNotificationSingleton(), static_cast<CFNotificationSuspensionBehavior>(0));
    });
}

void WebProcessPool::systemWillSleep()
{
    sendToAllProcesses(Messages::WebProcess::SystemWillSleep());
}

void WebProcessPool::systemDidWake()
{
    sendToAllProcesses(Messages::WebProcess::SystemDidWake());
#if PLATFORM(MAC)
    for (auto& networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::NetworkProcess::systemDidWake(), 0);
#endif
}
#endif // PLATFORM(MAC)

#if PLATFORM(IOS) || PLATFORM(VISION)
void WebProcessPool::registerHighDynamicRangeChangeCallback()
{
    static NeverDestroyed<LowPowerModeNotifier> notifier { [](bool) {
        for (auto& pool : WebProcessPool::allProcessPools())
            pool->screenPropertiesChanged();
    } };
}
#endif // PLATFORM(IOS) || PLATFORM(VISION)

#if PLATFORM(IOS_FAMILY)
void WebProcessPool::didRefreshDisplay()
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    bool headroomChanged = false;

    // FIXME: <https://webkit.org/b/324999> Remove use of deprecated UIScreen API.
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    for (UIScreen *screen in [UIScreen screens]) {
    ALLOW_DEPRECATED_DECLARATIONS_END
        float currentEDRHeadroom = [screen currentEDRHeadroom];
        auto addResult = m_currentEDRHeadrooms.add(WebCore::displayID(screen), currentEDRHeadroom);
        if (!addResult.isNewEntry && addResult.iterator->value == currentEDRHeadroom)
            continue;

        addResult.iterator->value = currentEDRHeadroom;
        headroomChanged = true;
    }

    if (headroomChanged)
        screenPropertiesChanged();
#endif
}
#endif

void WebProcessPool::suppressEDR(bool suppressEDR)
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (m_suppressEDR == suppressEDR)
        return;

    m_suppressEDR = suppressEDR;
    screenPropertiesChanged();
#else
    UNUSED_PARAM(m_suppressEDR);
#endif
}

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
ExtensionCapabilityGranter& WebProcessPool::extensionCapabilityGranter() LIFETIME_BOUND
{
    if (!m_extensionCapabilityGranter)
        lazyInitialize(m_extensionCapabilityGranter, ExtensionCapabilityGranter::create().releaseNonNull());
    return *m_extensionCapabilityGranter;
}
#endif

#if PLATFORM(IOS_FAMILY)
HardwareKeyboardState WebProcessPool::cachedHardwareKeyboardState() const
{
    RELEASE_ASSERT(isMainRunLoop());
    return m_hardwareKeyboardState;
}

void WebProcessPool::setCachedHardwareKeyboardState(HardwareKeyboardState hardwareKeyboardState)
{
    RELEASE_ASSERT(isMainRunLoop());
    m_hardwareKeyboardState = hardwareKeyboardState;
}
#endif

#if ENABLE(CONTENT_EXTENSIONS)
void WebProcessPool::platformLoadResourceMonitorRuleList(CompletionHandler<void(RefPtr<WebCompiledContentRuleList>)>&& completionHandler)
{
#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    RELEASE_LOG(ResourceMonitoring, "WebProcessPool::platformLoadResourceMonitorRuleList request to load rule list.");

    ResourceMonitorURLsController::singleton().prepare([weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)](WKContentRuleList *list, bool updated) mutable {
        RefPtr<WebCompiledContentRuleList> ruleList;

        if (RefPtr protectedThis = weakThis.get()) {
            if (list && (updated || !protectedThis->m_resourceMonitorRuleListCache)) {
                RELEASE_LOG(ResourceMonitoring, "WebProcessPool::platformLoadResourceMonitorRuleList rule list is loaded.");
                ruleList = createCompiledContentRuleList(list);
            } else
                RELEASE_LOG_ERROR(ResourceMonitoring, "WebProcessPool::platformLoadResourceMonitorRuleList failed to load rule list.");
        }
        completionHandler(WTF::move(ruleList));
    });
#else
    completionHandler(nullptr);
#endif
}

void WebProcessPool::platformCompileResourceMonitorRuleList(const String& rulesText, CompletionHandler<void(RefPtr<WebCompiledContentRuleList>)>&& completionHandler)
{
    StringView view { rulesText };
    RetainPtr source = view.createNSStringWithoutCopying();

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    auto& controller = ResourceMonitorURLsController::singleton();
    RetainPtr store = controller.contentRuleListStore() ? WebKit::wrapper(*controller.contentRuleListStore()) : [WKContentRuleListStore defaultStore];
#else
    RetainPtr store = [WKContentRuleListStore defaultStore];
#endif

    [store compileContentRuleListForIdentifier:WebKitResourceMonitorURLsForTestingIdentifier encodedContentRuleList:source.get() completionHandler:makeBlockPtr([completionHandler = WTF::move(completionHandler)](WKContentRuleList *list, NSError *error) mutable {
        if (error || !list)
            RELEASE_LOG_ERROR(ResourceLoadStatistics, "Failed to compile test urls");

        completionHandler(createCompiledContentRuleList(list));
    }).get()];
}

SUPPRESS_NODELETE String WebProcessPool::platformResourceMonitorRuleListSourceForTesting()
{
#if ENABLE(HEAVY_AD_UNLOADING)
    return R"json([
        { "action": { "type": "block" }, "trigger": { "url-filter": "googlesyndication.com" } },
        { "action": { "type": "block" }, "trigger": { "url-filter": "\/adserver-network\/" } }
    ])json"_s;
#else
    return emptyString();
#endif
}
#endif

#if PLATFORM(MAC)
template <typename Collection>
static Vector<SandboxExtension::Handle> sandboxExtensionsForFonts(const Collection& fontPathURLs, std::optional<audit_token_t> auditToken)
{
    Vector<SandboxExtension::Handle> handles;
    for (auto& fontPathURL : borrow(fontPathURLs)) {
        std::optional<SandboxExtension::Handle> sandboxExtensionHandle;
        if (auditToken)
            sandboxExtensionHandle = SandboxExtension::createHandleForReadByAuditToken(fontPathURL.fileSystemPath(), *auditToken);
        else
            sandboxExtensionHandle = SandboxExtension::createHandle(fontPathURL.fileSystemPath(), SandboxExtension::Type::ReadOnly);
        if (sandboxExtensionHandle)
            handles.append(WTF::move(*sandboxExtensionHandle));
    }
    return handles;
}

void WebProcessPool::registerUserInstalledFonts(WebProcessProxy& process)
{
    if (m_userInstalledFontURLs) {
        process.send(Messages::WebProcess::RegisterFontMap(*m_userInstalledFontURLs, *m_userInstalledFontFamilyMap,  sandboxExtensionsForFonts(*m_sandboxExtensionURLs, process.auditToken())), 0);
        return;
    }

    HashMap<String, URL> fontURLs;
    HashMap<String, Vector<String>> fontFamilyMap;
    Vector<URL> sandboxExtensionURLs;

    RELEASE_LOG(Process, "WebProcessPool::registerUserInstalledFonts: start registering fonts");
    RetainPtr requestedProperties = [NSSet setWithArray:@[@"NSFontNameAttribute", @"NSFontFamilyAttribute", @"NSCTFontFileURLAttribute", @"NSCTFontUserInstalledAttribute"]];
    RetainPtr fontProperties = adoptCF(XTCopyPropertiesForAllFontsWithOptions(bridge_cast(requestedProperties.get()), kXTScopeGlobal, kXTOptionsDoNotSortResults));
    if (!fontProperties)
        return;
    for (CFIndex i = 0; i < CFArrayGetCount(fontProperties.get()); ++i) {
        RetainPtr fontDictionary = checked_cf_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(fontProperties.get(), i));
        if (!fontDictionary)
            continue;
        RetainPtr cfFontURL = checked_cf_cast<CFURLRef>(CFDictionaryGetValue(fontDictionary.get(), CFSTR("NSCTFontFileURLAttribute")));
        String fontURLString = cfFontURL ? String(CFURLGetString(cfFontURL.get())) : String();
        if (startsWith(fontURLString, "file:///System/Library/Fonts/"_s))
            continue;
        if (startsWith(fontURLString, "file:///System/Library/PrivateFrameworks/"_s))
            continue;
        URL fontURL(cfFontURL.get());
        RetainPtr fontNameAttribute = checked_cf_cast<CFStringRef>(CFDictionaryGetValue(fontDictionary.get(), CFSTR("NSFontNameAttribute")));
        RetainPtr fontFamilyNameAttribute = checked_cf_cast<CFStringRef>(CFDictionaryGetValue(fontDictionary.get(), CFSTR("NSFontFamilyAttribute")));
        String fontName(fontNameAttribute.get());
        String fontFamilyName(fontFamilyNameAttribute.get());
        auto fontNameLowerCase = fontName.convertToASCIILowercase();
        if (fontNameLowerCase.isEmpty())
            continue;
        fontURLs.add(fontNameLowerCase, fontURL);
        auto fontFamilyNameLowerCase = fontFamilyName.convertToASCIILowercase();
        if (fontFamilyNameLowerCase.isEmpty())
            continue;
        auto fontNames = fontFamilyMap.find(fontFamilyNameLowerCase);
        if (fontNames != fontFamilyMap.end())
            fontNames->value.append(fontNameLowerCase);
        else {
            Vector<String> fontNames { fontNameLowerCase };
            fontFamilyMap.add(fontFamilyNameLowerCase, WTF::move(fontNames));
        }
    }
    RELEASE_LOG(Process, "WebProcessPool::registerUserInstalledFonts: done registering fonts");

    RetainPtr assetFontURL7 = adoptNS([[NSURL alloc] initFileURLWithPath:@"/System/Library/AssetsV2/com_apple_MobileAsset_Font7" isDirectory:YES]);
    RetainPtr assetFontURL8 = adoptNS([[NSURL alloc] initFileURLWithPath:@"/System/Library/AssetsV2/com_apple_MobileAsset_Font8" isDirectory:YES]);
    sandboxExtensionURLs.append(URL(assetFontURL7.get()));
    sandboxExtensionURLs.append(URL(assetFontURL8.get()));

    process.send(Messages::WebProcess::RegisterFontMap(fontURLs, fontFamilyMap, sandboxExtensionsForFonts(sandboxExtensionURLs, process.auditToken())), 0);
    m_userInstalledFontURLs = WTF::move(fontURLs);
    m_userInstalledFontFamilyMap = WTF::move(fontFamilyMap);
    m_sandboxExtensionURLs = WTF::move(sandboxExtensionURLs);
}

void WebProcessPool::registerAdditionalFonts(NSArray *fontNames)
{
    if (!fontNames)
        return;

    if (!m_userInstalledFontURLs) {
        m_userInstalledFontURLs = HashMap<String, URL>();
        m_userInstalledFontFamilyMap = HashMap<String, Vector<String>>();
        m_sandboxExtensionURLs = Vector<URL>();
    }

    for (NSString *nsFontName : fontNames) {
        RetainPtr ctFont = adoptCF(CTFontCreateWithName(bridge_cast(nsFontName), 0.0, nullptr));
        RetainPtr downloaded = adoptCF(static_cast<CFBooleanRef>(CTFontCopyAttribute(ctFont.get(), kCTFontDownloadedAttribute)));
        if (downloaded == kCFBooleanFalse)
            return;
        RetainPtr url = adoptCF(static_cast<CFURLRef>(CTFontCopyAttribute(ctFont.get(), kCTFontURLAttribute)));
        URL fontURL(url.get());
        String fontName(nsFontName);
        m_userInstalledFontURLs->add(fontName, fontURL);
        m_sandboxExtensionURLs->append(WTF::move(fontURL));
    }

    for (Ref process : borrow(m_processes)) {
        if (!process->canSendMessage())
            continue;
        process->send(Messages::WebProcess::RegisterFontMap(*m_userInstalledFontURLs, *m_userInstalledFontFamilyMap, sandboxExtensionsForFonts(*m_sandboxExtensionURLs, process->auditToken())), 0);
    }
}
#endif // PLATFORM(MAC)

static URL fontURLFromName(ASCIILiteral fontName)
{
    RetainPtr cfFontName = fontName.createCFString();
    RetainPtr font = adoptCF(CTFontCreateWithName(cfFontName.get(), 0.0, nullptr));
    return URL(adoptCF(static_cast<CFURLRef>(CTFontCopyAttribute(font.get(), kCTFontURLAttribute))).get());
}

static RetainPtr<CTFontDescriptorRef> fontDescription(ASCIILiteral fontName)
{
    RetainPtr nsFontName = fontName.createNSString();
    RetainPtr attributes = @{ bridge_cast(kCTFontFamilyNameAttribute): nsFontName.get(), bridge_cast(kCTFontRegistrationScopeAttribute): @(kCTFontPriorityComputer) };
    return adoptCF(CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attributes.get()));
}

void WebProcessPool::registerAssetFonts(WebProcessProxy& process)
{
    if (m_assetFontURLs) {
        process.send(Messages::WebProcess::RegisterAdditionalFonts(AdditionalFonts::additionalFonts({ *m_assetFontURLs }, process.auditToken())), 0);
        return;
    }

    Vector<ASCIILiteral> assetFonts = { "Canela Text"_s, "Proxima Nova"_s, "Publico Text"_s };

    RetainPtr<NSMutableArray> descriptions = [NSMutableArray array];
    for (auto& fontName : borrow(assetFonts))
        [descriptions addObject:(__bridge id)fontDescription(fontName).get()];

    auto blockPtr = makeBlockPtr([assetFonts = WTF::move(assetFonts), weakProcess = WeakPtr { process }, weakThis = WeakPtr { *this }](CTFontDescriptorMatchingState state, CFDictionaryRef progressParameter) mutable {
        if (state != kCTFontDescriptorMatchingDidFinish)
            return true;
        RELEASE_LOG(Process, "Font matching finished, progress parameter = %@", (__bridge id)progressParameter);
        RunLoop::mainSingleton().dispatch([assetFonts = WTF::move(assetFonts), weakProcess = WTF::move(weakProcess), weakThis = WTF::move(weakThis)] {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            if (!protectedThis->m_assetFontURLs) {
                protectedThis->m_assetFontURLs = Vector<URL> { };
                for (auto& fontName : borrow(assetFonts)) {
                    URL fontURL = fontURLFromName(fontName);
                    RELEASE_LOG(Process, "Registering font name %s with url %s", fontName, fontURL);
                    protectedThis->m_assetFontURLs->append(WTF::move(fontURL));
                }
            }
            if (RefPtr process = weakProcess)
                process->send(Messages::WebProcess::RegisterAdditionalFonts(AdditionalFonts::additionalFonts({ *protectedThis->m_assetFontURLs }, process->auditToken())), 0);
        });
        return true;
    });

    dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), [descriptions = RetainPtr<NSArray>(descriptions), blockPtr] {
        CTFontDescriptorMatchFontDescriptorsWithProgressHandler((__bridge CFArrayRef)descriptions.get(), nullptr, blockPtr.get());
    });
}

} // namespace WebKit
