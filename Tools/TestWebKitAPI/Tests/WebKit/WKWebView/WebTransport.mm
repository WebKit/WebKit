/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if HAVE(WEBTRANSPORT)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/HTTPServer/TestCertificates.h"
#import "Helpers/cocoa/SiteIsolationUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WebTransportServer.h"
#import <CommonCrypto/CommonDigest.h>
#import <Network/Network.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKInternalDebugFeature.h>
#import <pal/spi/cocoa/NetworkSPI.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/spi/cocoa/SecuritySPI.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/StringBuilder.h>

namespace TestWebKitAPI {

static void enableWebTransport(WKWebViewConfiguration *configuration)
{
    auto preferences = [configuration preferences];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"WebTransportEnabled"]) {
            [preferences _setEnabled:YES forFeature:feature];
            break;
        }
    }
    preferences.fraudulentWebsiteWarningEnabled = NO;
    configuration.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
}

static void validateChallenge(NSURLAuthenticationChallenge *challenge, uint16_t port)
{
    EXPECT_WK_STREQ(challenge.protectionSpace.authenticationMethod, NSURLAuthenticationMethodServerTrust);
    EXPECT_NOT_NULL(challenge.protectionSpace.serverTrust);
    EXPECT_EQ(challenge.protectionSpace.port, port);
    EXPECT_WK_STREQ(challenge.protectionSpace.host, "127.0.0.1");
    EXPECT_TRUE([TestCertificates verifyCertificateAndPublicKeyOfTrust:challenge.protectionSpace.serverTrust]);
}

TEST(WebTransport, ClientBidirectional)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        request.append('d');
        request.append('e');
        request.append('f');
        co_await connection.awaitableSend(WTF::move(request));
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    __block bool challenged { false };
    __block uint16_t port = echoServer.port();
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        validateChallenge(challenge, port);
        challenged = true;
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let s = await t.createBidirectionalStream();"
        "    let initialReadStats = await s.readable.getStats();"
        "    let initialWriteStats = await s.writable.getStats();"
        "    let w = s.writable.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let finalWriteStats = await s.writable.getStats();"
        "    let r = s.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    let finalReadStats = await s.readable.getStats();"
        "    await w.close();"
        "    await r.cancel();"
        "    t.close();"
        "    let writableThrew = false;"
        "    let readableThrew = false;"
        "    try { await s.writable.getStats() } catch (e) { writableThrew = true }"
        "    try { await s.readable.getStats() } catch (e) { readableThrew = true }"
        "    alert('successfully read ' + new TextDecoder().decode(value)"
        "        + ', stats before: ' + initialReadStats.bytesReceived + ' ' + initialWriteStats.bytesSent"
        "        + ', stats after: ' + finalReadStats.bytesReceived + ' ' + finalWriteStats.bytesSent"
        "        + ', writable threw after closing: ' + writableThrew"
        "        + ', readable threw after closing: ' + readableThrew"
        "    );"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        port];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    const char* expected =
        "successfully read abcdef"
        ", stats before: 0 0"
        ", stats after: 6 3"
        ", writable threw after closing: true"
        ", readable threw after closing: true";
    EXPECT_WK_STREQ([webView _test_waitForAlert], expected);
    EXPECT_TRUE(challenged);
}

TEST(WebTransport, ClientBidirectionalBYOB)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        request.append('d');
        request.append('e');
        request.append('f');
        co_await connection.awaitableSend(WTF::move(request));
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    __block bool challenged { false };
    __block uint16_t port = echoServer.port();
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        validateChallenge(challenge, port);
        challenged = true;
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let s = await t.createBidirectionalStream();"
        "    let w = s.writable.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let r = s.readable.getReader({ mode: 'byob' });"
        "    const { value, done } = await r.read(new Uint8Array(6));"
        "    await w.close();"
        "    r.releaseLock();"
        "    t.close();"
        "    alert('successfully read ' + new TextDecoder().decode(value) + ' done: ' + done);"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        port];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abcdef done: false");
    EXPECT_TRUE(challenged);
}

TEST(WebTransport, Datagram)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto datagramConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Datagram);
        for (size_t i = 0; i < 5; ++i) {
            auto request = co_await datagramConnection.awaitableReceiveBytes();
            co_await datagramConnection.awaitableSend(WTF::move(request));
        }
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    __block bool challenged { false };
    __block uint16_t port = echoServer.port();
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        validateChallenge(challenge, port);
        challenged = true;
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  var s = 'unexpected unset value';"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:1/');"
        "    await t.ready;"
        "    alert('unexpected success');"
        "  } catch (e) { s = 'abc' }"
        "  "
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    let g = t.createSendGroup();"
        "    await t.ready;"
        "    let w = t.datagrams.createWritable({ sendGroup : g }).getWriter();"
        "    for (let i = 0; i < 5; ++i)"
        "      await w.write(new TextEncoder().encode(s));"
        "    let r = t.datagrams.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    await r.cancel();"
        "    const groupStats = await g.getStats();"
        "    t.close();"
        "    await w.closed;"
        "    alert('successfully read ' + new TextDecoder().decode(value) + ', group sent ' + groupStats.bytesWritten + ' bytes, reliability ' + t.reliability);"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        port];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc, group sent 15 bytes, reliability supports-unreliable");
    EXPECT_TRUE(challenged);
}

