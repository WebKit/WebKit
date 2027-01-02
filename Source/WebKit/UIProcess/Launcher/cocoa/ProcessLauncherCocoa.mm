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
#import "ProcessLauncher.h"

#import "AuxiliaryProcess.h"
#import "Logging.h"
#import "MachPort.h"
#import "WebPreferencesDefaultValues.h"
#import "WebProcessPool.h"
#import "XPCUtilities.h"
#import <crt_externs.h>
#import <mach-o/dyld.h>
#import <mach/mach_error.h>
#import <mach/mach_init.h>
#import <mach/mach_traps.h>
#import <mach/machine.h>
#import <pal/spi/cocoa/ServersSPI.h>
#import <spawn.h>
#import <sys/param.h>
#import <sys/stat.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/FileSystem.h>
#import <wtf/MachSendRight.h>
#import <wtf/RunLoop.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/SoftLinking.h>
#import <wtf/Threading.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/darwin/XPCExtras.h>
#import <wtf/spi/cf/CFBundleSPI.h>
#import <wtf/text/CString.h>
#import <wtf/text/WTFString.h>

#if PLATFORM(MAC)
#import "CodeSigning.h"
#endif

#if USE(EXTENSIONKIT)
#import "AssertionCapability.h"
#import "ExtensionKitSPI.h"
#import <BrowserEngineKit/BENetworkingProcess.h>
#import <BrowserEngineKit/BERenderingProcess.h>
#import <BrowserEngineKit/BEWebContentProcess.h>
#endif // USE(EXTENSIONKIT)

