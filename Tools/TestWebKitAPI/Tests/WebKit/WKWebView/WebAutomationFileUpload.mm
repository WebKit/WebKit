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

#if ENABLE(REMOTE_INSPECTOR)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <wtf/RetainPtr.h>

namespace TestWebKitAPI {

static NSString *fileUploadJSONString(id object)
{
    return adoptNS([[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:object options:0 error:nil] encoding:NSUTF8StringEncoding]).autorelease();
}

static id fileUploadJSONObject(NSString *string)
{
    return [NSJSONSerialization JSONObjectWithData:[string dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
}

class WebAutomationFileUpload : public testing::Test {
public:
    void SetUp() override
    {
        RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
        m_session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
        [m_session setSessionIdentifier:@"FileUploadTest"];

        m_processPool = adoptNS([WKProcessPool new]);
        [m_processPool _setAutomationSession:m_session.get()];

        m_messages = adoptNS([NSMutableArray new]);
#if ENABLE(WEBDRIVER_BIDI)
        m_bidiMessages = adoptNS([NSMutableArray new]);
#endif
        [m_session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
            NSDictionary *automationMessage = fileUploadJSONObject(message);
            [m_messages addObject:automationMessage];
#if ENABLE(WEBDRIVER_BIDI)
            if ([automationMessage[@"method"] isEqualToString:@"Automation.bidiMessageSent"])
                [m_bidiMessages addObject:fileUploadJSONObject(automationMessage[@"params"][@"message"])];
#endif
            m_didReceiveMessage = true;
        }];

        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        [configuration setProcessPool:m_processPool.get()];
        [configuration _setControlledByAutomation:YES];

        m_webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
        m_pageMessages = adoptNS([NSMutableArray new]);
        [m_webView performAfterReceivingAnyMessage:^(NSString *message) {
            [m_pageMessages addObject:message];
            m_didReceiveMessage = true;
        }];
        [m_webView synchronouslyLoadHTMLString:@"<!DOCTYPE html>"
            "<input type=file id=single><input type=file id=other><input type=file id=multiple multiple>"
            "<script>"
            "window.results = { };"
            "for (const input of document.querySelectorAll('input')) {"
            "    input.addEventListener('change', () => {"
            "        results[input.id] = Array.from(input.files, file => file.name);"
            "        webkit.messageHandlers.testHandler.postMessage(input.id);"
            "    });"
            "    input.addEventListener('cancel', () => {"
            "        results[input.id] = 'cancel';"
            "        webkit.messageHandlers.testHandler.postMessage(input.id);"
            "    });"
            "}"
            "</script>"];

        m_handle = [m_session _registerWebViewForTesting:m_webView.get()];
        ASSERT_NOT_NULL(m_handle.get());

        m_directory = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSUUID UUID].UUIDString];
        [[NSFileManager defaultManager] createDirectoryAtPath:m_directory.get() withIntermediateDirectories:YES attributes:nil error:nil];
    }

    void TearDown() override
    {
        [m_webView performAfterReceivingAnyMessage:^(NSString *) { }];
        [m_session _setMessageToFrontendHandlerForTesting:nil];
        [m_processPool _setAutomationSession:nil];
        [[NSFileManager defaultManager] removeItemAtPath:m_directory.get() error:nil];
    }

    NSString *createFile(NSString *name)
    {
        NSString *path = [m_directory stringByAppendingPathComponent:name];
        [[@"file" dataUsingEncoding:NSUTF8StringEncoding] writeToFile:path atomically:YES];
        return path;
    }

    template<typename Condition>
    void waitUntil(Condition&& condition)
    {
        while (!condition()) {
            m_didReceiveMessage = false;
            Util::run(&m_didReceiveMessage);
        }
    }

    NSDictionary *sendCommand(NSString *method, NSDictionary *parameters)
    {
        NSNumber *commandID = @(++m_lastCommandID);
        [m_session _dispatchMessageFromRemoteForTesting:fileUploadJSONString(@{ @"id": commandID, @"method": method, @"params": parameters })];

        NSDictionary *reply = nil;
        waitUntil([&] {
            for (NSDictionary *message in m_messages.get()) {
                if ([message[@"id"] isEqual:commandID])
                    reply = message;
            }
            return !!reply;
        });
        return reply;
    }

    RetainPtr<NSArray<NSDictionary *>> fileChooserDismissedEvents()
    {
        RetainPtr<NSMutableArray<NSDictionary *>> events = adoptNS([NSMutableArray new]);
        for (NSDictionary *message in m_messages.get()) {
            if ([message[@"method"] isEqualToString:@"Automation.fileChooserDismissed"])
                [events addObject:message[@"params"]];
        }
        return events;
    }

    void stageFiles(NSArray<NSString *> *paths)
    {
        NSDictionary *reply = sendCommand(@"Automation.setFilesToSelectForFileUpload", @{ @"browsingContextHandle": m_handle.get(), @"filenames": paths });
        EXPECT_NOT_NULL(reply[@"result"]) << [fileUploadJSONString(reply) UTF8String];
    }