#if HAVE(WEBTRANSPORT_DATAGRAM_MAX_SIZE_HANDLER)
TEST(WebTransport, MaxDatagramSize)
{
    WebTransportServer server([](ConnectionGroup group) -> ConnectionTask {
        co_return;
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    __block uint16_t port = server.port();
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        validateChallenge(challenge, port);
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    const initialMaxDatagramSize = t.datagrams.maxDatagramSize;"
        "    await t.ready;"
        "    while (t.datagrams.maxDatagramSize <= 1024)"
        "      await new Promise(resolve => setTimeout(resolve, 10));"
        "    t.close();"
        "    alert('initial ' + initialMaxDatagramSize + ', updated ' + (t.datagrams.maxDatagramSize > 1024));"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        port];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "initial 1024, updated true");
}
#endif // HAVE(WEBTRANSPORT_DATAGRAM_MAX_SIZE_HANDLER)

TEST(WebTransport, Unidirectional)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        auto serverUnidirectionalStream = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Unidirectional);
        co_await serverUnidirectionalStream.awaitableSend(WTF::move(request));
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    __block bool challenged { false };
    __block uint16_t port = echoServer.port();
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        validateChallenge(challenge, port);
        challenged = true;
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let c = await t.createUnidirectionalStream();"
        "    let w = c.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    await w.close();"
        "    let sr = t.incomingUnidirectionalStreams.getReader();"
        "    let {value: s, d} = await sr.read();"
        "    let r = s.getReader();"
        "    const { value, done } = await r.read();"
        "    await r.cancel();"
        "    t.close();"
        "    alert('successfully read ' + new TextDecoder().decode(value));"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        port];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc");
    EXPECT_TRUE(challenged);
}

TEST(WebTransport, ServerStreamsWithSeparateFin)
{
    constexpr unsigned streamCount = 8;

    WebTransportServer server([&](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        co_await connection.awaitableReceiveBytes();
        Vector<Connection> streams;
        for (unsigned i = 0; i < streamCount; i++) {
            auto stream = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Unidirectional);
            co_await stream.awaitableSend("abc"_str, false);
            co_await stream.awaitableSend(Vector<uint8_t> { }, true);
            streams.append(WTF::move(stream));
        }
    }, nullptr, WebTransportServer::Protocol::H2);

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let c = await t.createUnidirectionalStream();"
        "    let w = c.getWriter();"
        "    await w.write(new TextEncoder().encode('go'));"
        "    await w.close();"
        "    let closed = 0, errors = 0, firstError = '';"
        "    async function readToEnd(s) {"
        "      let r = s.getReader();"
        "      try {"
        "        while (!(await r.read()).done) { }"
        "        closed++;"
        "      } catch (e) {"
        "        errors++;"
        "        if (!firstError) firstError = String(e);"
        "      }"
        "    }"
        "    let sr = t.incomingUnidirectionalStreams.getReader();"
        "    let reads = [];"
        "    for (let i = 0; i < %u; i++) {"
        "      let { value: s } = await sr.read();"
        "      reads.push(readToEnd(s));"
        "    }"
        "    await Promise.all(reads);"
        "    t.close();"
        "    alert('closed ' + closed + ', errors ' + errors + (firstError ? ', first error ' + firstError : ''));"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        server.port(), streamCount];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "closed 8, errors 0");
}

TEST(WebTransport, WebContentProcessCrashClosesSession)
{
    bool serverSawSessionEnd { false };
    WebTransportServer server([&](ConnectionGroup group) -> ConnectionTask {
        co_await group.awaitableFailure();
        serverSawSessionEnd = true;
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    alert('connected');"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        server.port()];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "connected");

    [webView _killWebContentProcessAndResetState];
    EXPECT_TRUE(Util::runFor(&serverSawSessionEnd, 5_s));
}

TEST(WebTransport, ServerBidirectional)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        auto serverBidirectionalStream = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Bidirectional);
        co_await serverBidirectionalStream.awaitableSend(WTF::move(request));
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    __block bool challenged { false };
    __block uint16_t port = echoServer.port();
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        validateChallenge(challenge, port);
        challenged = true;
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let c = await t.createBidirectionalStream();"
        "    let w = c.writable.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let sr = t.incomingBidirectionalStreams.getReader();"
        "    let {value: s, d} = await sr.read();"
        "    let r = s.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    await r.cancel();"
        "    await s.writable.getWriter().close();"
        "    t.close();"
        "    alert('successfully read ' + new TextDecoder().decode(value));"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>",
        port];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc");
    EXPECT_TRUE(challenged);
}

