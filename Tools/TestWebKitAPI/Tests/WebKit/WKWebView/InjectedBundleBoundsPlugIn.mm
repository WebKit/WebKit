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

#import "config.h"

#import <JavaScriptCore/JavaScriptCore.h>
#import <WebKit/WKBundleRangeHandlePrivate.h>
#import <WebKit/WKType.h>
#import <WebKit/WKWebProcessPlugIn.h>
#import <WebKit/WKWebProcessPlugInBrowserContextController.h>
#import <WebKit/WKWebProcessPlugInFrame.h>
#import <WebKit/WKWebProcessPlugInLoadDelegate.h>
#import <WebKit/WKWebProcessPlugInNodeHandle.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>

// Exposes the bounds that the injected bundle API reports for nodes and ranges to the page's script, so tests can
// read them in any frame, including frames in another web process.
@interface InjectedBundleBoundsPlugIn : NSObject <WKWebProcessPlugIn, WKWebProcessPlugInLoadDelegate>
@end

static NSArray<NSNumber *> *arrayFromRect(CGRect rect)
{
    return @[ @(rect.origin.x), @(rect.origin.y), @(rect.size.width), @(rect.size.height) ];
}

@implementation InjectedBundleBoundsPlugIn

- (void)webProcessPlugIn:(WKWebProcessPlugInController *)plugInController didCreateBrowserContextController:(WKWebProcessPlugInBrowserContextController *)browserContextController
{
    browserContextController.loadDelegate = self;
}

- (void)webProcessPlugInBrowserContextController:(WKWebProcessPlugInBrowserContextController *)controller didClearWindowObjectForFrame:(WKWebProcessPlugInFrame *)frame inScriptWorld:(WKWebProcessPlugInScriptWorld *)scriptWorld
{
    JSContext *context = [frame jsContextForWorld:scriptWorld];

    RetainPtr<id> elementBoundsBlock = makeBlockPtr(^(JSValue *element) {
        RetainPtr handle = [WKWebProcessPlugInNodeHandle nodeHandleWithJSValue:element inContext:[JSContext currentContext]];
        return arrayFromRect([handle elementBounds]);
    }).get();
    context[@"elementBoundsFromInjectedBundle"] = elementBoundsBlock.get();

    RetainPtr<id> rangeBoundsBlock = makeBlockPtr(^(JSValue *range) {
        JSGlobalContextRef globalContext = [JSContext currentContext].JSGlobalContextRef;
        WKBundleRangeHandleRef handle = WKBundleRangeHandleCreate(globalContext, JSValueToObject(globalContext, range.JSValueRef, nullptr));
        WKRect rect = WKBundleRangeHandleGetBoundingRectInWindowCoordinates(handle);
        WKRelease(handle);
        return arrayFromRect(CGRectMake(rect.origin.x, rect.origin.y, rect.size.width, rect.size.height));
    }).get();
    context[@"rangeBoundingRectInWindowCoordinatesFromInjectedBundle"] = rangeBoundsBlock.get();
}

@end
