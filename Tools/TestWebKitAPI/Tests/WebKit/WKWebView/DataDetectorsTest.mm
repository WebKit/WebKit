/*
 * Copyright (C) 2019-2026 Apple Inc. All rights reserved.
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

#if ENABLE(DATA_DETECTION)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewConfiguration.h>
#import <wtf/text/WTFString.h>

#if PLATFORM(MAC)
#import "InstanceMethodSwizzler.h"
#import <objc/runtime.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#endif

namespace TestWebKitAPI {

static RetainPtr<TestWKWebView> webViewWithDataDetectorTypes(WKDataDetectorTypes types, NSString *html)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().dataDetectorTypes = types;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadHTMLString:html];
    return webView;
}

static bool waitForDataDetectorLink(TestWKWebView *webView)
{
    // Detection finishes after the load on macOS.
    return Util::waitFor([&] {
        return [webView stringByEvaluatingJavaScript:@"document.querySelectorAll('a[x-apple-data-detectors=true]').length"].intValue > 0;
    });
}

TEST(DataDetectorTests, LoadWKWebViewWithDataDetectorTypePhoneNumber)
{
    NSString *const phoneNumber = @"(555) 867-5309";

    RetainPtr webView = webViewWithDataDetectorTypes(WKDataDetectorTypePhoneNumber, [NSString stringWithFormat:@"<!DOCTYPE><html><head></head><body><p>Call Jenny at %@</p></body></html>", phoneNumber]);
    ASSERT_TRUE(waitForDataDetectorLink(webView.get()));

    // Ensure that the phone number is linked by Data Detectors.
    NSString *linkCount = [webView stringByEvaluatingJavaScript:@"document.querySelectorAll('a').length"];
    EXPECT_EQ(1, linkCount.intValue);
    NSString *linkText = [webView stringByEvaluatingJavaScript:@"document.querySelectorAll('a')[0].innerText"];
    EXPECT_WK_STREQ(phoneNumber, linkText);
    NSString *linkURL = [webView stringByEvaluatingJavaScript:@"document.querySelectorAll('a')[0].href"];
    NSString *expectedLinkURL = [NSString stringWithFormat:@"tel:%@", [phoneNumber stringByAddingPercentEncodingWithAllowedCharacters:[NSCharacterSet whitespaceCharacterSet].invertedSet]];
    EXPECT_WK_STREQ(expectedLinkURL, linkURL);
}

static NSString *const phoneNumberAndLinkHTML = @"<body><p>Call (555) 867-5309</p><p>Visit webkit.org</p></body>";

static RetainPtr<NSArray<NSString *>> dataDetectorLinkURLs(TestWKWebView *webView)
{
    return [webView objectByEvaluatingJavaScript:@"[...document.querySelectorAll('a[x-apple-data-detectors=true]')].map(a => a.href)"];
}

TEST(DataDetectorTests, PhoneNumberAndLinkBecomeLinks)
{
    RetainPtr webView = webViewWithDataDetectorTypes(WKDataDetectorTypePhoneNumber | WKDataDetectorTypeLink, phoneNumberAndLinkHTML);
    ASSERT_TRUE(Util::waitFor([&] {
        return [dataDetectorLinkURLs(webView.get()) count] == 2;
    }));

    RetainPtr urls = dataDetectorLinkURLs(webView.get());
    EXPECT_TRUE([urls containsObject:@"tel:(555)%20867-5309"]);
    // Whether a bare domain becomes an http: or https: link is up to the system data detectors.
    EXPECT_TRUE([urls containsObject:@"https://webkit.org/"] || [urls containsObject:@"http://webkit.org/"]);
}

TEST(DataDetectorTests, OnlyTheRequestedTypesAreDetected)
{
    RetainPtr webView = webViewWithDataDetectorTypes(WKDataDetectorTypePhoneNumber, phoneNumberAndLinkHTML);
    ASSERT_TRUE(waitForDataDetectorLink(webView.get()));

    EXPECT_TRUE([dataDetectorLinkURLs(webView.get()) isEqualToArray:@[ @"tel:(555)%20867-5309" ]]);
}

// Data that has no URL of its own: an address, a date in the future, a shipment tracking number and a flight number.
struct DataWithoutURL {
    WKDataDetectorTypes type;
    NSString *text;
    NSString *detectedText;
};

static const DataWithoutURL address { WKDataDetectorTypeAddress, @"1 Apple Park Way, Cupertino, CA 95014", @"1 Apple Park Way" };
static const DataWithoutURL calendarEvent { WKDataDetectorTypeCalendarEvent, @"Let's meet on March 3, 2099 at 10:30 AM.", @"March 3, 2099" };
static const DataWithoutURL trackingNumber { WKDataDetectorTypeTrackingNumber, @"Your UPS tracking number is 1Z999AA10123456784.", @"1Z999AA10123456784" };
static const DataWithoutURL flightNumber { WKDataDetectorTypeFlightNumber, @"I'm on United flight 920 tomorrow.", @"flight 920" };

static RetainPtr<TestWKWebView> webViewWithDetectedData(const DataWithoutURL& data)
{
    return webViewWithDataDetectorTypes(data.type, [NSString stringWithFormat:@"<body style='margin: 0'><p>%@</p></body>", data.text]);
}

static void expectDataDetectorLink(const DataWithoutURL& data)
{
    RetainPtr webView = webViewWithDetectedData(data);
    ASSERT_TRUE(waitForDataDetectorLink(webView.get()));

    EXPECT_EQ(1, [webView stringByEvaluatingJavaScript:@"document.querySelectorAll('a').length"].intValue);
    EXPECT_TRUE([[webView stringByEvaluatingJavaScript:@"document.querySelector('a').innerText"] containsString:data.detectedText]);
    EXPECT_TRUE([[webView stringByEvaluatingJavaScript:@"document.querySelector('a').href"] hasPrefix:@"x-apple-data-detectors:"]);

    // Nothing is detected without the type.
    RetainPtr webViewWithoutType = webViewWithDataDetectorTypes(WKDataDetectorTypePhoneNumber, [NSString stringWithFormat:@"<body><p>%@</p></body>", data.text]);
    Util::runFor(0.5_s);
    EXPECT_EQ(0, [webViewWithoutType stringByEvaluatingJavaScript:@"document.querySelectorAll('a').length"].intValue);
}

TEST(DataDetectorTests, AddressBecomesLink)
{
    expectDataDetectorLink(address);
}

TEST(DataDetectorTests, CalendarEventBecomesLink)
{
    expectDataDetectorLink(calendarEvent);
}

TEST(DataDetectorTests, TrackingNumberBecomesLink)
{
    expectDataDetectorLink(trackingNumber);
}

TEST(DataDetectorTests, FlightNumberBecomesLink)
{
    expectDataDetectorLink(flightNumber);
}

#if PLATFORM(MAC) && ENABLE(REVEAL)

static void expectClickShowsDataDetectorMenu(const DataWithoutURL& data)
{
    __block bool didShowMenu = false;
    __block CGRect elementBounds = CGRectNull;
    InstanceMethodSwizzler showContextMenuSwizzler {
        NSClassFromString(@"WKRevealItemPresenter"),
        NSSelectorFromString(@"showContextMenu"),
        imp_implementationWithBlock(^(NSObject *presenter) {
            elementBounds = [checked_objc_cast<NSValue>([presenter valueForKey:@"frameInView"]) rectValue];
            didShowMenu = true;
        })
    };

    RetainPtr webView = webViewWithDetectedData(data);
    ASSERT_TRUE(waitForDataDetectorLink(webView.get()));
    RetainPtr pageURL = [webView URL];

    RetainPtr<NSArray<NSNumber *>> bounds = [webView objectByEvaluatingJavaScript:@"(() => { const r = document.querySelector('a').getBoundingClientRect(); return [r.x, r.y, r.width, r.height]; })()"];
    auto linkRect = CGRectMake([bounds.get()[0] doubleValue], [bounds.get()[1] doubleValue], [bounds.get()[2] doubleValue], [bounds.get()[3] doubleValue]);
    [webView sendClickAtPoint:[webView convertPoint:CGPointMake(CGRectGetMidX(linkRect), CGRectGetMidY(linkRect)) toView:nil]];

    ASSERT_TRUE(Util::runFor(&didShowMenu, 5_s));
    EXPECT_LE(std::abs(CGRectGetMinX(elementBounds) - CGRectGetMinX(linkRect)), 1);
    EXPECT_LE(std::abs(CGRectGetMinY(elementBounds) - CGRectGetMinY(linkRect)), 1);

    // Clicking the link doesn't navigate.
    EXPECT_WK_STREQ([pageURL absoluteString], [[webView URL] absoluteString]);
}

TEST(DataDetectorTests, ClickingAddressShowsDataDetectorMenu)
{
    expectClickShowsDataDetectorMenu(address);
}

TEST(DataDetectorTests, ClickingCalendarEventShowsDataDetectorMenu)
{
    expectClickShowsDataDetectorMenu(calendarEvent);
}

TEST(DataDetectorTests, ClickingTrackingNumberShowsDataDetectorMenu)
{
    expectClickShowsDataDetectorMenu(trackingNumber);
}

TEST(DataDetectorTests, ClickingFlightNumberShowsDataDetectorMenu)
{
    expectClickShowsDataDetectorMenu(flightNumber);
}

#endif // PLATFORM(MAC) && ENABLE(REVEAL)

} // namespace TestWebKitAPI

#endif // ENABLE(DATA_DETECTION)
