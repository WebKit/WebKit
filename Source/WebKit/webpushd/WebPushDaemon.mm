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
#if ENABLE(WEB_PUSH_NOTIFICATIONS)

#import "WebPushDaemon.h"

#import "BaseBoardSPI.h"
#import "DaemonDecoder.h"
#import "DaemonEncoder.h"
#import "DaemonUtilities.h"
#import "FrontBoardServicesSPI.h"
#import "HandleMessage.h"
#import "LaunchServicesSPI.h"
#import "MessageNames.h"
#import "UserNotificationsSPI.h"
#import "_WKMockUserNotificationCenter.h"
#import "_WKWebPushActionInternal.h"

#import <WebCore/ExceptionOr.h>
#import <WebCore/LocalizedStrings.h>
#import <WebCore/NotificationData.h>
#import <WebCore/NotificationPayload.h>
#import <WebCore/SecurityOrigin.h>
#import <WebCore/SecurityOriginData.h>
#import <notify.h>
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/cocoa/LaunchServicesSPI.h>
#import <span>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/CompletionHandler.h>
#import <wtf/FileSystem.h>
#import <wtf/HexNumber.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RunLoop.h>
#import <wtf/URL.h>
#import <wtf/WorkQueue.h>
#import <wtf/cocoa/NSURLExtras.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/darwin/XPCExtras.h>
#import <wtf/text/MakeString.h>

#if HAVE(MOBILE_KEY_BAG)
#import <pal/spi/ios/MobileKeyBagSPI.h>
#endif

#if PLATFORM(IOS) || PLATFORM(VISION)
#import "UIKitSPI.h"
#import <UIKit/UIApplication.h>
#endif

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebPushDaemonAdditions.mm>)
#import <WebKitAdditions/WebPushDaemonAdditions.mm>
#endif

#if !defined(GET_ALLOWED_BUNDLE_IDENTIFIER_ADDITIONS)
#define GET_ALLOWED_BUNDLE_IDENTIFIER_ADDITIONS
#endif

#if !defined(GET_ALLOWED_BUNDLE_IDENTIFIER_ADDITIONS_1)
#define GET_ALLOWED_BUNDLE_IDENTIFIER_ADDITIONS_1
#endif

#if PLATFORM(IOS)

// FIXME: This is only here temporarily for staging purposes.
static UNUSED_FUNCTION Vector<String> getAllowedBundleIdentifiers()
{
    Vector<String> result = { "com.apple.SafariViewService"_s };
    GET_ALLOWED_BUNDLE_IDENTIFIER_ADDITIONS;
    return result;
}

static String getAllowedBundleIdentifier()
{
    String result = "com.apple.SafariViewService"_s;
    GET_ALLOWED_BUNDLE_IDENTIFIER_ADDITIONS_1;
    return result;
}

#endif

#define WEBPUSHDAEMON_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%{public}s [connection=%p, app=%{public}s]: " fmt, __func__, &connection, makeUTF8CString(connection.debugDescription()), ##__VA_ARGS__)
#define WEBPUSHDAEMON_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%{public}s [connection=%p, app=%{public}s]: " fmt, __func__, &connection, makeUTF8CString(connection.debugDescription()), ##__VA_ARGS__)

using namespace WebKit::WebPushD;
using WebCore::PushSubscriptionSetIdentifier;
using WebCore::SecurityOriginData;

#if PLATFORM(MAC) && HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

ALLOW_DEPRECATED_DECLARATIONS_BEGIN

@interface _WKWebPushDaemonWebCenterClickRelay : NSObject <NSUserNotificationCenterDelegate>
- (void)observeCenter:(NSUserNotificationCenter *)center withIdentifier:(NSString *)centerIdentifier;
@end

@implementation _WKWebPushDaemonWebCenterClickRelay {
    RetainPtr<NSMutableDictionary<NSString *, NSUserNotificationCenter *>> _centers;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    _centers = adoptNS([[NSMutableDictionary alloc] init]);
    return self;
}

