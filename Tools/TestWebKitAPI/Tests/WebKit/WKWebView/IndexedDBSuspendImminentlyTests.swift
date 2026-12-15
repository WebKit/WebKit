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

import CoreGraphics
import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestNavigationDelegate
import Testing
import WebKit
private import WebKit_Private.WKProcessPoolPrivate
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebViewPrivateForTesting
private import WebKit_Private.WKWebsiteDataStorePrivate
private import WebKit_Private._WKProcessPoolConfiguration

import struct Foundation.URL
import struct Swift.String

// When a web content process is suspended, the IndexedDB server aborts the in-progress transactions of that process
// that block transactions of other processes, and leaves its other transactions alone. When the Networking process is
// about to be suspended, it aborts every in-progress transaction of a database that keeps its data on disk.

// The values of WebKit::ProcessThrottleState, which `_setThrottleState(forTesting:)` takes.
private enum ProcessThrottleState: Int32 {
    case suspended = 0
    case background = 1
    case foreground = 2
}

extension WKWebView {
    fileprivate func setThrottleState(_ state: ProcessThrottleState) {
        _setThrottleState(forTesting: state.rawValue)
    }
}

#if WTF_PLATFORM_IOS_FAMILY
// Responds to every request with the same HTML.
@MainActor
private final class HTMLSchemeHandler: NSObject, WKURLSchemeHandler {
    private let html: String

    init(html: String) {
        self.html = html
    }

    func webView(_ webView: WKWebView, start urlSchemeTask: any WKURLSchemeTask) {
        guard let url = urlSchemeTask.request.url else {
            urlSchemeTask.didFailWithError(URLError(.badURL))
            return
        }

        urlSchemeTask.didReceive(URLResponse(url: url, mimeType: "text/html", expectedContentLength: -1, textEncodingName: nil))
        urlSchemeTask.didReceive(Data(html.utf8))
        urlSchemeTask.didFinish()
    }

    func webView(_ webView: WKWebView, stop urlSchemeTask: any WKURLSchemeTask) {}
}

// Keeps sending requests to the Networking process of a data store until the task is cancelled, so that the process
// stays active.
@MainActor
private func keepNetworkProcessActive(_ dataStore: WKWebsiteDataStore) async {
    while !Task.isCancelled {
        _ = await dataStore.dataRecords(ofTypes: WKWebsiteDataStore.allWebsiteDataTypes())
    }
}
#endif

// Each test uses its own data store, but the data stores share one Networking process, which a data store terminates
// when its test ends, so the tests run one at a time.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1)))
struct IndexedDBSuspendImminentlyTests {
    private static let webViewFrame = CGRect(x: 0, y: 0, width: 800, height: 600)
    private static let baseURL = URL(string: "http://webkit.org")