TEST(WebTransport, NetworkProcessCrash)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto datagramConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Datagram);
        co_await datagramConnection.awaitableSend(@"abc");
        auto bidiConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Bidirectional);
        co_await bidiConnection.awaitableSend(@"abc", false);
        auto uniConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Unidirectional);
        co_await uniConnection.awaitableSend(@"abc", false);
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    __block bool challenged { false };
    __block uint16_t port = echoServer.port();
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        validateChallenge(challenge, port);
        challenged = true;
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };

    NSString *html = [NSString stringWithFormat:@""
        "<script>"
        "let session = new WebTransport('https://127.0.0.1:%d/');"
        "let bidiStream = null;"
        "let uniStream = null;"
        "let incomingBidiStream = null;"
        "let incomingUniStream = null;"
        "let data = new TextEncoder().encode('abc');"
        "async function setupSession() {"
        "  try {"
        "    await session.ready;"
        "    bidiStream = await session.createBidirectionalStream();"
        "    uniStream = await session.createUnidirectionalStream();"
        "    incomingBidiStream = await getIncomingBidiStream();"
        "    incomingUniStream = await getIncomingUniStream();"
        "    alert('successfully established');"
        "  } catch (e) { alert('caught ' + e); }"
        "}; setupSession();"
        "async function getIncomingBidiStream() {"
        "  let reader = session.incomingBidirectionalStreams.getReader();"
        "  let {value: s, d} = await reader.read();"
        "  reader.releaseLock();"
        "  return s;"
        "};"
        "async function getIncomingUniStream() {"
        "  let reader = session.incomingUnidirectionalStreams.getReader();"
        "  let {value: s, d} = await reader.read();"
        "  reader.releaseLock();"
        "  return s;"
        "};"
        "async function readFromBidiStream() {"
        "  let reader = bidiStream.readable.getReader();"
        "  let {value: c, d} = await reader.read();"
        "  reader.releaseLock();"
        "  return c;"
        "};"
        "async function readFromIncomingBidiStream() {"
        "  let reader = incomingBidiStream.readable.getReader();"
        "  let {value: c, d} = await reader.read();"
        "  reader.releaseLock();"
        "  return c;"
        "};"
        "async function readFromIncomingUniStream() {"
        "  let reader = incomingUniStream.getReader();"
        "  let {value: c, d} = await reader.read();"
        "  reader.releaseLock();"
        "  return c;"
        "};"
        "async function readDatagram() {"
        "  let reader = session.datagrams.readable.getReader();"
        "  let {value: c, d} = await reader.read();"
        "  reader.releaseLock();"
        "  return c;"
        "};"
        "async function writeOnBidiStream() {"
        "  let writer = bidiStream.writable.getWriter();"
        "  await writer.write(data);"
        "  writer.releaseLock();"
        "  return;"
        "};"
        "async function writeOnUniStream() {"
        "  let writer = uniStream.getWriter();"
        "  await writer.write(data);"
        "  writer.releaseLock();"
        "  return;"
        "};"
        "async function writeOnIncomingBidiStream() {"
        "  let writer = incomingBidiStream.writable.getWriter();"
        "  await writer.write(data);"
        "  writer.releaseLock();"
        "  return;"
        "};"
        "async function writeDatagram() {"
        "  let writer = session.datagrams.createWritable().getWriter();"
        "  await writer.write(data);"
        "  writer.releaseLock();"
        "  return;"
        "};"
        "</script>",
        port];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully established");
    EXPECT_TRUE(challenged);

    pid_t networkProcessIdentifier = [configuration.get().websiteDataStore _networkProcessIdentifier];

    kill(networkProcessIdentifier, SIGKILL);

    NSError *error = nil;

    id obj = [webView objectByCallingAsyncFunction:@"return await session.createBidirectionalStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await session.createUnidirectionalStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await getIncomingBidiStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await getIncomingUniStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await readFromBidiStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await readFromIncomingBidiStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await readFromIncomingUniStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await readDatagram()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await writeOnBidiStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await writeOnUniStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await writeOnIncomingBidiStream()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NOT_NULL(error);
    error = nil;

    obj = [webView objectByCallingAsyncFunction:@"return await writeDatagram()" withArguments:@{ } error:&error];
    EXPECT_EQ(obj, nil);
    EXPECT_NULL(error);
    error = nil;

    obj = [webView objectByEvaluatingJavaScript:@"session.close()"];
    EXPECT_EQ(obj, nil);
}

TEST(WebTransport, Worker)
{
    WebTransportServer transportServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        auto serverBidirectionalStream = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Bidirectional);
        co_await serverBidirectionalStream.awaitableSend(WTF::move(request));
    });

    auto mainHTML = "<script>"
    "const worker = new Worker('worker.js');"
    "worker.onmessage = (event) => {"
    "  alert('message from worker: ' + event.data);"
    "};"
    "</script>"_s;

    NSString *workerJS = [NSString stringWithFormat:@""
        "async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    let c = await t.createBidirectionalStream();"
        "    let w = c.writable.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let sr = t.incomingBidirectionalStreams.getReader();"
        "    let {value: s, d} = await sr.read();"
        "    let r = s.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    self.postMessage('successfully read ' + new TextDecoder().decode(value));"
        "  } catch (e) { self.postMessage('caught ' + e); }"
        "}; test();", transportServer.port()];

    HTTPServer loadingServer({
        { "/"_s, { mainHTML } },
        { "/worker.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, workerJS } }
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];
    [webView loadRequest:loadingServer.request()];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "message from worker: successfully read abc");
}