- (void)observeCenter:(NSUserNotificationCenter *)center withIdentifier:(NSString *)centerIdentifier
{
    if ([_centers objectForKey:centerIdentifier])
        return;

    center.delegate = self;
    [_centers setObject:center forKey:centerIdentifier];
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (void)userNotificationCenter:(NSUserNotificationCenter *)center didActivateNotification:(NSUserNotification *)notification
{
    // For now, only accept clicks on the notification body as we currently post without activation buttons.
    if (notification.activationType != NSUserNotificationActivationTypeContentsClicked)
        return;

    String centerIdentifier = retainPtr([[_centers allKeysForObject:center] firstObject]).get();
    ensureOnMainRunLoop([center = retainPtr(center), centerIdentifier = WTF::move(centerIdentifier).isolatedCopy(), notification = retainPtr(notification)] {
        ::WebPushD::WebPushDaemon::singleton().handleWebCenterNotificationActivation(center.get(), centerIdentifier, notification.get());
    });
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END
@end
ALLOW_DEPRECATED_DECLARATIONS_END

#endif // PLATFORM(MAC) && HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

namespace WebPushD {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebPushDaemon);

static unsigned s_protocolVersion = protocolVersionValue;

static constexpr Seconds s_incomingPushTransactionTimeout { 10_s };

#if HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

NODELETE static bool platformShouldPlaySound(const WebCore::NotificationData& data)
{
#if PLATFORM(IOS)
    return data.silent == std::nullopt || !(*data.silent);
#elif PLATFORM(MAC)
    return data.silent != std::nullopt && !(*data.silent);
#else
    return false;
#endif
}

static RetainPtr<NSString> platformDefaultActionBundleIdentifier(const WebCore::PushSubscriptionSetIdentifier& identifier)
{
#if PLATFORM(IOS)
    if (identifier.bundleIdentifier == "com.apple.SafariViewService"_s)
        return @"com.apple.webapp";
    return identifier.bundleIdentifier.createNSString();
#else
    // FIXME: Calculate appropriate value on macOS
    return nil;
#endif
}

static RetainPtr<NSString> platformNotificationCenterBundleIdentifier(const String& pushPartition)
{
    return adoptNS([[NSString alloc] initWithFormat:@"com.apple.WebKit.PushBundle.%@", pushPartition.createNSString().get()]);
}

#if PLATFORM(MAC)

static String webCenterDisplayHost(const SecurityOriginData& origin)
{
    if (origin.protocol() != "https"_s && origin.protocol() != "http"_s)
        return { };

    return WTF::decodeHostName(origin.host().createNSString().get());
}

// Bundler identifiers are in the format web.<bundle identifier>@<host>
// Hosts can't contain '@', so rejecting it in bundle identifiers keeps identifiers unique.
// Identifiers are also used as file names, so we also reject '/' and '\'.
// Safari is special cased for backwards compatibility.

static String webCenterIdentifier(const String& hostAppBundleIdentifier, const SecurityOriginData& origin)
{
    auto host = webCenterDisplayHost(origin);
    if (host.isEmpty())
        return { };

    if (hostAppBundleIdentifier == "com.apple.Safari"_s)
        return makeString("web."_s, host);

    if (hostAppBundleIdentifier.isEmpty() || hostAppBundleIdentifier.contains([](char16_t character) { return character == '@' || character == '/' || character == '\\'; }))
        return { };

    return makeString("web."_s, hostAppBundleIdentifier, '@', host);
}

// Keys used with posted notification userInfo so clicks can be routed back to the data store that
// showed the notification.
// Their presence also marks a notification as being from webpushd as opposed to legacy clients.
static NSString * const webCenterHostAppBundleIdentifierKey = @"WebKitWebPushHostAppBundleIdentifier";
static NSString * const webCenterDataStoreIdentifierKey = @"WebKitWebPushDataStoreIdentifier";

// webpushd's centers are "web.<host app bundle identifier>@<host>" (see webCenterIdentifier()). Safari's "web.<host>"
// centers still belong to SafariNotificationAgent.
static bool isWebPushDaemonWebCenterIdentifier(const String& centerIdentifier)
{
    return centerIdentifier.startsWith("web."_s) && centerIdentifier.contains('@');
}

static RetainPtr<NSDictionary> webCenterNotificationUserInfo(const WebCore::NotificationData& notificationData, const PushSubscriptionSetIdentifier& identifier)
{
    // All browsers cap web provided notification data at 1MB
    static constexpr NSUInteger maximumSerializedSize = 1024 * 1024;

    RetainPtr<NSMutableDictionary> userInfo = adoptNS([retainPtr(notificationData.dictionaryRepresentation()) mutableCopy]);
    RetainPtr serializedUserInfo = [NSPropertyListSerialization dataWithPropertyList:userInfo.get() format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];
    if (!serializedUserInfo || serializedUserInfo.get().length >= maximumSerializedSize) {
        RELEASE_LOG_ERROR(Push, "Not attaching notification data to web center notification because it is too large to serialize");
        userInfo = adoptNS([[NSMutableDictionary alloc] init]);
    }

    userInfo.get()[@"headTruncateSubtitle"] = @YES;
    userInfo.get()[webCenterHostAppBundleIdentifierKey] = identifier.bundleIdentifier.createNSString().get();
    if (identifier.dataStoreIdentifier)
        userInfo.get()[webCenterDataStoreIdentifierKey] = createNSString(identifier.dataStoreIdentifier->toString()).get();
    return userInfo;
}

static String webCenterBundlesDirectoryForTesting()
{
    RetainPtr<NSString> temporaryDirectory = NSTemporaryDirectory();
    return FileSystem::pathByAppendingComponent(String(temporaryDirectory.get()), "WebCenterBundlesForTesting"_s);
}

static String webCenterBundleInfoPlistPath(const String& bundlesDirectory, const String& centerIdentifier)
{
    return FileSystem::pathByAppendingComponents(bundlesDirectory, std::initializer_list<StringView>({ centerIdentifier, "Contents"_s, "Info.plist"_s }));
}

// usernoted reads a site's name for Notification Center and System Settings from a bundle named after its web center.
static void ensureWebCenterBundle(const String& bundlesDirectory, const String& centerIdentifier, const String& displayName)
{
    auto infoPlistPath = webCenterBundleInfoPlistPath(bundlesDirectory, centerIdentifier);
    if (FileSystem::fileExists(infoPlistPath))
        return;

    if (!FileSystem::makeAllDirectories(FileSystem::parentPath(infoPlistPath))) {
        RELEASE_LOG_ERROR(Push, "Failed to create web center bundle directory for %{sensitive}s", makeUTF8CString(centerIdentifier));
        return;
    }

    RetainPtr<NSString> nsDisplayName = displayName.createNSString();
    RetainPtr<NSDictionary> infoDictionary = @{
        bridge_cast(kCFBundleIdentifierKey): nsDisplayName.get(),
        bridge_cast(kCFBundleNameKey): nsDisplayName.get(),
        @"CFBundleDisplayName": nsDisplayName.get(),
        bridge_cast(kCFBundleInfoDictionaryVersionKey): @"6.0",
        @"CFBundlePackageType": @"BNDL",
    };
    RetainPtr data = [NSPropertyListSerialization dataWithPropertyList:infoDictionary.get() format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];
    if (![data writeToFile:infoPlistPath.createNSString().get() atomically:YES])
        RELEASE_LOG_ERROR(Push, "Failed to write web center bundle for %{sensitive}s", makeUTF8CString(centerIdentifier));
}

#endif // PLATFORM(MAC)

#endif // HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

WebPushDaemon& WebPushDaemon::singleton()
{
    static NeverDestroyed<WebPushDaemon> daemon;
    return daemon;
}

WebPushDaemon::WebPushDaemon()
    : m_incomingPushTransactionTimer { *this, &WebPushDaemon::incomingPushTransactionTimerFired }
    , m_silentPushTimer { *this, &WebPushDaemon::silentPushTimerFired }
#if HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
    , m_userNotificationCenterClass { [UNUserNotificationCenter class] }
#endif
{
#if PLATFORM(IOS)
    int token;
    notify_register_dispatch("com.apple.webclip.uninstalled", &token, mainDispatchQueueSingleton(), ^(int) {
        updateSubscriptionSetState();
    });
#endif
}

void WebPushDaemon::startMockPushService()
{
    m_usingMockPushService = true;

#if HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
    m_userNotificationCenterClass = [_WKMockUserNotificationCenter class];
#endif

#if PLATFORM(IOS)
    m_webClipCachePath = FileSystem::createTemporaryFile("WebClipCache"_s);
#endif

    auto messageHandler = [](const PushSubscriptionSetIdentifier& identifier, WebKit::WebPushMessage&& message) {
        WebPushDaemon::singleton().handleIncomingPush(identifier, WTF::move(message));
    };
    PushService::createMockService(WTF::move(messageHandler), [](auto&& pushService) mutable {
        WebPushDaemon::singleton().setPushService(WTF::move(pushService));
    });
}

void WebPushDaemon::startPushService(const String& incomingPushServiceName, const String& databasePath, const String& webClipCachePath)
{
#if PLATFORM(IOS)
    m_webClipCachePath = webClipCachePath;
#endif

    auto messageHandler = [](const PushSubscriptionSetIdentifier& identifier, WebKit::WebPushMessage&& message) {
        WebPushDaemon::singleton().handleIncomingPush(identifier, WTF::move(message));
    };
    PushService::create(incomingPushServiceName, databasePath, WTF::move(messageHandler), [webClipCachePath](auto&& pushService) mutable {
#if PLATFORM(IOS)
        auto& daemon = WebPushDaemon::singleton();
        if (!pushService) {
            daemon.setPushService(nullptr);
            return;
        }

        Ref pushServiceRef = *pushService;
        auto allowedBundleIdentifier = getAllowedBundleIdentifier();
        pushServiceRef->updateSubscriptionSetState(allowedBundleIdentifier, daemon.ensureWebClipCache().visibleWebClipIdentifiers(allowedBundleIdentifier), [pushService = WTF::move(pushService)] mutable {
            WebPushDaemon::singleton().setPushService(WTF::move(pushService));
        });
#else
        WebPushDaemon::singleton().setPushService(WTF::move(pushService));
#endif
    });
}

#if PLATFORM(IOS)

WebClipCache& WebPushDaemon::ensureWebClipCache()
{
    if (!m_webClipCache) {
        RELEASE_ASSERT(m_webClipCachePath);

#if HAVE(MOBILE_KEY_BAG)
        // Our data protection class only allows us to read files after the device has unlocked at
        // least once. So we need to make sure the web clip cache path is readable before
        // initializing the object.
        //
        // The only external events that cause webpushd activity are incoming IPC messages from
        // apps and incoming push messages from apsd. Apps shouldn't be able to run and send IPCs
        // before the device unlocks at least once. And PushService buffers incoming pushes until
        // the device unlocks at least once. So we never expect this assert to fire.
        RELEASE_ASSERT(MKBDeviceUnlockedSinceBoot() == 1);
#endif

        lazyInitialize(m_webClipCache, makeUnique<WebClipCache>(m_webClipCachePath));
    }

    return *m_webClipCache;
}

#endif

void WebPushDaemon::setPushService(RefPtr<PushService>&& pushService)
{
    ASSERT(!m_pushService);
    if (pushService)
        lazyInitialize(m_pushService, pushService.releaseNonNull());

    m_pushServiceStarted = true;

    if (!m_pendingPushServiceFunctions.size())
        return;

    WorkQueue::mainSingleton().dispatch([] {
        auto& daemon = WebPushDaemon::singleton();
        while (daemon.m_pendingPushServiceFunctions.size()) {
            auto function = daemon.m_pendingPushServiceFunctions.takeFirst();
            function();
        }
    });
}

void WebPushDaemon::runAfterStartingPushService(Function<void()>&& function)
{
    if (!m_pushServiceStarted) {
        m_pendingPushServiceFunctions.append(WTF::move(function));
        return;
    }
    function();
}

void WebPushDaemon::ensureIncomingPushTransaction()
{
    if (!m_incomingPushTransaction)
        m_incomingPushTransaction = adoptOSObject(os_transaction_create("com.apple.webkit.webpushd.daemon.incoming-push"));
    m_incomingPushTransactionTimer.startOneShot(s_incomingPushTransactionTimeout);
}

void WebPushDaemon::releaseIncomingPushTransaction()
{
    m_incomingPushTransactionTimer.stop();
    m_incomingPushTransaction = nullptr;
}

void WebPushDaemon::releaseIncomingPushTransactionIfIdle()
{
    removeExpiredNotificationClicks();
    if (m_pendingPushMessages.isEmpty() && m_pendingNotificationClicks.isEmpty())
        releaseIncomingPushTransaction();
}

#if PLATFORM(MAC)
void WebPushDaemon::logBuiltInNotificationsMismatchIfNecessary(const PushClientConnection& connection) const
{
    if (connection.hostAppHasPushInjectEntitlement() || connection.builtInNotificationsEnabled() == m_builtInNotificationsEnabled)
        return;

    if (connection.builtInNotificationsEnabled())
        RELEASE_LOG_ERROR(Push, "%{public}s uses built-in notifications, but webpushd isn't running with --builtInNotifications", makeUTF8CString(connection.debugDescription()));
    else
        RELEASE_LOG_ERROR(Push, "webpushd is running with --builtInNotifications, but %{public}s doesn't use built-in notifications", makeUTF8CString(connection.debugDescription()));
}
#endif

void WebPushDaemon::incomingPushTransactionTimerFired()
{
    RELEASE_LOG_ERROR_IF(m_incomingPushTransaction, Push, "UI process failed to fetch pending push messages or notification clicks before the incoming push transaction timed out.");
    m_incomingPushTransaction = nullptr;
    removeExpiredNotificationClicks();
}

Seconds WebPushDaemon::notificationClickLifetime() const
{
    return m_usingMockPushService ? WebKit::WebPushD::pendingNotificationClickLifetimeForTesting : WebKit::WebPushD::pendingNotificationClickLifetime;
}

void WebPushDaemon::removeExpiredNotificationClicks()
{
    auto now = MonotonicTime::now();
    if (size_t removedCount = m_pendingNotificationClicks.removeAllMatching([now](auto& click) { return click.expirationTime <= now; }))
        RELEASE_LOG(Push, "Dropped %zu notification clicks that the client app didn't fetch in time", removedCount);
}

static void tryCloseRequestConnection(xpc_object_t request)
{
    if (OSObjectPtr<xpc_connection_t> connection = xpc_dictionary_get_remote_connection(request))
        xpc_connection_cancel(connection.get());
}

void WebPushDaemon::connectionEventHandler(xpc_object_t request)
{
    if (xpc_get_type(request) != XPC_TYPE_DICTIONARY)
        return;

    auto version = xpc_dictionary_get_uint64(request, protocolVersionKey);
    if (version != s_protocolVersion) {
        RELEASE_LOG_ERROR(Push, "Received request with protocol version %llu not matching daemon protocol version %llu", version, protocolVersionValue);
        tryCloseRequestConnection(request);
        return;
    }

    auto data = xpcDictionaryGetData(request, protocolEncodedMessageKey);
    if (!data.data()) {
        RELEASE_LOG_ERROR(Push, "WebPushDaemon::connectionEventHandler - No encoded message data in xpc message");
        tryCloseRequestConnection(request);
        return;
    }

    auto decoder = IPC::Decoder::create(data, { });
    if (!decoder) {
        RELEASE_LOG_ERROR(Push, "WebPushDaemon::connectionEventHandler - Failed to create decoder for xpc message");
        tryCloseRequestConnection(request);
        return;
    }

    OSObjectPtr<xpc_connection_t> xpcConnection = xpc_dictionary_get_remote_connection(request);
    if (!xpcConnection)
        return;

    if (m_pendingConnectionSet.contains(xpcConnection.get())) {
        m_pendingConnectionSet.remove(xpcConnection.get());

        RefPtr pushConnection = PushClientConnection::create(xpcConnection.get(), *decoder);
        if (!pushConnection) {
            RELEASE_LOG_ERROR(Push, "WebPushDaemon::connectionEventHandler - Could not initialize PushClientConnection from xpc connection %p", xpcConnection.get());
            tryCloseRequestConnection(request);
            return;
        }

        m_connectionMap.set(xpcConnection.get(), *pushConnection);
#if PLATFORM(MAC)
        logBuiltInNotificationsMismatchIfNecessary(*pushConnection);
#endif
        return;
    }

    RefPtr pushConnection = m_connectionMap.get(xpcConnection.get());
    if (!pushConnection) {
        RELEASE_LOG_ERROR(Push, "WebPushDaemon::connectionEventHandler - Could not find a PushClientConnection mapped to this xpc request");
        tryCloseRequestConnection(request);
        return;
    }

#if PLATFORM(IOS)
    auto bundleIdentifier = pushConnection->hostAppCodeSigningIdentifier();
    auto pushPartition = pushConnection->pushPartitionIfExists();
    if (getAllowedBundleIdentifier() != bundleIdentifier || (!pushPartition.isEmpty() && !ensureWebClipCache().isWebClipVisible(bundleIdentifier, pushPartition))) {
        RELEASE_LOG_ERROR(Push, "WebPushDaemon::connectionEventHandler - Got message from unexpected bundleIdentifier = %{public}s and pushPartition = %{public}s", makeUTF8CString(bundleIdentifier), makeUTF8CString(pushPartition));
        updateSubscriptionSetState();
        tryCloseRequestConnection(request);
        return;
    }
#endif

    OSObjectPtr reply = adoptOSObject(xpc_dictionary_create_reply(request));
    auto replyHandler = [xpcConnection = WTF::move(xpcConnection), reply = WTF::move(reply)] (UniqueRef<IPC::Encoder>&& encoder) {
        RELEASE_ASSERT(RunLoop::isMain());
        auto xpcData = WebKit::encoderToXPCData(WTF::move(encoder));
        xpc_dictionary_set_uint64(reply.get(), WebKit::WebPushD::protocolVersionKey, WebKit::WebPushD::protocolVersionValue);
        xpc_dictionary_set_value(reply.get(), protocolEncodedMessageKey, xpcData.get());

        xpc_connection_send_message(xpcConnection.get(), reply.get());
    };

    pushConnection->didReceiveMessageWithReplyHandler(*decoder, WTF::move(replyHandler));
}

void WebPushDaemon::connectionAdded(xpc_connection_t connection)
{
    RELEASE_ASSERT(!m_pendingConnectionSet.contains(connection));
    RELEASE_ASSERT(!m_connectionMap.contains(connection));

    m_pendingConnectionSet.add(connection);
}

void WebPushDaemon::connectionRemoved(xpc_connection_t connection)
{
    if (m_pendingConnectionSet.contains(connection)) {
        m_pendingConnectionSet.remove(connection);
        return;
    }

    RefPtr clientConnection = m_connectionMap.take(connection);
    if (!clientConnection) {
        RELEASE_LOG_ERROR(Push, "WebPushDaemon::connectionRemoved: couldn't find XPC connection %p in pending connection set or connection map", connection);
        return;
    }

    clientConnection->connectionClosed();
}

#if PLATFORM(IOS)

void WebPushDaemon::updateSubscriptionSetState()
{
    runAfterStartingPushService([] {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService)
            return;

        auto allowedBundleIdentifier = getAllowedBundleIdentifier();
        auto visibleWebClipIdentifiers = daemon.ensureWebClipCache().visibleWebClipIdentifiers(allowedBundleIdentifier);
        daemon.m_pushService->updateSubscriptionSetState(allowedBundleIdentifier, visibleWebClipIdentifiers, []() { });

        for (auto& [xpcConnection, pushClientConnection] : daemon.m_connectionMap) {
            auto bundleIdentifier = pushClientConnection->hostAppCodeSigningIdentifier();
            auto pushPartition = pushClientConnection->pushPartitionIfExists();
            if (bundleIdentifier != allowedBundleIdentifier || (!pushPartition.isEmpty() && !visibleWebClipIdentifiers.contains(pushPartition))) {
                RELEASE_LOG(Push, "WebPushDaemon::updateSubscriptionSetState: killing obsolete connection %p associated with bundleIdentifier = %{public}s and pushPartition = %{public}s", xpcConnection.get(), makeUTF8CString(bundleIdentifier), makeUTF8CString(pushPartition));
                xpc_connection_cancel(xpcConnection.get());
            }
        }
    });
}

#endif

void WebPushDaemon::setPushAndNotificationsEnabledForOrigin(PushClientConnection& connection, const String& originString, bool enabled, CompletionHandler<void()>&& replySender)
{
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(SecurityOriginData::fromURL(URL { originString }));
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(originString));
        return replySender();
    }

    runAfterStartingPushService([identifier = WTF::move(*maybeIdentifier), originString, enabled, replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService)
            return replySender();

        daemon.m_pushService->setPushesEnabledForSubscriptionSetAndOrigin(identifier, originString, enabled, WTF::move(replySender));
    });
}

