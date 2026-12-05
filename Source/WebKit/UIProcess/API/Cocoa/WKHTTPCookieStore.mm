/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#import "WKHTTPCookieStoreInternal.h"

#import <WebCore/Cookie.h>
#import <WebCore/HTTPCookieAcceptPolicy.h>
#import <WebCore/HTTPCookieAcceptPolicyCocoa.h>
#import <pal/spi/cf/CFNetworkSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Lock.h>
#import <wtf/MainThread.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/URL.h>
#import <wtf/WorkQueue.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

#if PLATFORM(IOS_FAMILY)
static RetainPtr<NSHTTPCookie> clearCookiePartitionPropertyIfNeeded(RetainPtr<NSHTTPCookie>&& cookie, bool isCookiePartitioningEnabled)
{
#if ENABLE(OPT_IN_PARTITIONED_COOKIES) && defined(CFN_COOKIE_ACCEPTS_POLICY_PARTITION) && CFN_COOKIE_ACCEPTS_POLICY_PARTITION
    if (!cookie)
        return cookie;

    if (!isCookiePartitioningEnabled)
        return cookie;

    if (!cookie.get()._storagePartition)
        return cookie;

    RetainPtr properties = checked_objc_cast<NSMutableDictionary>(adoptNS([[cookie properties] mutableCopy]));
    [properties removeObjectForKey:@"StoragePartition"];
    return [NSHTTPCookie cookieWithProperties:properties.get()];
#else
    UNUSED_PARAM(isCookiePartitioningEnabled);
    return cookie;
#endif
}
#endif

static NSArray<NSHTTPCookie *> *coreCookiesToNSCookies(const Vector<WebCore::Cookie>& coreCookies, bool isCookiePartitioningEnabled)
{
    return createNSArray(coreCookies, [isCookiePartitioningEnabled] (auto& cookie) -> NSHTTPCookie * {
#if PLATFORM(IOS_FAMILY)
        if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::ExposePartitionFromWKHTTPCookieStoreAPI) && WTF::IOSApplication::isTableau())
            return clearCookiePartitionPropertyIfNeeded(cookie.createNSHTTPCookie(), isCookiePartitioningEnabled).autorelease();
#else
        UNUSED_PARAM(isCookiePartitioningEnabled);
#endif

        return cookie.createNSHTTPCookie().autorelease();
    }).autorelease();
}

static WorkQueue& cookieConversionQueueSingleton()
{
    static NeverDestroyed<Ref<WorkQueue>> queue = WorkQueue::create("com.apple.WebKit.WKHTTPCookieStoreCookieConversion"_s);
    return queue.get();
}

static CompletionHandler<void(Vector<WebCore::Cookie>&&)> makeCookieConversionHandler(bool isOptInCookiePartitioningEnabled, void (^completionHandler)(NSArray<NSHTTPCookie *> *))
{
    return { [isOptInCookiePartitioningEnabled, handler = makeBlockPtr(completionHandler)](Vector<WebCore::Cookie>&& cookies) mutable {
        assertIsCurrent(cookieConversionQueueSingleton());
        RetainPtr nsCookies = coreCookiesToNSCookies(cookies, isOptInCookiePartitioningEnabled);
        RunLoop::mainSingleton().dispatch([handler = WTF::move(handler), nsCookies = WTF::move(nsCookies)] {
            handler.get()(nsCookies.get());
        });
    }, CompletionHandlerCallThread::AnyThread };
}

@interface WKHTTPCookieStore ()
- (void)_notifyObserversOfCookieChange;
@end

class WKHTTPCookieStoreObserver : public API::HTTPCookieStoreObserver {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(WKHTTPCookieStoreObserver);
public:
    static Ref<WKHTTPCookieStoreObserver> create()
    {
        return adoptRef(*new WKHTTPCookieStoreObserver);
    }

private:
    WKHTTPCookieStoreObserver() = default;

    void cookiesDidChange(API::HTTPCookieStore& cookieStore) final
    {
        [protect(wrapper(cookieStore)) _notifyObserversOfCookieChange];
    }
};

