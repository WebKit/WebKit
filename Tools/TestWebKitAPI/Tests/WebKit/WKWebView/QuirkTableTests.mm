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

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "InstanceMethodSwizzler.h"
#import <pal/cocoa/SPIConstants.h>
#import <wtf/BlockPtr.h>
#import <wtf/RunLoop.h>

#import <pal/cocoa/WebPrivacySoftLink.h>

namespace TestWebKitAPI {

// navigator.userAgentData only exists on pages that match a row with NeedsNavigatorUserAgentDataQuirk, which makes it
// a convenient way to observe, from JavaScript, which quirk table the web process is using.
static NSString * const quirkHost = @"quirk-table-test.example";

static NSString *quirkTableJSON(NSString *host)
{
    return [NSString stringWithFormat:@"{ \"quirks\": [ { \"matches\": [\"*://%@/*\"], \"behaviors\": [ { \"id\": \"NeedsNavigatorUserAgentDataQuirk\" } ] } ] }", host];
}

static RetainPtr<NSData> s_quirkTableData;
static RetainPtr<NSError> s_quirkTableError;
static unsigned s_requestCount;
static bool s_holdCompletion;
static BlockPtr<void()> s_heldCompletion;
static bool s_didApplyResponse;

static IMP makeQuirkTableRequestHandler()
{
    return imp_implementationWithBlock([](WPResources *, WPResourceRequestOptions *, void(^completion)(NSData *, NSError *)) {
        ++s_requestCount;
        auto respond = makeBlockPtr([completion = makeBlockPtr(completion)] {
            completion(s_quirkTableData.get(), s_quirkTableError.get());
            s_didApplyResponse = true;
        });
        if (s_holdCompletion) {
            s_heldCompletion = respond;
            return;
        }
        RunLoop::mainSingleton().dispatch([respond] {
            respond();
        });
    });
}

class QuirkTableRequestSwizzler {
    WTF_MAKE_NONCOPYABLE(QuirkTableRequestSwizzler);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(QuirkTableRequestSwizzler);
public:
    QuirkTableRequestSwizzler()
    {
        s_quirkTableData = nil;
        s_quirkTableError = nil;
        s_requestCount = 0;
        s_holdCompletion = false;
        s_heldCompletion = nullptr;
        s_didApplyResponse = false;
        m_swizzler = makeUnique<InstanceMethodSwizzler>(
            PAL::getWPResourcesClassSingleton(),
            @selector(requestQuirkTable:completionHandler:),
            makeQuirkTableRequestHandler()
        );
    }

    ~QuirkTableRequestSwizzler()
    {
        s_heldCompletion = nullptr;
        s_quirkTableData = nil;
        s_quirkTableError = nil;
    }

    // Makes WebPrivacy announce a new quirk table, and waits for the response to have been handled.
    void deliver(NSString *json)
    {
        s_quirkTableData = [json dataUsingEncoding:NSUTF8StringEncoding];
        s_quirkTableError = nil;
        notifyAndWait();
    }

    void deliverError()
    {
        s_quirkTableData = nil;
        s_quirkTableError = [NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorNotConnectedToInternet userInfo:nil];
        notifyAndWait();
    }

    static void postNotification()
    {
        [[NSNotificationCenter defaultCenter] postNotificationName:PAL::WPResourceDataChangedNotificationName object:nil userInfo:@{ PAL::WPNotificationUserInfoResourceTypeKey : @(WPResourceTypeQuirkTable) }];
    }

private:
    void notifyAndWait()
    {
        s_didApplyResponse = false;
        postNotification();
        Util::run(&s_didApplyResponse);
    }

    std::unique_ptr<InstanceMethodSwizzler> m_swizzler;
};

static bool supportsQuirkTableRequests()
{
    return PAL::isWebPrivacyFrameworkAvailable()
        && [PAL::getWPResourcesClassSingleton() instancesRespondToSelector:@selector(requestQuirkTable:completionHandler:)];
}

// Loads the page again, so that the quirks for it are resolved with the table the web process has now.
static bool hasNavigatorUserAgentData(TestWKWebView *webView)
{
    RetainPtr baseURL = adoptNS([[NSURL alloc] initWithString:[NSString stringWithFormat:@"https://%@/", quirkHost]]);
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><body></body>" baseURL:baseURL.get()];
    return [[webView objectByEvaluatingJavaScript:@"'userAgentData' in navigator"] boolValue];
}

TEST(QuirkTableTests, DownloadedTableReachesRunningWebProcess)
{
    if (!supportsQuirkTableRequests())
        return;

    QuirkTableRequestSwizzler swizzler;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);