void WebPushDaemon::injectPushMessageForTesting(PushClientConnection& connection, PushMessageForTesting&& message, CompletionHandler<void(const String&)>&& replySender)
{
    auto checkConnectionAndInjectedMessage = [&]() -> ASCIILiteral {
        if (!connection.hostAppHasPushInjectEntitlement())
            return "Attempting to inject a push message from an unentitled process"_s;
        if (message.targetAppCodeSigningIdentifier.isEmpty() || !message.registrationURL.isValid())
            return "Attempting to inject an invalid push message"_s;
        return nullptr;
    };
    if (auto errorMessage = checkConnectionAndInjectedMessage()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "%{public}s", errorMessage.characters());
        return replySender(errorMessage);
    }

#if ENABLE(DECLARATIVE_WEB_PUSH)
    // Try to parse the message as JSON and discover if it has Notification disposition, as opposed to Legacy disposition.
    // Only for the testing/development push service, as testing messages are the only ones that should be injected.
    if (m_usingMockPushService) {
        auto exceptionOrPayload = WebCore::NotificationPayload::parseJSON(message.payload);
        if (!exceptionOrPayload.hasException())
            message.parsedPayload = exceptionOrPayload.returnValue();
        else if (WebCore::NotificationPayload::hasDeclarativeMessageHeader(message.payload)) {
            // This occurs when a message:
            // - Parses as JSON
            // - The JSON has the special declarative message headers
            // - The rest of the JSON is an invalid declarative push message
            replySender(exceptionOrPayload.exception().message());
            return;
        }
    }
#endif // ENABLE(DECLARATIVE_WEB_PUSH)

    PushSubscriptionSetIdentifier identifier { .bundleIdentifier = message.targetAppCodeSigningIdentifier, .pushPartition = message.pushPartitionString, .dataStoreIdentifier = connection.dataStoreIdentifier() };
    auto data = makeUTF8CString(message.payload);
#if ENABLE(DECLARATIVE_WEB_PUSH)
    WebKit::WebPushMessage pushMessage { Vector(byteCast<uint8_t>(data.span())), message.pushPartitionString, message.registrationURL, WTF::move(message.parsedPayload) };
#else
    WebKit::WebPushMessage pushMessage { Vector(byteCast<uint8_t>(data.span())), message.pushPartitionString, message.registrationURL, { } };
#endif

    WEBPUSHDAEMON_RELEASE_LOG(Push, "Injected a test push message for %{public}s at %{public}s with %zu pending messages, payload: %{public}s", makeUTF8CString(message.targetAppCodeSigningIdentifier), makeUTF8CString(message.registrationURL.string()), m_pendingPushMessages.size(), makeUTF8CString(message.payload));

    handleIncomingPushImpl(identifier, WTF::move(pushMessage));

    replySender({ });
}

void WebPushDaemon::injectEncryptedPushMessageForTesting(PushClientConnection& connection, const String& message, CompletionHandler<void(bool)>&& replySender)
{
    if (!connection.hostAppHasPushInjectEntitlement()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Attempting to inject a push message from an unentitled process");
        return replySender(false);
    }

    runAfterStartingPushService([message = message, replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService)
            return replySender(false);

        RetainPtr data = toNSData(utf8Bytes(message));

        id obj = [NSJSONSerialization JSONObjectWithData:data.get() options:0 error:nullptr];
        if (!obj || ![obj isKindOfClass:[NSDictionary class]])
            return replySender(false);

        daemon.m_pushService->didReceivePushMessage(protect(dynamic_objc_cast<NSString>(obj[@"topic"])), protect(dynamic_objc_cast<NSDictionary>(obj[@"userInfo"])), [replySender = WTF::move(replySender)] mutable {
            replySender(true);
        });
    });
}

void WebPushDaemon::handleIncomingPush(const PushSubscriptionSetIdentifier& identifier, WebKit::WebPushMessage&& message)
{
#if PLATFORM(IOS)
    if (getAllowedBundleIdentifier() != identifier.bundleIdentifier || !ensureWebClipCache().isWebClipVisible(identifier.bundleIdentifier, identifier.pushPartition)) {
        RELEASE_LOG(Push, "Got incoming push from unexpected app: %{public}s", makeUTF8CString(identifier.debugDescription()));
        updateSubscriptionSetState();
        return;
    }

    // FIXME(rdar://134509619): Move APNS topics to appropriate enabled/ignored list so that we
    // don't get push events for web clips without the appropriate permissions.
    RetainPtr notificationCenterBundleIdentifier = platformNotificationCenterBundleIdentifier(identifier.pushPartition);
    RetainPtr center = adoptNS([[m_userNotificationCenterClass.get() alloc] initWithBundleIdentifier:notificationCenterBundleIdentifier.get()]);
    auto blockPtr = makeBlockPtr([identifier = crossThreadCopy(identifier), message = WTF::move(message)](UNNotificationSettings *settings) mutable {
        auto status = settings.authorizationStatus;
        if (status != UNAuthorizationStatusAuthorized) {
            RELEASE_LOG_ERROR(Push, "Ignoring incoming push from app with invalid notification permission state %d: %{public}s", static_cast<int>(status), makeUTF8CString(identifier.debugDescription()));
            return;
        }

        WorkQueue::mainSingleton().dispatch([identifier = crossThreadCopy(identifier), message = WTF::move(message)] mutable {
            WebPushDaemon::singleton().handleIncomingPushImpl(identifier, WTF::move(message));
        });
    });
    [center getNotificationSettingsWithCompletionHandler:blockPtr.get()];
#else
    handleIncomingPushImpl(identifier, WTF::move(message));
#endif
}

#if HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
static bool supportsBuiltinNotifications(const PushSubscriptionSetIdentifier& identifier)
{
    bool hasPushPartition = !identifier.pushPartition.isEmpty();

#if PLATFORM(IOS)
    return hasPushPartition;
#endif
#if PLATFORM(MAC)
    return identifier.bundleIdentifier == "com.apple.WebKit.TestWebKitAPI"_s && hasPushPartition;
#endif // PLATFORM(MAC)
}
#endif // HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

