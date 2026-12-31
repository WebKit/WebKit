/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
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
#import "WebCoreThread.h"

#if PLATFORM(IOS_FAMILY)

#import "WebCoreThreadInternal.h"
#import "WebCoreThreadMessage.h"
#import <Foundation/NSInvocation.h>
#import <mutex>
#import <pthread.h>
#import <wtf/Assertions.h>
#import <wtf/RunLoop.h>
#import <wtf/ThreadSpecific.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

// WebCore always runs on the main thread. The functions below are kept for binary compatibility
// with clients that were written for the WebThread, and behave as if it is not running.

@implementation NSObject(WebCoreThreadAdditions)

- (void)releaseOnMainThread {
    if ([NSThread isMainThread])
        [self release];
    else
        [self performSelectorOnMainThread:@selector(release) withObject:nil waitUntilDone:NO];
}

@end

WEBCORE_EXPORT volatile bool webThreadShouldYield;
WEBCORE_EXPORT volatile unsigned webThreadDelegateMessageScopeCount = 0;

void WebThreadAdoptAndRelease(id obj)
{
    [obj release];
}

void WebCoreObjCDeallocOnWebThread(Class)
{
}

void WebThreadCallDelegate(NSInvocation* invocation)
{
    [invocation invoke];
}

void WebThreadCallDelegateAsync(NSInvocation* invocation)
{
    ASSERT(invocation);
    [invocation invoke];
}

void WebThreadRunOnMainThread(void(^delegateBlock)())
{
    ASSERT(pthread_main_np());
    delegateBlock();
}

void WebThreadPostNotification(NSString* name, id object, id userInfo)
{
    if (pthread_main_np())
        [[NSNotificationCenter defaultCenter] postNotificationName:name object:object userInfo:checked_objc_cast<NSDictionary>(userInfo)];
    else {
        RunLoop::mainSingleton().dispatch([name = retainPtr(name), object = retainPtr(object), userInfo = retainPtr(userInfo)] {
            [[NSNotificationCenter defaultCenter] postNotificationName:name.get() object:object.get() userInfo:checked_objc_cast<NSDictionary>(userInfo)];
        });
    }
}

// Note: despite the name, returns an autoreleased object.
NSInvocation* WebThreadMakeNSInvocation(id target, SEL selector)
{
    NSMethodSignature* signature = [target methodSignatureForSelector:selector];
    ASSERT(signature);
    if (signature) {
        NSInvocation* invocation = [NSInvocation invocationWithMethodSignature:signature];
        [invocation setSelector:selector];
        [invocation setTarget:target];
        [invocation retainArguments];
        return invocation;
    }
    return nil;
}

static ThreadSpecific<WebThreadContext, WTF::CanBeGCThread::True>* threadContext;
WebThreadContext* WebThreadCurrentContext(void)
{
    static std::once_flag flag;
    std::call_once(flag, [] {
        threadContext = new ThreadSpecific<WebThreadContext, WTF::CanBeGCThread::True>();
    });
    return *threadContext;
}

void WebThreadLock(void)
{
}

void WebThreadUnlock(void)
{
}

void WebThreadLockFromAnyThread(void)
{
}

void WebThreadLockFromAnyThreadNoLog(void)
{
}

void WebThreadUnlockFromAnyThread(void)
{
}

void WebThreadUnlockGuardForMail(void)
{
}

bool WebThreadIsLocked(void)
{
    // Clients assert that the lock is held after calling WebThreadLock().
    return true;
}

bool WebThreadIsLockedOrDisabled(void)
{
    return true;
}

bool WebThreadIsLockedOrDisabledInMainOrWebThread(void)
{
    return true;
}

void WebThreadLockPushModal(void)
{
}

void WebThreadLockPopModal(void)
{
}

NSRunLoop* WebThreadNSRunLoop(void)
{
    return [NSRunLoop currentRunLoop];
}

void WebThreadEnable(void)
{
}

bool WebThreadIsEnabled(void)
{
    return false;
}

bool WebThreadIsCurrent(void)
{
    return false;
}

bool WebThreadNotCurrent(void)
{
    return false;
}

#endif // PLATFORM(IOS_FAMILY)
