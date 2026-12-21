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

#if PLATFORM(MAC)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "InstanceMethodSwizzler.h"
#import <wtf/NeverDestroyed.h>
#import <wtf/RetainPtr.h>
#import <wtf/darwin/DispatchExtras.h>

#import <pal/cocoa/AVFoundationSoftLink.h>

namespace TestWebKitAPI {

static RetainPtr<AVSpeechUtterance>& fakeSpokenUtterance()
{
    static NeverDestroyed<RetainPtr<AVSpeechUtterance>> utterance;
    return utterance.get();
}

static void fakeSpeakUtterance(AVSpeechSynthesizer *synthesizer, SEL, AVSpeechUtterance *utterance)
{
    fakeSpokenUtterance() = utterance;
    RetainPtr protectedSynthesizer = synthesizer;
    RetainPtr protectedUtterance = utterance;
    dispatch_async(mainDispatchQueueSingleton(), ^{
        if (fakeSpokenUtterance() != protectedUtterance)
            return;
        [[protectedSynthesizer delegate] speechSynthesizer:protectedSynthesizer.get() didStartSpeechUtterance:protectedUtterance.get()];
        if (![[protectedUtterance speechString] isEqualToString:@"second"])
            return;
        dispatch_async(mainDispatchQueueSingleton(), ^{
            if (fakeSpokenUtterance() != protectedUtterance)
                return;
            fakeSpokenUtterance() = nil;
            [[protectedSynthesizer delegate] speechSynthesizer:protectedSynthesizer.get() didFinishSpeechUtterance:protectedUtterance.get()];
        });
    });
}

static BOOL fakeStopSpeakingAtBoundary(AVSpeechSynthesizer *synthesizer, SEL, AVSpeechBoundary)
{
    if (RetainPtr utterance = std::exchange(fakeSpokenUtterance(), nil))
        [[synthesizer delegate] speechSynthesizer:synthesizer didCancelSpeechUtterance:utterance.get()];
    return YES;
}

TEST(SpeechSynthesis, SpeakAfterCancelGetsStartAndEndEvents)
{
    InstanceMethodSwizzler speakSwizzler { PAL::getAVSpeechSynthesizerClassSingleton(), @selector(speakUtterance:), reinterpret_cast<IMP>(fakeSpeakUtterance) };
    InstanceMethodSwizzler stopSwizzler { PAL::getAVSpeechSynthesizerClassSingleton(), @selector(stopSpeakingAtBoundary:), reinterpret_cast<IMP>(fakeStopSpeakingAtBoundary) };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 300)]);
    [webView synchronouslyLoadHTMLString:@"<body>speech</body>"];

    [webView objectByEvaluatingJavaScript:@""
        "window.events = [];"
        "const first = new SpeechSynthesisUtterance('first');"
        "const second = new SpeechSynthesisUtterance('second');"
        "for (const utterance of [first, second]) {"
        "    for (const type of ['start', 'end', 'error'])"
        "        utterance.addEventListener(type, () => events.push(`${type} ${utterance.text}`));"
        "}"
        "first.addEventListener('start', () => {"
        "    speechSynthesis.cancel();"
        "    speechSynthesis.speak(second);"
        "});"
        "speechSynthesis.speak(first);"
        "true"];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"events.includes('end second')"] boolValue];
    }));
    EXPECT_WK_STREQ("start first,error first,start second,end second", [webView stringByEvaluatingJavaScript:@"events.join()"]);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
