// Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if ENABLE_SWIFTUI

public import Foundation

@available(anyAppleOSAndDownlevels 26.0, *)
@_spi_available(watchOSAndOpenSourceTBA, *)
@_spi_available(tvOSAndOpenSourceTBA, *)
extension WebPage {
    /// A type that contains information about a frame on a webpage.
    @MainActor
    @available(anyAppleOSAndDownlevels 26.0, *)
    @_spi_available(watchOSAndOpenSourceTBA, *)
    @_spi_available(tvOSAndOpenSourceTBA, *)
    public struct FrameInfo {
        // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
        @_spi(CrossImportOverlay)
        @_spi(Testing)
        public init(_ wrapped: WKFrameInfo) {
            self.wrapped = wrapped
        }

        /// Indicates whether the frame is the web site's main frame or a subframe.
        public var isMainFrame: Bool { wrapped.isMainFrame }

        /// The frame’s current request.
        public var request: URLRequest { wrapped.request }

        /// The frame’s security origin.
        public var securityOrigin: WKSecurityOrigin { wrapped.securityOrigin }

        /// The security origin of the main frame of the webpage that contains this frame.
        @available(WK_MAC_TBA, WK_IOS_TBA, WK_XROS_TBA, *)
        @_spi_available(watchOSAndOpenSourceTBA, *)
        @_spi_available(tvOSAndOpenSourceTBA, *)
        public var topOrigin: WKSecurityOrigin { wrapped.topOrigin }

        var wrapped: WKFrameInfo
    }
}

#endif
