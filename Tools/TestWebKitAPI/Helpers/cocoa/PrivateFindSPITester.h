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

#pragma once

#ifdef __cplusplus

#import <WebKit/_WKFindOptions.h>
#import <wtf/RetainPtr.h>

@class PrivateFindSPITesterDelegate;
@class TestWKWebView;

namespace TestWebKitAPI {

inline constexpr auto safariFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowFindIndicator | _WKFindOptionsDetermineMatchIndex | _WKFindOptionsShowOverlay) };
inline constexpr auto overlayFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowOverlay) };
inline constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };

class PrivateFindSPITester {
public:
    explicit PrivateFindSPITester(TestWKWebView *);
    ~PrivateFindSPITester();

    struct Result {
        bool found { false };
        unsigned matchCount { 0 };
        int matchIndex { 0 };
    };
    Result findString(NSString *, _WKFindOptions, NSUInteger maxCount = 1000);
    unsigned countStringMatches(NSString *, _WKFindOptions, NSUInteger maxCount = 1000);
    void hideFindUI();

private:
    RetainPtr<TestWKWebView> m_webView;
    RetainPtr<PrivateFindSPITesterDelegate> m_delegate;
};

} // namespace TestWebKitAPI

#endif // __cplusplus
