// Copyright (C) 2024-2026 Apple Inc. All rights reserved.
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

#if ENABLE_WK_WEB_EXTENSIONS

import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.WebExtensionUtilities
import Testing
import WebKit
private import WebKit_Private.WKWebExtensionContextPrivate
private import WebKit_Private.WKWebExtensionControllerConfigurationPrivate

import struct Foundation.URL
import struct Swift.String

@MainActor
struct WKWebExtensionAPIStorageTests {
    private let storageManifest: [String: Any] = [
        "manifest_version": 3,

        "name": "Storage Test",
        "description": "Storage Test",
        "version": "1",

        "permissions": ["storage"],
        "host_permissions": ["*://localhost/*"],

        "background": [
            "scripts": ["background.js"],
            "type": "module",
            "persistent": false,
        ],

        "content_scripts": [
            [
                "js": ["content.js"],
                "matches": ["*://localhost/*"],
            ]
        ],
    ]

    private let unlimitedStorageManifest: [String: Any] = [
        "manifest_version": 3,

        "name": "Storage Test",
        "description": "Storage Test",
        "version": "1",

        "permissions": ["unlimitedStorage"],

        "background": [
            "scripts": ["background.js"],
            "type": "module",
            "persistent": false,
        ],
    ]

    private func loadAndRun(backgroundScript: String, manifest: [String: Any]? = nil) async throws {
        let manager = try loadWebExtension(manifest: manifest ?? storageManifest, resources: ["background.js": backgroundScript])
        try await manager.run()
    }

    private func contextErrors(whileRunning backgroundScript: String) async throws -> [String] {
        let manager = try loadWebExtension(manifest: storageManifest, resources: ["background.js": backgroundScript])
        try await manager.run()

        let context = try #require(manager.context)
        return context.errors.map(\.localizedDescription)
    }

    @Test
    func errors() async throws {
        try await loadAndRun(
            backgroundScript: """
                browser.test.assertThrows(() => browser?.storage?.local?.get(Date.now()), /'items' value is invalid, because an object or a string or an array of strings or null is expected, but a number was provided/i)

                browser.test.assertThrows(() => browser?.storage?.local?.getKeys('invalid'), /'callback' value is invalid, because a function is expected/i)

                browser.test.assertThrows(() => browser?.storage?.local?.getBytesInUse({}), /'keys' value is invalid, because a string or an array of strings or null is expected, but an object was provided/i)
                browser.test.assertThrows(() => browser?.storage?.local?.getBytesInUse([1]), /'keys' value is invalid, because a string or an array of strings or null is expected, but an array of other values was provided/i)

                browser.test.assertThrows(() => browser?.storage?.local?.set(), /A required argument is missing/i)
                browser.test.assertThrows(() => browser?.storage?.local?.set([]), /'items' value is invalid, because an object is expected/i)
                browser.test.assertThrows(() => browser?.storage?.local?.set({ 'key': () => { 'function' } }), /it is not JSON-serializable/i)
                browser.test.assertThrows(() => browser?.storage?.sync?.set({ 'key': 'a'.repeat(8193) }), /exceeded maximum size for a single item/i)

                browser.test.assertThrows(() => browser?.storage?.local?.remove(), /A required argument is missing/i)
                browser.test.assertThrows(() => browser?.storage?.local?.remove({}), /'keys' value is invalid, because a string or an array of strings is expected, but an object was provided/i)
                browser.test.assertThrows(() => browser?.storage?.local?.remove([1]), /'keys' value is invalid, because a string or an array of strings is expected, but an array of other values was provided/i)

                browser.test.assertThrows(() => browser?.storage?.local?.clear('key'), /'callback' value is invalid, because a function is expected/i)

                browser.test.assertThrows(() => browser?.storage?.session?.setAccessLevel('INVALID_ACCESS_LEVEL'), /'accessOptions' value is invalid, because an object is expected/i)
                browser.test.assertThrows(() => browser?.storage?.session?.setAccessLevel({ 'accessLevel': 'INVALID_ACCESS_LEVEL' }), /'accessLevel' value is invalid, because it must specify either 'TRUSTED_CONTEXTS' or 'TRUSTED_AND_UNTRUSTED_CONTEXTS'/i)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func undefinedProperties() async throws {
        try await loadAndRun(
            backgroundScript: """
                browser.test.assertEq(browser?.storage?.local?.QUOTA_BYTES_PER_ITEM, undefined)
                browser.test.assertEq(browser?.storage?.session?.QUOTA_BYTES_PER_ITEM, undefined)

                browser.test.assertEq(browser?.storage?.local?.MAX_ITEMS, undefined)
                browser.test.assertEq(browser?.storage?.session?.MAX_ITEMS, undefined)

                browser.test.assertEq(browser?.storage?.local?.MAX_WRITE_OPERATIONS_PER_HOUR, undefined)
                browser.test.assertEq(browser?.storage?.session?.MAX_WRITE_OPERATIONS_PER_HOUR, undefined)

                browser.test.assertEq(browser?.storage?.local?.MAX_WRITE_OPERATIONS_PER_MINUTE, undefined)
                browser.test.assertEq(browser?.storage?.session?.MAX_WRITE_OPERATIONS_PER_MINUTE, undefined)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func setAccessLevelTrustedContexts() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/", headerFields: ["Content-Type": "text/html"]) {
                ""
            }
        }

        let backgroundScript = """
            browser.runtime.onMessage.addListener(async (message, sender, sendResponse) => {
              browser.test.assertEq(message, 'Ready')

              const tabs = await browser?.tabs?.query({ active: true, currentWindow: true })
              const tabId = tabs[0].id

              await browser?.storage?.session?.setAccessLevel({ accessLevel: 'TRUSTED_CONTEXTS' })
              await browser.storage.local.setAccessLevel({ accessLevel: 'TRUSTED_CONTEXTS' })
              await browser.storage.sync.setAccessLevel({ accessLevel: 'TRUSTED_CONTEXTS' })

              const response = await browser.test.assertSafeResolve(() => browser?.tabs?.sendMessage(tabId, { content: 'Access level set' }))
              browser.test.assertEq(response.session, undefined)
              browser.test.assertEq(response.local, undefined)
              browser.test.assertEq(response.sync, undefined)


              browser.test.notifyPass()
            })

            browser.test.sendMessage('Load Tab')
            """

        let contentScript = """
            browser.runtime.onMessage.addListener((message, sender, sendResponse) => {
              browser.test.assertEq(message?.content, 'Access level set', 'Should receive the correct message content')

              sendResponse({ session: browser.storage.session, local: browser.storage.local, sync: browser.storage.sync  })
            })

            browser.runtime.sendMessage('Ready')
            """