@implementation WKHTTPCookieStore {
    Lock _observersLock;
    RetainPtr<NSHashTable> _observers WTF_GUARDED_BY_LOCK(_observersLock);
    RefPtr<WKHTTPCookieStoreObserver> _registeredObserver;
}

WK_OBJECT_DISABLE_DISABLE_KVC_IVAR_ACCESS;

WK_OBJECT_DEALLOC_ON_MAIN_THREAD(WKHTTPCookieStore);

- (void)dealloc
{
    if (RefPtr registeredObserver = _registeredObserver)
        protect(*_cookieStore)->unregisterObserver(*registeredObserver);

    SUPPRESS_UNCOUNTED_ARG _cookieStore->API::HTTPCookieStore::~HTTPCookieStore();

    [super dealloc];
}

- (void)getAllCookies:(void (^)(NSArray<NSHTTPCookie *> *))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf getAllCookies:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->cookies(makeCookieConversionHandler(protect(*_cookieStore)->isOptInCookiePartitioningEnabled(), completionHandler), &cookieConversionQueueSingleton());
}

- (void)setCookie:(NSHTTPCookie *)cookie completionHandler:(void (^)(void))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), cookie = protect(cookie), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf setCookie:cookie completionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->setCookies({ cookie }, [handler = adoptNS([completionHandler copy])]() {
        auto rawHandler = (void (^)())handler.get();
        if (rawHandler)
            rawHandler();
    });

}

static std::optional<WebCore::Cookie> makeVectorElement(const WebCore::Cookie*, id arrayElement)
{
    if (NSHTTPCookie *nsCookie = dynamic_objc_cast<NSHTTPCookie>(arrayElement))
        return WebCore::Cookie { nsCookie };

    return std::nullopt;
}

- (void)setCookies:(NSArray<NSHTTPCookie *> *)cookies completionHandler:(void (^)(void))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), cookies = adoptNS([[NSArray alloc] initWithArray:cookies]), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf setCookies:cookies completionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->setCookies(makeVector<WebCore::Cookie>(cookies), [completionHandler = makeBlockPtr(completionHandler)]() {
        completionHandler();
    });
}

- (void)deleteCookie:(NSHTTPCookie *)cookie completionHandler:(void (^)(void))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), cookie = protect(cookie), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf deleteCookie:cookie completionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->deleteCookie(cookie, [handler = adoptNS([completionHandler copy])]() {
        auto rawHandler = (void (^)())handler.get();
        if (rawHandler)
            rawHandler();
    });
}

- (void)addObserver:(id<WKHTTPCookieStoreObserver>)observer
{
    {
        Locker locker { _observersLock };
        if (!_observers)
            _observers = adoptNS([[NSHashTable alloc] initWithOptions:NSPointerFunctionsWeakMemory | NSPointerFunctionsObjectPointerPersonality capacity:0]);
        [_observers addObject:observer];
    }
    [self _updateObserverRegistration];
}

- (void)removeObserver:(id<WKHTTPCookieStoreObserver>)observer
{
    {
        Locker locker { _observersLock };
        [_observers removeObject:observer];
    }
    [self _updateObserverRegistration];
}

- (BOOL)_hasObservers
{
    RetainPtr<id> observer;
    {
        Locker locker { _observersLock };
        observer = [_observers anyObject];
    }
    return !!observer;
}

- (void)_updateObserverRegistration
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self)] {
            [strongSelf _updateObserverRegistration];
        });
        return;
    }

    if ([self _hasObservers]) {
        if (_registeredObserver)
            return;
        Ref registeredObserver = WKHTTPCookieStoreObserver::create();
        protect(*_cookieStore)->registerObserver(registeredObserver);
        _registeredObserver = WTF::move(registeredObserver);
        return;
    }

    if (RefPtr registeredObserver = std::exchange(_registeredObserver, nullptr))
        protect(*_cookieStore)->unregisterObserver(*registeredObserver);
}

- (void)_notifyObserversOfCookieChange
{
    Vector<RetainPtr<id>> observers;
    {
        Locker locker { _observersLock };
        observers = makeVector<RetainPtr<id>>([_observers allObjects]);
    }

    for (RetainPtr observer : observers) {
        if ([observer respondsToSelector:@selector(cookiesDidChangeInCookieStore:)])
            [observer cookiesDidChangeInCookieStore:self];
    }
}

