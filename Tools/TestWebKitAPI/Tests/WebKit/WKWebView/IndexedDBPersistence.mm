/*
 * Copyright (C) 2016-2022 Apple Inc. All rights reserved.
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

#import "Helpers/DeprecatedGlobalValues.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/WebKit.h>
#import <wtf/RetainPtr.h>

TEST(IndexedDB, IndexedDBObjectStoreIdentifiersMustNotBeReused)
{
    RetainPtr websiteDataTypes = adoptNS([[NSSet alloc] initWithArray:@[WKWebsiteDataTypeIndexedDBDatabases]]);
    auto *dataStore = TestWebKitAPI::Util::temporaryPersistentDataStore();
    readyToContinue = false;
    [dataStore removeDataOfTypes:websiteDataTypes.get() modifiedSince:[NSDate distantPast] completionHandler:^() {
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:dataStore];
    RetainPtr webView1 = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView1 synchronouslyLoadHTMLString:@"<html></html>" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    NSString *createScript = @"return await new Promise((resolve, reject) => { "
        "let request = indexedDB.open('pocdb', 1); "
        "request.onupgradeneeded = (event) => { "
        "    let db = event.target.result; "
        "    for (let i = 0; i < 5; i++) "
        "        db.createObjectStore('store' + i); "
        "}; "
        "request.onsuccess = () => resolve('created'); "
        "request.onerror = () => reject(request.error.name); "
        "});";

    EXPECT_WK_STREQ(@"created", [webView1 objectByCallingAsyncFunction:createScript withArguments:nil error:nullptr]);
    auto pidA = [webView1 _webProcessIdentifier];

    webView1 = nil;
    [configuration.get().websiteDataStore _terminateNetworkProcess];

    RetainPtr webView2 = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView2 synchronouslyLoadHTMLString:@"<html></html>" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    auto pidB = [webView2 _webProcessIdentifier];
    EXPECT_NE(pidA, pidB);

    NSString *reuseScript = @"return await new Promise((resolve, reject) => { "
        "let request = indexedDB.open('pocdb', 2); "
        "request.onupgradeneeded = (event) => { "
        "    let db = event.target.result; "
        "    let transaction = event.target.transaction; "
        "    let handles = []; "
        "    for (let name of Array.from(db.objectStoreNames)) { "
        "        handles.push(transaction.objectStore(name)); "
        "        db.deleteObjectStore(name); "
        "    } "
        "    for (let k = 0; k < 20; k++) { "
        "        db.createObjectStore('throwaway' + k); "
        "        db.deleteObjectStore('throwaway' + k); "
        "    } "
        "    resolve(handles.map((store) => store.name).sort().join(',')); "
        "}; "
        "request.onsuccess = () => resolve('no-upgrade'); "
        "request.onerror = () => reject(request.error.name); "
        "});";

    NSError *error = nil;
    id result = [webView2 objectByCallingAsyncFunction:reuseScript withArguments:nil error:&error];
    EXPECT_NULL(error);
    EXPECT_WK_STREQ(@"store0,store1,store2,store3,store4", result);
}
