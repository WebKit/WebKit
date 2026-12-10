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

#if ENABLE(WEB_AUTHN) && ENABLE(REMOTE_INSPECTOR)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKContentWorld.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <wtf/RetainPtr.h>

namespace TestWebKitAPI {

static NSString *virtualAuthenticatorTestPage()
{
    return @"<!DOCTYPE html>"
        "<script>"
        "function toBase64URL(buffer) {"
        "  return btoa(String.fromCharCode(...new Uint8Array(buffer))).replace(/\\+/g, '-').replace(/\\//g, '_').replace(/=+$/, '');"
        "}"
        "function fromBase64URL(string) {"
        "  return Uint8Array.from(atob(string.replace(/-/g, '+').replace(/_/g, '/')), c => c.charCodeAt(0));"
        "}"
        "window.makeCredential = async function(options) {"
        "  try {"
        "    let publicKey = {"
        "      challenge: new Uint8Array(32),"
        "      rp: { id: 'example.com', name: 'Example' },"
        "      user: { id: new Uint8Array([options.userId ?? 1]), name: 'user', displayName: 'User' },"
        "      pubKeyCredParams: [{ type: 'public-key', alg: -7 }],"
        "      authenticatorSelection: { authenticatorAttachment: 'cross-platform', residentKey: options.residentKey ?? 'discouraged', userVerification: options.userVerification ?? 'discouraged' },"
        "      excludeCredentials: (options.excludeCredentials ?? []).map(id => ({ type: 'public-key', id: fromBase64URL(id) })),"
        "      extensions: options.extensions ?? { },"
        "      timeout: 5000,"
        "    };"
        "    let credential = await navigator.credentials.create({ publicKey });"
        "    let flags = new Uint8Array(credential.response.getAuthenticatorData())[32];"
        "    return JSON.stringify({ id: credential.id, flags, extensions: credential.getClientExtensionResults() });"
        "  } catch (e) { return e.name + ': ' + e.message; }"
        "};"
        "window.getAssertion = async function(options) {"
        "  try {"
        "    let publicKey = {"
        "      challenge: new Uint8Array(32),"
        "      rpId: 'example.com',"
        "      allowCredentials: (options.allowCredentials ?? []).map(id => ({ type: 'public-key', id: fromBase64URL(id) })),"
        "      userVerification: options.userVerification ?? 'discouraged',"
        "      extensions: options.extensions ?? { },"
        "      timeout: 5000,"
        "    };"
        "    let credential = await navigator.credentials.get({ publicKey });"
        "    let userHandle = credential.response.userHandle ? toBase64URL(credential.response.userHandle) : null;"
        "    let flags = new Uint8Array(credential.response.authenticatorData)[32];"
        "    return JSON.stringify({ id: credential.id, userHandle, flags, extensions: credential.getClientExtensionResults() });"
        "  } catch (e) { return e.name + ': ' + e.message; }"
        "};"
        "</script>";
}

class WebAuthnVirtualAuthenticator : public testing::Test {
public:
    void SetUp() override
    {
        RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
        m_session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
        [m_session setSessionIdentifier:@"WebAuthnVirtualAuthenticator"];

        m_processPool = adoptNS([WKProcessPool new]);
        [m_processPool _setAutomationSession:m_session.get()];

        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        [configuration setProcessPool:m_processPool.get()];
        [configuration setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];

        m_webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
        [m_webView focus];
        [m_webView synchronouslyLoadHTMLString:virtualAuthenticatorTestPage() baseURL:[NSURL URLWithString:@"https://example.com/"]];

        m_handle = [m_session _registerWebViewForTesting:m_webView.get()];
        ASSERT_NOT_NULL(m_handle.get());
    }

    void TearDown() override
    {
        [m_processPool _setAutomationSession:nil];
    }

    RetainPtr<NSDictionary> dispatchCommand(NSString *method, NSDictionary *params)
    {
        NSDictionary *command = @{ @"id": @(++m_lastCommandIdentifier), @"method": method, @"params": params };
        RetainPtr commandString = adoptNS([[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:command options:0 error:nil] encoding:NSUTF8StringEncoding]);

        __block bool gotReply = false;
        __block RetainPtr<NSDictionary> reply;
        NSInteger identifier = m_lastCommandIdentifier;
        [m_session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
            NSDictionary *parsedMessage = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
            if (![parsedMessage[@"id"] isEqual:@(identifier)])
                return;
            reply = parsedMessage;
            gotReply = true;
        }];
        [m_session _dispatchMessageFromRemoteForTesting:commandString.get()];
        Util::run(&gotReply);
        [m_session _setMessageToFrontendHandlerForTesting:nil];
        return reply;
    }