    NSDictionary *clickAndWaitForFileChooserDismissed(NSString *inputID)
    {
        NSUInteger previousCount = [fileChooserDismissedEvents() count];
        NSDictionary *reply = sendCommand(@"Automation.evaluateJavaScriptFunction", @{
            @"browsingContextHandle": m_handle.get(),
            @"function": @"function(id) { document.getElementById(id).click(); }",
            @"arguments": @[ [NSString stringWithFormat:@"\"%@\"", inputID] ],
            @"forceUserGesture": @YES,
        });
        EXPECT_NOT_NULL(reply[@"result"]) << [fileUploadJSONString(reply) UTF8String];

        waitUntil([&] {
            return [fileChooserDismissedEvents() count] > previousCount;
        });
        return [fileChooserDismissedEvents() lastObject];
    }

    NSString *resultForInput(NSString *inputID)
    {
        waitUntil([&] {
            return [m_pageMessages containsObject:inputID];
        });
        return [m_webView stringByEvaluatingJavaScript:[NSString stringWithFormat:@"JSON.stringify(results['%@'])", inputID]];
    }

#if ENABLE(WEBDRIVER_BIDI)
    NSDictionary *sendBidiCommand(NSString *method, NSDictionary *parameters)
    {
        NSNumber *commandID = @(++m_lastCommandID);
        NSString *bidiCommand = fileUploadJSONString(@{ @"id": commandID, @"method": method, @"params": parameters });
        [m_session _dispatchMessageFromRemoteForTesting:fileUploadJSONString(@{ @"id": commandID, @"method": @"Automation.processBidiMessage", @"params": @{ @"message": bidiCommand } })];

        NSDictionary *response = nil;
        waitUntil([&] {
            for (NSDictionary *message in m_bidiMessages.get()) {
                if ([message[@"id"] isEqual:commandID])
                    response = message;
            }
            return !!response;
        });
        return response;
    }

    RetainPtr<NSArray<NSDictionary *>> bidiEventParameters(NSString *eventName)
    {
        RetainPtr<NSMutableArray<NSDictionary *>> parameters = adoptNS([NSMutableArray new]);
        for (NSDictionary *message in m_bidiMessages.get()) {
            if ([message[@"method"] isEqualToString:eventName])
                [parameters addObject:message[@"params"]];
        }
        return parameters;
    }
#endif

    RetainPtr<_WKAutomationSession> m_session;
    RetainPtr<WKProcessPool> m_processPool;
    RetainPtr<TestWKWebView> m_webView;
    RetainPtr<NSString> m_handle;
    RetainPtr<NSString> m_directory;
    RetainPtr<NSMutableArray<NSDictionary *>> m_messages;
#if ENABLE(WEBDRIVER_BIDI)
    RetainPtr<NSMutableArray<NSDictionary *>> m_bidiMessages;
#endif
    RetainPtr<NSMutableArray<NSString *>> m_pageMessages;
    bool m_didReceiveMessage { false };
    unsigned m_lastCommandID { 0 };
};

TEST_F(WebAutomationFileUpload, StagedFilesAnswerOnlyTheNextFileChooser)
{
#if ENABLE(WEBDRIVER_BIDI)
    NSDictionary *subscription = sendBidiCommand(@"session.subscribe", @{ @"events": @[ @"input.fileDialogOpened" ] });
    EXPECT_WK_STREQ("success", (NSString *)subscription[@"type"]) << [fileUploadJSONString(subscription) UTF8String];
#endif

    stageFiles(@[ createFile(@"a.txt") ]);

    NSDictionary *first = clickAndWaitForFileChooserDismissed(@"single");
    EXPECT_FALSE([first[@"selectionCancelled"] boolValue]) << [fileUploadJSONString(first) UTF8String];
    EXPECT_WK_STREQ("[\"a.txt\"]", resultForInput(@"single"));

    NSDictionary *second = clickAndWaitForFileChooserDismissed(@"other");
    EXPECT_TRUE([second[@"selectionCancelled"] boolValue]) << [fileUploadJSONString(second) UTF8String];
    EXPECT_WK_STREQ("\"cancel\"", resultForInput(@"other"));

#if ENABLE(WEBDRIVER_BIDI)
    RetainPtr events = bidiEventParameters(@"input.fileDialogOpened");
    ASSERT_EQ(1u, [events count]);

    NSDictionary *other = sendBidiCommand(@"script.evaluate", @{ @"expression": @"document.getElementById('other')", @"target": @{ @"context": m_handle.get() }, @"awaitPromise": @NO });
    NSString *otherSharedID = other[@"result"][@"result"][@"sharedId"];
    ASSERT_NOT_NULL(otherSharedID) << [fileUploadJSONString(other) UTF8String];
    EXPECT_WK_STREQ(otherSharedID, (NSString *)[events firstObject][@"element"][@"sharedId"]);
#endif
}

TEST_F(WebAutomationFileUpload, RejectedStagedFilesAreNotReused)
{
    stageFiles(@[ createFile(@"a.txt"), createFile(@"b.txt") ]);

    NSDictionary *first = clickAndWaitForFileChooserDismissed(@"single");
    EXPECT_TRUE([first[@"selectionCancelled"] boolValue]) << [fileUploadJSONString(first) UTF8String];
    EXPECT_WK_STREQ("\"cancel\"", resultForInput(@"single"));

    NSDictionary *second = clickAndWaitForFileChooserDismissed(@"multiple");
    EXPECT_TRUE([second[@"selectionCancelled"] boolValue]) << [fileUploadJSONString(second) UTF8String];
    EXPECT_WK_STREQ("\"cancel\"", resultForInput(@"multiple"));
}

} // namespace TestWebKitAPI

#endif // ENABLE(REMOTE_INSPECTOR)
