// Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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
import Testing
import WebKit
private import WebKit_Private.WKPreferencesPrivate
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebsiteDataStorePrivate

import struct Foundation.URL
import struct Foundation.URLRequest
import struct Swift.String

@MainActor
private final class SchemeHandler: NSObject, WKURLSchemeHandler {
    private let responseProvider: (URL) -> (mimeType: String, body: String)

    init(responseProvider: @escaping (URL) -> (mimeType: String, body: String)) {
        self.responseProvider = responseProvider
    }

    convenience init(html: String) {
        self.init { _ in (mimeType: "text/html", body: html) }
    }

    func webView(_ webView: WKWebView, start urlSchemeTask: any WKURLSchemeTask) {
        guard let url = urlSchemeTask.request.url else {
            urlSchemeTask.didFailWithError(URLError(.badURL))
            return
        }

        let (mimeType, body) = responseProvider(url)
        let response = URLResponse(url: url, mimeType: mimeType, expectedContentLength: 0, textEncodingName: nil)
        urlSchemeTask.didReceive(response)
        urlSchemeTask.didReceive(Data(body.utf8))
        urlSchemeTask.didFinish()
    }

    func webView(_ webView: WKWebView, stop urlSchemeTask: any WKURLSchemeTask) {}
}

private let mainFramePersistenceHTML = """
    <script>
    function postResult(event) {
        window.webkit.messageHandlers.testHandler.postMessage(event.data);
    }
    addEventListener('message', postResult, false);
    </script>
    <iframe src='iframe://'>
    """

private let thirdPartyIframeHTML = """
    <script>
    function postResult(result) {
        if (window.parent != window.top) {
            parent.postMessage(result, '*');
        } else {
            window.webkit.messageHandlers.testHandler.postMessage(result);
        }
    }

    try {
        var request = window.indexedDB.open('IndexedDBThirdPartyFrameHasAccess');
        var db = null;
        request.onupgradeneeded = function(event) {
            db = event.target.result;
            var objectStore = db.createObjectStore('TestObjectStore');
            var putRequest = objectStore.put('TestValue', 'TestKey');
            putRequest.onsuccess = function(event) {
                postResult('database is created - put item success');
            }
            putRequest.onerror = function(event) {
                postResult('database is created - put item error: ' + event.target.error.name + ' - ' + event.target.error.message);
            }
        }
        request.onsuccess = function(event) {
            if (db)
                return;
            db = event.target.result;
            var objectStore = db.transaction(['TestObjectStore']).objectStore('TestObjectStore');
            var getRequest = objectStore.get('TestKey');
            getRequest.onsuccess = function(event) {
                postResult('database exists - get item success: ' + event.target.result);
            }
            getRequest.onerror = function(event) {
                postResult('database exists - get item error: ' + event.target.error.name + ' - ' + event.target.error.message);
            }
        }
        request.onerror = function(event) {
            if (!db) {
                postResult('database error: ' + event.target.error.name + ' - ' + event.target.error.message);
            }
        }
    } catch(err) {
        postResult('database error: ' + err.name + ' - ' + err.message);
    }
    </script>
    """

private func fileExists(_ url: URL) -> Bool {
    FileManager.default.fileExists(atPath: url.path(percentEncoded: false))
}

@MainActor
@Suite(.serialized, .timeLimit(.minutes(1)))
struct IndexedDBPersistenceTests {
    private static let webViewFrame = CGRect(x: 0, y: 0, width: 800, height: 600)

    private func loadThirdPartyPage(in webView: WKWebView, messages: ScriptMessageRecorder) async throws -> String {
        let baseURL = try #require(URL(string: "http://webkit.org"))
        webView.loadHTMLString(mainFramePersistenceHTML, baseURL: baseURL)
        return try await messages.nextStringMessage()
    }

