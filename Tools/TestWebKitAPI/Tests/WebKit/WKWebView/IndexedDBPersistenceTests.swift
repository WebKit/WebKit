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
private import TestWebKitAPILibrary.Helpers.cocoa.TestNavigationDelegate
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
import WebKit
private import WebKit_Private.WKPreferencesPrivate
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebsiteDataStorePrivate
private import WebKit_Private._WKWebsiteDataStoreConfiguration

import struct Foundation.URL
import struct Foundation.URLRequest
import struct Swift.String

#if WTF_PLATFORM_MAC
private import AppKit
#endif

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

    @Test
    func migrateThirdPartyDataToGeneralStorageDirectory() async throws {
        let resourceSalt = try #require(Bundle.testResources.url(forResource: "general-storage-directory", withExtension: "salt"))
        let resourceDatabase = try #require(
            Bundle.testResources.url(forResource: "indexeddb-persistence-third-party", withExtension: "sqlite3")
        )
        let hashedDatabaseName = sqliteFileNameHash("IndexedDBThirdPartyFrameHasAccess")

        func populateLegacyThirdPartyDatabase(_ storeConfiguration: _WKWebsiteDataStoreConfiguration) throws {
            storeConfiguration.unifiedOriginStorageLevel = .basic

            let generalStorageDirectory = try #require(storeConfiguration.generalStorageDirectory)
            try FileManager.default.createDirectory(at: generalStorageDirectory, withIntermediateDirectories: true)
            try FileManager.default.copyItem(
                at: resourceSalt,
                to: generalStorageDirectory.appending(path: "salt", directoryHint: .notDirectory)
            )

            let oldWebKitIframeDatabaseDirectory = storeConfiguration._indexedDBDatabaseDirectory.appending(
                components: "v1",
                "http_webkit.org_0",
                "iframe__0",
                hashedDatabaseName,
                directoryHint: .isDirectory
            )
            try FileManager.default.createDirectory(at: oldWebKitIframeDatabaseDirectory, withIntermediateDirectories: true)
            try FileManager.default.copyItem(
                at: resourceDatabase,
                to: oldWebKitIframeDatabaseDirectory.appending(path: "IndexedDB.sqlite3", directoryHint: .notDirectory)
            )
        }

        try await withTemporaryWebsiteDataStore(configure: populateLegacyThirdPartyDatabase) { dataStore, storeConfiguration in
            let generalStorageDirectory = try #require(storeConfiguration.generalStorageDirectory)
            let webkitOriginHash = "EAO66s8JvCWNn4D3YQut5pXfiGF_UXNZGvMGN6aKILg"
            let iframeOriginHash = "vudvbMlKXj1m6RibnVvc8PdAdcXZsNE6ON_Al7yqOsg"
            let webkitOriginDirectory = generalStorageDirectory.appending(
                components: webkitOriginHash,
                webkitOriginHash,
                directoryHint: .isDirectory
            )
            let webkitOriginFile = webkitOriginDirectory.appending(path: "origin", directoryHint: .notDirectory)
            let wrongWebKitIframeDatabaseDirectory = webkitOriginDirectory.appending(
                components: "IndexedDB",
                "iframe__0",
                directoryHint: .isDirectory
            )
            let webkitIframeOriginDirectory = generalStorageDirectory.appending(
                components: webkitOriginHash,
                iframeOriginHash,
                directoryHint: .isDirectory
            )
            let webkitIframeOriginFile = webkitIframeOriginDirectory.appending(path: "origin", directoryHint: .notDirectory)
            let webkitIframeDatabaseFile = webkitIframeOriginDirectory.appending(
                components: "IndexedDB",
                hashedDatabaseName,
                "IndexedDB.sqlite3",
                directoryHint: .notDirectory
            )

            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)
            configuration.setURLSchemeHandler(SchemeHandler(html: thirdPartyIframeHTML), forURLScheme: "iframe")
            configuration.preferences._storageBlockingPolicy = .allowAll

            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(webView) }

            // Opening a first-party database must not migrate third-party data.
            let firstPartyHTML = """
                <script>
                var request = window.indexedDB.open('TestDatabase');
                request.onsuccess = function() {
                    window.webkit.messageHandlers.testHandler.postMessage('database is created');
                };
                request.onerror = function() {
                    window.webkit.messageHandlers.testHandler.postMessage('database error');
                };
                </script>
                """
            let webkitURL = try #require(URL(string: "http://webkit.org"))
            webView.loadHTMLString(firstPartyHTML, baseURL: webkitURL)
            #expect(try await messages.nextStringMessage() == "database is created")
            #expect(fileExists(webkitOriginFile))
            #expect(!fileExists(wrongWebKitIframeDatabaseDirectory))

            // Opening the third-party database migrates its data so it can be read.
            let migratedResult = try await loadThirdPartyPage(in: webView, messages: messages)
            #expect(migratedResult == "database exists - get item success: TestValue")
            #expect(fileExists(webkitIframeOriginFile))
            #expect(fileExists(webkitIframeDatabaseFile))
        }
    }

    @Test
    func thirdPartyWorkerHasAccess() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ in
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)
            var requestedWorkerURLs: [String] = []
            configuration.setURLSchemeHandler(
                SchemeHandler { url in
                    if url.absoluteString == "iframe://" {
                        return (mimeType: "text/html", body: workerFrameHTML)
                    }
                    requestedWorkerURLs.append(url.absoluteString)
                    return (mimeType: "text/javascript", body: indexedDBWorkerScript)
                },
                forURLScheme: "iframe"
            )

            do {
                let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
                let secondWebView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
                defer { extendLifetime((webView, secondWebView)) }

                let firstResult = try await loadThirdPartyPage(in: webView, messages: messages)
                #expect(firstResult == "database is created")

                let secondResult = try await loadThirdPartyPage(in: secondWebView, messages: messages)
                #expect(secondResult == "database exists")
            }

            dataStore._terminateNetworkProcess()

            let thirdWebView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime(thirdWebView) }
            let thirdResult = try await loadThirdPartyPage(in: thirdWebView, messages: messages)
            #expect(thirdResult == "database is created")
            #expect(requestedWorkerURLs == Array(repeating: "iframe:///worker.js", count: 3))
        }
    }

    @Test
    func getDatabases() async throws {
        try await withTemporaryWebsiteDataStore { dataStore, _ in
            await dataStore.removeData(ofTypes: [WKWebsiteDataTypeIndexedDBDatabases], modifiedSince: .distantPast)

            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            let messages = ScriptMessageRecorder(addingTo: configuration)
            configuration.setURLSchemeHandler(SchemeHandler(html: getDatabasesFrameHTML), forURLScheme: "webkit")

            let webView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            let secondWebView = WKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer { extendLifetime((webView, secondWebView)) }

            let appleURL = try #require(URL(string: "http://apple.com"))
            let webkitURL = try #require(URL(string: "webkit://"))

            webView.loadHTMLString(getDatabasesMainHTML, baseURL: appleURL)
            #expect(try await messages.nextStringMessage() == #"databases: [{"name":"IndexedDBGetDatabases","version":1}]"#)

            webView.startEvaluatingJavaScript("loadFrame()")
            #expect(try await messages.nextStringMessage() == "child frame databases: []")

            secondWebView.load(URLRequest(url: webkitURL))
            #expect(try await messages.nextStringMessage() == "main frame databases: []")

            // Getting databases should not create files on disk.
            let appleDirectoryURL = await dataStore.originDirectory(
                for: appleURL,
                topOrigin: appleURL,
                type: WKWebsiteDataTypeIndexedDBDatabases
            )
            let webkitDirectoryURL = await dataStore.originDirectory(
                for: webkitURL,
                topOrigin: webkitURL,
                type: WKWebsiteDataTypeIndexedDBDatabases
            )
            let appleWebKitDirectoryURL = await dataStore.originDirectory(
                for: webkitURL,
                topOrigin: appleURL,
                type: WKWebsiteDataTypeIndexedDBDatabases
            )

            #expect(fileExists(appleDirectoryURL))
            #expect(!fileExists(appleWebKitDirectoryURL))
            #expect(!fileExists(webkitDirectoryURL))
        }
    }

    @Test
    func getDatabasesFromCrossOriginIframe() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/main") {
                """
                <script>
                window.addEventListener('message', function(event) {
                    window.webkit.messageHandlers.testHandler.postMessage(event.data);
                });
                </script>
                <iframe src='https://webkit.org/iframe'></iframe>
                """
            }

            Route("/iframe") {
                """
                <script>
                var request = indexedDB.open('CrossOriginIframeDB');
                request.onsuccess = function(event) {
                    indexedDB.databases().then(function(databases) {
                        parent.postMessage('databases: ' + JSON.stringify(databases), '*');
                    });
                };
                </script>
                """
            }
        }

        try await server.run { serverConfiguration in
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            let messages = ScriptMessageRecorder(addingTo: configuration)
            let navigationDelegate = TestNavigationDelegate()
            navigationDelegate.allowAnyTLSCertificate()

            let webView = TestWKWebView(frame: Self.webViewFrame, configuration: configuration)
            defer {
                #if WTF_PLATFORM_MAC
                webView.hostWindow()?.close()
                #endif
                webView.removeFromTestWindow()
                extendLifetime((webView, navigationDelegate))
            }
            webView.navigationDelegate = navigationDelegate

            let mainURL = try #require(URL(string: "https://apple.com/main"))
            webView.load(URLRequest(url: mainURL))
            #expect(try await messages.nextStringMessage() == #"databases: [{"name":"CrossOriginIframeDB","version":1}]"#)
        }
    }

    @Test
    func getFileByIndex() async throws {
        try await withTemporaryDirectory(prefix: "IndexedDBOpenPanel") { fileDirectoryURL in
            try await withTemporaryWebsiteDataStore { dataStore, _ in
                await dataStore.removeData(ofTypes: [WKWebsiteDataTypeIndexedDBDatabases], modifiedSince: .distantPast)

                let configuration = WKWebViewConfiguration()
                configuration.websiteDataStore = dataStore
                let messages = ScriptMessageRecorder(addingTo: configuration)

                let uiDelegate = OpenPanelUIDelegate(directoryURL: fileDirectoryURL)
                let webView = TestWKWebView(frame: CGRect(x: 0, y: 0, width: 100, height: 100), configuration: configuration)
                defer {
                    #if WTF_PLATFORM_MAC
                    webView.hostWindow()?.close()
                    #endif
                    webView.removeFromTestWindow()
                    extendLifetime((webView, uiDelegate))
                }
                webView.uiDelegate = uiDelegate

                let baseURL = try #require(URL(string: "https://webkit.org"))
                webView.loadHTMLString(openFileHTML, baseURL: baseURL)
                #expect(try await messages.nextStringMessage() == "Opened")

                webView.click(onElementID: "file")
                #expect(try await messages.nextStringMessage() == "Put")

                let observedPanel = try #require(uiDelegate.observedPanel)
                #expect(!observedPanel.allowsMultipleSelection)
                #expect(!observedPanel.allowsDirectories)
                let selectedFileURL = try #require(uiDelegate.selectedFileURL)
                // Remove the file on disk to validate that the database stores a copy.
                try FileManager.default.removeItem(at: selectedFileURL)
                webView._killWebContentProcessAndResetState()

                webView.loadHTMLString(openFileHTML, baseURL: baseURL)
                #expect(try await messages.nextStringMessage() == "Opened")

                webView.startEvaluatingJavaScript("indexGetAll()")
                #expect(try await messages.nextStringMessage() == "This is test file")

                webView.startEvaluatingJavaScript("indexGet()")
                #expect(try await messages.nextStringMessage() == "This is test file")
            }
        }
    }
}