    // Start from a table that doesn't mention the host, and keep the same web process for the rest of the test.
    swizzler.deliver(quirkTableJSON(@"unrelated.example"));
    EXPECT_FALSE(hasNavigatorUserAgentData(webView.get()));

    swizzler.deliver(quirkTableJSON(quirkHost));
    EXPECT_TRUE(hasNavigatorUserAgentData(webView.get()));

    swizzler.deliver(quirkTableJSON(@"unrelated.example"));
    EXPECT_FALSE(hasNavigatorUserAgentData(webView.get()));
}

TEST(QuirkTableTests, DownloadedTableUsedByNewWebProcess)
{
    if (!supportsQuirkTableRequests())
        return;

    QuirkTableRequestSwizzler swizzler;
    swizzler.deliver(quirkTableJSON(quirkHost));

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);
    EXPECT_TRUE(hasNavigatorUserAgentData(webView.get()));
}

TEST(QuirkTableTests, UnusableDownloadsKeepCurrentTable)
{
    if (!supportsQuirkTableRequests())
        return;

    QuirkTableRequestSwizzler swizzler;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);

    swizzler.deliver(quirkTableJSON(quirkHost));
    ASSERT_TRUE(hasNavigatorUserAgentData(webView.get()));

    swizzler.deliverError();
    EXPECT_TRUE(hasNavigatorUserAgentData(webView.get()));

    swizzler.deliver(@"this is not a quirk table");
    EXPECT_TRUE(hasNavigatorUserAgentData(webView.get()));

    swizzler.deliver(@"{ \"quirks\": [] }");
    EXPECT_TRUE(hasNavigatorUserAgentData(webView.get()));

    // A table with some rows that fail to parse still installs the rows that did.
    swizzler.deliver([NSString stringWithFormat:@"{ \"quirks\": [ { \"matches\": [\"*://bad.example/*\"], \"notARealField\": true, \"behaviors\": [ { \"id\": \"NeedsNavigatorUserAgentDataQuirk\" } ] }, { \"matches\": [\"*://%@/*\"], \"behaviors\": [ { \"id\": \"NeedsNavigatorUserAgentDataQuirk\" } ] } ] }", quirkHost]);
    EXPECT_TRUE(hasNavigatorUserAgentData(webView.get()));

    swizzler.deliver(quirkTableJSON(@"unrelated.example"));
    EXPECT_FALSE(hasNavigatorUserAgentData(webView.get()));
}

TEST(QuirkTableTests, UpdatesWhileARequestIsPendingAreCoalesced)
{
    if (!supportsQuirkTableRequests())
        return;

    QuirkTableRequestSwizzler swizzler;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);

    // Let any request made while the web view's process pool started up settle before counting.
    swizzler.deliver(quirkTableJSON(@"unrelated.example"));
    ASSERT_FALSE(hasNavigatorUserAgentData(webView.get()));

    s_quirkTableData = [quirkTableJSON(quirkHost) dataUsingEncoding:NSUTF8StringEncoding];
    s_holdCompletion = true;
    s_requestCount = 0;
    s_didApplyResponse = false;

    QuirkTableRequestSwizzler::postNotification();
    QuirkTableRequestSwizzler::postNotification();
    Util::spinRunLoop(10);
    EXPECT_EQ(s_requestCount, 1u);
    EXPECT_FALSE(s_didApplyResponse);
    EXPECT_FALSE(hasNavigatorUserAgentData(webView.get()));

    s_holdCompletion = false;
    s_heldCompletion();
    EXPECT_TRUE(s_didApplyResponse);
    EXPECT_TRUE(hasNavigatorUserAgentData(webView.get()));
    EXPECT_EQ(s_requestCount, 1u);
}

} // namespace TestWebKitAPI

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
