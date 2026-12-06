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

#import "config.h"
#import "QuirkTable.h"

#import "QuirkMatchPattern.h"

#import <Foundation/Foundation.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RetainPtr.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cocoa/SpanCocoa.h>

namespace WebCore {

RefPtr<StringImpl> loadQuirkTableJSON()
{
    static NeverDestroyed<RefPtr<StringImpl>> json;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        RetainPtr url = [[NSBundle bundleWithIdentifier:@"com.apple.WebCore"] URLForResource:@"QuirkTable" withExtension:@"json"];
        if (!url)
            return;

        RetainPtr data = [NSData dataWithContentsOfURL:url.get()];
        if (!data)
            return;

        json.get() = StringImpl::fromUTF8(span(data.get()));
    });
    return json.get();
}

std::optional<OSVersionCondition::OSVersion> OSVersionCondition::current()
{
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    constexpr auto os = OS::MacOS;
#elif PLATFORM(VISION)
    constexpr auto os = OS::VisionOS;
#elif PLATFORM(APPLETV)
    constexpr auto os = OS::TVOS;
#elif PLATFORM(WATCHOS)
    constexpr auto os = OS::WatchOS;
#elif PLATFORM(IOS)
    constexpr auto os = OS::IOS;
#else
#error "Map this Cocoa platform to an OSVersionCondition::OS."
#endif

    static NeverDestroyed<OSVersion> current = [] {
        auto version = NSProcessInfo.processInfo.operatingSystemVersion;
        return OSVersion { os, { clampTo<unsigned>(version.majorVersion), clampTo<unsigned>(version.minorVersion), clampTo<unsigned>(version.patchVersion) } };
    }();
    return current.get();
}

} // namespace WebCore