void WebPushDaemon::handleIncomingPushImpl(const PushSubscriptionSetIdentifier& identifier, WebKit::WebPushMessage&& message)
{
    ensureIncomingPushTransaction();

#if ENABLE(DECLARATIVE_WEB_PUSH)
    String payloadString;
    if (message.pushData)
        payloadString = String::fromUTF8(borrow(*message.pushData)->span());

    if (!payloadString.isNull()) {
        auto exceptionOrPayload = WebCore::NotificationPayload::parseJSON(payloadString);
        if (!exceptionOrPayload.hasException())
            message.notificationPayload = exceptionOrPayload.returnValue();
    }

#if PLATFORM(MAC) && HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
    // For immutable declarative web pushes the app doesn't need to be woken to display the notification.
    // FIXME: Currently we cannot display badges using web centers, therefore if there is a badge update
    // in the payload the app must still be woken up.
    // FIXME: webpushd can't turn the payload's data JSON into notification data, so pushes with data must still
    // wake the app.
    auto& payload = message.notificationPayload;
    if (m_builtInNotificationsEnabled && identifier.pushPartition.isEmpty() && payload && !payload->isMutable && !payload->appBadge && (!payload->options || payload->options->dataJSONString.isEmpty())) {
        auto notificationData = message.notificationPayload->toNotificationData();
        notificationData.originString = SecurityOriginData::fromURL(message.registrationURL).toString();
        notificationData.serviceWorkerRegistrationURL = message.registrationURL;
        notificationData.creationTime = WallTime::now();
        showNotificationOnWebCenter(nullptr, identifier, notificationData, [] { });
        releaseIncomingPushTransactionIfIdle();
        return;
    }
#endif

#if HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
    if (message.notificationPayload && !message.notificationPayload->isMutable && supportsBuiltinNotifications(identifier)) {
        // This is a declarative push message without the mutable flag set,
        // so we don't need to remember it for later.
        // Instead we can just display its notification right now.

        auto notificationData = message.notificationPayload->toNotificationData();
        notificationData.serviceWorkerRegistrationURL = message.registrationURL;
        showNotification(identifier, notificationData, nullptr, message.notificationPayload->appBadge, []() {
        });

        return;
    }
#endif // HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
#endif // ENABLE(DECLARATIVE_WEB_PUSH)

    m_pendingPushMessages.append({ identifier, WTF::move(message) });

    notifyClientPushMessageIsAvailable(identifier);
}

#if PLATFORM(MAC)
void WebPushDaemon::launchClientToProcessPendingWork(const WebCore::PushSubscriptionSetIdentifier& subscriptionSetIdentifier, ShouldActivateClient shouldActivate)
{
    // The URL only wakes the client; clients must not parse anything out of it. On launch, the client
    // pulls everything pending for each of its data stores (push messages and web push events).
    CFArrayRef urls = (__bridge CFArrayRef)@[ [NSURL URLWithString:@"x-webkit-app-launch://1"] ];
    RetainPtr identifier = subscriptionSetIdentifier.bundleIdentifier.createCFString();

    bool activate = shouldActivate == ShouldActivateClient::Yes;
    CFDictionaryRef options = (__bridge CFDictionaryRef)@{
        (id)_kLSOpenOptionPreferRunningInstanceKey: @(kLSOpenRunningInstanceBehaviorUseRunningProcess),
        (id)_kLSOpenOptionActivateKey: @(activate),
        (id)_kLSOpenOptionAddToRecentsKey: @NO,
        (id)_kLSOpenOptionBackgroundLaunchKey: @(!activate),
        (id)_kLSOpenOptionHideKey: @(!activate),
    };

    _LSOpenURLsUsingBundleIdentifierWithCompletionHandler(urls, identifier.get(), options, ^(LSASNRef, Boolean, CFErrorRef cfError) {
        RELEASE_LOG_ERROR_IF(cfError, Push, "Failed to launch process to handle pending web push work: %{public}@", (__bridge NSError *)cfError);
    });
}
#endif // PLATFORM(MAC)

void WebPushDaemon::notifyClientPushMessageIsAvailable(const WebCore::PushSubscriptionSetIdentifier& subscriptionSetIdentifier)
{
    const auto& bundleIdentifier = subscriptionSetIdentifier.bundleIdentifier;
    RELEASE_LOG(Push, "Launching %{public}s in response to push for %{public}s", makeUTF8CString(bundleIdentifier), makeUTF8CString(subscriptionSetIdentifier.debugDescription()));

#if PLATFORM(MAC)
    launchClientToProcessPendingWork(subscriptionSetIdentifier, ShouldActivateClient::No);
#elif PLATFORM(IOS) || PLATFORM(VISION)
    if (subscriptionSetIdentifier.pushPartition.isEmpty()) {
        RELEASE_LOG_ERROR(Push, "Cannot notify client app about web push action with empty pushPartition string");
        return;
    }

    if (bundleIdentifier == "com.apple.SafariViewService"_s) {
        const NSString *URLPrefix = @"webapp://web-push/";
        RetainPtr launchURL = adoptNS([[NSURL alloc] initWithString:[URLPrefix stringByAppendingFormat:@"%@", subscriptionSetIdentifier.pushPartition.createNSString().get()]]);

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        NSDictionary *options = @{
            PAL::FBSOpenApplicationOptionKeyActivateForEvent: @{ PAL::FBSActivateForEventOptionTypeBackgroundContentFetching: @{ } },
            PAL::FBSOpenApplicationOptionKeyPayloadURL : launchURL.get(),
            PAL::FBSOpenApplicationOptionKeyPayloadOptions : @{ UIApplicationLaunchOptionsSourceApplicationKey : @"com.apple.WebKit.webpushd" },
        };
ALLOW_DEPRECATED_DECLARATIONS_END

        RetainPtr configuration = adoptNS([[_LSOpenConfiguration alloc] init]);
        configuration.get().sensitive = YES;
        configuration.get().frontBoardOptions = options;
        configuration.get().allowURLOverrides = NO;

        [[LSApplicationWorkspace defaultWorkspace] openURL:launchURL.get() configuration:configuration.get() completionHandler:^(NSDictionary<NSString *, id> *result, NSError *error) {
            if (error)
                RELEASE_LOG_ERROR(Push, "Failed to open app to handle push: %{public}@", error);
        }];

        return;
    }

    RetainPtr settingsInfo = @{
        pushActionVersionKeySingleton(): currentPushActionVersionSingleton(),
        pushActionPartitionKeySingleton(): subscriptionSetIdentifier.pushPartition.createNSString().get(),
        pushActionTypeKeySingleton(): _WKWebPushActionTypePushEvent
    };
    RetainPtr<BSMutableSettings> bsSettings = adoptNS([[BSMutableSettings alloc] init]);
    [bsSettings setObject:settingsInfo.get() forSetting:WebKit::WebPushD::pushActionSetting];

    RetainPtr bsResponder = [BSActionResponder responderWithHandler:^void (BSActionResponse *response) {
        if (response.error)
            RELEASE_LOG_ERROR(Push, "Client app failed to response to web push action: %{public}@", response.error);
    }];

    RetainPtr action = adoptNS([[BSAction alloc] initWithInfo:bsSettings.get() responder:bsResponder.get()]);

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    FBSOpenApplicationOptions *options = [FBSOpenApplicationOptions optionsWithDictionary:@{
        PAL::FBSOpenApplicationOptionKeyActivateForEvent: @{ PAL::FBSActivateForEventOptionTypeBackgroundContentFetching: @{ } },
        FBSOpenApplicationOptionKeyActivateSuspended : @YES,
        FBSOpenApplicationOptionKeyActions : @[ action.get() ],
        PAL::FBSOpenApplicationOptionKeyPayloadOptions : @{ UIApplicationLaunchOptionsSourceApplicationKey : @"com.apple.WebKit.webpushd" },
    }];
ALLOW_DEPRECATED_DECLARATIONS_END

    // This function doesn't actually follow the create rule, therefore we don't use adoptNS on it.
    if (!m_openService)
        lazyInitialize(m_openService, retainPtr(SBSCreateOpenApplicationService()));

    [m_openService openApplication:bundleIdentifier.createNSString().get() withOptions:options completion:^(BSProcessHandle *process, NSError *error) {
        if (error)
            RELEASE_LOG_ERROR(Push, "Failed to open app to handle push: %{public}@", error);
    }];
#endif
}

Seconds WebPushDaemon::silentPushTimeout() const
{
    return m_usingMockPushService ? WebCore::silentPushTimeoutForTesting : WebCore::silentPushTimeoutForProduction;
}

// This only needs to be called if the first entry in m_potentialSilentPushes was changed or removed.
void WebPushDaemon::rescheduleSilentPushTimer()
{
    if (m_potentialSilentPushes.empty()) {
        m_silentPushTimer.stop();
        m_silentPushTransaction = nullptr;
        return;
    }

    auto expirationTime = m_potentialSilentPushes.front().expirationTime;
    auto delay = std::max(expirationTime - MonotonicTime::now(), 0_s);
    m_silentPushTimer.startOneShot(delay);

    if (!m_silentPushTransaction)
        m_silentPushTransaction = adoptOSObject(os_transaction_create("com.apple.webkit.webpushd.daemon.awaiting-show-notification"));
}

void WebPushDaemon::silentPushTimerFired()
{
    auto now = MonotonicTime::now();
    for (auto it = m_potentialSilentPushes.begin(); it != m_potentialSilentPushes.end();) {
        if (it->expirationTime > now)
            break;

        auto origin = WebCore::SecurityOriginData::fromURL(URL { it->scope });
        auto originString = origin.toString();
        if (m_inspectedServiceWorkerOrigins.contains(origin))
            RELEASE_LOG(Push, "showNotification not called in time for %{public}s (origin = %{sensitive}s), but not incrementing silent push count since it is being inspected", makeUTF8CString(it->identifier.debugDescription()), makeUTF8CString(originString));
        else {
            m_pushService->incrementSilentPushCount(it->identifier, originString, [identifier = it->identifier, originString](unsigned newSilentPushCount) {
                RELEASE_LOG(Push, "showNotification not called in time for %{public}s (origin = %{sensitive}s), silent push count is now %u", makeUTF8CString(identifier.debugDescription()), makeUTF8CString(originString), newSilentPushCount);
            });
        }

        it = m_potentialSilentPushes.erase(it);
    }

    rescheduleSilentPushTimer();
}