        try await server.run { configuration in
            let manager = try loadWebExtension(
                manifest: storageManifest,
                resources: ["background.js": backgroundScript, "content.js": contentScript]
            )
            let context = try #require(manager.context)

            context.setPermissionStatus(.grantedExplicitly, for: configuration.localhostAddress)

            try await manager.waitForTestMessage("Load Tab")

            let webView = try #require(manager.defaultTab?.webView)
            webView.load(URLRequest(url: configuration.localhostAddress))

            try await manager.run()
        }
    }

    @Test
    func setAccessLevelTrustedAndUntrustedContexts() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/", headerFields: ["Content-Type": "text/html"]) {
                ""
            }
        }

        let backgroundScript = """
            browser.runtime.onMessage.addListener(async (message, sender, sendResponse) => {
              browser.test.assertEq(message, 'Ready')

              const tabs = await browser?.tabs?.query({ active: true, currentWindow: true })
              const tabId = tabs[0].id

              await browser?.storage?.session?.setAccessLevel({ accessLevel: 'TRUSTED_AND_UNTRUSTED_CONTEXTS' })

              const response = await browser.test.assertSafeResolve(() => browser?.tabs?.sendMessage(tabId, { content: 'Access level set' }))
              browser.test.assertEq(response?.content, 'object')

              browser.test.notifyPass()
            })

            browser.test.sendMessage('Load Tab')
            """

        let contentScript = """
            browser.runtime.onMessage.addListener((message, sender, sendResponse) => {
              browser.test.assertEq(message?.content, 'Access level set', 'Should receive the correct message content')

              sendResponse({ content: typeof browser?.storage?.session })
            })

            browser.runtime.sendMessage('Ready')
            """

        try await server.run { configuration in
            let manager = try loadWebExtension(
                manifest: storageManifest,
                resources: ["background.js": backgroundScript, "content.js": contentScript]
            )
            let context = try #require(manager.context)

            context.setPermissionStatus(.grantedExplicitly, for: configuration.localhostAddress)

            try await manager.waitForTestMessage("Load Tab")

            let webView = try #require(manager.defaultTab?.webView)
            webView.load(URLRequest(url: configuration.localhostAddress))

            try await manager.run()
        }
    }

    @Test
    func defaultAccessLevels() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/", headerFields: ["Content-Type": "text/html"]) {
                ""
            }
        }

        let backgroundScript = """
            browser.runtime.onMessage.addListener(async (message, sender, sendResponse) => {
              browser.test.assertEq(message, 'Ready')

              const tabs = await browser.tabs.query({ active: true, currentWindow: true })
              const tabId = tabs[0].id

              const response = await browser.test.assertSafeResolve(() => browser.tabs.sendMessage(tabId, { content: 'Report access' }))
              browser.test.assertEq(response.local, 'object', 'Local storage should be available to content scripts by default')
              browser.test.assertEq(response.sync, 'object', 'Sync storage should be available to content scripts by default')
              browser.test.assertEq(response.session, 'undefined', 'Session storage should not be available to content scripts by default')

              browser.test.notifyPass()
            })

            browser.test.sendMessage('Load Tab')
            """

        let contentScript = """
            browser.runtime.onMessage.addListener((message, sender, sendResponse) => {
              browser.test.assertEq(message.content, 'Report access', 'Should receive the correct message content')

              sendResponse({ local: typeof browser.storage.local, sync: typeof browser.storage?.sync, session: typeof browser.storage.session })
            })

            browser.runtime.sendMessage('Ready')
            """

        try await server.run { configuration in
            let manager = try loadWebExtension(
                manifest: storageManifest,
                resources: ["background.js": backgroundScript, "content.js": contentScript]
            )
            let context = try #require(manager.context)

            context.setPermissionStatus(.grantedExplicitly, for: configuration.localhostAddress)

            try await manager.waitForTestMessage("Load Tab")

            let webView = try #require(manager.defaultTab?.webView)
            webView.load(URLRequest(url: configuration.localhostAddress))

            try await manager.run()
        }
    }

    @Test
    func migratesLegacySessionStorageAllowedInUntrusedContextsState() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/", headerFields: ["Content-Type": "text/html"]) {
                ""
            }
        }

        let backgroundScript = """
            browser.runtime.onMessage.addListener((message, sender, sendResponse) => {
              browser.test.assertEq(message.session, 'object', 'The legacy session storage opt-in should have been migrated')
              browser.test.sendMessage('Content script reported')
            })

            browser.test.sendMessage('Load Tab')
            """

        let contentScript = """
            browser.runtime.sendMessage({ session: typeof browser.storage.session })
            """

        let manager = parseWebExtension(
            manifest: storageManifest,
            resources: ["background.js": backgroundScript, "content.js": contentScript],
            configuration: ._temporary()
        )
        let context = try #require(manager.context)

        // Give the extension a unique identifier so it opts into saving state in the temporary configuration.
        context.uniqueIdentifier = "org.webkit.test.extension (76C788B8)"

        try await server.run { configuration in
            let urlRequest = URLRequest(url: configuration.localhostAddress)
            context.setPermissionStatus(.grantedExplicitly, for: configuration.localhostAddress)

            let storageDirectoryPath = try #require(manager.controller.configuration._storageDirectoryPath)
            let storageDirectory = URL(fileURLWithPath: storageDirectoryPath).appending(path: context.uniqueIdentifier)
            try FileManager.default.createDirectory(at: storageDirectory, withIntermediateDirectories: true)

            let stateFileURL = storageDirectory.appending(path: "State.plist")
            let legacyState: NSDictionary = ["SessionStorageAllowedInContentScripts": true]
            try legacyState.write(to: stateFileURL)

            manager.load()
            try await manager.waitForTestMessage("Load Tab")

            let webView = try #require(manager.defaultTab?.webView)
            webView.load(urlRequest)
            try await manager.waitForTestMessage("Content script reported")

            // The migration should have rewritten the state with the new key.
            let savedState = try #require(NSDictionary(contentsOf: stateFileURL))
            #expect(savedState["SessionStorageAllowedInContentScripts"] == nil)
            #expect(savedState["StorageAccessLevels"] as? NSDictionary == ["session": "TRUSTED_AND_UNTRUSTED_CONTEXTS"])

            manager.unload()
            manager.load()
            try await manager.waitForTestMessage("Load Tab")

            let reloadedWebView = try #require(manager.defaultTab?.webView)
            reloadedWebView.load(urlRequest)
            try await manager.waitForTestMessage("Content script reported")
        }
    }

    @Test
    func set() async throws {
        try await loadAndRun(
            backgroundScript: """
                const data = { 'string': 'string', 'number': 1, 'boolean': true, 'dictionary': {'key': 'value'}, 'array': [1, true, 'string'], 'null': null, 'undefined': undefined }
                await browser?.storage?.local?.set(data)

                var result = await browser?.storage?.local?.get()
                browser.test.assertDeepEq(data, result)

                const additionalData = { 'newItem' : 'item' }
                await browser?.storage?.local?.set(additionalData)

                result = await browser?.storage?.local?.get()
                browser.test.assertDeepEq({ ...data, ...additionalData }, result)

                await browser?.storage?.local?.set({ 'boolean': false })
                result = await browser?.storage?.local?.get('boolean')
                browser.test.assertFalse(result?.boolean)

                const updatedArray = [ 'new', 'values' ]
                await browser?.storage?.local?.set({ 'array': updatedArray })

                result = await browser?.storage?.local?.get('array')
                browser.test.assertDeepEq(updatedArray, result?.array)

                // Ensure there isn't a maximum item quota if the storageArea isn't sync.
                await browser.storage?.local?.clear()
                await browser.test.assertSafeResolve(() => browser.storage?.local?.set({ 'key': 'a'.repeat(8193) }))

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func setCustomObject() async throws {
        try await loadAndRun(
            backgroundScript: """
                class BaseObject {
                  constructor(name) {
                    this.name = name
                  }

                  toJSON() {
                    return { type: 'BaseObject', name: this.name }
                  }
                }

                class DerivedObject extends BaseObject {
                  constructor(name, value) {
                    super(name)
                    this.value = value
                  }

                  toJSON() {
                    let baseSerialization = super.toJSON()
                    return { ...baseSerialization, type: 'DerivedObject', value: this.value }
                  }
                }

                const customObject = new DerivedObject('TestObject', 42)
                await browser.test.assertSafeResolve(() => browser?.storage?.local?.set({ customObject }))

                var result = await browser.test.assertSafeResolve(() => browser?.storage?.local?.get('customObject'))
                browser.test.assertDeepEq(customObject?.toJSON(), result?.customObject, 'Custom object should be correctly stored and retrieved')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func get() async throws {
        try await loadAndRun(
            backgroundScript: """
                const data = { 'string': 'string', 'number': 1, 'boolean': true, 'dictionary': {'key': 'value'}, 'array': [1, true, 'string'], 'null': null, 'nan': NaN, '': 'empty' }
                await browser?.storage?.local?.set(data)

                var result = await browser?.storage?.local?.get()
                browser.test.assertDeepEq(data, result)

                result = await browser?.storage?.local?.get('boolean')
                browser.test.assertTrue(result?.boolean)

                result = await browser?.storage?.local?.get('nan')
                browser.test.assertEq(result?.nan, null)

                result = await browser?.storage?.local?.get('')
                browser.test.assertEq(result?.[''], 'empty')

                result = await browser?.storage?.local?.get([ 'string', 'number', 'boolean', 'dictionary', 'array', 'null', 'nan', '' ])
                browser.test.assertDeepEq(data, result)

                result = await browser?.storage?.local?.get({ 'boolean': false, 'unrecognized_key': 'default_value', 'array': [1, true, 'string'], 'null': 42 })
                browser.test.assertDeepEq({ 'boolean': true, 'unrecognized_key': 'default_value', 'array': [1, true, 'string'], 'null': null }, result)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getWithDefaultValue() async throws {
        try await loadAndRun(
            backgroundScript: """
                const data = { 'abc': 123 }
                await browser.storage.local.set(data)

                var result = await browser.storage.local.get()
                browser.test.assertDeepEq(data, result, 'Should retrieve the data that was set')

                result = await browser.storage.local.get({ 'abc': null, 'unrecognized_key': 'default_value' })
                browser.test.assertEq(result?.abc, 123, 'Should return the stored value when the key exists, even if default value is null')
                browser.test.assertEq(result?.unrecognized_key, 'default_value', 'Should return the default value for unrecognized keys')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getKeepsNullsInNestedDefaultValues() async throws {
        try await loadAndRun(
            backgroundScript: """
                const defaults = { object: { key: null }, array: [ { key: null } ] }
                const result = await browser.storage.local.get(defaults)
                browser.test.assertDeepEq(result, defaults, 'Nulls in nested default values should be kept')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getDoesNotAliasEmptyArrays() async throws {
        try await loadAndRun(
            backgroundScript: """
                await browser.storage.local.set({ data: { first: [], second: [] } })
                const { data } = await browser.storage.local.get('data')
                browser.test.assertFalse(data.first === data.second, 'Empty arrays should be distinct')

                data.first.push(1)
                browser.test.assertEq(data.second.length, 0, 'Mutating one empty array should not change the other')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getDoesNotAliasEmptyObjects() async throws {
        try await loadAndRun(
            backgroundScript: """
                await browser.storage.local.set({ data: { first: {}, second: {} } })
                const { data } = await browser.storage.local.get('data')
                browser.test.assertFalse(data.first === data.second, 'Empty objects should be distinct')

                data.first.key = 1
                browser.test.assertEq(Object.keys(data.second).length, 0, 'Mutating one empty object should not change the other')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getDoesNotAliasNestedEmptyContainers() async throws {
        try await loadAndRun(
            backgroundScript: """
                await browser.storage.local.set({ data: { arrays: [[], []], objects: [{}, {}], nested: { array: [], object: {}, deeper: { array: [], object: {} } }, mixed: [[], {}, [[]], [{}]] } })
                const { data } = await browser.storage.local.get('data')

                const containers = [
                  data.arrays[0], data.arrays[1], data.objects[0], data.objects[1],
                  data.nested.array, data.nested.object, data.nested.deeper.array, data.nested.deeper.object,
                  data.mixed[0], data.mixed[1], data.mixed[2], data.mixed[2][0], data.mixed[3], data.mixed[3][0]
                ]

                for (let i = 0; i < containers.length; ++i) {
                  for (let j = i + 1; j < containers.length; ++j)
                    browser.test.assertFalse(containers[i] === containers[j], `Containers ${i} and ${j} should be distinct`)
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getDoesNotAliasEmptyContainersAcrossKeys() async throws {
        try await loadAndRun(
            backgroundScript: """
                await browser.storage.local.set({ firstArray: [], secondArray: [], firstObject: {}, secondObject: {} })

                const byKeys = await browser.storage.local.get(['firstArray', 'secondArray', 'firstObject', 'secondObject'])
                browser.test.assertFalse(byKeys.firstArray === byKeys.secondArray, 'Empty arrays from different keys should be distinct')
                browser.test.assertFalse(byKeys.firstObject === byKeys.secondObject, 'Empty objects from different keys should be distinct')

                const all = await browser.storage.local.get(null)
                browser.test.assertFalse(all.firstArray === all.secondArray, 'Empty arrays from a get of all keys should be distinct')
                browser.test.assertFalse(all.firstObject === all.secondObject, 'Empty objects from a get of all keys should be distinct')

                browser.test.assertFalse(byKeys.firstArray === all.firstArray, 'Empty arrays from separate get calls should be distinct')
                browser.test.assertFalse(byKeys.firstObject === all.firstObject, 'Empty objects from separate get calls should be distinct')

                browser.test.notifyPass()
                """
        )
    }

    @Test(arguments: ["null", "undefined", "null, undefined", "undefined, null"])
    func getAllItemsWithoutCallbackDoesNotRecordContextError(callArguments: String) async throws {
        let contextErrors = try await contextErrors(
            whileRunning: """
                await browser.storage.local.set({ theme: 'dark', fontSize: 14, recentSites: ['example.com', 'webkit.org'] })

                const items = await browser.storage.local.get(\(callArguments))
                browser.test.assertDeepEq(items, { theme: 'dark', fontSize: 14, recentSites: ['example.com', 'webkit.org'] }, 'Should return every stored item')

                browser.test.notifyPass()
                """
        )

        #expect(contextErrors.isEmpty, "An unspecified callback should not record an error: \(contextErrors)")
    }

    @Test
    func explicitNullAndUndefinedCallbacksDoNotRecordContextError() async throws {
        let contextErrors = try await contextErrors(
            whileRunning: """
                await browser.storage.local.set({ theme: 'dark', fontSize: 14 }, null)
                browser.test.assertDeepEq(await browser.storage.local.get('theme', null), { theme: 'dark' }, 'Should return the requested item')

                await browser.storage.local.remove('theme', undefined)
                browser.test.assertDeepEq(await browser.storage.local.get(['theme', 'fontSize'], undefined), { fontSize: 14 }, 'Should no longer return the removed item')

                await browser.storage.local.clear(null)
                browser.test.assertDeepEq(await browser.storage.local.get(undefined), {}, 'Should return nothing after clearing')

                browser.test.notifyPass()
                """
        )

        #expect(contextErrors.isEmpty, "An unspecified callback should not record an error: \(contextErrors)")
    }

    @Test
    func getWithCallbackReturnsItemsWithoutRecordingContextError() async throws {
        let contextErrors = try await contextErrors(
            whileRunning: """
                await browser.storage.local.set({ theme: 'dark', fontSize: 14 })

                const allItems = await new Promise(resolve => browser.storage.local.get(null, resolve))
                browser.test.assertDeepEq(allItems, { theme: 'dark', fontSize: 14 }, 'Callback should receive every stored item')

                const someItems = await new Promise(resolve => browser.storage.local.get(['theme'], resolve))
                browser.test.assertDeepEq(someItems, { theme: 'dark' }, 'Callback should receive the requested item')

                const callbackOnly = await new Promise(resolve => browser.storage.local.get(resolve))
                browser.test.assertDeepEq(callbackOnly, { theme: 'dark', fontSize: 14 }, 'A lone callback should receive every stored item')

                browser.test.notifyPass()
                """
        )

        #expect(contextErrors.isEmpty, "A function callback should not record an error: \(contextErrors)")
    }

    @Test
    func getDoesNotAliasEmptyContainersInSessionStorage() async throws {
        try await loadAndRun(
            backgroundScript: """
                await browser.storage.session.set({ data: { first: [], second: [], third: {}, fourth: {} } })
                const { data } = await browser.storage.session.get('data')
                browser.test.assertFalse(data.first === data.second, 'Empty arrays should be distinct')
                browser.test.assertFalse(data.third === data.fourth, 'Empty objects should be distinct')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getWithDefaultValuesDoesNotAliasEmptyContainers() async throws {
        try await loadAndRun(
            backgroundScript: """
                await browser.storage.local.set({ stored: [] })

                const result = await browser.storage.local.get({ stored: [], firstArray: [], secondArray: [], firstObject: {}, secondObject: {} })
                browser.test.assertFalse(result.stored === result.firstArray, 'A stored empty array should differ from a default')
                browser.test.assertFalse(result.firstArray === result.secondArray, 'Default empty arrays should be distinct')
                browser.test.assertFalse(result.firstObject === result.secondObject, 'Default empty objects should be distinct')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getKeys() async throws {
        try await loadAndRun(
            backgroundScript: """
                const data = { 'string': 'string', 'number': 1, 'boolean': true, 'dictionary': {'key': 'value'}, 'array': [1, true, 'string'], 'null': null }
                await browser?.storage?.local?.set(data)

                var keys = await browser?.storage?.local?.getKeys()
                browser.test.assertEq(keys.length, 6, 'Should have 6 keys')
                browser.test.assertTrue(keys.includes('string'), 'Should include string key')
                browser.test.assertTrue(keys.includes('number'), 'Should include number key')
                browser.test.assertTrue(keys.includes('boolean'), 'Should include boolean key')
                browser.test.assertTrue(keys.includes('dictionary'), 'Should include dictionary key')
                browser.test.assertTrue(keys.includes('array'), 'Should include array key')
                browser.test.assertTrue(keys.includes('null'), 'Should include null key')

                await browser?.storage?.local?.remove('number')
                keys = await browser?.storage?.local?.getKeys()
                browser.test.assertEq(keys.length, 5, 'Should have 5 keys after removal')
                browser.test.assertFalse(keys.includes('number'), 'Should not include removed number key')

                await browser?.storage?.local?.clear()
                keys = await browser?.storage?.local?.getKeys()
                browser.test.assertEq(keys.length, 0, 'Should have no keys after clear')

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getBytesInUse() async throws {
        try await loadAndRun(
            backgroundScript: """
                const data = { 'string': 'string', 'number': 1, 'boolean': true, 'dictionary': {'key': 'value'}, 'array': [1, true, 'string'] }
                await browser?.storage?.local?.set(data)

                var result = await browser?.storage?.local?.getBytesInUse()
                browser.test.assertEq(result, 79)

                result = await browser?.storage?.local?.getBytesInUse('array')
                browser.test.assertEq(result, 22)

                result = await browser?.storage?.local?.getBytesInUse([ 'boolean', 'dictionary' ])
                browser.test.assertEq(result, 36)

                await browser?.storage?.local?.remove('array')
                result = await browser?.storage?.local?.getBytesInUse()
                browser.test.assertEq(result, 57)

                await browser?.storage?.local?.clear()
                result = await browser?.storage?.local?.getBytesInUse()
                browser.test.assertEq(result, 0)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getBytesInUseWhenEmpty() async throws {
        try await loadAndRun(
            backgroundScript: """
                var result = await browser?.storage?.local?.getBytesInUse()
                browser.test.assertEq(result, 0)

                result = await browser?.storage?.local?.getBytesInUse('nonexistent')
                browser.test.assertEq(result, 0)

                result = await browser?.storage?.local?.getBytesInUse([ 'a', 'b', 'c' ])
                browser.test.assertEq(result, 0)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getBytesInUseCountsUTF8Bytes() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const area of [ browser?.storage?.local, browser?.storage?.sync, browser?.storage?.session ]) {
                    // Each value is stored as JSON, so its quotes are counted too. The key is one character and three bytes.
                    for (const [character, size] of [ [ 'a', 1 ], [ '\\u00e9', 2 ], [ '\\u4e2d', 3 ], [ '\\u{1f600}', 4 ] ]) {
                        await area.set({ '\\u4e2d': character.repeat(10) })

                        browser.test.assertEq(await area.getBytesInUse('\\u4e2d'), 5 + size * 10, 'One key should be counted in UTF-8 bytes')
                        browser.test.assertEq(await area.getBytesInUse(), 5 + size * 10, 'Every key should be counted in UTF-8 bytes')
                    }

                    await area.clear()
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func setReplacesNonASCIIValueWithShorterValue() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const area of [ browser?.storage?.local, browser?.storage?.sync, browser?.storage?.session ]) {
                    for (const character of [ 'a', '\\u00e9', '\\u2013', '\\u4e2d', '\\u{1f600}' ]) {
                        for (const replacement of [ character, 'a', '' ]) {
                            await area.set({ 'key': character.repeat(100) })
                            await browser.test.assertSafeResolve(() => area.set({ 'key': replacement }))

                            const result = await area.get('key')
                            browser.test.assertEq(result?.key, replacement, 'The shorter value should be stored')
                        }
                    }

                    await area.clear()
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func setAllowsShrinkingDataOverQuota() async throws {
        let backgroundScript = """
            // Three bytes per character goes over the quota with less text. Each call stays under the 1 MB per-call limit used in testing mode.
            const filler = '\\u4e2d'.repeat(340 * 1024)

            browser.test.onMessage.addListener(async (message, argument) => {
                if (message === 'Fill') {
                    await browser.storage.local.set({ 'key': '12345', [`filler${argument}`]: filler })
                    browser.test.sendMessage('Filled')
                    return
                }

                const quota = 10 * 1024 * 1024
                browser.test.assertTrue(await browser.storage.local.getBytesInUse() > quota, 'The data should start over the quota')

                await browser.test.assertRejects(browser.storage.local.set({ 'new': 'value' }), /exceeded storage quota/i)
                await browser.test.assertRejects(browser.storage.local.set({ 'key': '123456' }), /exceeded storage quota/i)

                await browser.test.assertSafeResolve(() => browser.storage.local.set({ 'key': '54321' }))
                await browser.test.assertSafeResolve(() => browser.storage.local.set({ 'key': '4321' }))
                browser.test.assertTrue(await browser.storage.local.getBytesInUse() > quota, 'The data should still be over the quota')

                const result = await browser.storage.local.get('key')
                browser.test.assertEq(result?.key, '4321', 'The shorter value should be stored')

                browser.test.notifyPass()
            })
            """

        var manifest = storageManifest
        manifest["permissions"] = ["storage", "unlimitedStorage"]

        let manager = try loadWebExtension(manifest: manifest, resources: ["background.js": backgroundScript])
        let context = try #require(manager.context)

        // Each message keeps the background page from unloading, which it otherwise could do before a slow build is done.
        for index in 0..<11 {
            manager.sendTestMessage("Fill", withArgument: index)
            try await manager.waitForTestMessage("Filled")
        }

        // Without this permission, the usual 10 MB quota applies to the data that is already stored.
        context.setPermissionStatus(.deniedExplicitly, for: WKWebExtension.Permission.unlimitedStorage)

        manager.sendTestMessage("Quota Lowered")
        try await manager.run()
    }

    @Test
    func syncSetOverwritingKeysDoesNotCountThemTwice() async throws {
        try await loadAndRun(
            backgroundScript: """
                const items = Object.fromEntries(Array.from({ length: 257 }, (_, index) => [ `key${index}`, 0 ]))

                await browser.test.assertSafeResolve(() => browser.storage.sync.set(items))
                await browser.test.assertSafeResolve(() => browser.storage.sync.set(items))

                const stored = await browser.storage.sync.get(null)
                browser.test.assertEq(Object.keys(stored).length, 257)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func syncSetAtMaximumItemsCanUpdateExistingKeys() async throws {
        try await loadAndRun(
            backgroundScript: """
                const items = Object.fromEntries(Array.from({ length: 512 }, (_, index) => [ `key${index}`, 0 ]))
                await browser.test.assertSafeResolve(() => browser.storage.sync.set(items))

                await browser.test.assertSafeResolve(() => browser.storage.sync.set({ key0: 1 }))

                const result = await browser.storage.sync.get('key0')
                browser.test.assertEq(result.key0, 1)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func syncSetRejectsMoreThanMaximumDistinctItems() async throws {
        try await loadAndRun(
            backgroundScript: """
                const items = Object.fromEntries(Array.from({ length: 512 }, (_, index) => [ `key${index}`, 0 ]))
                await browser.test.assertSafeResolve(() => browser.storage.sync.set(items))

                await browser.test.assertRejects(browser.storage.sync.set({ key0: 1, extra: 1 }), /exceeded maximum number of items/i)

                const result = await browser.storage.sync.get([ 'key0', 'extra' ])
                browser.test.assertEq(result.key0, 0)
                browser.test.assertEq(result.extra, undefined)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getBytesInUseWithEmptyArrayIsZero() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const area of [ browser?.storage?.local, browser?.storage?.sync, browser?.storage?.session ]) {
                    await area.set({ 'string': 'string', 'array': [1, true, 'string'] })

                    const emptyArrayResult = await area.getBytesInUse([])
                    browser.test.assertEq(emptyArrayResult, 0, 'An empty key list should count no keys')

                    const nullResult = await area.getBytesInUse(null)
                    browser.test.assertTrue(nullResult > 0, 'A null key list should count every key')

                    const allKeysResult = await area.getBytesInUse()
                    browser.test.assertEq(allKeysResult, nullResult, 'No argument should count every key')

                    const missingKeysResult = await area.getBytesInUse([ 'nonexistent' ])
                    browser.test.assertEq(missingKeysResult, 0, 'A missing key should count no bytes')

                    await area.clear()
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func remove() async throws {
        try await loadAndRun(
            backgroundScript: """
                const data = { 'string': 'string', 'number': 1, 'boolean': true, 'dictionary': {'key': 'value'}, 'array': [1, true, 'string'] }
                await browser?.storage?.local?.set(data)

                await browser?.storage?.local?.remove('string')
                var result = await browser?.storage?.local?.get('string')
                browser.test.assertDeepEq(result, {})

                await browser?.storage?.local?.remove([ 'boolean', 'dictionary' ])
                result = await browser?.storage?.local?.get([ 'boolean', 'dictionary' ])
                browser.test.assertDeepEq(result, {})

                result = await browser?.storage?.local?.get()
                browser.test.assertDeepEq(result, { 'number': 1, 'array': [1, true, 'string'] })

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func removeEmptyArrayRemovesNothing() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const areaName of [ 'local', 'sync', 'session' ]) {
                  const area = browser.storage[areaName]
                  await area.set({ 'keep': 42, 'alsoKeep': 'value' })

                  await area.remove([])

                  const result = await area.get()
                  browser.test.assertDeepEq(result, { 'keep': 42, 'alsoKeep': 'value' }, `remove([]) should not remove anything from ${areaName}`)

                  await area.clear()
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func removeEmptyArrayDoesNotFireOnChanged() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const areaName of [ 'local', 'sync', 'session' ]) {
                  const area = browser.storage[areaName]

                  let areaEvents = []
                  let globalEvents = []
                  const areaListener = changes => areaEvents.push(changes)
                  const globalListener = (changes, changedAreaName) => {
                    if (changedAreaName === areaName)
                      globalEvents.push({ changes, changedAreaName })
                  }
                  area.onChanged.addListener(areaListener)
                  browser.storage.onChanged.addListener(globalListener)

                  const waitForChange = async key => {
                    while (!areaEvents.some(changes => key in changes) || !globalEvents.some(event => key in event.changes))
                      await new Promise(resolve => setTimeout(resolve, 10))
                  }

                  await area.set({ 'keep': 42 })
                  await waitForChange('keep')
                  areaEvents = []
                  globalEvents = []

                  await area.remove([])
                  await area.remove([ 'missing' ])

                  // Events are delivered in order, so the marker change arrives after any change caused by the removals.
                  await area.set({ 'marker': 1 })
                  await waitForChange('marker')

                  browser.test.assertDeepEq(areaEvents, [ { 'marker': { 'newValue': 1 } } ], `${areaName}.onChanged should only report the marker`)
                  browser.test.assertDeepEq(globalEvents, [ { 'changes': { 'marker': { 'newValue': 1 } }, 'changedAreaName': areaName } ], `storage.onChanged should only report the marker for ${areaName}`)

                  area.onChanged.removeListener(areaListener)
                  browser.storage.onChanged.removeListener(globalListener)

                  await area.clear()
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func clear() async throws {
        try await loadAndRun(
            backgroundScript: """
                const data = { 'string': 'string', 'number': 1, 'boolean': true, 'dictionary': {'key': 'value'}, 'array': [1, true, 'string'] }
                await browser?.storage?.local?.set(data)

                var result = await browser?.storage?.local?.getBytesInUse()
                browser.test.assertEq(result, 79)

                await browser?.storage?.local?.clear()

                result = await browser?.storage?.local?.getBytesInUse()
                browser.test.assertEq(result, 0)

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func getAfterSetWithoutWaiting() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const areaName of [ 'local', 'sync', 'session' ]) {
                  const area = browser.storage[areaName]

                  const setPromise = area.set({ 'kitten': 'meow' })
                  const getPromise = area.get('kitten')

                  await setPromise
                  browser.test.assertDeepEq(await getPromise, { 'kitten': 'meow' }, `get() right after set() should see the new value in ${areaName}`)

                  await area.clear()
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func removeAfterSetWithoutWaiting() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const areaName of [ 'local', 'sync', 'session' ]) {
                  const area = browser.storage[areaName]

                  const setPromise = area.set({ 'kitten': 'meow', 'monster': 'roar' })
                  const removePromise = area.remove('monster')

                  await Promise.all([ setPromise, removePromise ])
                  browser.test.assertDeepEq(await area.get(), { 'kitten': 'meow' }, `remove() right after set() should remove the new value in ${areaName}`)

                  await area.clear()
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func clearAfterSetWithoutWaiting() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const areaName of [ 'local', 'sync', 'session' ]) {
                  const area = browser.storage[areaName]

                  const setPromise = area.set({ 'kitten': 'meow' })
                  const clearPromise = area.clear()

                  await Promise.all([ setPromise, clearPromise ])
                  browser.test.assertDeepEq(await area.get(), { }, `clear() right after set() should clear the new value in ${areaName}`)
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func callbacksRunInCallOrder() async throws {
        try await loadAndRun(
            backgroundScript: """
                for (const areaName of [ 'local', 'sync', 'session' ]) {
                  const area = browser.storage[areaName]
                  const completionOrder = []

                  const track = (name, promise) => promise.then(result => {
                    completionOrder.push(name)
                    return result
                  })

                  const results = await Promise.all([
                    track('set', area.set({ 'kitten': 'meow', 'monster': 'roar' })),
                    track('get', area.get()),
                    track('getKeys', area.getKeys()),
                    track('remove', area.remove('monster')),
                    track('getAfterRemove', area.get()),
                    track('clear', area.clear()),
                    track('getAfterClear', area.get()),
                  ])

                  browser.test.assertDeepEq(completionOrder, [ 'set', 'get', 'getKeys', 'remove', 'getAfterRemove', 'clear', 'getAfterClear' ], `calls should complete in the order they were made in ${areaName}`)
                  browser.test.assertDeepEq(results[1], { 'kitten': 'meow', 'monster': 'roar' }, `get() should see the set() in ${areaName}`)
                  browser.test.assertDeepEq(results[2].sort(), [ 'kitten', 'monster' ], `getKeys() should see the set() in ${areaName}`)
                  browser.test.assertDeepEq(results[4], { 'kitten': 'meow' }, `get() should see the remove() in ${areaName}`)
                  browser.test.assertDeepEq(results[6], { }, `get() should see the clear() in ${areaName}`)
                }

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func callsAfterFailedSetStillRun() async throws {
        try await loadAndRun(
            backgroundScript: """
                const area = browser.storage.sync

                const tooManyItems = { }
                for (let i = 0; i < 513; ++i)
                  tooManyItems[`item${i}`] = i

                const failedSetPromise = area.set(tooManyItems).then(() => 'resolved', () => 'rejected')
                const setPromise = area.set({ 'kitten': 'meow' })
                const getPromise = area.get()

                browser.test.assertEq(await failedSetPromise, 'rejected', 'set() with too many items should be rejected')

                await setPromise
                browser.test.assertDeepEq(await getPromise, { 'kitten': 'meow' }, 'calls after a failed set() should still run in order')

                await area.clear()

                browser.test.notifyPass()
                """
        )
    }

    @Test
    func storageOnChanged() async throws {
        try await loadAndRun(
            backgroundScript: """
                let changeCount = 0

                browser.storage.onChanged.addListener((changes, areaName) => {
                  browser.test.assertEq(areaName, 'local', 'The storage area should be local')

                  if (changeCount === 0) {
                    browser.test.assertEq(changes?.string?.newValue, 'newString', 'The new value of string should be correct')
                    browser.test.assertEq(changes?.string?.oldValue, undefined, 'The old value of string should be null')

                    browser.test.assertEq(changes?.number?.newValue, 2, 'The new value of number should be correct')
                    browser.test.assertEq(changes?.number?.oldValue, undefined, 'The old value of number should be null')

                    browser.test.assertEq(changes?.boolean?.newValue, false, 'The new value of boolean should be correct')
                    browser.test.assertEq(changes?.boolean?.oldValue, undefined, 'The old value of boolean should be null')

                    browser.test.assertEq(changes?.dictionary?.newValue?.key, 'newValue', 'The new value of dictionary should be correct')
                    browser.test.assertEq(changes?.dictionary?.oldValue, undefined, 'The old value of dictionary should be null')

                    browser.test.assertEq(changes?.array?.newValue[0], 2, 'The new value of array[0] should be correct')
                    browser.test.assertEq(changes?.array?.oldValue, undefined, 'The old value of array should be null')
                  } else if (changeCount === 1) {
                    browser.test.assertEq(changes?.string?.newValue, 'finalString', 'The new value of string should be correct')
                    browser.test.assertEq(changes?.string?.oldValue, 'newString', 'The old value of string should be correct')

                    browser.test.assertEq(changes?.number?.newValue, 3, 'The new value of number should be correct')
                    browser.test.assertEq(changes?.number?.oldValue, 2, 'The old value of number should be correct')

                    browser.test.assertEq(changes?.boolean?.newValue, true, 'The new value of boolean should be correct')
                    browser.test.assertEq(changes?.boolean?.oldValue, false, 'The old value of boolean should be correct')

                    browser.test.assertEq(changes?.dictionary?.newValue?.key, 'finalValue', 'The new value of dictionary should be correct')
                    browser.test.assertEq(changes?.dictionary?.oldValue?.key, 'newValue', 'The old value of dictionary should be correct')

                    browser.test.assertEq(changes?.array?.newValue[0], 3, 'The new value of array[0] should be correct')
                    browser.test.assertEq(changes?.array?.oldValue[0], 2, 'The old value of array[0] should be correct')
                  } else if (changeCount === 2) {
                    browser.test.assertEq(changes?.string?.newValue, undefined, 'The string should be removed')
                    browser.test.assertEq(changes?.string?.oldValue, 'finalString', 'The old value of string should be correct')

                    browser.test.assertEq(changes?.number?.newValue, undefined, 'The number should be removed')
                    browser.test.assertEq(changes?.number?.oldValue, 3, 'The old value of number should be correct')

                    browser.test.assertEq(changes?.boolean?.newValue, undefined, 'The boolean should be removed')
                    browser.test.assertEq(changes?.boolean?.oldValue, true, 'The old value of boolean should be correct')

                    browser.test.assertEq(changes?.dictionary?.newValue, undefined, 'The dictionary should be removed')
                    browser.test.assertEq(changes?.dictionary?.oldValue?.key, 'finalValue', 'The old value of dictionary should be correct')

                    browser.test.assertEq(changes?.array?.newValue, undefined, 'The array should be removed')
                    browser.test.assertEq(changes?.array?.oldValue[0], 3, 'The old value of array[0] should be correct')

                    browser.test.notifyPass()
                  }

                  changeCount++
                })

                const initialData = { 'string': 'newString', 'number': 2, 'boolean': false, 'dictionary': { 'key': 'newValue' }, 'array': [ 2, false, 'newString' ] }
                await browser.storage.local.set(initialData)

                const updatedData = { 'string': 'finalString', 'number': 3, 'boolean': true, 'dictionary': { 'key': 'finalValue' }, 'array': [ 3, true, 'finalString' ] }
                await browser.storage.local.set(updatedData)

                await browser.storage.local.remove([ 'string', 'number', 'boolean', 'dictionary', 'array' ])
                """
        )
    }

    @Test
    func storageAreaOnChanged() async throws {
        try await loadAndRun(
            backgroundScript: """
                let changeCount = 0

                browser.storage.local.onChanged.addListener((changes, areaName) => {
                  browser.test.assertEq(areaName, 'local', 'The storage area should be local')

                  if (changeCount === 0) {
                    browser.test.assertEq(changes?.string?.newValue, 'newString', 'The new value of string should be correct')
                    browser.test.assertEq(changes?.string?.oldValue, undefined, 'The old value of string should be null')

                    browser.test.assertEq(changes?.number?.newValue, 2, 'The new value of number should be correct')
                    browser.test.assertEq(changes?.number?.oldValue, undefined, 'The old value of number should be null')

                    browser.test.assertEq(changes?.boolean?.newValue, false, 'The new value of boolean should be correct')
                    browser.test.assertEq(changes?.boolean?.oldValue, undefined, 'The old value of boolean should be null')

                    browser.test.assertEq(changes?.dictionary?.newValue?.key, 'newValue', 'The new value of dictionary should be correct')
                    browser.test.assertEq(changes?.dictionary?.oldValue, undefined, 'The old value of dictionary should be null')

                    browser.test.assertEq(changes?.array?.newValue[0], 2, 'The new value of array[0] should be correct')
                    browser.test.assertEq(changes?.array?.oldValue, undefined, 'The old value of array should be null')
                  } else if (changeCount === 1) {
                    browser.test.assertEq(changes?.string?.newValue, 'finalString', 'The new value of string should be correct')
                    browser.test.assertEq(changes?.string?.oldValue, 'newString', 'The old value of string should be correct')

                    browser.test.assertEq(changes?.number?.newValue, 3, 'The new value of number should be correct')
                    browser.test.assertEq(changes?.number?.oldValue, 2, 'The old value of number should be correct')

                    browser.test.assertEq(changes?.boolean?.newValue, true, 'The new value of boolean should be correct')
                    browser.test.assertEq(changes?.boolean?.oldValue, false, 'The old value of boolean should be correct')

                    browser.test.assertEq(changes?.dictionary?.newValue?.key, 'finalValue', 'The new value of dictionary should be correct')
                    browser.test.assertEq(changes?.dictionary?.oldValue?.key, 'newValue', 'The old value of dictionary should be correct')

                    browser.test.assertEq(changes?.array?.newValue[0], 3, 'The new value of array[0] should be correct')
                    browser.test.assertEq(changes?.array?.oldValue[0], 2, 'The old value of array[0] should be correct')

                  } else if (changeCount === 2) {
                    browser.test.assertEq(changes?.string?.newValue, undefined, 'The string should be removed')
                    browser.test.assertEq(changes?.string?.oldValue, 'finalString', 'The old value of string should be correct')

                    browser.test.assertEq(changes?.number?.newValue, undefined, 'The number should be removed')
                    browser.test.assertEq(changes?.number?.oldValue, 3, 'The old value of number should be correct')

                    browser.test.assertEq(changes?.boolean?.newValue, undefined, 'The boolean should be removed')
                    browser.test.assertEq(changes?.boolean?.oldValue, true, 'The old value of boolean should be correct')

                    browser.test.assertEq(changes?.dictionary?.newValue, undefined, 'The dictionary should be removed')
                    browser.test.assertEq(changes?.dictionary?.oldValue?.key, 'finalValue', 'The old value of dictionary should be correct')

                    browser.test.assertEq(changes?.array?.newValue, undefined, 'The array should be removed')
                    browser.test.assertEq(changes?.array?.oldValue[0], 3, 'The old value of array[0] should be correct')

                    browser.test.notifyPass()
                  }

                  changeCount++
                })

                const initialData = { 'string': 'newString', 'number': 2, 'boolean': false, 'dictionary': { 'key': 'newValue' }, 'array': [ 2, false, 'newString' ] }
                await browser.storage.local.set(initialData)

                const updatedData = { 'string': 'finalString', 'number': 3, 'boolean': true, 'dictionary': { 'key': 'finalValue' }, 'array': [ 3, true, 'finalString' ] }
                await browser.storage.local.set(updatedData)

                await browser.storage.local.remove([ 'string', 'number', 'boolean', 'dictionary', 'array' ])
                """
        )
    }

    @Test
    func onChangedDoesNotAliasEmptyContainers() async throws {
        try await loadAndRun(
            backgroundScript: """
                let changeCount = 0

                browser.storage.onChanged.addListener((changes) => {
                  const { newValue, oldValue } = changes.data

                  if (changeCount === 0) {
                    browser.test.assertEq(oldValue, undefined, 'The first change should have no old value')
                    browser.test.assertFalse(newValue.firstArray === newValue.secondArray, 'New empty arrays should be distinct')
                    browser.test.assertFalse(newValue.firstObject === newValue.secondObject, 'New empty objects should be distinct')
                  } else {
                    browser.test.assertFalse(oldValue.firstArray === oldValue.secondArray, 'Old empty arrays should be distinct')
                    browser.test.assertFalse(oldValue.firstObject === oldValue.secondObject, 'Old empty objects should be distinct')
                    browser.test.assertFalse(newValue.firstArray === newValue.secondArray, 'New empty arrays should be distinct')
                    browser.test.assertFalse(newValue.firstObject === newValue.secondObject, 'New empty objects should be distinct')
                    browser.test.assertFalse(oldValue.firstArray === newValue.firstArray, 'Old and new empty arrays should be distinct')
                    browser.test.assertFalse(oldValue.firstObject === newValue.firstObject, 'Old and new empty objects should be distinct')

                    browser.test.notifyPass()
                  }

                  ++changeCount
                })

                await browser.storage.local.set({ data: { firstArray: [], secondArray: [], firstObject: {}, secondObject: {} } })
                await browser.storage.local.set({ data: { firstArray: [], secondArray: [], firstObject: {}, secondObject: {}, extra: 1 } })
                """
        )
    }

    @Test
    func storageFromSubframe() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/main", headerFields: ["Content-Type": "text/html"]) {
                """
                <body><script>
                  document.write('<iframe src="http://127.0.0.1:' + location.port + '/subframe"></iframe>')
                </script></body>
                """
            }
            Route("/subframe", headerFields: ["Content-Type": "text/html"]) {
                ""
            }
        }

        let contentScript = """
            (async () => {
              await browser.storage.local.set({ key: 'value' })
              const result = await browser.storage.local.get('key')
              browser.test.assertEq(result?.key, 'value', 'Stored value should be retrievable')

              browser.test.notifyPass()
            })()
            """

        let manifest: [String: Any] = [
            "manifest_version": 3,

            "name": "Test",
            "description": "Test",
            "version": "1",

            "permissions": ["storage"],

            "content_scripts": [
                [
                    "matches": ["*://127.0.0.1/*"],
                    "js": ["content.js"],
                    "all_frames": true,
                ]
            ],
        ]

        let resources: [String: Any] = [
            "content.js": contentScript
        ]

        try await server.run { configuration in
            let urlRequestMain = URLRequest(url: configuration.localhostAddress.appending(path: "main"))
            let urlRequestSubframe = URLRequest(url: configuration.address.appending(path: "subframe"))

            let manager = try loadWebExtension(manifest: manifest, resources: resources)
            let context = try #require(manager.context)

            context.setPermissionStatus(.grantedExplicitly, for: try #require(urlRequestSubframe.url))

            let webView = try #require(manager.defaultTab?.webView)
            webView.load(urlRequestMain)

            try await manager.run()
        }
    }

    @Test
    func setExceedsMaximumDataSize() async throws {
        try await loadAndRun(
            backgroundScript: """
                // 3 keys × 400 KB ≈ 1.2 MB of data, exceeding the 1 MB per-call limit used in testing mode.
                const value = 'x'.repeat(400 * 1024)

                browser.test.assertThrows(() => browser.storage.local.set({ key0: value, key1: value, key2: value }), /exceeded maximum data size allowed per call/i)

                // Data under the limit can still be set.
                await browser.test.assertSafeResolve(() => browser.storage.local.set({ key0: value, key1: value }))

                browser.test.notifyPass()
                """,
            manifest: unlimitedStorageManifest
        )
    }

    @Test
    func getExceedsMaximumDataSize() async throws {
        try await loadAndRun(
            backgroundScript: """
                // Each call stays under the 1 MB per-call limit used in testing mode, but getting all 3 keys at once exceeds it.
                const value = 'x'.repeat(400 * 1024)

                await browser.test.assertSafeResolve(() => browser.storage.local.set({ key0: value, key1: value }))
                await browser.test.assertSafeResolve(() => browser.storage.local.set({ key2: value }))

                await browser.test.assertRejects(browser.storage.local.get(), /exceeded maximum data size allowed per call/i)

                // Getting fewer keys stays under the limit.
                const result = await browser.test.assertSafeResolve(() => browser.storage.local.get([ 'key0', 'key1' ]))
                browser.test.assertEq(Object.keys(result).length, 2)

                browser.test.notifyPass()
                """,
            manifest: unlimitedStorageManifest
        )
    }

    #if WTF_PLATFORM_MAC
    @Test
    func migratesVersion1StorageDatabaseWithoutDataLoss() async throws {
        let backgroundScript = """
            const result = await browser.storage.local.get('preservedKey')
            browser.test.assertEq(result?.preservedKey, 'preservedValue', 'Existing data must survive v1 to v2 schema migration')

            browser.test.notifyPass()
            """

        let manager = parseWebExtension(
            manifest: storageManifest,
            resources: ["background.js": backgroundScript],
            configuration: ._temporary()
        )
        let context = try requireNonNil(manager.context)
        context.uniqueIdentifier = "org.webkit.test.extension (storage-v1-migration)"

        let storageDirectoryPath = try requireNonNil(manager.controller.configuration._storageDirectoryPath)
        let storageDirectory = (storageDirectoryPath as NSString).appendingPathComponent(context.uniqueIdentifier)
        try FileManager.default.createDirectory(atPath: storageDirectory, withIntermediateDirectories: true)

        let databasePath = (storageDirectory as NSString).appendingPathComponent("LocalStorage.db")
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/sqlite3")
        process.arguments = [
            databasePath,
            "CREATE TABLE extension_storage (key TEXT PRIMARY KEY NOT NULL, value TEXT NOT NULL); INSERT INTO extension_storage (key, value) VALUES ('preservedKey', '\"preservedValue\"'); PRAGMA user_version = 1;",
        ]
        try process.run()
        process.waitUntilExit()
        #expect(process.terminationStatus == 0)

        try await manager.loadAndRun()
    }
    #endif

    @Test
    func deeplyNestedDefaultObjectDoesNotHang() async throws {
        try await loadAndRun(
            backgroundScript: """
                let deep = { leaf: 'ok' }
                for (let i = 0; i < 30; ++i)
                  deep = { nested: deep }

                const result = await browser.storage.local.get({ deep })

                let cursor = result.deep
                for (let i = 0; i < 30; ++i)
                  cursor = cursor?.nested

                browser.test.assertEq(cursor?.leaf, 'ok', 'Deeply nested default object should round-trip intact')

                browser.test.notifyPass()
                """
        )
    }
}

#endif // ENABLE_WK_WEB_EXTENSIONS
