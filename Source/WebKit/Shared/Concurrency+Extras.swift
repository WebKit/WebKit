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

#if WTF_PLATFORM_COCOA && !HAVE_SWIFT_STDLIB_6_2
#if USE_APPLE_INTERNAL_SDK
@_spi(MainActorUtilities) import _Concurrency
#else
import _Concurrency_SPI
#endif
#endif

#if hasFeature(Embedded)
import _Concurrency
import WebKit_Internal
import wtf

// FIXME: Embedded Swift has no MainActor, and UnownedSerialExecutor has no public initializer from the runtime's main
// executor. This stands in for it, so that @MainActor code keeps the compiler's isolation checking; entering it from
// nonisolated code checks at run time that the caller is on the main thread.
@globalActor
final actor MainActor: GlobalActor {
    static let shared = MainActor()

    // The runtime's main executor, which the runtime takes as the current one on the main thread, so that a main-actor
    // Task.immediate starts there synchronously, as in the standard build. With Embedded Swift's default executor it is
    // also the global executor, so the runtime can't tell this actor from nonisolated code; that is sound only while
    // installSwiftEmbeddedMainRunLoopHooks() runs every job of both on the main run loop, and tasks are created only on
    // the main thread (SwiftEmbeddedTaskCreate.cpp).
    nonisolated var unownedExecutor: UnownedSerialExecutor {
        unsafe unsafeBitCast(WebKit.swiftEmbeddedMainExecutor(), to: UnownedSerialExecutor.self)
    }

    @_unavailableFromAsync
    static func assumeIsolated<T: Sendable>(_ operation: @MainActor () throws -> T) rethrows -> T {
        precondition(WTF.isMainThread(), "MainActor.assumeIsolated called off the main thread")
        typealias Nonisolated = () throws -> T
        return try withoutActuallyEscaping(operation) { (operation: @escaping @MainActor () throws -> T) in
            try unsafe unsafeBitCast(operation, to: Nonisolated.self)()
        }
    }
}
#endif

extension Task where Failure == Never {
    /// `Task.immediate` for a main-actor operation: it runs inline until its first suspension, so that
    /// generated dispatch handles a message in order with C++-handled messages. `Task.immediate` needs
    /// the OS 26 concurrency runtime; on older OSes the `startOnMainActor` SPI does the same thing.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Uses startOnMainActor until the OS 26 concurrency runtime is required")
    #endif
    @MainActor
    @discardableResult
    static func immediateOnMainActor(_ operation: sending @escaping @MainActor () async -> Success) -> Task<Success, Never> {
        #if HAVE_SWIFT_STDLIB_6_2 || !WTF_PLATFORM_COCOA
        Task.immediate(operation: operation)
        #else
        startOnMainActor(operation)
        #endif
    }
}

extension Result {
    /// The standard library's `init(catching:)` for an asynchronous closure, which it doesn't provide.
    ///
    /// Like the synchronous one, this captures the value `body` returns as a success, or the error it throws as a
    /// failure.
    ///
    /// A closure's thrown type is `any Error` unless it says otherwise, so to get a typed failure, state it:
    ///
    /// ```swift
    /// let result = await Result { () async throws(SomeError) in
    ///     try await somethingThatThrows()
    /// }
    /// ```
    ///
    /// - Parameter body: The closure to run, on the caller's isolation.
    nonisolated(nonsending) init(catching body: nonisolated(nonsending) () async throws(Failure) -> Success) async {
        do throws(Failure) {
            self = .success(try await body())
        } catch {
            self = .failure(error)
        }
    }
}