void WebPushDaemon::didShowNotification(const WebCore::PushSubscriptionSetIdentifier& identifier, const String& scope)
{
    auto now = MonotonicTime::now();
    bool removedFirst = false;

    for (auto it = m_potentialSilentPushes.begin(); it != m_potentialSilentPushes.end();) {
        if (it->identifier == identifier && it->scope == scope && it->expirationTime > now) {
            RELEASE_LOG(Push, "showNotification called in time for %{public}s (origin = %{sensitive}s)", makeUTF8CString(it->identifier.debugDescription()), makeUTF8CString(it->scope));
            removedFirst = (it == m_potentialSilentPushes.begin());
            it = m_potentialSilentPushes.erase(it);
            break;
        }
        ++it;
    }

    if (removedFirst)
        rescheduleSilentPushTimer();
}

static bool connectionMatchesPendingWork(const PushClientConnection& connection, const PushSubscriptionSetIdentifier& identifierForPendingWork)
{
    if (connection.hostAppCodeSigningIdentifier() != identifierForPendingWork.bundleIdentifier)
        return false;

    if (connection.dataStoreIdentifier() != identifierForPendingWork.dataStoreIdentifier.asOptional())
        return false;

#if PLATFORM(IOS)
    // If the connection did not specify a particular push partition (i.e. "implicit webclip mode"),
    // then we'll return any pending work for that app. Otherwise, it has to match the partition
    // the work was queued for.
    auto pushPartition = connection.pushPartitionIfExists();
    return pushPartition.isEmpty() || pushPartition == identifierForPendingWork.pushPartition;
#else
    return equalIgnoringNullity(connection.pushPartitionIfExists(), identifierForPendingWork.pushPartition);
#endif
}

void WebPushDaemon::getPendingPushMessage(PushClientConnection& connection, CompletionHandler<void(const std::optional<WebKit::WebPushMessage>&)>&& replySender)
{
    auto pendingPushMessage = m_pendingPushMessages.takeFirst([&](const PendingPushMessage& candidate) {
        return connectionMatchesPendingWork(connection, candidate.identifier);
    });

    if (pendingPushMessage.identifier.bundleIdentifier.isEmpty()) {
        WEBPUSHDAEMON_RELEASE_LOG(Push, "No pending push message");
        return replySender(std::nullopt);
    }

    // Declarative push messages can never result in a silent push timeout,
    // so don't push them onto the m_potentialSilentPushes queue.
    if (!connection.declarativeWebPushEnabled() || !pendingPushMessage.message.notificationPayload)
        m_potentialSilentPushes.push_back(PotentialSilentPush { pendingPushMessage.identifier, pendingPushMessage.message.registrationURL.string(), MonotonicTime::now() + silentPushTimeout() });

    if (m_potentialSilentPushes.size() == 1)
        rescheduleSilentPushTimer();

    WEBPUSHDAEMON_RELEASE_LOG(Push, "Fetched 1 push message, %zu remaining", m_pendingPushMessages.size());
    replySender(WTF::move(pendingPushMessage.message));

    releaseIncomingPushTransactionIfIdle();
}

void WebPushDaemon::getPendingPushMessages(PushClientConnection& connection, CompletionHandler<void(const Vector<WebKit::WebPushMessage>&)>&& replySender)
{
    Vector<WebKit::WebPushMessage> result;
    Deque<PendingPushMessage> newPendingPushMessages;

    while (!m_pendingPushMessages.isEmpty()) {
        auto pendingPushMessage = m_pendingPushMessages.takeFirst();
        if (connectionMatchesPendingWork(connection, pendingPushMessage.identifier))
            result.append(WTF::move(pendingPushMessage.message));
        else
            newPendingPushMessages.append(WTF::move(pendingPushMessage));
    }

    m_pendingPushMessages = WTF::move(newPendingPushMessages);
    WEBPUSHDAEMON_RELEASE_LOG(Push, "Fetched %zu push messages, %zu remaining", result.size(), m_pendingPushMessages.size());

    replySender(WTF::move(result));

    releaseIncomingPushTransactionIfIdle();
}

void WebPushDaemon::getPushTopicsForTesting(PushClientConnection& connection, CompletionHandler<void(Vector<String>&&, Vector<String>&&)>&& completionHandler)
{
    if (!connection.hostAppHasPushInjectEntitlement()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Need entitlement to get push topics");
        return completionHandler({ }, { });
    }

    runAfterStartingPushService([completionHandler = WTF::move(completionHandler)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            completionHandler({ }, { });
            return;
        }
        completionHandler(daemon.m_pushService->enabledTopics(), daemon.m_pushService->ignoredTopics());
    });
}

void WebPushDaemon::subscribeToPushService(PushClientConnection& connection, const URL& scopeURL, const Vector<uint8_t>& vapidPublicKey, CompletionHandler<void(const std::expected<WebCore::PushSubscriptionData, WebCore::ExceptionData>&)>&& replySender)
{
    auto origin = SecurityOriginData::fromURL(scopeURL);
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return replySender(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::NotAllowedError, "User denied push permission"_s }));
    }
    auto identifier = WTF::move(*maybeIdentifier);

#if PLATFORM(IOS)
    const auto& webClipIdentifier = identifier.pushPartition;
    RetainPtr webClip = [UIWebClip webClipWithIdentifier:webClipIdentifier.createNSString().get()];
    auto webClipOrigin = SecurityOriginData::fromURL(URL { [webClip pageURL] });

    if (origin.isNull() || origin.isOpaque() || origin != webClipOrigin) {
        WEBPUSHDAEMON_RELEASE_LOG(Push, "Cannot subscribe because web clip origin %{sensitive}s does not match expected origin %{sensitive}s", makeUTF8CString(webClipOrigin.toString()), makeUTF8CString(origin.toString()));
        return replySender(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::NotAllowedError, "User denied push permission"_s }));
    }
#endif

#if PLATFORM(IOS) && HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
    RetainPtr notificationCenterBundleIdentifier = platformNotificationCenterBundleIdentifier(identifier.pushPartition);
    RetainPtr center = adoptNS([[m_userNotificationCenterClass.get() alloc] initWithBundleIdentifier:notificationCenterBundleIdentifier.get()]);
    UNNotificationSettings *settings = [center notificationSettings];
    if (settings.authorizationStatus != UNAuthorizationStatusAuthorized) {
        WEBPUSHDAEMON_RELEASE_LOG(Push, "Cannot subscribe because web clip origin %{sensitive}s does not have correct permissions", makeUTF8CString(origin.toString()));
        return replySender(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::NotAllowedError, "User denied push permission"_s }));
    }
#endif

    runAfterStartingPushService([identifier = WTF::move(identifier), scope = scopeURL.string(), vapidPublicKey, replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, "Push service initialization failed"_s }));
            return;
        }

        daemon.m_pushService->subscribe(identifier, scope, vapidPublicKey, WTF::move(replySender));
    });
}

void WebPushDaemon::unsubscribeFromPushService(PushClientConnection& connection, const URL& scopeURL, std::optional<WebCore::PushSubscriptionIdentifier> subscriptionIdentifier, CompletionHandler<void(const std::expected<bool, WebCore::ExceptionData>&)>&& replySender)
{
    auto origin = SecurityOriginData::fromURL(scopeURL);
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return replySender(false);
    }

    runAfterStartingPushService([identifier = WTF::move(*maybeIdentifier), scope = scopeURL.string(), subscriptionIdentifier, replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, "Push service initialization failed"_s }));
            return;
        }

        daemon.m_pushService->unsubscribe(identifier, scope, subscriptionIdentifier, WTF::move(replySender));
    });
}

void WebPushDaemon::getPushSubscription(PushClientConnection& connection, const URL& scopeURL, CompletionHandler<void(const std::expected<std::optional<WebCore::PushSubscriptionData>, WebCore::ExceptionData>&)>&& replySender)
{
    auto origin = SecurityOriginData::fromURL(scopeURL);
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return replySender(std::optional<WebCore::PushSubscriptionData> { });
    }

    runAfterStartingPushService([identifier = WTF::move(*maybeIdentifier), scope = scopeURL.string(), replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender(makeUnexpected(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, "Push service initialization failed"_s }));
            return;
        }

        daemon.m_pushService->getSubscription(identifier, scope, WTF::move(replySender));
    });
}

void WebPushDaemon::incrementSilentPushCount(PushClientConnection& connection, const WebCore::SecurityOriginData& securityOrigin, CompletionHandler<void(unsigned)>&& replySender)
{
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(securityOrigin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(securityOrigin.toString()));
        return replySender(0);
    }

    runAfterStartingPushService([identifier = WTF::move(*maybeIdentifier), securityOrigin = securityOrigin.toString(), replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender(0);
            return;
        }

        daemon.m_pushService->incrementSilentPushCount(identifier, securityOrigin, WTF::move(replySender));
    });
}

void WebPushDaemon::removeAllPushSubscriptions(PushClientConnection& connection, CompletionHandler<void(unsigned)>&& replySender)
{
    PushSubscriptionSetIdentifier identifier { connection.hostAppCodeSigningIdentifier(), connection.pushPartitionIfExists(), connection.dataStoreIdentifier() };
    runAfterStartingPushService([identifier = WTF::move(identifier), replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender(0);
            return;
        }

#if PLATFORM(IOS)
        // When implicit web clip mode is used, remove all push subscriptions irrespective of webClipIdentifier/pushPartition.
        if (identifier.pushPartition.isEmpty()) {
            daemon.m_pushService->removeRecordsForBundleIdentifierAndDataStore(identifier.bundleIdentifier, identifier.dataStoreIdentifier, WTF::move(replySender));
            return;
        }
#endif
        daemon.m_pushService->removeRecordsForSubscriptionSet(identifier, WTF::move(replySender));
    });
}

void WebPushDaemon::removePushSubscriptionsForOrigin(PushClientConnection& connection, const WebCore::SecurityOriginData& securityOrigin, CompletionHandler<void(unsigned)>&& replySender)
{
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(securityOrigin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(securityOrigin.toString()));
        return replySender(0);
    }

    runAfterStartingPushService([identifier = WTF::move(*maybeIdentifier), securityOrigin = securityOrigin.toString(), replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender(0);
            return;
        }

        daemon.m_pushService->removeRecordsForSubscriptionSetAndOrigin(identifier, securityOrigin, WTF::move(replySender));
    });
}