    @Test
    func persistence() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ in
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)

            let firstPage = try #require(Bundle.testResources.url(forResource: "IndexedDBPersistence-1", withExtension: "html"))
            let secondPage = try #require(Bundle.testResources.url(forResource: "IndexedDBPersistence-2", withExtension: "html"))

            do {
                let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
                defer { extendLifetime(webView) }
                webView.load(URLRequest(url: firstPage))

                #expect(try await messages.nextStringMessage() == "UpgradeNeeded")
                #expect(try await messages.nextStringMessage() == "Success")
            }

            dataStore._terminateNetworkProcess()

            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }
            webView.load(URLRequest(url: secondPage))

            #expect(try await messages.nextStringMessage() == "2 TestObjectStore")
        }
    }

    @Test
    func persistencePrivate() async throws {
        let configuration = WKWebViewConfiguration()
        configuration.websiteDataStore = .nonPersistent()
        let messages = ScriptMessageRecorder(addingTo: configuration)

        let firstPage = try #require(Bundle.testResources.url(forResource: "IndexedDBPersistence-1", withExtension: "html"))
        let secondPage = try #require(Bundle.testResources.url(forResource: "IndexedDBPersistence-2", withExtension: "html"))

        let firstWebViewPID: Int32
        do {
            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }
            webView.load(URLRequest(url: firstPage))

            #expect(try await messages.nextStringMessage() == "UpgradeNeeded")
            #expect(try await messages.nextStringMessage() == "Success")
            firstWebViewPID = webView._webProcessIdentifier
        }

        let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
        defer { extendLifetime(webView) }
        webView.load(URLRequest(url: secondPage))

        #expect(try await messages.nextStringMessage() == "2 TestObjectStore")
        #expect(firstWebViewPID != webView._webProcessIdentifier)
    }

    @Test
    func dataRemoval() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ in
            let websiteDataTypes: Set = [WKWebsiteDataTypeIndexedDBDatabases]

            await dataStore.removeData(ofTypes: websiteDataTypes, modifiedSince: .distantPast)
            #expect(await dataStore.dataRecords(ofTypes: websiteDataTypes).isEmpty)

            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)

            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }
            let page = try #require(Bundle.testResources.url(forResource: "IndexedDBPersistence-1", withExtension: "html"))
            webView.load(URLRequest(url: page))
            #expect(try await messages.nextStringMessage() == "UpgradeNeeded")
            #expect(try await messages.nextStringMessage() == "Success")

            let dataRecords = await dataStore.dataRecords(ofTypes: websiteDataTypes)
            try #require(dataRecords.count == 1)
            await dataStore.removeData(ofTypes: websiteDataTypes, for: dataRecords)

            #expect(await dataStore.dataRecords(ofTypes: websiteDataTypes).isEmpty)
        }
    }

    @Test
    func thirdPartyFrameHasAccess() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ in
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)
            configuration.setURLSchemeHandler(SchemeHandler(html: thirdPartyIframeHTML), forURLScheme: "iframe")

            do {
                let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
                let secondWebView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
                defer { extendLifetime((webView, secondWebView)) }

                let firstResult = try await loadThirdPartyPage(in: webView, messages: messages)
                #expect(firstResult == "database is created - put item success")

                let secondResult = try await loadThirdPartyPage(in: secondWebView, messages: messages)
                #expect(secondResult == "database exists - get item success: TestValue")
            }

            dataStore._terminateNetworkProcess()

            // Third-party IDB storage is stored in the memory of the Networking process.
            let thirdWebView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(thirdWebView) }
            let thirdResult = try await loadThirdPartyPage(in: thirdWebView, messages: messages)
            #expect(thirdResult == "database is created - put item success")
        }
    }

    @Test
    func thirdPartyDataRemoval() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ in
            let websiteDataTypes: Set = [WKWebsiteDataTypeIndexedDBDatabases]
            await dataStore.removeData(ofTypes: websiteDataTypes, modifiedSince: .distantPast)

            WKWebsiteDataStore._allowWebsiteDataRecordsForAllOrigins()

            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)
            configuration.setURLSchemeHandler(SchemeHandler(html: thirdPartyIframeHTML), forURLScheme: "iframe")

            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            let secondWebView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            let thirdWebView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime((webView, secondWebView, thirdWebView)) }

            #expect(try await loadThirdPartyPage(in: webView, messages: messages) == "database is created - put item success")

            let iframeURL = try #require(URL(string: "iframe://"))
            secondWebView.load(URLRequest(url: iframeURL))
            #expect(try await messages.nextStringMessage() == "database is created - put item success")

            let records = await dataStore.dataRecords(ofTypes: websiteDataTypes)
            #expect(records.map(\.displayName).sorted() == ["iframe", "webkit.org"])
            await dataStore.removeData(ofTypes: websiteDataTypes, for: records)

            #expect(try await loadThirdPartyPage(in: thirdWebView, messages: messages) == "database is created - put item success")
        }
    }

    @Test
    func thirdPartyStorageLayout() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ in
            let webkitURL = try #require(URL(string: "http://webkit.org"))
            let iframeURL = try #require(URL(string: "iframe://"))

            let webkitIframeRootDirectory = await dataStore.originDirectory(
                for: iframeURL,
                topOrigin: webkitURL,
                type: WKWebsiteDataTypeIndexedDBDatabases
            )
            let webkitIframeDatabaseFile = webkitIframeRootDirectory.appending(
                components: sqliteFileNameHash("IndexedDBThirdPartyFrameHasAccess"),
                "IndexedDB.sqlite3",
                directoryHint: .notDirectory
            )
            let iframeWebKitRootDirectory = await dataStore.originDirectory(
                for: webkitURL,
                topOrigin: iframeURL,
                type: WKWebsiteDataTypeIndexedDBDatabases
            )

            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)
            configuration.setURLSchemeHandler(SchemeHandler(html: thirdPartyIframeHTML), forURLScheme: "iframe")
            // Allow the third-party frame to store data on disk.
            configuration.preferences._storageBlockingPolicy = .allowAll

            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }
            #expect(try await loadThirdPartyPage(in: webView, messages: messages) == "database is created - put item success")

            #expect(fileExists(webkitIframeRootDirectory))
            #expect(fileExists(webkitIframeDatabaseFile))
            #expect(!fileExists(iframeWebKitRootDirectory))
        }
    }
}