@MainActor
private final class OpenPanelUIDelegate: NSObject, WKUIDelegate {
    struct ObservedPanel {
        let allowsMultipleSelection: Bool
        let allowsDirectories: Bool
    }

    private let directoryURL: URL
    private(set) var observedPanel: ObservedPanel?
    private(set) var selectedFileURL: URL?

    init(directoryURL: URL) {
        self.directoryURL = directoryURL
    }

    func webView(
        _ webView: WKWebView,
        runOpenPanelWith parameters: WKOpenPanelParameters,
        initiatedByFrame frame: WKFrameInfo
    ) async -> [URL]? {
        observedPanel = ObservedPanel(
            allowsMultipleSelection: parameters.allowsMultipleSelection,
            allowsDirectories: parameters.allowsDirectories
        )
        let fileURL = directoryURL.appending(path: "IndexedDBPersistence.txt", directoryHint: .notDirectory)
        guard (try? Data("This is test file".utf8).write(to: fileURL)) != nil else {
            return nil
        }
        selectedFileURL = fileURL
        return [fileURL]
    }
}

private let indexedDBWorkerScript = """
    try {
        var request = indexedDB.open('IndexedDBThirdPartyWorkerHasAccess');
        var db = null;
        request.onupgradeneeded = function(event) {
            db = event.target.result;
            self.postMessage('database is created');
        }
        request.onsuccess = function(event) {
            if (db)
                return;
            self.postMessage('database exists');
        }
        request.onerror = function(event) {
            if (!db) {
                self.postMessage('database error: ' + event.target.error.name + ' - ' + event.target.error.message);
            }
        }
    } catch(err) {
        self.postMessage('database error: ' + err.name + ' - ' + err.message);
    }
    """