void WebPushDaemon::getAllPushSubscriptionOrigins(PushClientConnection&, CompletionHandler<void(Vector<WebCore::SecurityOriginData>&&)>&& replySender)
{
    runAfterStartingPushService([replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender({ });
            return;
        }

        daemon.m_pushService->getAllPushSubscriptionOrigins(WTF::move(replySender));
    });
}

void WebPushDaemon::setPublicTokenForTesting(PushClientConnection& connection, const String& publicToken, CompletionHandler<void()>&& replySender)
{
    if (!connection.hostAppHasPushInjectEntitlement()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Need entitlement to set public token");
        return replySender();
    }

    runAfterStartingPushService([publicToken, replySender = WTF::move(replySender)]() mutable {
        auto& daemon = WebPushDaemon::singleton();
        if (!daemon.m_pushService) {
            replySender();
            return;
        }

        daemon.m_pushService->setPublicTokenForTesting(utf8Bytes(publicToken));
        replySender();
    });
}

#if HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

void WebPushDaemon::showNotification(PushClientConnection& connection, const WebCore::NotificationData& notificationData, RefPtr<WebCore::NotificationResources> resources, CompletionHandler<void()>&& completionHandler)
{
    auto origin = SecurityOriginData::fromURL(URL { notificationData.originString });
    std::optional<WebCore::PushSubscriptionSetIdentifier> maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return completionHandler();
    }

#if PLATFORM(MAC)
    if (connection.usesBuiltInWebCenters())
        return showNotificationOnWebCenter(&connection, *maybeIdentifier, notificationData, WTF::move(completionHandler));
#endif

    showNotification(*maybeIdentifier, notificationData, resources, std::nullopt, WTF::move(completionHandler));
}

#if PLATFORM(MAC)

void WebPushDaemon::showNotificationOnWebCenter(PushClientConnection* connection, const PushSubscriptionSetIdentifier& identifier, const WebCore::NotificationData& notificationData, CompletionHandler<void()>&& completionHandler)
{
    auto origin = SecurityOriginData::fromURL(URL { notificationData.originString });

    if (connection && connection->subscriptionSetIdentifierForOrigin(origin) != identifier) {
        RELEASE_LOG_ERROR(Push, "Not showing notification for %{public}s: the subscription set doesn't belong to connection %{public}s", makeUTF8CString(identifier.debugDescription()), makeUTF8CString(connection->debugDescription()));
        return completionHandler();
    }

    auto host = webCenterDisplayHost(origin);
    auto centerIdentifier = webCenterIdentifier(identifier.bundleIdentifier, origin);
    if (centerIdentifier.isEmpty()) {
        RELEASE_LOG_ERROR(Push, "No web center for origin %{sensitive}s for %{public}s", makeUTF8CString(origin.toString()), makeUTF8CString(identifier.debugDescription()));
        return completionHandler();
    }

    ensureWebCenterBundle(webCenterBundlesDirectory(), centerIdentifier, host);

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    RetainPtr<id> center;
    if (m_usingMockPushService)
        center = [_WKMockWebNotificationCenter _centerForIdentifier:centerIdentifier.createNSString().get() type:_NSUserNotificationCenterTypeWeb];
    else
        center = [NSUserNotificationCenter _centerForIdentifier:centerIdentifier.createNSString().get() type:_NSUserNotificationCenterTypeWeb];

    if ([center _notificationsDisabled]) {
        RELEASE_LOG(Push, "Not showing notification because web center %{sensitive}s is turned off", makeUTF8CString(centerIdentifier));

        // Mark the notification as shown (don't penalize the site's service worker as if it did a silent push)
        didShowNotification(identifier, notificationData.serviceWorkerRegistrationURL.string());
        return completionHandler();
    }

    RetainPtr notification = adoptNS([[NSUserNotification alloc] init]);
    notification.get().identifier = createNSString(notificationData.notificationID.toString()).get();
    notification.get().title = notificationData.title.createNSString().get();
    notification.get().subtitle = host.createNSString().get();
    notification.get().informativeText = notificationData.body.createNSString().get();
    notification.get().hasActionButton = NO;
    if (platformShouldPlaySound(notificationData))
        notification.get().soundName = NSUserNotificationDefaultSoundName;
    notification.get().userInfo = webCenterNotificationUserInfo(notificationData, identifier).get();

    if (m_webCenterClickRelay && isWebPushDaemonWebCenterIdentifier(centerIdentifier)) {
        if (RetainPtr userNotificationCenter = dynamic_objc_cast<NSUserNotificationCenter>(center.get()))
            [m_webCenterClickRelay observeCenter:userNotificationCenter.get() withIdentifier:centerIdentifier.createNSString().get()];
    }

    [center deliverNotification:notification.get()];
ALLOW_DEPRECATED_DECLARATIONS_END

    didShowNotification(identifier, notificationData.serviceWorkerRegistrationURL.string());
    completionHandler();
}

void WebPushDaemon::getWebCenterNotificationsForTesting(PushClientConnection&, CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    if (!m_usingMockPushService)
        return completionHandler({ });

    completionHandler(makeVector<String>(retainPtr([_WKMockWebNotificationCenter deliveredNotificationDescriptionsForTesting]).get()));
}

String WebPushDaemon::webCenterBundlesDirectory() const
{
    if (m_usingMockPushService)
        return webCenterBundlesDirectoryForTesting();

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    RetainPtr<NSString> searchPath = [NSUserNotificationCenter _searchPathForCenterType:_NSUserNotificationCenterTypeWeb];
ALLOW_DEPRECATED_DECLARATIONS_END
    return searchPath.get();
}

void WebPushDaemon::getWebCenterBundlesDirectoryForTesting(PushClientConnection&, CompletionHandler<void(String&&)>&& completionHandler)
{
    if (!m_usingMockPushService)
        return completionHandler({ });

    completionHandler(webCenterBundlesDirectory());
}

void WebPushDaemon::setWebCenterNotificationsDisabledForTesting(PushClientConnection&, const String& centerIdentifier, bool disabled, CompletionHandler<void()>&& completionHandler)
{
    if (!m_usingMockPushService)
        return completionHandler();

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    RetainPtr<_WKMockWebNotificationCenter> center = [_WKMockWebNotificationCenter _centerForIdentifier:centerIdentifier.createNSString().get() type:_NSUserNotificationCenterTypeWeb];
ALLOW_DEPRECATED_DECLARATIONS_END
    center.get()._notificationsDisabled = disabled;
    completionHandler();
}

void WebPushDaemon::activateLatestWebCenterNotificationForTesting(PushClientConnection& connection, const String& centerIdentifier, unsigned activationCount, CompletionHandler<void(unsigned)>&& replySender)
{
    if (!connection.hostAppHasPushInjectEntitlement() || !m_usingMockPushService)
        return replySender(0);

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    RetainPtr<id> center = [_WKMockWebNotificationCenter _centerForIdentifier:centerIdentifier.createNSString().get() type:_NSUserNotificationCenterTypeWeb];
    RetainPtr notification = [_WKMockWebNotificationCenter latestDeliveredNotificationForTesting:centerIdentifier.createNSString().get()];
ALLOW_DEPRECATED_DECLARATIONS_END
    if (!notification)
        return replySender(0);

    unsigned queuedClicks = 0;
    for (unsigned i = 0; i < activationCount; ++i) {
        if (handleWebCenterNotificationActivation(center.get(), centerIdentifier, notification.get()))
            ++queuedClicks;
    }
    replySender(queuedClicks);
}

void WebPushDaemon::startWebCenterClickRelay()
{
    if (m_webCenterClickRelay)
        return;

    m_webCenterClickRelay = adoptNS([[_WKWebPushDaemonWebCenterClickRelay alloc] init]);
    RELEASE_LOG(Push, "Observing web centers webpushd posts to for notification activations");
}

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
bool WebPushDaemon::handleWebCenterNotificationActivation(id center, const String& centerIdentifier, NSUserNotification *notification)
{
    static constexpr size_t maximumRememberedActivations = 100;

    if (!isWebPushDaemonWebCenterIdentifier(centerIdentifier)) {
        RELEASE_LOG(Push, "Ignoring activation on web center %{sensitive}s, which webpushd doesn't own", makeUTF8CString(centerIdentifier));
        return false;
    }

    [center removeDeliveredNotification:notification];

    String notificationIdentifier = retainPtr(notification.identifier).get();
    RetainPtr<NSDictionary> userInfo = notification.userInfo;
ALLOW_DEPRECATED_DECLARATIONS_END

    if (!notificationIdentifier.isEmpty()) {
        if (!m_recentlyActivatedWebCenterNotifications.add(notificationIdentifier).isNewEntry) {
            RELEASE_LOG(Push, "Ignoring repeated activation of web center notification %{public}s", makeUTF8CString(notificationIdentifier));
            return false;
        }
        if (m_recentlyActivatedWebCenterNotifications.size() > maximumRememberedActivations)
            m_recentlyActivatedWebCenterNotifications.removeFirst();
    }

    String bundleIdentifier = dynamic_objc_cast<NSString>([userInfo objectForKey:webCenterHostAppBundleIdentifierKey]);
    if (bundleIdentifier.isEmpty()) {
        RELEASE_LOG_ERROR(Push, "Ignoring activation of a web center notification without a host app bundle identifier");
        return false;
    }

    std::optional<WTF::UUID> dataStoreIdentifier;
    if (String dataStoreIdentifierString = dynamic_objc_cast<NSString>([userInfo objectForKey:webCenterDataStoreIdentifierKey]); !dataStoreIdentifierString.isEmpty()) {
        dataStoreIdentifier = WTF::UUID::parse(dataStoreIdentifierString);
        if (!dataStoreIdentifier) {
            RELEASE_LOG_ERROR(Push, "Ignoring activation of a web center notification with an invalid data store identifier");
            return false;
        }
    }

    auto notificationData = WebCore::NotificationData::fromDictionary(userInfo.get());
    if (!notificationData) {
        RELEASE_LOG_ERROR(Push, "Ignoring activation of a web center notification without notification data");
        return false;
    }

    // The notification has to be on the center its host app and origin map to.
    if (webCenterIdentifier(bundleIdentifier, SecurityOriginData::fromURL(URL { notificationData->originString })) != centerIdentifier) {
        RELEASE_LOG_ERROR(Push, "Ignoring activation of a web center notification that doesn't match web center %{sensitive}s", makeUTF8CString(centerIdentifier));
        return false;
    }

    // Only clicks on persistent notifications are queued (see enqueueNotificationClick()).
    if (!notificationData->serviceWorkerRegistrationURL.isValid()) {
        RELEASE_LOG(Push, "Ignoring activation of a non-persistent web center notification");
        return false;
    }

    // Web centers are only used for unpartitioned (browser) data stores.
    PushSubscriptionSetIdentifier identifier { .bundleIdentifier = WTF::move(bundleIdentifier), .pushPartition = { }, .dataStoreIdentifier = dataStoreIdentifier };
    enqueueNotificationClick(identifier, WTF::move(*notificationData));
    return true;
}