namespace WebKit {

#if USE(EXTENSIONKIT)
static std::pair<ASCIILiteral, RetainPtr<NSString>> serviceNameAndIdentifier(ProcessLauncher::ProcessType processType, ProcessLauncher::Client* client, bool isRetryingLaunch)
{
    bool hasExtensionsInAppBundle = ProcessLauncher::hasExtensionsInAppBundle();
    switch (processType) {
    case ProcessLauncher::ProcessType::Web: {
        bool useCaptivePortal = client && client->shouldEnableLockdownMode();
        bool useEnhancedSecurity = client && client->shouldEnableEnhancedSecurity();
        if (!hasExtensionsInAppBundle) {
            if (!useCaptivePortal && !useEnhancedSecurity)
#if PLATFORM(MAC)
                return { "com.apple.WebKit.WebContent"_s, @"com.apple.WebKit.WebContent.Extension" };
#else
                return { "com.apple.WebKit.WebContent"_s, @"com.apple.WebKit.WebContent" };
#endif

            if (useCaptivePortal)
#if PLATFORM(MAC)
                return { "com.apple.WebKit.WebContent"_s, @"com.apple.WebKit.WebContent.CaptivePortal.Extension" };
#else
                return { "com.apple.WebKit.WebContent"_s, @"com.apple.WebKit.WebContent.CaptivePortal" };
#endif

#if PLATFORM(MAC)
            return { "com.apple.WebKit.WebContent"_s, @"com.apple.WebKit.WebContent.EnhancedSecurity.Extension" };
#else
            return { "com.apple.WebKit.WebContent"_s, @"com.apple.WebKit.WebContent.EnhancedSecurity" };
#endif
        }
        NSString *webContentAppex = nil;

        if (useCaptivePortal)
            webContentAppex = @"WebContentCaptivePortalExtension";
        else if (useEnhancedSecurity)
            webContentAppex = @"WebContentEnhancedSecurityExtension";
        else
            webContentAppex = @"WebContentExtension";

        return { "com.apple.WebKit.WebContent"_s, [NSString stringWithFormat:@"%@.%@", [[NSBundle mainBundle] bundleIdentifier], webContentAppex] };
    }
    case ProcessLauncher::ProcessType::Network:
        if (!hasExtensionsInAppBundle)
#if PLATFORM(MAC)
            return { "com.apple.WebKit.Networking"_s, @"com.apple.WebKit.Networking.Extension" };
#else
            return { "com.apple.WebKit.Networking"_s, @"com.apple.WebKit.Networking" };
#endif
        return { "com.apple.WebKit.Networking"_s, [NSString stringWithFormat:@"%@.NetworkingExtension", [[NSBundle mainBundle] bundleIdentifier]] };
#if ENABLE(GPU_PROCESS)
    case ProcessLauncher::ProcessType::GPU:
        if (!hasExtensionsInAppBundle)
#if PLATFORM(MAC)
            return { "com.apple.WebKit.GPU"_s, @"com.apple.WebKit.GPU.Extension" };
#else
            return { "com.apple.WebKit.GPU"_s, @"com.apple.WebKit.GPU" };
#endif
        return { "com.apple.WebKit.GPU"_s, [NSString stringWithFormat:@"%@.GPUExtension", [[NSBundle mainBundle] bundleIdentifier]] };
#endif
    }
}

bool ProcessLauncher::hasExtensionsInAppBundle()
{
#if PLATFORM(IOS)
    static bool hasExtensions = [[NSBundle mainBundle] pathForResource:@"WebContentExtension" ofType:@"appex" inDirectory:@"Extensions"]
            && [[NSBundle mainBundle] pathForResource:@"NetworkingExtension" ofType:@"appex" inDirectory:@"Extensions"]
            && [[NSBundle mainBundle] pathForResource:@"GPUExtension" ofType:@"appex" inDirectory:@"Extensions"];
    return hasExtensions;
#else
    return false;
#endif
}

static void launchWithExtensionKit(ProcessLauncher& processLauncher, ProcessLauncher::ProcessType processType, ProcessLauncher::Client* client, WTF::Function<void(ThreadSafeWeakPtr<ProcessLauncher> weakProcessLauncher, ExtensionProcess&& process, ASCIILiteral name, NSError *error)>&& handler)
{
    auto [name, identifier] = serviceNameAndIdentifier(processType, client, processLauncher.isRetryingLaunch());

    switch (processType) {
    case ProcessLauncher::ProcessType::Web: {
        auto block = makeBlockPtr([handler = WTF::move(handler), weakProcessLauncher = ThreadSafeWeakPtr { processLauncher }, name = name](BEWebContentProcess *_Nullable process, NSError *_Nullable error) mutable {
            handler(WTF::move(weakProcessLauncher), process, name, error);
        });
        [BEWebContentProcess webContentProcessWithBundleID:identifier.get() interruptionHandler:^{ } completion:block.get()];
        break;
    }
    case ProcessLauncher::ProcessType::Network: {
        auto block = makeBlockPtr([handler = WTF::move(handler), weakProcessLauncher = ThreadSafeWeakPtr { processLauncher }, name = name](BENetworkingProcess *_Nullable process, NSError *_Nullable error) mutable {
            handler(WTF::move(weakProcessLauncher), process, name, error);
        });
        [BENetworkingProcess networkProcessWithBundleID:identifier.get() interruptionHandler:^{ } completion:block.get()];
        break;
    }
    case ProcessLauncher::ProcessType::GPU: {
        auto block = makeBlockPtr([handler = WTF::move(handler), weakProcessLauncher = ThreadSafeWeakPtr { processLauncher }, name = name](BERenderingProcess *_Nullable process, NSError *_Nullable error) mutable {
            handler(WTF::move(weakProcessLauncher), process, name, error);
        });
        [BERenderingProcess renderingProcessWithBundleID:identifier.get() interruptionHandler:^{ } completion:block.get()];
        break;
    }
    }
}

#if PLATFORM(MAC)
static bool shouldLaunchWithExtensionKit()
{
    static bool shouldLaunch = [] {
        if (!AuxiliaryProcess::isSystemWebKit())
            return false;

        return !!NSClassFromString(@"BEWebContentProcess");
    }();
    return shouldLaunch;
}
#endif
#endif // USE(EXTENSIONKIT)

#if !USE(EXTENSIONKIT) || !PLATFORM(IOS)
static ASCIILiteral webContentServiceName(const ProcessLauncher::LaunchOptions& launchOptions, ProcessLauncher::Client* client)
{
    bool useCaptivePortal = client && client->shouldEnableLockdownMode();
    bool useEnhancedSecurity = client && client->shouldEnableEnhancedSecurity();

    if (useCaptivePortal)
        return "com.apple.WebKit.WebContent.CaptivePortal"_s;

    if (useEnhancedSecurity)
        return "com.apple.WebKit.WebContent.EnhancedSecurity"_s;

    return launchOptions.nonValidInjectedCodeAllowed ? "com.apple.WebKit.WebContent.Development"_s : "com.apple.WebKit.WebContent"_s;
}

static ASCIILiteral serviceName(const ProcessLauncher::LaunchOptions& launchOptions, ProcessLauncher::Client* client)
{
    switch (launchOptions.processType) {
    case ProcessLauncher::ProcessType::Web:
        return webContentServiceName(launchOptions, client);
    case ProcessLauncher::ProcessType::Network:
        return "com.apple.WebKit.Networking"_s;
#if ENABLE(GPU_PROCESS)
    case ProcessLauncher::ProcessType::GPU:
        return "com.apple.WebKit.GPU"_s;
#endif
#if ENABLE(MODEL_PROCESS)
    case ProcessLauncher::ProcessType::Model:
        return "com.apple.WebKit.Model"_s;
#endif
    }
}
#endif // !USE(EXTENSIONKIT) || !PLATFORM(IOS)

#if USE(EXTENSIONKIT)
Ref<LaunchGrant> LaunchGrant::create(ExtensionProcess& process)
{
    return adoptRef(*new LaunchGrant(process));
}

LaunchGrant::LaunchGrant(ExtensionProcess& process)
{
    AssertionCapability capability(String { emptyString() }, "com.apple.webkit"_s, "Foreground"_s);
    auto grant = process.grantCapability(capability.platformCapability());
    m_grant.setPlatformGrant(WTF::move(grant));
}

LaunchGrant::~LaunchGrant()
{
    m_grant.invalidate();
}
#endif

void ProcessLauncher::platformDestroy()
{
#if USE(EXTENSIONKIT)
    if (m_process)
        m_process->invalidate();
#endif
}

void ProcessLauncher::launchProcess()
{
    ASSERT(!m_xpcConnection);

#if USE(EXTENSIONKIT)
    auto handler = [](ThreadSafeWeakPtr<ProcessLauncher> weakProcessLauncher, ExtensionProcess&& process, ASCIILiteral name, NSError *error)
    {
        if (error) {
            RELEASE_LOG_FAULT(Process, "Error launching process, description '%s', reason '%s'", UTF8CString { error.localizedDescription }, UTF8CString { error.localizedFailureReason ?: @"" });
#if PLATFORM(IOS)
            // Fallback to legacy extension identifiers
            // FIXME: this fallback is temporary and should be removed when possible. See rdar://120793705.
            callOnMainRunLoop([weakProcessLauncher = weakProcessLauncher] {
                auto launcher = weakProcessLauncher.get();
                if (!launcher || launcher->isRetryingLaunch())
                    return;
                launcher->setIsRetryingLaunch();
                launcher->launchProcess();
            });
#else
            // Fallback to XPC service launch
            callOnMainRunLoop([weakProcessLauncher = weakProcessLauncher] {
                auto launcher = weakProcessLauncher.get();
                if (!launcher)
                    return;
                auto name = serviceName(launcher->m_launchOptions, launcher->m_client);
                launcher->m_xpcConnection = adoptOSObject(xpc_connection_create(name, nullptr));
                launcher->finishLaunchingProcess(name);
            });
#endif
            process.invalidate();
            return;
        }

        Ref launchGrant = LaunchGrant::create(process);

        callOnMainRunLoop([weakProcessLauncher, name, process = WTF::move(process), launchGrant = WTF::move(launchGrant)] () mutable {
            RefPtr launcher = weakProcessLauncher.get();
            // If m_client is null, the Process launcher has been invalidated, and we should not proceed with the launch.
            if (!launcher || !launcher->m_client) {
                process.invalidate();
                return;
            }

            auto xpcConnection = process.makeLibXPCConnection();

            if (!xpcConnection) {
                RELEASE_LOG_ERROR(Process, "Failed to make libxpc connection for process");
                process.invalidate();
                launcher->didFinishLaunchingProcess(0, { });
                return;
            }

            launcher->m_xpcConnection = WTF::move(xpcConnection);
            launcher->m_process = WTF::move(process);
            launcher->m_launchGrant = WTF::move(launchGrant);
            launcher->finishLaunchingProcess(name);
        });
    };

#if PLATFORM(MAC)
    if (!shouldLaunchWithExtensionKit()) {
        auto name = serviceName(m_launchOptions, protect(m_client));
        SUPPRESS_RETAINPTR_CTOR_ADOPT m_xpcConnection = adoptOSObject(xpc_connection_create(name, nullptr));
        finishLaunchingProcess(name);
        return;
    }
#endif
    launchWithExtensionKit(*this, m_launchOptions.processType, m_client.get(), WTF::move(handler));
#else
    auto name = serviceName(m_launchOptions, protect(m_client));
    SUPPRESS_RETAINPTR_CTOR_ADOPT m_xpcConnection = adoptOSObject(xpc_connection_create(name, nullptr));
    finishLaunchingProcess(name);
#endif
}

void ProcessLauncher::finishLaunchingProcess(ASCIILiteral name, int retriesRemaining)
{
    tryFinishLaunchingProcess(name, [weakThis = ThreadSafeWeakPtr { *this }, name, retriesRemaining]() mutable {
        RefPtr processLauncher = weakThis;
        if (!processLauncher)
            return;
        // FIXME(rdar://173715411): optional workaround for intermittent launch failures
        // if binaries are huge (for example if code coverage has been enabled)
#if ENABLE(RETRY_LAUNCHES) && (!USE(EXTENSIONKIT) || !PLATFORM(IOS))
        if (retriesRemaining > 0 && processLauncher->isLaunchedAsXPCService()) {
            LOG_ERROR("Retrying launch of %s (%d retries remaining)", name, retriesRemaining - 1);
            // Each new launch requires a new XPC connection. tryFinishLaunchingProcess destroyed
            // the previous one.
            processLauncher->m_xpcConnection = adoptOSObject(xpc_connection_create(name, nullptr));
            processLauncher->finishLaunchingProcess(name, retriesRemaining - 1);
            return;
        }
#else
        UNUSED_PARAM(retriesRemaining);
        UNUSED_PARAM(name);
#endif
        processLauncher->didFinishLaunchingProcess(0, IPC::Connection::Identifier());
    });
}

void ProcessLauncher::tryFinishLaunchingProcess(ASCIILiteral name, Function<void()>&& onFailure)
{
#if !USE(EXTENSIONKIT) || !PLATFORM(IOS)
    if (isLaunchedAsXPCService()) {
        uuid_t uuid;
        uuid_generate(uuid);

        xpc_connection_set_oneshot_instance(m_xpcConnection.get(), uuid);

        // Inherit UI process localization. It can be different from child process default localization:
        // 1. When the application and system frameworks simply have different localized resources available, we should match the application.
        // 1.1. An important case is WebKitTestRunner, where we should use English localizations for all system frameworks.
        // 2. When AppleLanguages is passed as command line argument for UI process, or set in its preferences, we should respect it in child processes.
        SUPPRESS_RETAINPTR_CTOR_ADOPT OSObjectPtr initializationMessage = adoptOSObject(xpc_dictionary_create(nullptr, nullptr, 0));
        _CFBundleSetupXPCBootstrap(initializationMessage.get());
        xpc_connection_set_bootstrap(m_xpcConnection.get(), initializationMessage.get());
    }
#endif

    // Create the listening port.
    mach_port_t listeningPort = MACH_PORT_NULL;
    auto kr = IPC::allocateImmovableConnectionPort(&listeningPort);
    if (kr != KERN_SUCCESS) {
        RELEASE_LOG_ERROR(IPC, "Could not allocate mach port, error: %{private}s (%x)", mach_error_string(kr), kr);
        CRASH();
    }

    // Insert a send right so we can send to it.
    mach_port_insert_right(mach_task_self(), listeningPort, listeningPort, MACH_MSG_TYPE_MAKE_SEND);

    mach_port_t previousNotificationPort = MACH_PORT_NULL;
    auto mc = mach_port_request_notification(mach_task_self(), listeningPort, MACH_NOTIFY_NO_SENDERS, 0, listeningPort, MACH_MSG_TYPE_MAKE_SEND_ONCE, &previousNotificationPort);
    ASSERT(!previousNotificationPort);
    ASSERT(mc == KERN_SUCCESS);
    if (mc != KERN_SUCCESS) {
        // If mach_port_request_notification fails, 'previousNotificationPort' will be uninitialized.
        LOG_ERROR("mach_port_request_notification failed: (%x) %s", mc, mach_error_string(mc));
    }

    RefPtr<StringImpl> clientIdentifier;
#if PLATFORM(MAC)
    clientIdentifier = codeSigningIdentifierForCurrentProcess();
#endif
    if (!clientIdentifier)
        clientIdentifier = StringImpl::create([[NSBundle mainBundle] bundleIdentifier]);

    // FIXME: Switch to xpc_connection_set_bootstrap once it's available everywhere we need.
    SUPPRESS_RETAINPTR_CTOR_ADOPT OSObjectPtr bootstrapMessage = adoptOSObject(xpc_dictionary_create(nullptr, nullptr, 0));

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    xpc_dictionary_set_string(bootstrapMessage.get(), "WebKitBundleVersion", WEBKIT_BUNDLE_VERSION);
#endif

    {
        Borrow initializationData { m_launchOptions.extraInitializationData };
        auto languagesIterator = initializationData->find<HashTranslatorASCIILiteral>("OverrideLanguages"_s);
        if (languagesIterator != initializationData->end()) {
            LOG_WITH_STREAM(Language, stream << "Process Launcher is copying OverrideLanguages into initialization message: " << languagesIterator->value);
            SUPPRESS_RETAINPTR_CTOR_ADOPT OSObjectPtr languages = adoptOSObject(xpc_array_create(nullptr, 0));
            for (auto language : StringView(languagesIterator->value).split(','))
                xpcArraySetString(languages.get(), XPC_ARRAY_APPEND, makeUTF8CString(language));
            xpc_dictionary_set_value(bootstrapMessage.get(), "OverrideLanguages", languages.get());
        }
    }

#if PLATFORM(IOS_FAMILY)
    bool isWebContentOrGPUExtension = false;
#if USE(EXTENSIONKIT)
    isWebContentOrGPUExtension = (m_launchOptions.processType == ProcessLauncher::ProcessType::Web) || (m_launchOptions.processType == ProcessLauncher::ProcessType::GPU);
#endif
    if (!isWebContentOrGPUExtension) {
        // Clients that set these environment variables explicitly do not have the values automatically forwarded by libxpc.
        SUPPRESS_RETAINPTR_CTOR_ADOPT OSObjectPtr containerEnvironmentVariables = adoptOSObject(xpc_dictionary_create(nullptr, nullptr, 0));
        if (const char* environmentHOME = getenv("HOME"))
            xpc_dictionary_set_string(containerEnvironmentVariables.get(), "HOME", environmentHOME);
        if (const char* environmentCFFIXED_USER_HOME = getenv("CFFIXED_USER_HOME"))
            xpc_dictionary_set_string(containerEnvironmentVariables.get(), "CFFIXED_USER_HOME", environmentCFFIXED_USER_HOME);
        if (const char* environmentTMPDIR = getenv("TMPDIR"))
            xpc_dictionary_set_string(containerEnvironmentVariables.get(), "TMPDIR", environmentTMPDIR);
        xpc_dictionary_set_value(bootstrapMessage.get(), "ContainerEnvironmentVariables", containerEnvironmentVariables.get());
    }
#endif

    CheckedPtr client = m_client;
    if (client) {
        if (client->shouldConfigureJSCForTesting())
            xpc_dictionary_set_bool(bootstrapMessage.get(), "configure-jsc-for-testing", true);
        if (!client->isJITEnabled())
            xpc_dictionary_set_bool(bootstrapMessage.get(), "disable-jit", true);
    }

    xpc_dictionary_set_string(bootstrapMessage.get(), "message-name", "bootstrap");

    xpc_dictionary_set_mach_send(bootstrapMessage.get(), "server-port", listeningPort);

    auto clientIdentifierUTF8 = makeUTF8CString(clientIdentifier);
    xpcDictionarySetString(bootstrapMessage.get(), "client-identifier"_s, !isEmpty(clientIdentifier) ? UTF8CStringView { clientIdentifierUTF8 } : UTF8CStringView::unsafeFromUTF8(*_NSGetProgname()));
    xpcDictionarySetString(bootstrapMessage.get(), "client-bundle-identifier"_s, makeUTF8CString(applicationBundleIdentifierForProcessLaunch()));
    xpcDictionarySetString(bootstrapMessage.get(), "process-identifier"_s, makeUTF8CString(String::number(m_launchOptions.processIdentifier.toUInt64())));
    RetainPtr processName = [&]() -> RetainPtr<NSString> {
#if PLATFORM(MAC)
        if (RetainPtr<NSString> name = NSRunningApplication.currentApplication.localizedName; name.get().length)
            return name;
#endif
        return NSProcessInfo.processInfo.processName;
    }();
    xpc_dictionary_set_string(bootstrapMessage.get(), "ui-process-name", [processName UTF8String]);
    xpc_dictionary_set_string(bootstrapMessage.get(), "service-name", name);

    bool shouldForwardLogsToUIProcess = false;
    switch (m_launchOptions.processType) {
    case ProcessLauncher::ProcessType::Web:
#if ENABLE(MODEL_PROCESS)
    case ProcessLauncher::ProcessType::Model:
#endif
        shouldForwardLogsToUIProcess = true;
        break;
    default:
        break;
    }
    if (shouldForwardLogsToUIProcess) {
#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
        bool disableLogging = true;
#else
        bool disableLogging = false;
#endif
        xpc_dictionary_set_bool(bootstrapMessage.get(), "disable-logging", disableLogging);
    }

    if (!AuxiliaryProcess::isSystemWebKit()) {
        xpc_dictionary_set_fd(bootstrapMessage.get(), "stdout", STDOUT_FILENO);
        xpc_dictionary_set_fd(bootstrapMessage.get(), "stderr", STDERR_FILENO);
    }
    
    auto sdkBehaviors = sdkAlignedBehaviors();
    auto sdkBehaviorBytes = sdkBehaviors.storageBytes();
    xpc_dictionary_set_data(bootstrapMessage.get(), "client-sdk-aligned-behaviors", sdkBehaviorBytes.data(), sdkBehaviorBytes.size());

    SUPPRESS_RETAINPTR_CTOR_ADOPT OSObjectPtr extraInitializationData = adoptOSObject(xpc_dictionary_create(nullptr, nullptr, 0));

    for (const auto& keyValuePair : borrow(m_launchOptions.extraInitializationData))
        xpcDictionarySetString(extraInitializationData.get(), makeUTF8CString(keyValuePair.key), makeUTF8CString(keyValuePair.value));

    xpc_dictionary_set_value(bootstrapMessage.get(), "extra-initialization-data", extraInitializationData.get());

    Function<void(xpc_object_t)> errorHandlerImpl = [weakProcessLauncher = ThreadSafeWeakPtr { *this }, listeningPort, name, onFailure = WTF::move(onFailure)] (xpc_object_t event) mutable {
        ASSERT(!event || xpc_get_type(event) == XPC_TYPE_ERROR);

        auto processLauncher = weakProcessLauncher.get();
        if (!processLauncher)
            return;

        if (!processLauncher->isLaunching())
            return;

#if ERROR_DISABLED
        UNUSED_PARAM(name);
#endif

        if (event)
            LOG_ERROR("Error while launching %s: %s", name, xpcDictionaryGetString(event, xpcErrorDescriptionKey));
        else
            LOG_ERROR("Error while launching %s: No xpc_object_t event available.", name);

#if ASSERT_ENABLED
        mach_port_urefs_t sendRightCount = 0;
        mach_port_get_refs(mach_task_self(), listeningPort, MACH_PORT_RIGHT_SEND, &sendRightCount);
        ASSERT(sendRightCount >= 1);
#endif

        // We failed to launch. Release the send right.
        deallocateSendRightSafely(listeningPort);

        // And the receive right.
        mach_port_mod_refs(mach_task_self(), listeningPort, MACH_PORT_RIGHT_RECEIVE, -1);

        if (processLauncher->m_xpcConnection)
            xpc_connection_cancel(processLauncher->m_xpcConnection.get());
        processLauncher->m_xpcConnection = nullptr;

        onFailure();
    };

    Function<void(xpc_object_t)> eventHandler = [errorHandlerImpl = WTF::move(errorHandlerImpl), xpcEventHandler = client->xpcEventHandler()] (xpc_object_t event) mutable {

        if (!event || xpc_get_type(event) == XPC_TYPE_ERROR) {
            RunLoop::mainSingleton().dispatch([errorHandlerImpl = std::exchange(errorHandlerImpl, nullptr), event = OSObjectPtr<xpc_object_t> { event }] {
                if (errorHandlerImpl)
                    errorHandlerImpl(event.get());
                else if (event.get() != XPC_ERROR_CONNECTION_INVALID)
                    LOG_ERROR("Multiple errors while launching: %@", event.get());
            });
            return;
        }

        if (xpcEventHandler) {
            RunLoop::mainSingleton().dispatch([xpcEventHandler = xpcEventHandler, event = OSObjectPtr<xpc_object_t> { event }] {
                xpcEventHandler->handleXPCEvent(event.get());
            });
        }
    };

    auto eventHandlerBlock = makeBlockPtr(WTF::move(eventHandler));
    xpc_connection_set_event_handler(m_xpcConnection.get(), eventHandlerBlock.get());

    xpc_connection_resume(m_xpcConnection.get());

    if (m_launchOptions.shouldMakeProcessLaunchFailForTesting) [[unlikely]] {
        eventHandlerBlock(nullptr);
        return;
    }

    ref();
    xpc_connection_send_message_with_reply(m_xpcConnection.get(), bootstrapMessage.get(), mainDispatchQueueSingleton(), ^(xpc_object_t reply) {
        // Errors are handled in the event handler.
        // It is possible for this block to be called after the error event handler, in which case we're no longer
        // launching and we already took care of cleaning things up.
        if (isLaunching() && xpc_get_type(reply) != XPC_TYPE_ERROR) {
            ASSERT(xpc_get_type(reply) == XPC_TYPE_DICTIONARY);
            ASSERT(xpcDictionaryGetString(reply, "message-name"_s) == "process-finished-launching"_s);

#if ASSERT_ENABLED
            mach_port_urefs_t sendRightCount = 0;
            mach_port_get_refs(mach_task_self(), listeningPort, MACH_PORT_RIGHT_SEND, &sendRightCount);
            ASSERT(sendRightCount >= 1);
#endif

            deallocateSendRightSafely(listeningPort);

            if (!m_xpcConnection) {
                // The process was terminated.
                didFinishLaunchingProcess(0, IPC::Connection::Identifier());
                return;
            }

            // The process has finished launching, grab the pid from the connection.
            pid_t processIdentifier = xpc_connection_get_pid(m_xpcConnection.get());

            didFinishLaunchingProcess(processIdentifier, IPC::Connection::Identifier(listeningPort, m_xpcConnection));
            m_xpcConnection = nullptr;
        }

        deref();
    });
}

void ProcessLauncher::terminateProcess([[maybe_unused]] const String& reason)
{
#if USE(EXTENSIONKIT)
    if (m_process) {
        if (reason.isEmpty())
            m_process->invalidate();
        else
            m_process->invalidate(reason);
    }
#endif

    terminateXPCConnection();

    m_processID = 0;
}

void ProcessLauncher::platformInvalidate()
{
#if USE(EXTENSIONKIT)
    releaseLaunchGrant();
    if (m_process)
        m_process->invalidate();
#endif

    terminateXPCConnection();
}

void ProcessLauncher::terminateXPCConnection()
{
    if (!m_xpcConnection)
        return;

    xpc_connection_cancel(m_xpcConnection.get());
#if !USE(EXTENSIONKIT_PROCESS_TERMINATION)
    if (isLaunchedAsXPCService())
        terminateWithReason(m_xpcConnection.get(), WebKitReasonCode::Invalidation, "ProcessLauncher::platformInvalidate");
#endif
    m_xpcConnection = nullptr;
}

} // namespace WebKit