private let workerFrameHTML = """
    <script>
        var worker = new Worker('worker.js');
        worker.onmessage = function(event) {
            parent.postMessage(event.data, '*');
        };
    </script>
    """

private let getDatabasesMainHTML = """
    <script>
    function sendMessage(message) {
        window.webkit.messageHandlers.testHandler.postMessage(message);
    }
    function postResult(event) {
        sendMessage(event.data);
    }
    function postDatabases(databases) {
        sendMessage('databases: ' + JSON.stringify(databases));
    }
    function loadFrame() {
        var frame = document.createElement('iframe');
        frame.src = 'webkit://';
        document.body.appendChild(frame);
    }
    addEventListener('message', postResult, false);
    var request = indexedDB.open('IndexedDBGetDatabases');
    request.onsuccess = function(event) {
        indexedDB.databases().then(postDatabases);
    }
    </script>
    """

private let getDatabasesFrameHTML = """
    <script>
    function postResult(result) {
        if (window.self !== window.top)
            parent.postMessage(result, '*');
        else
            window.webkit.messageHandlers.testHandler.postMessage(result);
    }
    function postDatabases(databases) {
        var prefix = 'main frame databases: ';
        if (window.self !== window.top)
            prefix = 'child frame databases: ';
        postResult(prefix + JSON.stringify(databases));
    }
    indexedDB.databases().then(postDatabases);
    </script>
    """