#endif // PLATFORM(MAC)

void WebPushDaemon::showNotification(const WebCore::PushSubscriptionSetIdentifier& identifier, const WebCore::NotificationData& notificationData, RefPtr<WebCore::NotificationResources> resources, std::optional<unsigned long long> appBadge, CompletionHandler<void()>&& completionHandler)
{
    RetainPtr content = adoptNS([[UNMutableNotificationContent alloc] init]);

    [content setDefaultActionBundleIdentifier:platformDefaultActionBundleIdentifier(identifier).get()];

    content.get().targetContentIdentifier = identifier.pushPartition.createNSString().get();
    content.get().title = notificationData.title.createNSString().get();
    content.get().body = notificationData.body.createNSString().get();
    content.get().categoryIdentifier = @"webpushdCategory";
    content.get().badge = appBadge ? [NSNumber numberWithLongLong:*appBadge] : nil;

    if (platformShouldPlaySound(notificationData))
        content.get().sound = [UNNotificationSound defaultSound];

    auto notificationCenterBundleIdentifier = platformNotificationCenterBundleIdentifier(identifier.pushPartition);
    content.get().icon = [UNNotificationIcon iconForApplicationIdentifier:notificationCenterBundleIdentifier.get()];

    NSString *notificationSourceForDisplay = nil;

#if PLATFORM(IOS)
    const auto& webClipIdentifier = identifier.pushPartition;
    RetainPtr webClip = [UIWebClip webClipWithIdentifier:webClipIdentifier.createNSString().get()];
    notificationSourceForDisplay = [webClip title];
#endif

ALLOW_NONLITERAL_FORMAT_BEGIN
    content.get().subtitle = adoptNS([[NSString alloc] initWithFormat:WEB_UI_STRING("from %@", "Web Push Notification string to indicate the name of the Web App/Web Site a notification was sent from, such as 'from Wikipedia'").createNSString().get(), notificationSourceForDisplay]).get();
ALLOW_NONLITERAL_FORMAT_END

    content.get().userInfo = retainPtr(notificationData.dictionaryRepresentation()).get();

    RetainPtr request = [UNNotificationRequest requestWithIdentifier:createNSString(notificationData.notificationID.toString()).get() content:content.get() trigger:nil];
    RetainPtr<UNUserNotificationCenter> center = adoptNS([[m_userNotificationCenterClass.get() alloc] initWithBundleIdentifier:notificationCenterBundleIdentifier.get()]);
    if (!center)
        RELEASE_LOG_ERROR(Push, "Failed to instantiate UNUserNotificationCenter center");

    UNNotificationCategory *category = [UNNotificationCategory categoryWithIdentifier:@"webpushdCategory" actions:@[] intentIdentifiers:@[] options:UNNotificationCategoryOptionCustomDismissAction];
    center.get().notificationCategories = [NSSet setWithObject:category];

    auto blockPtr = makeBlockPtr([identifier = crossThreadCopy(identifier), scope = crossThreadCopy(notificationData.serviceWorkerRegistrationURL.string()), completionHandler = WTF::move(completionHandler)](NSError *error) mutable {
        WorkQueue::mainSingleton().dispatch([identifier = crossThreadCopy(identifier), scope = crossThreadCopy(scope), error = RetainPtr { error }, completionHandler = WTF::move(completionHandler)] mutable {
            if (error)
                RELEASE_LOG_ERROR(Push, "Failed to add notification request: %{public}@", error.get());
            else
                WebPushDaemon::singleton().didShowNotification(identifier, scope);
            completionHandler();
        });
    });

    [center addNotificationRequest:request.get() withCompletionHandler:blockPtr.get()];
}

void WebPushDaemon::getNotifications(PushClientConnection& connection, const URL& registrationURL, const String& tag, CompletionHandler<void(std::expected<Vector<WebCore::NotificationData>, WebCore::ExceptionData>&&)>&& completionHandler)
{
    auto origin = SecurityOriginData::fromURL(registrationURL);
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return completionHandler(Vector<WebCore::NotificationData> { });
    }
    auto identifier = WTF::move(*maybeIdentifier);

    auto placeholderBundleIdentifier = platformNotificationCenterBundleIdentifier(identifier.pushPartition);
    RetainPtr center = adoptNS([[m_userNotificationCenterClass.get() alloc] initWithBundleIdentifier:placeholderBundleIdentifier.get()]);

    auto blockPtr = makeBlockPtr([identifier = crossThreadCopy(identifier), registrationURL = crossThreadCopy(registrationURL), tag = crossThreadCopy(tag), completionHandler = WTF::move(completionHandler)](NSArray<UNNotification *> *notifications) mutable {
        ensureOnMainRunLoop([identifier = crossThreadCopy(identifier), notifications = RetainPtr { notifications }, registrationURL = crossThreadCopy(WTF::move(registrationURL)), tag = crossThreadCopy(WTF::move(tag)), completionHandler = WTF::move(completionHandler)] mutable {
            Vector<WebCore::NotificationData> notificationDatas;
            for (UNNotification *notification in notifications.get()) {
                auto notificationData = WebCore::NotificationData::fromDictionary(retainPtr(notification.request.content.userInfo).get());
                if (!notificationData) {
                    RELEASE_LOG_ERROR(Push, "WebPushDaemon::getNotifications error: skipping notification with invalid Notification userInfo for subscription %{public}s", makeUTF8CString(identifier.debugDescription()));
                    continue;
                }

                if ((!tag.isEmpty() && notificationData->tag != tag) || notificationData->serviceWorkerRegistrationURL != registrationURL)
                    continue;

                notificationDatas.append(*notificationData);
            }
            RELEASE_LOG(Push, "WebPushDaemon::getNotifications: returned %zu notifications for subscription %{public}s", notificationDatas.size(), makeUTF8CString(identifier.debugDescription()));
            completionHandler(notificationDatas);
        });
    });

    [center getDeliveredNotificationsWithCompletionHandler:blockPtr.get()];
}

void WebPushDaemon::cancelNotification(PushClientConnection& connection, WebCore::SecurityOriginData&& origin, const WTF::UUID& notificationID)
{
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return;
    }
    auto identifier = WTF::move(*maybeIdentifier);

    auto placeholderBundleIdentifier = platformNotificationCenterBundleIdentifier(identifier.pushPartition);
    RetainPtr center = adoptNS([[m_userNotificationCenterClass.get() alloc] initWithBundleIdentifier:placeholderBundleIdentifier.get()]);

    RetainPtr identifiers = @[ createNSString(notificationID.toString()).get() ];
    [center removePendingNotificationRequestsWithIdentifiers:identifiers.get()];
    [center removeDeliveredNotificationsWithIdentifiers:identifiers.get()];
}

void WebPushDaemon::getPushPermissionState(PushClientConnection& connection, const WebCore::SecurityOriginData& origin, CompletionHandler<void(WebCore::PushPermissionState)>&& replySender)
{
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return replySender(WebCore::PushPermissionState::Denied);
    }
    auto identifier = WTF::move(*maybeIdentifier);

#if PLATFORM(IOS)
    if (identifier.pushPartition.isEmpty()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Denied push permission since no pushPartition specified");
        return replySender(WebCore::PushPermissionState::Denied);
    }

    const auto& webClipIdentifier = identifier.pushPartition;
    RetainPtr webClip = [UIWebClip webClipWithIdentifier:webClipIdentifier.createNSString().get()];
    auto webClipOrigin = WebCore::SecurityOriginData::fromURL(URL { [webClip pageURL] });

    if (origin.isNull() || origin.isOpaque() || origin != webClipOrigin) {
        WEBPUSHDAEMON_RELEASE_LOG(Push, "Denied push permission because web clip origin %{sensitive}s does not match expected origin %{sensitive}s", makeUTF8CString(webClipOrigin.toString()), makeUTF8CString(origin.toString()));
        return replySender(WebCore::PushPermissionState::Denied);
    }
#endif

    RetainPtr notificationCenterBundleIdentifier = platformNotificationCenterBundleIdentifier(identifier.pushPartition);
    RetainPtr center = adoptNS([[m_userNotificationCenterClass.get() alloc] initWithBundleIdentifier:notificationCenterBundleIdentifier.get()]);

    auto blockPtr = makeBlockPtr([originString = crossThreadCopy(origin.toString()), replySender = WTF::move(replySender)](UNNotificationSettings *settings) mutable {
        auto permissionState = [](UNAuthorizationStatus status) {
            switch (status) {
            case UNAuthorizationStatusNotDetermined: return WebCore::PushPermissionState::Prompt;
            case UNAuthorizationStatusDenied: return WebCore::PushPermissionState::Denied;
            case UNAuthorizationStatusAuthorized: return WebCore::PushPermissionState::Granted;
            default: return WebCore::PushPermissionState::Prompt;
            }
        }(settings.authorizationStatus);
        RELEASE_LOG(Push, "getPushPermissionState for %{sensitive}s with result: %u", makeUTF8CString(originString), static_cast<unsigned>(permissionState));

        WorkQueue::mainSingleton().dispatch([replySender = WTF::move(replySender), permissionState] mutable {
            replySender(permissionState);
        });
    });

    [center getNotificationSettingsWithCompletionHandler:blockPtr.get()];
}

void WebPushDaemon::requestPushPermission(PushClientConnection& connection, const WebCore::SecurityOriginData& origin, CompletionHandler<void(bool)>&& replySender)
{
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(origin);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(origin.toString()));
        return replySender(false);
    }
    auto identifier = WTF::move(*maybeIdentifier);