    RetainPtr<NSString> addVirtualAuthenticator(NSDictionary *configuration)
    {
        NSMutableDictionary *authenticator = [NSMutableDictionary dictionaryWithDictionary:@{
            @"protocol": @"ctap2",
            @"transport": @"usb",
            @"hasResidentKey": @YES,
            @"hasUserVerification": @YES,
            @"isUserConsenting": @YES,
            @"isUserVerified": @YES,
        }];
        [authenticator addEntriesFromDictionary:configuration];

        RetainPtr reply = dispatchCommand(@"Automation.addVirtualAuthenticator", @{ @"browsingContextHandle": m_handle.get(), @"authenticator": authenticator });
        EXPECT_NULL(reply.get()[@"error"]);
        return reply.get()[@"result"][@"authenticatorId"];
    }

    RetainPtr<NSString> runCeremony(NSString *function, NSDictionary *options)
    {
        __block bool done = false;
        __block RetainPtr<NSString> result;
        [m_webView callAsyncJavaScript:[NSString stringWithFormat:@"return await window.%@(options);", function] arguments:@{ @"options": options } inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id value, NSError *error) {
            result = error ? [error description] : (NSString *)value;
            done = true;
        }];
        Util::run(&done);
        return result;
    }

    static RetainPtr<NSString> errorName(NSString *result)
    {
        return [result componentsSeparatedByString:@":"].firstObject;
    }

    static RetainPtr<NSDictionary> parseResult(NSString *result)
    {
        id parsed = [NSJSONSerialization JSONObjectWithData:[result dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        return [parsed isKindOfClass:NSDictionary.class] ? parsed : nil;
    }

    RetainPtr<NSString> makeCredential(NSDictionary *options = @{ }) { return runCeremony(@"makeCredential", options); }
    RetainPtr<NSString> getAssertion(NSDictionary *options = @{ }) { return runCeremony(@"getAssertion", options); }

    RetainPtr<NSString> makeCredentialAndReturnIdentifier(NSDictionary *options = @{ })
    {
        RetainPtr result = makeCredential(options);
        RetainPtr parsed = parseResult(result.get());
        EXPECT_NOT_NULL(parsed.get()) << [result UTF8String];
        return parsed.get()[@"id"];
    }

    RetainPtr<_WKAutomationSession> m_session;
    RetainPtr<WKProcessPool> m_processPool;
    RetainPtr<TestWKWebView> m_webView;
    RetainPtr<NSString> m_handle;
    NSInteger m_lastCommandIdentifier { 0 };
};

TEST_F(WebAuthnVirtualAuthenticator, MakeCredentialThenGetAssertion)
{
    addVirtualAuthenticator(@{ });

    RetainPtr credentialId = makeCredentialAndReturnIdentifier();
    ASSERT_NOT_NULL(credentialId.get());

    RetainPtr assertion = parseResult(getAssertion(@{ @"allowCredentials": @[ credentialId.get() ] }).get());
    EXPECT_WK_STREQ(credentialId.get(), assertion.get()[@"id"]);
}

TEST_F(WebAuthnVirtualAuthenticator, DiscoverableCredentialReturnsUserHandle)
{
    addVirtualAuthenticator(@{ });

    RetainPtr credentialId = makeCredentialAndReturnIdentifier(@{ @"residentKey": @"required", @"userId": @7 });
    ASSERT_NOT_NULL(credentialId.get());

    RetainPtr assertion = parseResult(getAssertion().get());
    EXPECT_WK_STREQ(credentialId.get(), assertion.get()[@"id"]);
    EXPECT_WK_STREQ(@"Bw", assertion.get()[@"userHandle"]);
}

TEST_F(WebAuthnVirtualAuthenticator, GetAssertionWithUnknownCredentialFails)
{
    addVirtualAuthenticator(@{ });

    EXPECT_WK_STREQ(@"NotAllowedError", errorName(getAssertion(@{ @"allowCredentials": @[ @"AAAA" ] }).get()).get());
}

TEST_F(WebAuthnVirtualAuthenticator, RemovedAuthenticatorIsNotUsed)
{
    RetainPtr authenticatorId = addVirtualAuthenticator(@{ });
    RetainPtr reply = dispatchCommand(@"Automation.removeVirtualAuthenticator", @{ @"browsingContextHandle": m_handle.get(), @"authenticatorId": authenticatorId.get() });
    EXPECT_NULL(reply.get()[@"error"]);

    EXPECT_WK_STREQ(@"NotAllowedError", errorName(makeCredential().get()).get());
}

} // namespace TestWebKitAPI

#endif // ENABLE(WEB_AUTHN) && ENABLE(REMOTE_INSPECTOR)