#if HAVE(WEBTRANSPORT_DATAGRAM_MAX_SIZE_HANDLER)
TEST(WebTransport, WorkerMaxDatagramSize)
{
    WebTransportServer transportServer([](ConnectionGroup group) -> ConnectionTask {
        co_return;
    });

    auto mainHTML = "<script>"
    "const worker = new Worker('worker.js');"
    "worker.onmessage = (event) => {"
    "  alert('message from worker: ' + event.data);"
    "};"
    "</script>"_s;

    NSString *workerJS = [NSString stringWithFormat:@""
        "async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    const initialMaxDatagramSize = t.datagrams.maxDatagramSize;"
        "    await t.ready;"
        "    while (t.datagrams.maxDatagramSize <= 1024)"
        "      await new Promise(resolve => setTimeout(resolve, 10));"
        "    t.close();"
        "    self.postMessage('initial ' + initialMaxDatagramSize + ', updated ' + (t.datagrams.maxDatagramSize > 1024));"
        "  } catch (e) { self.postMessage('caught ' + e); }"
        "}; test();", transportServer.port()];

    HTTPServer loadingServer({
        { "/"_s, { mainHTML } },
        { "/worker.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, workerJS } }
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];
    [webView loadRequest:loadingServer.request()];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "message from worker: initial 1024, updated true");
}
#endif // HAVE(WEBTRANSPORT_DATAGRAM_MAX_SIZE_HANDLER)

TEST(WebTransport, WorkerAfterNetworkProcessCrash)
{
    WebTransportServer transportServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        auto serverBidirectionalStream = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Bidirectional);
        co_await serverBidirectionalStream.awaitableSend(WTF::move(request));
    });

    auto mainHTML = "<script>"
    "const worker = new Worker('worker.js');"
    "worker.onmessage = (event) => {"
    "  alert('message from worker: ' + event.data);"
    "};"
    "</script>"_s;

    NSString *workerJS = [NSString stringWithFormat:@""
        "async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let c = await t.createBidirectionalStream();"
        "    let w = c.writable.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let sr = t.incomingBidirectionalStreams.getReader();"
        "    let {value: s, d} = await sr.read();"
        "    let r = s.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    self.postMessage('successfully read ' + new TextDecoder().decode(value));"
        "  } catch (e) { self.postMessage('caught ' + e); }"
        "};"
        "addEventListener('message', test);"
        "self.postMessage('started worker');", transportServer.port()];

    HTTPServer loadingServer({
        { "/"_s, { mainHTML } },
        { "/worker.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, workerJS } }
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];
    [webView loadRequest:loadingServer.request()];
    [delegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "message from worker: started worker");
    kill([configuration.get().websiteDataStore _networkProcessIdentifier], SIGKILL);
    while ([[configuration websiteDataStore] _networkProcessExists])
        TestWebKitAPI::Util::spinRunLoop();
    [webView objectByEvaluatingJavaScript:@"'wait for web process to be informed of network process termination'"];
    [webView evaluateJavaScript:@"worker.postMessage('start')" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "message from worker: successfully read abc");
}

TEST(WebTransport, ServiceWorker)
{
    WebTransportServer datagramServer([](ConnectionGroup group) -> ConnectionTask {
        auto datagramConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Datagram);
        auto request = co_await datagramConnection.awaitableReceiveBytes();
        co_await datagramConnection.awaitableSend(WTF::move(request));
    });

    static constexpr auto serviceWorkerMainBytes = R"SWRESOURCE(
    <script>
    const channel = new MessageChannel();
    channel.port1.onmessage = (event) => {
        alert(event.data);
    };

    navigator.serviceWorker.register('/' + 'sw.js').then((registration) => {
        if (registration.active) {
            registration.active.postMessage({ port: channel.port2 }, [channel.port2]);
            return;
        }
        worker = registration.installing;
        worker.addEventListener('statechange', function() {
            if (worker.state == 'activated')
                worker.postMessage({ port: channel.port2 }, [channel.port2]);
        });
    }).catch((error) => {
        alert("Registration failed with: " + error);
    });
    </script>
    )SWRESOURCE"_s;

    RetainPtr serviceWorkerJS = [NSString stringWithFormat:@""
    "let port;"
    "self.addEventListener('message', (event) => {"
    "    port = event.data.port;"
    "    port.onmessage = async (event) => {"
    "        if (event.data != 'startWebTransport')"
    "            return;"
    "        try {"
    "            const w = new WebTransport('https://127.0.0.1:%d/');"
    "            const writer = w.datagrams.createWritable().getWriter();"
    "            const reader = w.datagrams.readable.getReader();"
    "            await writer.write(new TextEncoder().encode('abc'));"
    "            const { value, done } = await reader.read();"
    "            port.postMessage('successfully read ' + new TextDecoder().decode(value));"
    "        } catch (e) { port.postMessage('caught ' + e); }"
    "    };"
    "    port.postMessage('ServiceWorker is running');"
    "});", datagramServer.port()];

    TestWebKitAPI::HTTPServer server({
        { "/"_s, { serviceWorkerMainBytes } },
        { "/sw.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, serviceWorkerJS.get() } }
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:server.request()];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "ServiceWorker is running");

    [webView evaluateJavaScript:@"channel.port1.postMessage('startWebTransport');" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc");
}

TEST(WebTransport, CreateStreamsBeforeReady)
{
    WebTransportServer datagramServer([](ConnectionGroup group) -> ConnectionTask {
        auto datagramConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Datagram);
        auto request = co_await datagramConnection.awaitableReceiveBytes();
        co_await datagramConnection.awaitableSend(WTF::move(request));
    });

    WebTransportServer streamServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        co_await connection.awaitableSend(WTF::move(request));
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *datagramHTML = [NSString stringWithFormat:@"<script>"
    "async function test() {"
    "  try {"
    "    const w = new WebTransport('https://127.0.0.1:%d/');"
    "    const writer = w.datagrams.createWritable().getWriter();"
    "    const reader = w.datagrams.readable.getReader();"
    "    await writer.write(new TextEncoder().encode('abc'));"
    "    const { value, done } = await reader.read();"
    "    alert('successfully read ' + new TextDecoder().decode(value));"
    "  } catch (e) { alert('caught ' + e); }"
    "}; test()"
    "</script>", datagramServer.port()];
    [webView loadHTMLString:datagramHTML baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc");

    NSString *streamHTML = [NSString stringWithFormat:@"<script>"
    "async function test() {"
    "  try {"
    "    const w = new WebTransport('https://127.0.0.1:%d/');"
    "    let c = await w.createBidirectionalStream();"
    "    let writer = c.writable.getWriter();"
    "    await writer.write(new TextEncoder().encode('abc'));"
    "    let reader = await c.readable.getReader();"
    "    const { value, done } = await reader.read();"
    "    alert('successfully read ' + new TextDecoder().decode(value));"
    "  } catch (e) { alert('caught ' + e); }"
    "}; test()"
    "</script>", streamServer.port()];
    [webView loadHTMLString:streamHTML baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc");
}

TEST(WebTransport, CSP)
{
    WebTransportServer server([](ConnectionGroup group) -> ConnectionTask {
        co_return;
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    auto runTest = [&] (const char* allowedDestination) {
        NSString *html = [NSString stringWithFormat:@"<script>"
            "function setCSP(destination) {"
            "  let meta = document.createElement('meta');"
            "  meta.httpEquiv = 'Content-Security-Policy';"
            "  meta.content = 'connect-src ' + destination;"
            "  document.head.appendChild(meta);"
            "};"
            "async function test() {"
            "  try {"
            "    setCSP('%s');"
            "    const w = new WebTransport('https://localhost:%d/');"
            "    await w.ready;"
            "    alert('ready');"
            "  } catch (e) { alert('caught ' + e.name + ' ' + e.source + ' ' + e.streamErrorCode + ' ' + (e instanceof WebTransportError)); }"
            "}; test()"
            "</script>", allowedDestination, server.port()];
        [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        return [webView _test_waitForAlert];
    };
    EXPECT_WK_STREQ(runTest("none"), "caught WebTransportError session null true");
    EXPECT_WK_STREQ(runTest([NSString stringWithFormat:@"https://localhost:%d", server.port()].UTF8String), "ready");
}

TEST(WebTransport, AllowedNetworkHosts)
{
    WebTransportServer transportServer([](ConnectionGroup group) -> ConnectionTask {
        co_return;
    });

    NSString *transportURL = [NSString stringWithFormat:@"https://127.0.0.1:%d/", transportServer.port()];

    NSString *workerJS = [NSString stringWithFormat:@""
        "async function test() {"
        "  try {"
        "    let t = new WebTransport('%@');"
        "    await t.ready;"
        "    self.postMessage('ready');"
        "  } catch (e) { self.postMessage('caught ' + e.name); }"
        "}; test();", transportURL];

    NSString *mainHTML = [NSString stringWithFormat:@"<script>"
        "async function connectFromDocument() {"
        "  try {"
        "    let t = new WebTransport('%@');"
        "    await t.ready;"
        "    return 'ready';"
        "  } catch (e) { return 'caught ' + e.name; }"
        "}"
        "async function test() {"
        "  const documentResult = await connectFromDocument();"
        "  const worker = new Worker('worker.js');"
        "  worker.onmessage = (event) => {"
        "    alert('document: ' + documentResult + ', worker: ' + event.data);"
        "  };"
        "}; test();"
        "</script>", transportURL];

    HTTPServer loadingServer({
        { "/"_s, { mainHTML } },
        { "/worker.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, workerJS } }
    });

    auto runTest = [&] (NSSet<NSString *> *allowedNetworkHosts) {
        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        enableWebTransport(configuration.get());
        configuration.get()._allowedNetworkHosts = allowedNetworkHosts;
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
        [delegate allowAnyTLSCertificate];
        [webView setNavigationDelegate:delegate.get()];
        [webView loadRequest:loadingServer.requestWithLocalhost()];
        return [webView _test_waitForAlert];
    };

    EXPECT_WK_STREQ(runTest([NSSet setWithObject:@"localhost"]), "document: caught WebTransportError, worker: caught WebTransportError");
    EXPECT_WK_STREQ(runTest(([NSSet setWithObjects:@"localhost", @"127.0.0.1", nil])), "document: ready, worker: ready");
}

TEST(WebTransport, ServerCertificateHashes)
{
    auto runTest = [] (uint64_t certLifetime, bool matchHash = true) {
        // FIXME: rdar://195715455 Stop using the deprecated kSecAttrKeySizeInBits.
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        NSDictionary* options = @{
            (id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom,
            (id)kSecAttrKeyClass: (id)kSecAttrKeyClassPrivate,
            (id)kSecAttrKeySizeInBits: @256,
        };
ALLOW_DEPRECATED_DECLARATIONS_END
        RetainPtr<SecKeyRef> privateKey;
        RetainPtr<CFErrorRef> keyError;
        {
            // FIXME: The Security framework API is missing the `CF_RETURNS_RETAINED` annotation (rdar://161546781).
            CFErrorRef rawError = NULL;
            privateKey = adoptCF(SecKeyCreateRandomKey(bridge_cast(options), &rawError));
            SUPPRESS_RETAINPTR_CTOR_ADOPT keyError = adoptCF(rawError);
        }
        EXPECT_NULL(keyError);

        NSArray *subject = @[];
        NSDictionary *parameters = @{
            (__bridge NSString*)kSecCertificateLifetime: @(certLifetime)
        };
        RetainPtr certificate = adoptCF(SecGenerateSelfSignedCertificate((__bridge CFArrayRef)subject, (__bridge CFDictionaryRef)parameters, nullptr, privateKey.get()));
        RetainPtr identity = adoptCF(SecIdentityCreate(kCFAllocatorDefault, certificate.get(), privateKey.get()));
        RetainPtr certificateDER = adoptNS((__bridge NSData *)SecCertificateCopyData(certificate.get()));

        WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
            auto connection = co_await group.receiveIncomingConnection();
            auto request = co_await connection.awaitableReceiveBytes();
            auto serverBidirectionalStream = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Bidirectional);
            co_await serverBidirectionalStream.awaitableSend(WTF::move(request));
        }, adoptNS(sec_identity_create(identity.get())).get());

        std::array<uint8_t, CC_SHA256_DIGEST_LENGTH> sha2 { };
        if (matchHash)
            CC_SHA256([certificateDER bytes], [certificateDER length], sha2.data());

        StringBuilder certificateBytes;
        for (NSUInteger i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) {
            if (i)
                certificateBytes.append(", "_s);
            certificateBytes.append(makeString((unsigned)sha2[i]));
        }

        NSString *html = [NSString stringWithFormat:@""
            "<script>async function test() {"
            "  try {"
            "    const hashValue = new Uint8Array([%s]);"
            "    let t = new WebTransport('https://127.0.0.1:%d/',{serverCertificateHashes: [{algorithm: 'sha-256',value: hashValue}]});"
            "    try { await t.ready } catch (e) { alert('did not become ready') };"
            "    let c = await t.createBidirectionalStream();"
            "    let w = c.writable.getWriter();"
            "    await w.write(new TextEncoder().encode('abc'));"
            "    let sr = t.incomingBidirectionalStreams.getReader();"
            "    let {value: s, d} = await sr.read();"
            "    let r = s.readable.getReader();"
            "    const { value, done } = await r.read();"
            "    alert('successfully read ' + new TextDecoder().decode(value));"
            "  } catch (e) { alert('caught ' + e); }"
            "}; test();"
            "</script>", makeUTF8CString(certificateBytes.toString()).legacyCStringPointer(), echoServer.port()];

        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        enableWebTransport(configuration.get());
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
        [webView setNavigationDelegate:delegate.get()];

        __block bool challenged { false };
        delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
            challenged = true;
            completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
        };

        [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        NSString *result = [webView _test_waitForAlert];
        EXPECT_FALSE(challenged);
        return result;
    };

    constexpr uint64_t oneWeekValidity = 7 * 24 * 60 * 60;
    EXPECT_WK_STREQ(runTest(oneWeekValidity), "successfully read abc");
    // FIXME: Add negative tests once rdar://161855525 is fixed.
}

TEST(WebTransport, ServerConnectionTermination)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        EXPECT_EQ(request.size(), 3u);
        group.cancel();
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let c = await t.createUnidirectionalStream();"
        "    let w = c.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let closeInfo = await t.closed;"
        "    alert('successfully read closeInfo (' + closeInfo.closeCode + ', ' + closeInfo.reason + ')');"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>", echoServer.port()];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read closeInfo (0, )");
}

TEST(WebTransport, ServerConnectionTerminationClosesReadables)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto datagramConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Datagram);
        co_await datagramConnection.awaitableSend(@"abc");
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        EXPECT_EQ(request.size(), 3u);
        group.cancel();
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let incomingUnidirectionalRead = t.incomingUnidirectionalStreams.getReader().read();"
        "    let incomingBidirectionalRead = t.incomingBidirectionalStreams.getReader().read();"
        "    let c = await t.createUnidirectionalStream();"
        "    let w = c.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let closeInfo = await t.closed;"
        "    let incomingUnidirectionalDone = (await incomingUnidirectionalRead).done;"
        "    let incomingBidirectionalDone = (await incomingBidirectionalRead).done;"
        "    let datagramsDone = (await t.datagrams.readable.getReader().read()).done;"
        "    alert('successfully read closeInfo (' + closeInfo.closeCode + ', ' + closeInfo.reason + '), done ' + datagramsDone + ' ' + incomingUnidirectionalDone + ' ' + incomingBidirectionalDone);"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>", echoServer.port()];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read closeInfo (0, ), done true true true");
}