#if PLATFORM(IOS)
    if (identifier.pushPartition.isEmpty()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Denied push permission since no pushPartition specified");
        return replySender(false);
    }

    const auto& webClipIdentifier = identifier.pushPartition;
    RetainPtr webClip = [UIWebClip webClipWithIdentifier:webClipIdentifier.createNSString().get()];
    auto webClipOrigin = WebCore::SecurityOriginData::fromURL(URL { [webClip pageURL] });

    if (origin.isNull() || origin.isOpaque() || origin != webClipOrigin) {
        WEBPUSHDAEMON_RELEASE_LOG(Push, "Denied push permission because web clip origin %{sensitive}s does not match expected origin %{sensitive}s", makeUTF8CString(webClipOrigin.toString()), makeUTF8CString(origin.toString()));
        return replySender(false);
    }
#endif

    RetainPtr notificationCenterBundleIdentifier = platformNotificationCenterBundleIdentifier(identifier.pushPartition);
    RetainPtr center = adoptNS([[m_userNotificationCenterClass.get() alloc] initWithBundleIdentifier:notificationCenterBundleIdentifier.get()]);
    UNAuthorizationOptions options = UNAuthorizationOptionBadge | UNAuthorizationOptionAlert | UNAuthorizationOptionSound;

    auto blockPtr = makeBlockPtr([originString = crossThreadCopy(origin.toString()), replySender = WTF::move(replySender)](BOOL granted, NSError *error) mutable {
        if (error)
            RELEASE_LOG_ERROR(Push, "Failed to request push permission for %{sensitive}s: %{public}@", makeUTF8CString(originString), error);
        else
            RELEASE_LOG(Push, "Requested push permission for %{sensitive}s with result: %d", makeUTF8CString(originString), granted);

        WorkQueue::mainSingleton().dispatch([replySender = WTF::move(replySender), granted] mutable {
            replySender(granted);
        });
    });

    [center requestAuthorizationWithOptions:options completionHandler:blockPtr.get()];
}

void WebPushDaemon::setAppBadge(PushClientConnection& connection, WebCore::SecurityOriginData&& badgeOriginData, std::optional<uint64_t> appBadge)
{
    auto maybeIdentifier = connection.subscriptionSetIdentifierForOrigin(badgeOriginData);
    if (!maybeIdentifier) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "No web clip associated with origin %{sensitive}s", makeUTF8CString(badgeOriginData.toString()));
        return;
    }

    auto identifier = WTF::move(*maybeIdentifier);
    URL appPageURL;

#if PLATFORM(IOS)
    auto webClipIdentifier = identifier.pushPartition;
    RetainPtr webClip = [UIWebClip webClipWithIdentifier:webClipIdentifier.createNSString().get()];
    appPageURL = [webClip pageURL];
#elif PLATFORM(MAC)
    // FIXME: Establish the app page URL for Mac apps here
#endif

    if (!appPageURL.isEmpty()) {
        auto badgeOrigin = badgeOriginData.securityOrigin();
        auto appOrigin = WebCore::SecurityOrigin::create(appPageURL);
        if (!badgeOrigin->isSameSiteAs(appOrigin.get()))
            return;
    }

#if PLATFORM(IOS)
    RetainPtr state = adoptNS([[UISApplicationState alloc] initWithBundleIdentifier:platformNotificationCenterBundleIdentifier(identifier.pushPartition).get()]);
    state.get().badgeValue = appBadge ? [NSNumber numberWithUnsignedLongLong:*appBadge] : nil;
#elif PLATFORM(MAC)
    String bundleIdentifier = identifier.pushPartition.isEmpty() ? connection.hostAppCodeSigningIdentifier() : identifier.pushPartition;
    RetainPtr center = adoptNS([[m_userNotificationCenterClass.get() alloc]  initWithBundleIdentifier:bundleIdentifier.createNSString().get()]);
    if (!center)
        return;

    RetainPtr content = adoptNS([UNMutableNotificationContent new]);
    content.get().badge = appBadge ? [NSNumber numberWithLongLong:*appBadge] : nil;
    RetainPtr request = [UNNotificationRequest requestWithIdentifier:retainPtr(NSUUID.UUID.UUIDString).get() content:content.get() trigger:nil];
    RetainPtr debugDescription = identifier.debugDescription().createNSString().get();
    [center addNotificationRequest:request.get() withCompletionHandler:^(NSError *error) {
        if (error) {
            RELEASE_LOG_ERROR(Push, "Error attempting to set badge count for web app %{public}@", debugDescription.get());
            return;
        }

        RELEASE_LOG(Push, "%{public}s badge count for web app %{public}@", appBadge ? "Set" : "Reset", debugDescription.get());
    }];
#endif // PLATFORM(MAC)
}

void WebPushDaemon::getAppBadgeForTesting(PushClientConnection& connection, CompletionHandler<void(std::optional<uint64_t>)>&& completionHandler)
{
#if PLATFORM(IOS)
    UNUSED_PARAM(connection);
    completionHandler(std::nullopt);
#else
    RELEASE_ASSERT(m_userNotificationCenterClass.get() == _WKMockUserNotificationCenter.class);

    String bundleIdentifier = connection.pushPartitionIfExists().isEmpty() ? connection.hostAppCodeSigningIdentifier() : connection.pushPartitionIfExists();
    RetainPtr center = adoptNS([[_WKMockUserNotificationCenter alloc] initWithBundleIdentifier:bundleIdentifier.createNSString().get()]);
    RetainPtr<NSNumber> centerBadge = [center getAppBadgeForTesting];

    if (centerBadge)
        completionHandler([centerBadge unsignedLongLongValue]);
    else
        completionHandler(std::nullopt);
#endif
}

#endif // HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

void WebPushDaemon::setBuiltInNotificationsEnabledForTesting(PushClientConnection& connection, bool enabled, CompletionHandler<void()>&& completionHandler)
{
    if (!connection.hostAppHasPushInjectEntitlement() || !m_usingMockPushService) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Ignoring request to change built-in notifications for testing");
        return completionHandler();
    }

    m_builtInNotificationsEnabled = enabled;
    completionHandler();
}

void WebPushDaemon::getBuiltInNotificationsEnabledForTesting(PushClientConnection&, CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler(m_builtInNotificationsEnabled);
}

void WebPushDaemon::setProtocolVersionForTesting(PushClientConnection& connection, unsigned version, CompletionHandler<void()>&& completionHandler)
{
    s_protocolVersion = version;
    completionHandler();
}

bool WebPushDaemon::enqueueNotificationClick(const PushSubscriptionSetIdentifier& identifier, WebCore::NotificationData&& notificationData)
{
    // Only clicks on persistent notifications, which have a service worker registration to handle them, are queued.
    // FIXME: Deliver clicks on non-persistent notifications to the web process that showed them.
    if (!notificationData.serviceWorkerRegistrationURL.isValid()) {
        RELEASE_LOG_ERROR(Push, "Dropping click on a notification without a valid service worker registration URL for %{public}s", makeUTF8CString(identifier.debugDescription()));
        return false;
    }

#if PLATFORM(MAC)
    ensureIncomingPushTransaction();
    removeExpiredNotificationClicks();
    if (m_pendingNotificationClicks.size() >= WebKit::WebPushD::maximumPendingNotificationClicks) {
        RELEASE_LOG_ERROR(Push, "Too many pending notification clicks, dropping the oldest");
        m_pendingNotificationClicks.removeFirst();
    }
    m_pendingNotificationClicks.append({ identifier, WTF::move(notificationData), MonotonicTime::now() + notificationClickLifetime() });
    RELEASE_LOG(Push, "Queued notification click for %{public}s, %zu pending", makeUTF8CString(identifier.debugDescription()), m_pendingNotificationClicks.size());

    launchClientToProcessPendingWork(identifier, ShouldActivateClient::Yes);
    return true;
#else
    RELEASE_LOG_ERROR(Push, "Dropping notification click for %{public}s: no way to wake the app on this platform", makeUTF8CString(identifier.debugDescription()));
    return false;
#endif
}

void WebPushDaemon::getPendingNotificationClicks(PushClientConnection& connection, CompletionHandler<void(Vector<WebCore::NotificationData>&&)>&& replySender)
{
    removeExpiredNotificationClicks();

    Vector<WebCore::NotificationData> result;
    Deque<PendingNotificationClick> remainingClicks;

    while (!m_pendingNotificationClicks.isEmpty()) {
        auto pendingClick = m_pendingNotificationClicks.takeFirst();
        if (connectionMatchesPendingWork(connection, pendingClick.identifier))
            result.append(WTF::move(pendingClick.notificationData));
        else
            remainingClicks.append(WTF::move(pendingClick));
    }

    m_pendingNotificationClicks = WTF::move(remainingClicks);
    WEBPUSHDAEMON_RELEASE_LOG(Push, "Fetched %zu notification clicks, %zu remaining", result.size(), m_pendingNotificationClicks.size());

    replySender(WTF::move(result));

    releaseIncomingPushTransactionIfIdle();
}

void WebPushDaemon::injectNotificationClickForTesting(PushClientConnection& connection, WebCore::NotificationData&& notificationData, CompletionHandler<void(bool)>&& replySender)
{
    if (!connection.hostAppHasPushInjectEntitlement()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Attempting to inject a notification click from an unentitled process");
        return replySender(false);
    }

    if (connection.hostAppCodeSigningIdentifier().isEmpty()) {
        WEBPUSHDAEMON_RELEASE_LOG_ERROR(Push, "Cannot inject a notification click without a target app bundle identifier");
        return replySender(false);
    }

    PushSubscriptionSetIdentifier identifier { .bundleIdentifier = connection.hostAppCodeSigningIdentifier(), .pushPartition = connection.pushPartitionIfExists(), .dataStoreIdentifier = connection.dataStoreIdentifier() };
    replySender(enqueueNotificationClick(identifier, WTF::move(notificationData)));
}

void WebPushDaemon::setServiceWorkerOriginIsBeingInspected(const WebCore::SecurityOriginData& origin, bool isInspected)
{
    auto result = m_inspectedServiceWorkerOrigins.add(origin, 0);

    if (!isInspected) {
        auto count = --result.iterator->value;
        if (count <= 0)
            m_inspectedServiceWorkerOrigins.remove(result.iterator);
        RELEASE_LOG(Push, "Service worker for origin %{sensitive}s no longer being inspected (inspection count = %d)", makeUTF8CString(origin.toString()), count);
    } else {
        auto count = ++result.iterator->value;
        RELEASE_LOG(Push, "Service worker for origin %{sensitive}s is being inspected (inspection count = %d); suspending silent push enforcement", makeUTF8CString(origin.toString()), count);
    }
}

} // namespace WebPushD

#endif // ENABLE(WEB_PUSH_NOTIFICATIONS)
