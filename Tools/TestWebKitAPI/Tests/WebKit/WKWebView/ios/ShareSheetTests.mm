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

#if PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <LinkPresentation/LinkPresentation.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKActivatedElementInfo.h>
#import <WebKit/_WKElementAction.h>
#import <wtf/BlockPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

@interface ShareSheetObserver : NSObject<WKUIDelegatePrivate>
@property (nonatomic) BlockPtr<NSArray *(_WKActivatedElementInfo *, NSArray *)> presentationHandler;
@property (nonatomic) BlockPtr<void(NSArray *)> activityItemsHandler;
@end

@implementation ShareSheetObserver

- (NSArray *)_webView:(WKWebView *)webView actionsForElement:(_WKActivatedElementInfo *)element defaultActions:(NSArray<_WKElementAction *> *)defaultActions
{
    return _presentationHandler ? _presentationHandler(element, defaultActions) : defaultActions;
}

- (void)_webView:(WKWebView *)webView willShareActivityItems:(NSArray *)activityItems
{
    if (_activityItemsHandler)
        _activityItemsHandler(activityItems);
}

@end

namespace TestWebKitAPI {

#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)

static void showShareSheet(WKWebView *webView, ShareSheetObserver *observer, CGPoint location)
{
    __block RetainPtr<_WKElementAction> copyAction;
    __block RetainPtr<_WKActivatedElementInfo> copyElement;
    __block bool done = false;
    [observer setPresentationHandler:^(_WKActivatedElementInfo *element, NSArray *actions) {
        copyElement = element;
        for (_WKElementAction *action in actions) {
            if (action.type == _WKElementActionTypeShare)
                copyAction = action;
        }
        done = true;
        return @[ copyAction.get() ];
    }];
    [webView _simulateLongPressActionAtLocation:location];
    TestWebKitAPI::Util::run(&done);

    EXPECT_TRUE(!!copyAction);
    EXPECT_TRUE(!!copyElement);
    [copyAction runActionWithElementInfo:copyElement.get()];
}

// rdar://142903525 (REGRESSION(iOS 18): TestWebKitAPI.ShareSheetTests.ShareImgElementWithBase64URL (api-test) is a flaky crash on iOS (285929))
#if PLATFORM(IOS)
TEST(ShareSheetTests, DISABLED_ShareImgElementWithBase64URL)
#else
TEST(ShareSheetTests, ShareImgElementWithBase64URL)
#endif
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr observer = adoptNS([[ShareSheetObserver alloc] init]);
    [webView setUIDelegate:observer.get()];
    [webView synchronouslyLoadTestPageNamed:@"img-with-base64-url"];

    __block bool done = false;
    [observer setActivityItemsHandler:^(NSArray *activityItems) {
        EXPECT_EQ(1UL, activityItems.count);
        NSURL *url = [activityItems objectAtIndex:0];
        EXPECT_WK_STREQ("Shared Image.png", url.lastPathComponent);
        done = true;
    }];

    showShareSheet(webView.get(), observer.get(), CGPointMake(100, 100));
    TestWebKitAPI::Util::run(&done);
}

TEST(ShareSheetTests, ShareAnchorElementAsURL)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr observer = adoptNS([[ShareSheetObserver alloc] init]);
    [webView setUIDelegate:observer.get()];
    [webView synchronouslyLoadTestPageNamed:@"link-and-input"];

    __block bool done = false;
    [observer setActivityItemsHandler:^(NSArray *activityItems) {
        EXPECT_EQ(1UL, activityItems.count);
        EXPECT_WK_STREQ("https://www.apple.com/", [[activityItems objectAtIndex:0] absoluteString]);
        done = true;
    }];

    showShareSheet(webView.get(), observer.get(), CGPointMake(100, 100));
    TestWebKitAPI::Util::run(&done);
}