private let openFileHTML = """
    <input style='width: 100vw; height: 100vh;' id='file' type='file'>
    <script>
    var database = null;
    var selectedFile = null;
    function fileSelected(event) {
        selectedFile = event.target.files[0];
        if (!database) {
            window.webkit.messageHandlers.testHandler.postMessage('Error: no database');
            return;
        }
        const transaction = database.transaction('TestObjectStore', 'readwrite');
        const objectStore = transaction.objectStore('TestObjectStore');
        objectStore.put({ });
        const request = objectStore.put({ index:1, file: selectedFile });
        request.onsuccess = function() {
            window.webkit.messageHandlers.testHandler.postMessage('Put');
        };
        request.onerror = function() {
            window.webkit.messageHandlers.testHandler.postMessage('Error: put failed');
        };
    }
    function indexGetAll() {
        if (!database) {
            window.webkit.messageHandlers.testHandler.postMessage('Error: no database');
            return;
        }
        const transaction = database.transaction('TestObjectStore');
        const objectStore = transaction.objectStore('TestObjectStore', 'readonly');
        const index = objectStore.index('index');
        const request = index.getAll(1);
        request.onsuccess = function(event) {
            const files = event.target.result;
            if (files.length == 1) {
                readFileAsText(files[0].file);
            } else {
                window.webkit.messageHandlers.testHandler.postMessage('Error: files length ' + files.length);
            }
        };
    }
    function indexGet() {
        if (!database) {
            window.webkit.messageHandlers.testHandler.postMessage('Error: no database');
            return;
        }
        const transaction = database.transaction('TestObjectStore');
        const objectStore = transaction.objectStore('TestObjectStore', 'readonly');
        const index = objectStore.index('index');
        const request = index.get(IDBKeyRange.upperBound(1));
        request.onsuccess = function(event) {
            readFileAsText(event.target.result.file);
        };
    }
    function readFileAsText(file)
    {
        const reader = new FileReader();
        reader.onload = function(event) {
            window.webkit.messageHandlers.testHandler.postMessage(event.target.result);
        };
        reader.readAsText(file);
    }
    const openRequest = indexedDB.open('StoreFile');
    openRequest.onupgradeneeded = function(event) {
        database = event.target.result;
        const objectStore = database.createObjectStore('TestObjectStore', { keyPath: 'id', autoIncrement: true });
        objectStore.createIndex('index', 'index');
    };
    openRequest.onsuccess = function(event) {
        database = event.target.result;
        window.webkit.messageHandlers.testHandler.postMessage('Opened');
    };
    const fileElement = document.getElementById('file');
    fileElement.onchange = fileSelected;
    </script>
    """
