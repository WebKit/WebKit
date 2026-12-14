/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#import "Helpers/cocoa/TestNavigationDelegate.h"
#import <sys/types.h>

@class WKWebsiteDataStore;

namespace TestWebKitAPI {

bool processStillRunning(pid_t);
bool waitForProcessExitWithoutSpinningRunLoop(pid_t);
void runFunctionsDispatchedToMainRunLoop();

// Waits until the NetworkProcess has no WebProcess connections for the data store. The
// NetworkProcess removes a connection during NetworkConnectionToWebProcess::didClose(), so any
// message didClose() sends to the UIProcess (such as a replacement worker request) arrives before
// this returns.
bool waitForNetworkProcessToCloseAllWebProcessConnections(WKWebsiteDataStore *);

} // namespace TestWebKitAPI

NS_HEADER_AUDIT_BEGIN(nullability, sendability)

// When hasCrashHandler is NO, does not respond to the termination selector so WebKit uses its
// default crash handling.
NS_SWIFT_UI_ACTOR
@interface CrashCountingNavigationDelegate : TestNavigationDelegate

- (instancetype)initWithCrashHandler:(BOOL)hasCrashHandler;
- (instancetype)init;

@property (nonatomic, readonly) NSUInteger crashCount;
@property (nonatomic, readonly) _WKProcessTerminationReason lastCrashReason;
@property (nonatomic, readonly) NSUInteger didStartProvisionalNavigationCount;
@property (nonatomic, readonly) NSUInteger didFinishNavigationCount;

@end

NS_HEADER_AUDIT_END(nullability, sendability)