static RetainPtr<LPLinkMetadata> linkMetadataForFileSharedByWebPage(NSString *fileCreationScript)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr observer = adoptNS([[ShareSheetObserver alloc] init]);
    [webView setUIDelegate:observer.get()];
    [webView synchronouslyLoadHTMLString:@"<body></body>" baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    [webView objectByEvaluatingJavaScript:[fileCreationScript stringByAppendingString:@"; true"]];

    __block RetainPtr<LPLinkMetadata> metadata;
    __block bool done = false;
    [observer setActivityItemsHandler:^(NSArray *activityItems) {
        EXPECT_EQ(1UL, activityItems.count);
        id<UIActivityItemSource> item = activityItems.firstObject;
        EXPECT_TRUE([item respondsToSelector:@selector(activityViewControllerLinkMetadata:)]);
        RetainPtr activityViewController = adoptNS([[UIActivityViewController alloc] initWithActivityItems:activityItems applicationActivities:nil]);
        metadata = [item activityViewControllerLinkMetadata:activityViewController.get()];
        done = true;
    }];

    [webView objectByEvaluatingJavaScriptWithUserGesture:@"navigator.share({ files: [window.sharedFile] }); true"];
    TestWebKitAPI::Util::run(&done);
    return metadata;
}

static NSString *scriptCreatingImageFileNamed(NSString *fileName)
{
    return [NSString stringWithFormat:@""
        "const canvas = document.createElement('canvas');"
        "canvas.width = 1024;"
        "canvas.height = 256;"
        "const context = canvas.getContext('2d');"
        "context.fillStyle = 'red';"
        "context.fillRect(0, 0, canvas.width, canvas.height);"
        "const bytes = Uint8Array.from(atob(canvas.toDataURL('image/png').split(',')[1]), c => c.charCodeAt(0));"
        "window.sharedFile = new File([bytes], '%@', { type: 'image/png' });", fileName];
}

static RetainPtr<UIImage> thumbnailForLinkMetadata(LPLinkMetadata *metadata)
{
    RetainPtr imageProvider = [metadata imageProvider];
    EXPECT_EQ(imageProvider.get(), [metadata iconProvider]);
    if (!imageProvider)
        return nil;

    __block RetainPtr<UIImage> thumbnail;
    __block bool done = false;
    [imageProvider loadObjectOfClass:UIImage.class completionHandler:^(id<NSItemProviderReading> object, NSError *error) {
        EXPECT_NULL(error);
        thumbnail = dynamic_objc_cast<UIImage>(object);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    return thumbnail;
}

TEST(ShareSheetTests, ShareImageFileShowsThumbnail)
{
    RetainPtr metadata = linkMetadataForFileSharedByWebPage(scriptCreatingImageFileNamed(@"red.png"));
    EXPECT_NOT_NULL(metadata);

    RetainPtr thumbnail = thumbnailForLinkMetadata(metadata.get());
    EXPECT_NOT_NULL(thumbnail);
    EXPECT_EQ(512, [thumbnail size].width * [thumbnail scale]);
    EXPECT_EQ(128, [thumbnail size].height * [thumbnail scale]);
}

TEST(ShareSheetTests, ShareImageFileWithNonImageNameShowsNoThumbnail)
{
    RetainPtr metadata = linkMetadataForFileSharedByWebPage(scriptCreatingImageFileNamed(@"red.pdf"));
    EXPECT_NOT_NULL(metadata);
    EXPECT_NULL(thumbnailForLinkMetadata(metadata.get()));
}

TEST(ShareSheetTests, ShareNonImageFileShowsNoThumbnail)
{
    RetainPtr metadata = linkMetadataForFileSharedByWebPage(@"window.sharedFile = new File(['Hello world'], 'hello.txt', { type: 'text/plain' });");
    EXPECT_NOT_NULL(metadata);
    EXPECT_NULL(thumbnailForLinkMetadata(metadata.get()));
}

TEST(ShareSheetTests, ShareUndecodableImageFileShowsNoThumbnail)
{
    RetainPtr metadata = linkMetadataForFileSharedByWebPage(@"window.sharedFile = new File(['This is not a PNG file'], 'broken.png', { type: 'image/png' });");
    EXPECT_NOT_NULL(metadata);
    EXPECT_NULL(thumbnailForLinkMetadata(metadata.get()));
}

#endif // !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
