// Copyright (C) 2019-2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
import WebKit
private import WebKit_Private.WKUIDelegatePrivate
private import WebKit_Private.WKWebsiteDataStorePrivate
private import WebKit_Private._WKWebsiteDataStoreConfiguration

import struct Foundation.URL
import struct Swift.String

#if WTF_PLATFORM_MAC
private import AppKit
#endif

// Counts the requests for more storage space that WebKit asks the UI delegate about, and denies each one.
@MainActor
private final class QuotaRequestCounter: NSObject, WKUIDelegatePrivate {
    private(set) var requestCount = 0

    // swift-format-ignore: NoLeadingUnderscores
    func _webView(
        _ webView: WKWebView,
        decideDatabaseQuotaFor securityOrigin: WKSecurityOrigin,
        currentQuota: UInt64,
        currentOriginUsage: UInt64,
        currentDatabaseUsage: UInt64,
        expectedUsage: UInt64,
        decisionHandler: @escaping (UInt64) -> Void
    ) {
        requestCount += 1
        decisionHandler(currentQuota)
    }
}

// The origin quota is half of the volume's capacity, so 1 MB.
private func useOneMegabyteOriginQuota(_ configuration: _WKWebsiteDataStoreConfiguration) {
    configuration.volumeCapacityOverride = NSNumber(value: 2 * 1024 * 1024)
    configuration.originQuotaRatio = 0.5
}

// Terminating the Networking process in originQuotaSharedByCacheStorageAndIndexedDB affects every data store in the UI
// process, so the tests in this suite run one at a time.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(2)))
struct StorageQuotaTests {
    private static let webViewFrame = CGRect(x: 0, y: 0, width: 800, height: 600)

    @Test
    func defaultQuotaFits100MBWithoutAsking() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/") {
                """
                <script>
                var index = 0;
                async function test(num)
                {
                    index++;
                    url = "http://example.org/test" + index;

                    try {
                        const cache = await window.caches.open("mycache");
                        const promise = cache.put(url, new Response(new ArrayBuffer(num * 1024 * 1024)));
                        promise.then(() => {
                            window.webkit.messageHandlers.qt.postMessage("pass");
                        }, () => {
                            window.webkit.messageHandlers.qt.postMessage("fail");
                        });
                    } catch (e) {
                        window.webkit.messageHandlers.qt.postMessage("fail with exception " + e);
                    }
                }

                function doTest(num)
                {
                    test(num);
                }
                </script>
                """
            }
        }

        try await server.run { serverConfiguration in
            try await withTemporaryWebsiteDataStore { dataStore, _ in
                let configuration = WKWebViewConfiguration()
                configuration.websiteDataStore = dataStore
                let messages = ScriptMessageRecorder(addingTo: configuration, name: "qt")

                // Placed in a window so that if the fixed-quota path were used and exceeded, the UI delegate would be asked.
                let webView = TestWKWebView(frame: Self.webViewFrame, configuration: configuration, addToWindow: true)
                let quotaRequests = QuotaRequestCounter()
                defer {
                    #if WTF_PLATFORM_MAC
                    webView.hostWindow()?.close()
                    #endif
                    webView.removeFromTestWindow()
                    extendLifetime(webView)
                    extendLifetime(quotaRequests)
                }
                webView.uiDelegate = quotaRequests

                try await webView.loadAndWait(URLRequest(url: serverConfiguration.address))

                // The default quota is a share of the volume's capacity, so ten puts of 10 MB fit in it.
                for _ in 0..<10 {
                    try await webView.callJavaScript { "doTest(10)" }
                    expectEqual(try await messages.nextStringMessage(), "pass")
                }
                expectEqual(quotaRequests.requestCount, 0)
            }
        }
    }

    @Test
    func originQuotaSharedByCacheStorageAndIndexedDB() async throws {
        let cacheStoragePutPage = """
            <script>
            window.caches.open('test').then(cache => {
                return cache.put(new Request('/test'), new Response(new Uint8Array(512 * 1024)));
            }).then(async() => {
                window.webkit.messageHandlers.testHandler.postMessage('Continue');
            }).catch(error => {
                window.webkit.messageHandlers.testHandler.postMessage(error.name);
            });
            </script>
            """

        let indexedDBPutPage = """
            <script>
            var messageSent = false;
            function sendMessage(message) {
                if (messageSent) return;
                messageSent = true;
                window.webkit.messageHandlers.testHandler.postMessage(message);
            };
            var request = indexedDB.open('testRatio');
            request.onupgradeneeded = function(event) {
                db = event.target.result;
                os = db.createObjectStore('os');
                const item = new Array(512 * 1024).join('x');
                os.put(item, 'key').onerror = function(event) { sendMessage(event.target.error.name); };
            };
            request.onsuccess = function() { sendMessage('Unexpected success'); };
            request.onerror = function(event) { sendMessage(event.target.error.name); };
            </script>
            """

        try await withTemporaryWebsiteDataStore(configure: useOneMegabyteOriginQuota) { dataStore, dataStoreConfiguration in
            expectEqual(dataStoreConfiguration.originQuotaRatio, 0.5)

            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)

            // Setting originQuotaRatio clears the quota-increase callback in the Networking process, so puts over 1 MB fail
            // directly with QuotaExceededError.
            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }

            let baseURL = URL(string: "https://webkit.org/")
            try await webView.load(html: cacheStoragePutPage, baseURL: baseURL)
            expectEqual(try await messages.nextStringMessage(), "Continue")

            try await webView.load(html: indexedDBPutPage, baseURL: baseURL)
            expectEqual(try await messages.nextStringMessage(), "QuotaExceededError")

            // Terminating the Networking process makes the next quota check read the usage from the files on disk.
            dataStore._terminateNetworkProcess()

            try await webView.load(html: indexedDBPutPage, baseURL: baseURL)
            expectEqual(try await messages.nextStringMessage(), "QuotaExceededError")
        }
    }
}