TEST(WebTransport, BackForwardCache)
{
    bool serverConnectionTerminatedByClient { false };
    WebTransportServer echoServer([&](ConnectionGroup group) -> ConnectionTask {
        auto datagramConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Datagram);
        auto request = co_await datagramConnection.awaitableReceiveBytes();
        co_await datagramConnection.awaitableSend(WTF::move(request));
        co_await group.awaitableFailure();
        serverConnectionTerminatedByClient = true;
    });

    NSString *mainHTML = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let w = t.datagrams.createWritable().getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let r = t.datagrams.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    alert('successfully read ' + new TextDecoder().decode(value));"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>", echoServer.port()];

    HTTPServer loadingServer({
        { "/"_s, { mainHTML } },
        { "/other"_s, { @"<script>alert('loaded')</script>" } }
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:loadingServer.request()];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc");
    [webView loadRequest:loadingServer.request("/other"_s)];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");
    Util::run(&serverConnectionTerminatedByClient);
}

TEST(WebTransport, ServerDrain)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        auto request = co_await connection.awaitableReceiveBytes();
        EXPECT_EQ(request.size(), 3u);
        group.drainWebTransportSession();
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let c = await t.createUnidirectionalStream();"
        "    let w = c.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    await t.draining;"
        "    alert('successfully receieved draining');"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>", echoServer.port()];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully receieved draining");
}

