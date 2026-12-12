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

#include <wtf/Platform.h>

#if defined(__cplusplus) && (!PLATFORM(COCOA) || !__has_feature(modules))

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import <Foundation/Foundation.h>
#import <WebKit/WKContentRuleList.h>
#import <WebKit/WKContentRuleListStore.h>
#import <wtf/RetainPtr.h>
#import <wtf/Scope.h>
#import <wtf/text/ASCIILiteral.h>

namespace TestWebKitAPI {

inline constexpr auto loadScriptFunction =
    "function loadScript(path) {"
    "    return new Promise(resolve => {"
    "        const script = document.createElement('script');"
    "        script.async = true;"
    "        script.src = path;"
    "        script.onload = () => resolve('loaded');"
    "        script.onerror = () => resolve('blocked');"
    "        document.head.appendChild(script);"
    "    });"
    "}"_s;

inline RetainPtr<WKContentRuleList> compileBlockingContentRuleList(NSString *identifier, NSString *urlFilter)
{
    RetainPtr storeURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
    auto cleanupStoreDirectory = makeScopeExit([storeURL] {
        [[NSFileManager defaultManager] removeItemAtURL:storeURL.get() error:nil];
    });
    RetainPtr store = [WKContentRuleListStore storeWithURL:storeURL.get()];
    NSString *source = [NSString stringWithFormat:@"[{\"trigger\":{\"url-filter\":\"%@\"},\"action\":{\"type\":\"block\"}}]", urlFilter];
    __block RetainPtr<WKContentRuleList> ruleList;
    __block bool done = false;
    [store compileContentRuleListForIdentifier:identifier encodedContentRuleList:source completionHandler:^(WKContentRuleList *compiledRuleList, NSError *error) {
        EXPECT_NULL(error);
        ruleList = compiledRuleList;
        done = true;
    }];
    Util::run(&done);
    return ruleList;
}

} // namespace TestWebKitAPI

#endif