    // Each web view gets its own process pool, so that it runs in its own web content process. Sharing the data store
    // makes the web views use the same Networking process, and so the same IndexedDB server.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    private static func makeWebViewInOwnProcess(dataStore: WKWebsiteDataStore) -> (WKWebView, ScriptMessageRecorder) {
        let configuration = WKWebViewConfiguration()
        configuration.processPool = WKProcessPool()
        configuration.websiteDataStore = dataStore
        let messages = ScriptMessageRecorder(addingTo: configuration)
        return (WKWebView(frame: webViewFrame, configuration: configuration), messages)
    }

    #if WTF_PLATFORM_IOS_FAMILY
    @Test
    func suspendImminentlyAbortsInProgressTransaction() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)
            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }

            try await webView.load(testPageNamed: "IndexedDBSuspendImminently")
            #expect(try await messages.nextStringMessage() == "Continue")

            // Resume only once storage is suspended, which is when the in-progress transaction has been aborted.
            dataStore._sendNetworkProcessWillSuspendImminently()
            try await waitForCondition("storage to be suspended", timeout: .seconds(10)) {
                await dataStore._isStorageSuspendedForTesting()
            }
            dataStore._sendNetworkProcessDidResume()

            // The Networking process stays active until this child task is cancelled, when the scope ends.
            async let _ = keepNetworkProcessActive(dataStore)

            #expect(try await messages.nextStringMessage() == "Expected Abort For Suspension")
            #expect(try await messages.nextStringMessage() == "Expected Success After Resume")
        }
    }

    // A third-party database is transient, so it holds no file lock that the suspended Networking process would need to
    // give up, and its transactions are left alone.
    @Test
    func suspendImminentlyDoesNotAbortThirdPartyTransaction() async throws {
        let mainFramePage = """
            <script>
            function postResult(event) {
                window.webkit.messageHandlers.testHandler.postMessage(event.data);
            }
            addEventListener('message', postResult, false);
            </script>
            <iframe src='iframe://'>
            """

        let iframePage = """
            <script>
            function postResult(result) {
                if (window.parent != window.top) {
                    parent.postMessage(result, '*');
                } else {
                    window.webkit.messageHandlers.testHandler.postMessage(result);
                }
            }

            try {
                var request = window.indexedDB.open('IndexedDBSuspendImminentlyForThirdPartyDatabases');
                request.onupgradeneeded = function(event) {
                    var db = event.target.result;
                    var os = db.createObjectStore('TestObjectStore');
                    var transaction = event.target.transaction;
                    transaction.onabort = function(event) {
                        postResult('transaction is aborted');
                    }
                    transaction.oncomplete = function(event) {
                        postResult('transaction is completed');
                    }

                    postResult('database is created');

                    for (let i = 0; i < 1000; i ++)
                        os.put('TestValue', 'TestKey');
                }
                request.onerror = function(event) {
                    postResult('database error: ' + event.target.error.name + ' - ' + event.target.error.message);
                }
            } catch(err) {
                postResult('database error: ' + err.name + ' - ' + err.message);
            }
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            configuration.setURLSchemeHandler(HTMLSchemeHandler(html: iframePage), forURLScheme: "iframe")
            let messages = ScriptMessageRecorder(addingTo: configuration)
            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }

            webView.loadHTMLString(mainFramePage, baseURL: Self.baseURL)
            #expect(try await messages.nextStringMessage() == "database is created")

            dataStore._sendNetworkProcessWillSuspendImminently()
            dataStore._sendNetworkProcessDidResume()

            #expect(try await messages.nextStringMessage() == "transaction is completed")
        }
    }
    #endif // WTF_PLATFORM_IOS_FAMILY

    @Test
    func transactionOfSuspendedProcessDoesNotBlockOtherProcesses() async throws {
        let firstClientPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('SuspendedProcessContentionDatabase');
            request.onupgradeneeded = function(event) {
                event.target.result.createObjectStore('TestObjectStore');
            };
            request.onerror = function() {
                post('first database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction('TestObjectStore', 'readwrite');
                transaction.onabort = function() {
                    post('first transaction aborted');
                };
                transaction.oncomplete = function() {
                    post('first transaction completed');
                };
                var objectStore = transaction.objectStore('TestObjectStore');
                var started = false;
                function keepTransactionAlive() {
                    var putRequest = objectStore.put('TestValue', 'TestKey');
                    putRequest.onsuccess = function() {
                        if (!started) {
                            started = true;
                            post('first transaction started');
                        }
                        keepTransactionAlive();
                    };
                }
                keepTransactionAlive();
            };
            </script>
            """

        let secondClientPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('SuspendedProcessContentionDatabase');
            request.onupgradeneeded = function(event) {
                event.target.result.createObjectStore('TestObjectStore');
            };
            request.onerror = function() {
                post('second database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction('TestObjectStore', 'readwrite');
                transaction.onabort = function() {
                    post('second transaction aborted');
                };
                transaction.oncomplete = function() {
                    post('second transaction completed');
                };
                transaction.objectStore('TestObjectStore').put('OtherValue', 'OtherKey');
            };
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            let (firstWebView, firstMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(firstWebView) }
            firstWebView.loadHTMLString(firstClientPage, baseURL: Self.baseURL)
            #expect(try await firstMessages.nextStringMessage() == "first transaction started")

            // Mark the first web view's process as suspended; its read-write transaction can no longer finish on its own.
            firstWebView.setThrottleState(.suspended)

            let (secondWebView, secondMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(secondWebView) }
            secondWebView.loadHTMLString(secondClientPage, baseURL: Self.baseURL)

            // Without aborting the suspended process's in-progress transaction, this transaction would be queued behind it
            // forever.
            #expect(try await secondMessages.nextStringMessage() == "second transaction completed")

            // The first client learns about the abort the next time it uses the transaction.
            #expect(try await firstMessages.nextStringMessage() == "first transaction aborted")
        }
    }

    @Test
    func readOnlyTransactionOfSuspendedProcessDoesNotBlockOtherProcesses() async throws {
        let firstClientPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('ReadOnlyContentionDatabase');
            request.onupgradeneeded = function(event) {
                event.target.result.createObjectStore('TestObjectStore');
            };
            request.onerror = function() {
                post('first database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction('TestObjectStore', 'readonly');
                transaction.onabort = function() {
                    post('first transaction aborted');
                };
                var objectStore = transaction.objectStore('TestObjectStore');
                var started = false;
                function keepTransactionAlive() {
                    var getRequest = objectStore.get('TestKey');
                    getRequest.onsuccess = function() {
                        if (!started) {
                            started = true;
                            post('first transaction started');
                        }
                        keepTransactionAlive();
                    };
                }
                keepTransactionAlive();
            };
            </script>
            """

        let secondClientPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('ReadOnlyContentionDatabase');
            request.onerror = function() {
                post('second database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction('TestObjectStore', 'readwrite');
                transaction.oncomplete = function() {
                    post('second transaction completed');
                };
                transaction.objectStore('TestObjectStore').put('OtherValue', 'OtherKey');
            };
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            let (firstWebView, firstMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(firstWebView) }
            firstWebView.loadHTMLString(firstClientPage, baseURL: Self.baseURL)
            #expect(try await firstMessages.nextStringMessage() == "first transaction started")

            // The in-progress read-only transaction belongs to the suspended process and shares an object store with the
            // second process's read-write transaction, so it blocks it through the scope-overlap path (rather than the
            // read-write serialization path).
            firstWebView.setThrottleState(.suspended)

            let (secondWebView, secondMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(secondWebView) }
            secondWebView.loadHTMLString(secondClientPage, baseURL: Self.baseURL)

            // The read-write transaction completes only if the suspended process's overlapping read-only transaction is
            // aborted.
            #expect(try await secondMessages.nextStringMessage() == "second transaction completed")
            #expect(try await firstMessages.nextStringMessage() == "first transaction aborted")
        }
    }

    @Test
    func uncontendedTransactionOfSuspendedProcessIsNotAborted() async throws {
        let firstClientPage = """
            <script>
            var stopTransaction = false;
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('UncontendedSuspensionDatabase');
            request.onerror = function() {
                post('first database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction('FirstObjectStore', 'readonly');
                transaction.onabort = function() {
                    post('first transaction aborted');
                };
                transaction.oncomplete = function() {
                    post('first transaction completed');
                };
                var objectStore = transaction.objectStore('FirstObjectStore');
                var started = false;
                function keepTransactionAlive() {
                    if (stopTransaction)
                        return;
                    var getRequest = objectStore.get('TestKey');
                    getRequest.onsuccess = function() {
                        if (!started) {
                            started = true;
                            post('first transaction started');
                        }
                        keepTransactionAlive();
                    };
                }
                keepTransactionAlive();
            };
            </script>
            """

        let secondClientPage = """
            <script>
            var database = null;
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            function runTransaction() {
                var transaction = database.transaction('SecondObjectStore', 'readwrite');
                transaction.oncomplete = function() {
                    post('second transaction completed');
                };
                transaction.objectStore('SecondObjectStore').put('OtherValue', 'OtherKey');
            }
            var request = indexedDB.open('UncontendedSuspensionDatabase');
            request.onupgradeneeded = function(event) {
                event.target.result.createObjectStore('FirstObjectStore');
                event.target.result.createObjectStore('SecondObjectStore');
            };
            request.onerror = function() {
                post('second database error');
            };
            request.onsuccess = function(event) {
                database = event.target.result;
                post('second ready');
            };
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            // Bring up the second web view first and create the database. Keeping its process unsuspended for the rest of
            // the test keeps the Networking process out of suspension; otherwise, once the first process is suspended, the
            // Networking process could suspend too and abort every in-progress transaction through its own suspension path,
            // masking whether the contention-based abort left the uncontended transaction alone.
            let (secondWebView, secondMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(secondWebView) }
            secondWebView.loadHTMLString(secondClientPage, baseURL: Self.baseURL)
            #expect(try await secondMessages.nextStringMessage() == "second ready")

            // Start the first process's read-only transaction on a different object store.
            let (firstWebView, firstMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(firstWebView) }
            firstWebView.loadHTMLString(firstClientPage, baseURL: Self.baseURL)
            #expect(try await firstMessages.nextStringMessage() == "first transaction started")

            // Suspend the first process. Its in-progress read-only transaction touches a different object store than the
            // second process's read-write transaction, so it doesn't block it and must be left alone.
            firstWebView.setThrottleState(.suspended)

            // The second transaction runs concurrently because it doesn't overlap the suspended one.
            try await secondWebView.callJavaScript { "runTransaction()" }
            #expect(try await secondMessages.nextStringMessage() == "second transaction completed")

            // Resume the first process and let its transaction finish. It should complete rather than abort, confirming
            // the uncontended transaction was never touched.
            firstWebView.setThrottleState(.foreground)
            try await firstWebView.callJavaScript { "stopTransaction = true" }
            #expect(try await firstMessages.nextStringMessage() == "first transaction completed")
        }
    }

    @Test
    func abortMultipleTransactionsOfSuspendedProcess() async throws {
        let firstClientPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var storeCount = 10;
            var startedCount = 0;
            var abortedCount = 0;
            var request = indexedDB.open('ManySuspendedTransactionsDatabase');
            request.onupgradeneeded = function(event) {
                var db = event.target.result;
                for (var i = 0; i < storeCount; i++)
                    db.createObjectStore('Store' + i);
            };
            request.onerror = function() {
                post('first database error');
            };
            request.onsuccess = function(event) {
                var db = event.target.result;
                for (var i = 0; i < storeCount; i++) {
                    (function(storeName) {
                        var transaction = db.transaction(storeName, 'readonly');
                        transaction.onabort = function() {
                            abortedCount++;
                            if (abortedCount === storeCount)
                                post('all first transactions aborted');
                        };
                        var objectStore = transaction.objectStore(storeName);
                        var started = false;
                        function keepTransactionAlive() {
                            var getRequest = objectStore.get('TestKey');
                            getRequest.onsuccess = function() {
                                if (!started) {
                                    started = true;
                                    if (++startedCount === storeCount)
                                        post('first transactions started');
                                }
                                keepTransactionAlive();
                            };
                        }
                        keepTransactionAlive();
                    })('Store' + i);
                }
            };
            </script>
            """

        let secondClientPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var storeCount = 10;
            var storeNames = [];
            for (var i = 0; i < storeCount; i++)
                storeNames.push('Store' + i);
            var request = indexedDB.open('ManySuspendedTransactionsDatabase');
            request.onerror = function() {
                post('second database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction(storeNames, 'readwrite');
                transaction.oncomplete = function() {
                    post('second transaction completed');
                };
                transaction.objectStore(storeNames[0]).put('OtherValue', 'OtherKey');
            };
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            let (firstWebView, firstMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(firstWebView) }
            firstWebView.loadHTMLString(firstClientPage, baseURL: Self.baseURL)
            // These waits are long because opening and blocking this many transactions is slow on a loaded machine.
            #expect(try await firstMessages.nextStringMessage(timeout: .seconds(30)) == "first transactions started")

            firstWebView.setThrottleState(.suspended)

            let (secondWebView, secondMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(secondWebView) }
            secondWebView.loadHTMLString(secondClientPage, baseURL: Self.baseURL)

            // The read-write transaction covers every object store, so each of the suspended process's transactions blocks
            // it and is aborted.
            #expect(try await secondMessages.nextStringMessage(timeout: .seconds(30)) == "second transaction completed")
            #expect(try await firstMessages.nextStringMessage(timeout: .seconds(30)) == "all first transactions aborted")
        }
    }

    // The queued transactions run one at a time after the process resumes, so there are few of them to keep the test fast
    // on a loaded machine.
    @Test
    func manyQueuedTransactionsOfSuspendedProcessAreDeferredNotAborted() async throws {
        let firstClientPage = """
            <script>
            var transactionCount = 10;
            var completedCount = 0;
            var abortedCount = 0;
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            function checkQueuedTransactionsSettled() {
                if (completedCount + abortedCount === transactionCount - 1)
                    post('queued transactions settled completed=' + completedCount + ' aborted=' + abortedCount);
            }
            var request = indexedDB.open('ManyQueuedSuspendedTransactionsDatabase');
            request.onupgradeneeded = function(event) {
                event.target.result.createObjectStore('Store');
            };
            request.onerror = function() {
                post('first database error');
            };
            request.onsuccess = function(event) {
                var db = event.target.result;
                var firstTransaction = db.transaction('Store', 'readwrite');
                firstTransaction.onabort = function() {
                    post('first transaction aborted');
                };
                var objectStore = firstTransaction.objectStore('Store');
                function keepTransactionAlive() {
                    objectStore.get('TestKey').onsuccess = keepTransactionAlive;
                }
                keepTransactionAlive();
                for (var i = 1; i < transactionCount; i++) {
                    var transaction = db.transaction('Store', 'readwrite');
                    transaction.onabort = function() {
                        abortedCount++;
                        checkQueuedTransactionsSettled();
                    };
                    transaction.oncomplete = function() {
                        completedCount++;
                        checkQueuedTransactionsSettled();
                    };
                    transaction.objectStore('Store').put('Value' + i, 'Key' + i);
                }
                objectStore.get('TestKey').onsuccess = function() {
                    post('first transactions queued');
                };
            };
            </script>
            """

        let secondClientPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('ManyQueuedSuspendedTransactionsDatabase');
            request.onerror = function() {
                post('second database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction('Store', 'readwrite');
                transaction.oncomplete = function() {
                    post('second transaction completed');
                };
                transaction.objectStore('Store').put('OtherValue', 'OtherKey');
            };
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            let (firstWebView, firstMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(firstWebView) }
            firstWebView.loadHTMLString(firstClientPage, baseURL: Self.baseURL)
            // This request is issued after every transaction, so its reply means the server has them all.
            #expect(try await firstMessages.nextStringMessage(timeout: .seconds(30)) == "first transactions queued")
            let networkProcessIdentifier = dataStore._networkProcessIdentifier()
            try #require(networkProcessIdentifier != 0)

            firstWebView.setThrottleState(.suspended)

            let (secondWebView, secondMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(secondWebView) }
            secondWebView.loadHTMLString(secondClientPage, baseURL: Self.baseURL)

            #expect(try await secondMessages.nextStringMessage(timeout: .seconds(30)) == "second transaction completed")
            #expect(try await firstMessages.nextStringMessage(timeout: .seconds(30)) == "first transaction aborted")

            // The Networking process must not have crashed and relaunched.
            #expect(dataStore._networkProcessIdentifier() == networkProcessIdentifier)

            firstWebView.setThrottleState(.foreground)
            let settled = try await firstMessages.nextStringMessage(timeout: .seconds(30))
            #expect(settled == "queued transactions settled completed=9 aborted=0")
        }
    }

    @Test
    func transactionOfSuspendedProcessIsNotAbortedByItsOwnQueuedTransaction() async throws {
        let clientPage = """
            <script>
            var stopFirstTransaction = false;
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('OwnQueuedTransactionDatabase');
            request.onupgradeneeded = function(event) {
                event.target.result.createObjectStore('Store');
            };
            request.onerror = function() {
                post('database error');
            };
            request.onsuccess = function(event) {
                var db = event.target.result;
                var firstTransaction = db.transaction('Store', 'readwrite');
                firstTransaction.onabort = function() {
                    post('first transaction aborted');
                };
                firstTransaction.oncomplete = function() {
                    post('first transaction completed');
                };
                var objectStore = firstTransaction.objectStore('Store');
                function keepTransactionAlive() {
                    if (stopFirstTransaction)
                        return;
                    objectStore.get('TestKey').onsuccess = keepTransactionAlive;
                }
                keepTransactionAlive();
                var secondTransaction = db.transaction('Store', 'readwrite');
                secondTransaction.onabort = function() {
                    post('second transaction aborted');
                };
                secondTransaction.oncomplete = function() {
                    post('second transaction completed');
                };
                secondTransaction.objectStore('Store').put('OtherValue', 'OtherKey');
                objectStore.get('TestKey').onsuccess = function() {
                    post('second transaction queued');
                };
            };
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            // Keep another web view's process alive and unsuspended, so that the Networking process isn't suspended and
            // doesn't abort the transaction through a different path.
            let (holderWebView, _) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(holderWebView) }
            try await holderWebView.load(html: "<script></script>", baseURL: Self.baseURL)

            let (webView, messages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(webView) }
            webView.loadHTMLString(clientPage, baseURL: Self.baseURL)
            // This request is issued after the second transaction, so its reply means the server has it.
            #expect(try await messages.nextStringMessage() == "second transaction queued")

            // The in-progress transaction only blocks a transaction of the same, suspended client, so there is no live
            // client waiting on it and it must be left alone.
            webView.setThrottleState(.suspended)
            webView.setThrottleState(.foreground)

            try await webView.callJavaScript { "stopFirstTransaction = true" }
            #expect(try await messages.nextStringMessage() == "first transaction completed")
            #expect(try await messages.nextStringMessage() == "second transaction completed")
        }
    }

    @Test
    func transactionOfSuspendedProcessIsAbortedWhenAnotherSuspendedProcessResumes() async throws {
        let holderPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('SuspendedContentionOnResumeDatabase', 1);
            request.onupgradeneeded = function(event) {
                event.target.result.createObjectStore('Store');
                event.target.result.createObjectStore('Sync');
            };
            request.onerror = function() {
                post('holder database error');
            };
            request.onsuccess = function(event) {
                var transaction = event.target.result.transaction('Store', 'readwrite');
                transaction.onabort = function() {
                    post('holder transaction aborted');
                };
                var objectStore = transaction.objectStore('Store');
                var started = false;
                function keepTransactionAlive() {
                    objectStore.put('HolderValue', 'HolderKey').onsuccess = function() {
                        if (!started) {
                            started = true;
                            post('holder transaction started');
                        }
                        keepTransactionAlive();
                    };
                }
                keepTransactionAlive();
            };
            </script>
            """

        let waiterPage = """
            <script>
            function post(message) {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            var request = indexedDB.open('SuspendedContentionOnResumeDatabase');
            request.onerror = function() {
                post('waiter database error');
            };
            request.onsuccess = function(event) {
                var db = event.target.result;
                var blockedTransaction = db.transaction('Store', 'readwrite');
                blockedTransaction.oncomplete = function() {
                    post('waiter transaction completed');
                };
                blockedTransaction.objectStore('Store').put('WaiterValue', 'WaiterKey');
                var syncTransaction = db.transaction('Sync', 'readonly');
                syncTransaction.oncomplete = function() {
                    post('waiter transaction queued');
                };
                syncTransaction.objectStore('Sync').get('TestKey');
            };
            </script>
            """

        try await withTemporaryWebsiteDataStore { dataStore, _ throws in
            let (holderWebView, holderMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(holderWebView) }
            holderWebView.loadHTMLString(holderPage, baseURL: Self.baseURL)
            #expect(try await holderMessages.nextStringMessage() == "holder transaction started")

            // The transaction on the other object store is not blocked, so its completion means the server has already
            // received the blocked one ahead of it on the same connection.
            let (waiterWebView, waiterMessages) = Self.makeWebViewInOwnProcess(dataStore: dataStore)
            defer { extendLifetime(waiterWebView) }
            waiterWebView.loadHTMLString(waiterPage, baseURL: Self.baseURL)
            #expect(try await waiterMessages.nextStringMessage() == "waiter transaction queued")

            // While both processes are suspended, the holder's transaction blocks no live client. Once the waiter's process
            // resumes, it does, and is aborted.
            waiterWebView.setThrottleState(.suspended)
            holderWebView.setThrottleState(.suspended)

            waiterWebView.setThrottleState(.foreground)
            #expect(try await waiterMessages.nextStringMessage() == "waiter transaction completed")
            #expect(try await holderMessages.nextStringMessage() == "holder transaction aborted")
        }
    }

    // A page that a service worker controls stores a value, navigates to another site in a new process, and goes back. A
    // transaction after going back still reads the value, whether the page comes back from the back/forward cache or loads
    // again.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [true, false])
    func transactionAfterCrossSiteNavigationWithServiceWorker(backForwardCacheEnabled: Bool) async throws {
        let page = """
            <script>
            function post(message)
            {
                window.webkit.messageHandlers.testHandler.postMessage(message);
            }
            const database = new Promise((resolve, reject) => {
                const request = indexedDB.open("BackNavigationDatabase", 1);
                request.onupgradeneeded = () => request.result.createObjectStore("store");
                request.onsuccess = () => resolve(request.result);
                request.onerror = () => reject(request.error);
            });
            async function transaction(value)
            {
                const connection = await database;
                return new Promise((resolve, reject) => {
                    const transaction = connection.transaction("store", "readwrite");
                    const store = transaction.objectStore("store");
                    const request = value ? store.put(value, "key") : store.get("key");
                    transaction.oncomplete = () => resolve(request.result);
                    transaction.onabort = transaction.onerror = () => reject(transaction.error);
                });
            }
            async function read()
            {
                await navigator.serviceWorker.register("/worker.js");
                await navigator.serviceWorker.ready;
                if (!navigator.serviceWorker.controller)
                    await new Promise(resolve => navigator.serviceWorker.addEventListener("controllerchange", resolve, { once: true }));
                const value = await transaction();
                post(value === undefined ? "empty" : value);
            }
            addEventListener("pageshow", () => read().catch(error => post(String(error))));
            </script>
            """

        var server = try HTTPServer(protocol: .http) {
            Route("/") {
                page
            }

            Route("/worker.js", headerFields: ["Content-Type": "application/javascript"]) {
                "addEventListener('activate', event => event.waitUntil(clients.claim()));"
            }

            Route("/other.html") {
                "<p>Other site</p>"
            }
        }

        try await server.run { serverConfiguration in
            let processPoolConfiguration = _WKProcessPoolConfiguration()
            processPoolConfiguration.pageCacheEnabled = backForwardCacheEnabled
            processPoolConfiguration.processSwapsOnNavigation = true
            let processPool = WKProcessPool._processPool(with: processPoolConfiguration)

            let configuration = WKWebViewConfiguration()
            configuration.processPool = try #require(processPool)
            configuration.websiteDataStore = .nonPersistent()
            let messages = ScriptMessageRecorder(addingTo: configuration)

            let navigationDelegate = TestNavigationDelegate()
            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer {
                extendLifetime(webView)
                extendLifetime(navigationDelegate)
            }
            webView.navigationDelegate = navigationDelegate

            webView.load(URLRequest(url: serverConfiguration.address))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(try await messages.nextStringMessage() == "empty")

            try await webView.callJavaScript { "await transaction('TestValue')" }
            let initialProcessIdentifier = webView._webProcessIdentifier

            webView.load(URLRequest(url: serverConfiguration.localhostAddress.appending(path: "other.html")))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != initialProcessIdentifier)

            webView.goBack()
            #expect(try await messages.nextStringMessage() == "TestValue")
        }
    }
}