// FIXME: Re-enable this test once rdar://157795985 is widely available.
TEST(WebTransport, DISABLED_ClientStreamAborts)
{
    bool receivedReadError = false;
    bool receivedWriteError = false;
    uint64_t readErrorCode = 0;
    uint64_t writeErrorCode = 0;

    WebTransportServer echoServer([&](ConnectionGroup group) -> ConnectionTask {
        auto connection = co_await group.receiveIncomingConnection();
        connection.setRemoteReceiveErrorHandler([&](uint64_t errorCode) {
            readErrorCode = errorCode;
            receivedReadError = true;
        });
        connection.setRemoteSendErrorHandler([&](uint64_t errorCode) {
            writeErrorCode = errorCode;
            receivedWriteError = true;
        });
        auto request = co_await connection.awaitableReceiveBytes();
        co_await connection.awaitableSend(WTF::move(request), false);
        co_await group.awaitableFailure();
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let s = await t.createBidirectionalStream();"
        "    let w = s.writable.getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let r = s.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    let received = new TextDecoder().decode(value);"
        "    await w.abort(new WebTransportError('write error', {streamErrorCode: 42}));"
        "    await r.cancel(new WebTransportError('read error', {streamErrorCode: 123}));"
        "    t.close();"
        "    alert('successfully read ' + received + ' then aborted stream');"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>", echoServer.port()];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc then aborted stream");

    Util::run(&receivedReadError);
    Util::run(&receivedWriteError);
    EXPECT_EQ(readErrorCode, 42u);
    EXPECT_EQ(writeErrorCode, 123u);
}

// FIXME: Re-enable this test once rdar://157795985 is widely available.
TEST(WebTransport, DISABLED_ServerStreamAborts)
{
    WebTransportServer server([](ConnectionGroup group) -> ConnectionTask {
        auto stream = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Bidirectional);
        co_await stream.awaitableSend(@"abc", false);
        auto echo = co_await stream.awaitableReceiveBytes();
        EXPECT_EQ(echo.size(), 3u);

        stream.abortReads(456);
        stream.abortWrites(789);
        co_await group.awaitableFailure();
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    NSString *html = [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let sr = t.incomingBidirectionalStreams.getReader();"
        "    let {value: s, d} = await sr.read();"
        "    let r = s.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    let received = new TextDecoder().decode(value);"
        "    let w = s.writable.getWriter();"
        "    await w.write(value);"
        "    let readError = null;"
        "    let writeError = null;"
        "    try {"
        "      await r.read();"
        "    } catch (e) {"
        "      readError = e.streamErrorCode;"
        "    }"
        "    try {"
        "      await w.write(new TextEncoder().encode('test'));"
        "    } catch (e) {"
        "      writeError = e.streamErrorCode;"
        "    }"
        "    t.close();"
        "    alert('received ' + received + ', read error: ' + readError + ', write error: ' + writeError);"
        "  } catch (e) { alert('caught ' + e); }"
        "}; test();"
        "</script>", server.port()];
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "received abc, read error: 789, write error: 456");
}

TEST(WebTransport, ExportKeyingMaterial)
{
    auto runTest = [] (auto protocol) {
        constexpr auto label = "EXPORTER-webtransport"_s;
        constexpr auto context = "context"_s;
        constexpr uint32_t keyingMaterialLength = 32;

        WebTransportServer server([&](ConnectionGroup group) -> ConnectionTask {
            auto connection = co_await group.receiveIncomingConnection();
            Vector<uint8_t> clientKeyingMaterial;
            while (clientKeyingMaterial.size() < keyingMaterialLength)
                clientKeyingMaterial.appendVector(co_await connection.awaitableReceiveBytes());
            auto serverKeyingMaterial = group.exportKeyingMaterial(byteCast<uint8_t>(label.span8()), byteCast<uint8_t>(context.span8()), keyingMaterialLength);
            EXPECT_EQ(serverKeyingMaterial.size(), keyingMaterialLength);
            co_await connection.awaitableSend(clientKeyingMaterial == serverKeyingMaterial ? "matches"_str : "differs"_str);
        }, nullptr, protocol);

        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        enableWebTransport(configuration.get());
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
        [delegate allowAnyTLSCertificate];
        [webView setNavigationDelegate:delegate.get()];

        NSString *html = [NSString stringWithFormat:@""
            "<script>"
            "function equal(a, b) { return a.length === b.length && a.every((v, i) => v === b[i]); }"
            "async function test() {"
            "  try {"
            "    let t = new WebTransport('https://127.0.0.1:%d/');"
            "    await t.ready;"
            "    let reliability = t.reliability;"
            "    let encoder = new TextEncoder();"
            "    let label = encoder.encode('%s');"
            "    let context = encoder.encode('%s');"
            "    let keyingMaterial = await t.exportKeyingMaterial(label, context, %u);"
            "    let otherLabel = await t.exportKeyingMaterial(encoder.encode('EXPORTER-other'), context, %u);"
            "    let s = await t.createBidirectionalStream();"
            "    let w = s.writable.getWriter();"
            "    await w.write(keyingMaterial);"
            "    let r = s.readable.getReader();"
            "    const { value, done } = await r.read();"
            "    await r.cancel();"
            "    t.close();"
            "    alert('reliability ' + reliability"
            "        + ', length ' + keyingMaterial.byteLength"
            "        + ', label changes material ' + !equal(keyingMaterial, otherLabel)"
            "        + ', server ' + new TextDecoder().decode(value)"
            "    );"
            "  } catch (e) { alert('caught ' + e); }"
            "}; test();"
            "</script>",
            server.port(),
            label.characters(),
            context.characters(),
            keyingMaterialLength,
            keyingMaterialLength];
        [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        const char* expected = protocol == WebTransportServer::Protocol::H2 ?
        "reliability reliable-only"
        ", length 32"
        ", label changes material true"
        ", server matches" :
        "reliability supports-unreliable"
        ", length 32"
        ", label changes material true"
        ", server matches";
        EXPECT_WK_STREQ([webView _test_waitForAlert], expected);
    };
    runTest(WebTransportServer::Protocol::H2);
    runTest(WebTransportServer::Protocol::H3);
}

static NSString *datagramEchoHTML(uint16_t port)
{
    return [NSString stringWithFormat:@""
        "<script>async function test() {"
        "  try {"
        "    let t = new WebTransport('https://127.0.0.1:%d/');"
        "    await t.ready;"
        "    let w = t.datagrams.createWritable().getWriter();"
        "    await w.write(new TextEncoder().encode('abc'));"
        "    let r = t.datagrams.readable.getReader();"
        "    const { value, done } = await r.read();"
        "    alert('successfully read ' + new TextDecoder().decode(value));"
        "  } catch (e) { alert('caught'); }"
        "}; test();"
        "</script>", port];
}

static RetainPtr<WKWebView> webTransportWebView(nw_proxy_config_t proxyConfig, RetainPtr<TestNavigationDelegate>& delegate)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableWebTransport(configuration.get());
    if (proxyConfig)
        configuration.get().websiteDataStore.proxyConfigurations = @[ proxyConfig ];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];
    return webView;
}

