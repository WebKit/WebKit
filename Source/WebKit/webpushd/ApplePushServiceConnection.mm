/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#import "ApplePushServiceConnection.h"

#if HAVE(APPLE_PUSH_SERVICE_URL_TOKEN_SUPPORT)

#import <pal/cocoa/SPIConstants.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/WeakPtr.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/darwin/DispatchExtras.h>

@interface _WKAPSConnectionDelegate : NSObject<APSConnectionDelegate> {
    WeakPtr<WebPushD::ApplePushServiceConnection> _connection;
}
@end

@implementation _WKAPSConnectionDelegate

- (instancetype)initWithConnection:(WebPushD::ApplePushServiceConnection *)connection
{
    if ((self = [super init]))
        _connection = connection;
    return self;
}

- (void)connection:(APSConnection *)connection didReceivePublicToken:(NSData *)publicToken
{
    UNUSED_PARAM(connection);
    RELEASE_ASSERT(isMainRunLoop());

    if (RefPtr connection = _connection.get(); connection && publicToken.length)
        connection->didReceivePublicToken(makeVector(publicToken));
}

- (void)connection:(APSConnection *)connection didReceiveIncomingMessage:(APSIncomingMessage *)message
{
    UNUSED_PARAM(connection);
    RELEASE_ASSERT(isMainRunLoop());

    if (RefPtr connection = _connection.get())
        connection->didReceivePushMessage(retainPtr(message.topic).get(), retainPtr(message.userInfo).get());
}

@end

namespace WebPushD {

ApplePushServiceConnection::ApplePushServiceConnection(StringImpl* incomingPushServiceName)
{
    lazyInitialize(m_connection, adoptNS([[APSConnection alloc] initWithEnvironmentName:PAL::APSEnvironmentProduction namedDelegatePort:createNSString(incomingPushServiceName).get() queue:mainDispatchQueueSingleton()]));
    RetainPtr delegate = adoptNS([[_WKAPSConnectionDelegate alloc] initWithConnection:this]);
    lazyInitialize(m_delegate, RetainPtr { delegate });
    [m_connection setDelegate:delegate.get()];
}

ApplePushServiceConnection::~ApplePushServiceConnection()
{
    [m_connection setDelegate:nil];
}

static RetainPtr<APSURLTokenInfo> makeTokenInfo(StringImpl* topic, const Vector<uint8_t>& vapidPublicKey)
{
    return adoptNS([[APSURLTokenInfo alloc] initWithTopic:createNSString(topic).get() vapidPublicKey:toNSData(borrow(vapidPublicKey)->span()).get()]);
}

void ApplePushServiceConnection::subscribe(StringImpl* topic, const Vector<uint8_t>& vapidPublicKey, SubscribeHandler&& subscribeHandler)
{
    RELEASE_ASSERT(isMainRunLoop());

    // Stash the completion handler away and look it up by id so that we can ensure it gets destructed on the main thread. If we move the handler and capture it in the Obj-C block, it might get destructed on a secondary thread since this completion block moves between different dispatch queues in the APS implementation.
    auto identifier = ++m_handlerIdentifier;
    m_subscribeHandlers.add(identifier, WTF::move(subscribeHandler));

    [m_connection requestURLTokenForInfo:makeTokenInfo(topic, vapidPublicKey).get() completion:makeBlockPtr([weakThis = WeakPtr { *this }, identifier] (APSURLToken *token, NSError *error) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        auto handler = protectedThis->m_subscribeHandlers.take(identifier);
        handler(retainPtr(token.tokenURL).get(), error);
    }).get()];
}

void ApplePushServiceConnection::unsubscribe(StringImpl* topic, const Vector<uint8_t>& vapidPublicKey, UnsubscribeHandler&& unsubscribeHandler)
{
    RELEASE_ASSERT(isMainRunLoop());

    // See subscribe for why we stash the handler into a map.
    auto identifier = ++m_handlerIdentifier;
    m_unsubscribeHandlers.add(identifier, WTF::move(unsubscribeHandler));

    [m_connection invalidateURLTokenForInfo:makeTokenInfo(topic, vapidPublicKey).get() completion:makeBlockPtr([weakThis = WeakPtr { *this }, identifier] (BOOL success, NSError *error) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        auto handler = protectedThis->m_unsubscribeHandlers.take(identifier);
        handler(success, error);
    }).get()];
}

Vector<RefPtr<StringImpl>> ApplePushServiceConnection::enabledTopics()
{
    return makeVector<RefPtr<StringImpl>>(retainPtr([m_connection enabledTopics]).get());
}

Vector<RefPtr<StringImpl>> ApplePushServiceConnection::ignoredTopics()
{
    return makeVector<RefPtr<StringImpl>>(retainPtr([m_connection ignoredTopics]).get());
}

Vector<RefPtr<StringImpl>> ApplePushServiceConnection::opportunisticTopics()
{
    return makeVector<RefPtr<StringImpl>>(retainPtr([m_connection opportunisticTopics]).get());
}

Vector<RefPtr<StringImpl>> ApplePushServiceConnection::nonWakingTopics()
{
    return makeVector<RefPtr<StringImpl>>(retainPtr([m_connection nonWakingTopics]).get());
}

void ApplePushServiceConnection::setEnabledTopics(Vector<RefPtr<StringImpl>>&& topics)
{
    [m_connection _setEnabledTopics:createNSArray(WTF::move(topics)).get()];
}

void ApplePushServiceConnection::setIgnoredTopics(Vector<RefPtr<StringImpl>>&& topics)
{
    [m_connection _setIgnoredTopics:createNSArray(WTF::move(topics)).get()];
}

void ApplePushServiceConnection::setOpportunisticTopics(Vector<RefPtr<StringImpl>>&& topics)
{
    [m_connection _setOpportunisticTopics:createNSArray(WTF::move(topics)).get()];
}

void ApplePushServiceConnection::setNonWakingTopics(Vector<RefPtr<StringImpl>>&& topics)
{
    [m_connection _setNonWakingTopics:createNSArray(WTF::move(topics)).get()];
}

void ApplePushServiceConnection::setTopicLists(TopicLists&& topicLists)
{
    [m_connection setEnabledTopics:createNSArray(WTF::move(topicLists.enabledTopics)).get() ignoredTopics:createNSArray(WTF::move(topicLists.ignoredTopics)).get() opportunisticTopics:createNSArray(WTF::move(topicLists.opportunisticTopics)).get() nonWakingTopics:createNSArray(WTF::move(topicLists.nonWakingTopics)).get()];
}

} // namespace WebPushD

#endif // HAVE(APPLE_PUSH_SERVICE_URL_TOKEN_SUPPORT)