NODELETE static WebCore::HTTPCookieAcceptPolicy toHTTPCookieAcceptPolicy(WKCookiePolicy wkCookiePolicy)
{
    switch (wkCookiePolicy) {
    case WKCookiePolicyAllow:
        return WebCore::HTTPCookieAcceptPolicy::OnlyFromMainDocumentDomain;
    case WKCookiePolicyDisallow:
        return WebCore::HTTPCookieAcceptPolicy::Never;
    }
    ASSERT_NOT_REACHED();
}

NODELETE static WKCookiePolicy toWKCookiePolicy(WebCore::HTTPCookieAcceptPolicy policy)
{
    switch (policy) {
    case WebCore::HTTPCookieAcceptPolicy::OnlyFromMainDocumentDomain:
        return WKCookiePolicyAllow;
    case WebCore::HTTPCookieAcceptPolicy::Never:
        return WKCookiePolicyDisallow;
    case WebCore::HTTPCookieAcceptPolicy::AlwaysAccept:
    case WebCore::HTTPCookieAcceptPolicy::ExclusivelyFromMainDocumentDomain:
        return WKCookiePolicyAllow;
    }
}

- (void)setCookiePolicy:(WKCookiePolicy)policy completionHandler:(void (^)(void))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), policy, completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf setCookiePolicy:policy completionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->setHTTPCookieAcceptPolicy(toHTTPCookieAcceptPolicy(policy), [completionHandler = makeBlockPtr(completionHandler)] {
        if (completionHandler)
            completionHandler.get()();
    });
}

- (void)getCookiePolicy:(void (^)(WKCookiePolicy))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf getCookiePolicy:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->getHTTPCookieAcceptPolicy([completionHandler = makeBlockPtr(completionHandler)] (WebCore::HTTPCookieAcceptPolicy policy) {
        completionHandler(toWKCookiePolicy(policy));
    });
}

- (void)getCookiesForURL:(NSURL *)url completionHandler:(void (^)(NSArray<NSHTTPCookie *> *))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), url = protect(url), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf getCookiesForURL:url completionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->cookiesForURL(url, makeCookieConversionHandler(protect(*_cookieStore)->isOptInCookiePartitioningEnabled(), completionHandler), &cookieConversionQueueSingleton());
}
#pragma mark WKObject protocol implementation

- (API::Object&)_apiObject
{
    return *_cookieStore;
}

@end

@implementation WKHTTPCookieStore (WKPrivate)

- (void)_getCookiesForURL:(NSURL *)url completionHandler:(void (^)(NSArray<NSHTTPCookie *> *))completionHandler
{
    [self getCookiesForURL:url completionHandler:completionHandler];
}

- (void)_setCookieAcceptPolicy:(NSHTTPCookieAcceptPolicy)policy completionHandler:(void (^)())completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), policy, completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf _setCookieAcceptPolicy:policy completionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->setHTTPCookieAcceptPolicy(WebCore::toHTTPCookieAcceptPolicy(policy), [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler.get()();
    });
}

- (void)_flushCookiesToDiskWithCompletionHandler:(void(^)(void))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf _flushCookiesToDiskWithCompletionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->flushCookies([completionHandler = makeBlockPtr(completionHandler)]() {
        completionHandler();
    });
}

#if !TARGET_OS_IPHONE

- (void)_setCookies:(NSArray<NSHTTPCookie *> *)cookies completionHandler:(void (^)(void))completionHandler
{
    if (!RunLoop::isMain()) {
        callOnMainRunLoop([strongSelf = protect(self), cookies = adoptNS([[NSArray alloc] initWithArray:cookies]), completionHandler = makeBlockPtr(completionHandler)] {
            [strongSelf _setCookies:cookies completionHandler:completionHandler.get()];
        });
        return;
    }

    protect(*_cookieStore)->setCookies(makeVector<WebCore::Cookie>(cookies), [completionHandler = makeBlockPtr(completionHandler)]() {
        completionHandler();
    });
}

#endif

@end
