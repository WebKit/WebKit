// Copyright (C) 2026 Apple Inc. All rights reserved.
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
import struct Swift.String

#if WTF_PLATFORM_MAC
private import AppKit
#endif

@main
struct TestWebKitAPI {
    private static func overrideDefaultSiteIsolation(enabled: Bool) {
        let theClass = NSClassFromString("WKPreferences") as? NSObject.Type
        let sel = Selector(enabled ? "_forceSiteIsolationAlwaysOnForTesting" : "_forceSiteIsolationAlwaysOffForTesting")
        if let theClass, theClass.responds(to: sel) {
            unsafe theClass.perform(sel)
        }
    }

    private func handleArguments(_ argumentDefaults: inout [String: Any]) {
        // FIXME: We should switch these defaults to use overlay scrollbars, since they are the
        // default on the platform, but a variety of tests will need changes.
        argumentDefaults["NSOverlayScrollersEnabled"] = false
        argumentDefaults["AppleShowScrollBars"] = "Always"

        // FIXME: Remove once the root cause is fixed in rdar://159372811
        argumentDefaults["NSEventConcurrentProcessingEnabled"] = false
    }

    @MainActor
    private func configure() -> TestRunner.Configuration {
        let configuration = TestRunner.Configuration(parsing: CommandLine.arguments)

        #if WTF_PLATFORM_MACCATALYST
        UINSApplicationInstantiate()
        #endif

        UserDefaults.standard.removePersistentDomain(forName: "TestWebKitAPI")

        var argumentDomain = UserDefaults.standard.volatileDomain(forName: UserDefaults.argumentDomain)

        #if WTF_PLATFORM_MAC
        // CAUTION: Defaults set here are not automatically propagated to the
        // Web Content process. Those listed below are propagated manually.
        handleArguments(&argumentDomain)
        #endif

        let arguments = CommandLine.arguments.dropFirst()
        if arguments.contains("--site-isolation-enabled-by-default") {
            Self.overrideDefaultSiteIsolation(enabled: true)
        } else if arguments.contains("--site-isolation-disabled-by-default") {
            Self.overrideDefaultSiteIsolation(enabled: false)
        }

        UserDefaults.standard.setVolatileDomain(argumentDomain, forName: UserDefaults.argumentDomain)

        #if !WTF_PLATFORM_MAC
        let uiKitDefaults = UserDefaults(suiteName: "com.apple.UIKit")
        uiKitDefaults?
            .register(
                defaults: [
                    "ForceLegacyHostingRemoteViewControllerForService": "com.apple.ScreenTime.ScreenTimeWebExtension"
                ]
            )
        #endif // !WTF_PLATFORM_MAC

        TestWebKitAPIEnableAllSDKAlignedBehaviors()

        #if WTF_PLATFORM_MAC
        // Only tests that run need these, so don't make printing help or listing tests wait on them.
        if !configuration.help && !configuration.listTests {
            TestWebKitAPIIsolatePasteboards()
            TestWebKitAPIEnableTextCheckerTestingMode()
            _ = NSApplication.shared
        }
        #endif

        return configuration
    }

    @MainActor
    private func runGoogleTests(with configuration: TestRunner.Configuration) async throws -> (passed: Bool, didRun: Bool) {
        let (passed, didRun) = try await GoogleTestsController.shared.run(with: configuration)
        if didRun && !configuration.listTests {
            exit(passed ? EXIT_SUCCESS : EXIT_FAILURE)
        }

        return (passed, didRun)
    }

    @MainActor
    private func runSwiftTests(with configuration: TestRunner.Configuration, googleTestsPassed: Bool) async throws {
        let (passed, didRun) = try await SwiftTestsController.shared.run(with: configuration)
        if didRun && !configuration.listTests {
            exit(passed ? EXIT_SUCCESS : EXIT_FAILURE)
        }

        exit(googleTestsPassed && passed ? EXIT_SUCCESS : EXIT_FAILURE)
    }

    #if WTF_PLATFORM_MAC
    // Swift Testing suites whose tests synthesize HID events, which the system only delivers to an app with a running
    // AppKit event loop (see `NSApplication.waitForActivation()`).
    private static let suitesRequiringEventLoop = ["MacTouchSupportTests"]

    // Running the AppKit event loop has `NSApplication` finish launching, which checks the process in with the window
    // server and Launch Services. With many test processes doing that at once, it adds a second or more to every one of
    // them, so only do it when the filter may select a test that needs the event loop.
    private static func needsEventLoop(for configuration: TestRunner.Configuration) -> Bool {
        if configuration.filter.isEmpty {
            return true
        }

        return configuration.filter.contains { pattern in
            suitesRequiringEventLoop.contains { pattern.contains($0) }
        }
    }
    #endif

    static func main() async throws {
        let instance = TestWebKitAPI()

        let configuration = instance.configure()

        // Swift Testing relaunches this executable with no arguments to run one exit test, which its entry point finds.
        if ProcessInfo.processInfo.environment["SWT_EXIT_TEST_ID"] != nil {
            try await instance.runSwiftTests(with: configuration, googleTestsPassed: true)
        }

        if configuration.help {
            print(configuration.usage)
            exit(EXIT_SUCCESS)
        }

        let (googleTestsPassed, didRunGoogleTests) = try await instance.runGoogleTests(with: configuration)

        #if WTF_PLATFORM_MAC
        // Only start the AppKit event loop when we will actually run Swift tests that may need it: i.e. when running
        // (not listing) tests, no GoogleTest tests have run, and the filter may select a test in
        // `suitesRequiringEventLoop`. Tests that need the app to be frontmost activate it themselves (see
        // `NSApplication.waitForActivation()`), so that other tests do not steal focus.
        if !configuration.listTests && !didRunGoogleTests && Self.needsEventLoop(for: configuration) {
            let application = NSApplication.shared

            Task { @MainActor in
                do {
                    try await instance.runSwiftTests(with: configuration, googleTestsPassed: googleTestsPassed)
                } catch {
                    exit(EXIT_FAILURE)
                }
            }

            application.run()
            return
        }
        #endif

        // Non-macOS, or macOS when listing tests, after GoogleTest tests ran, or when no selected test needs the AppKit
        // event loop; Swift concurrency's main executor still runs the main run loop.
        try await instance.runSwiftTests(with: configuration, googleTestsPassed: googleTestsPassed)
    }
}