TEST(WebTransport, Proxies)
{
    WebTransportServer echoServer([](ConnectionGroup group) -> ConnectionTask {
        auto datagramConnection = group.createWebTransportConnection(ConnectionGroup::ConnectionType::Datagram);
        auto request = co_await datagramConnection.awaitableReceiveBytes();
        co_await datagramConnection.awaitableSend(WTF::move(request));
    });

    {
        RetainPtr<TestNavigationDelegate> delegate;
        RetainPtr webView = webTransportWebView(nullptr, delegate);
        [webView loadHTMLString:datagramEchoHTML(echoServer.port()) baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        EXPECT_WK_STREQ([webView _test_waitForAlert], "successfully read abc");
    }

    {
        RetainPtr endpoint = adoptNS(nw_endpoint_create_host("127.0.0.1", "9000"));
        RetainPtr proxyConfig = adoptNS(nw_proxy_config_create_socksv5(endpoint.get()));

        RetainPtr<TestNavigationDelegate> delegate;
        RetainPtr webView = webTransportWebView(proxyConfig.get(), delegate);
        [webView loadHTMLString:datagramEchoHTML(echoServer.port()) baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        EXPECT_WK_STREQ([webView _test_waitForAlert], "caught");
    }

    {
        RetainPtr endpoint = adoptNS(nw_endpoint_create_host("127.0.0.1", "9000"));
        RetainPtr proxyConfig = adoptNS(nw_proxy_config_create_http_connect(endpoint.get(), nil));

        RetainPtr<TestNavigationDelegate> delegate;
        RetainPtr webView = webTransportWebView(proxyConfig.get(), delegate);
        [webView loadHTMLString:datagramEchoHTML(echoServer.port()) baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        EXPECT_WK_STREQ([webView _test_waitForAlert], "caught");
    }
}
} // namespace TestWebKitAPI

#endif // HAVE(WEBTRANSPORT)
