/*
 * Copyright (C) 2021-2022 Apple Inc. All rights reserved.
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

#if ENABLE(IMAGE_ANALYSIS) || HAVE(VISION)

#import <WebCore/FloatRect.h>
#import <pal/spi/cocoa/VisionKitCoreSPI.h>
#import <wtf/CompletionHandler.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>
#import <wtf/text/WTFString.h>

OBJC_CLASS NSData;
OBJC_CLASS NSError;

namespace WebCore {
struct TextRecognitionResult;
}

namespace WebKit {

#if ENABLE(IMAGE_ANALYSIS)

bool isLiveTextAvailableAndEnabled();
bool languageIdentifierSupportsLiveText(NSString *);

WebCore::TextRecognitionResult makeTextRecognitionResult(VKCImageAnalysis *);

RetainPtr<VKCImageAnalyzer> createImageAnalyzer();
RetainPtr<VKCImageAnalyzerRequest> createImageAnalyzerRequest(CGImageRef, VKAnalysisTypes);

void requestVisualTranslation(VKCImageAnalyzer *, NSURL *, StringImpl* source, StringImpl* target, CGImageRef, CompletionHandler<void(WebCore::TextRecognitionResult&&)>&&);
void requestBackgroundRemoval(CGImageRef, CompletionHandler<void(CGImageRef)>&&);

constexpr VKAnalysisTypes analysisTypesForElementFullscreenVideo()
{
    return VKAnalysisTypeText
#if ENABLE(IMAGE_ANALYSIS_FOR_MACHINE_READABLE_CODES)
        | VKAnalysisTypeMachineReadableCode
#endif
#if HAVE(VK_IMAGE_ANALYSIS_TYPE_IMAGE_SEGMENTATION)
        | VKAnalysisTypeImageSegmentation
#endif
        | VKAnalysisTypeAppClip;
}

constexpr VKAnalysisTypes analysisTypesForFullscreenVideo()
{
    return analysisTypesForElementFullscreenVideo() | VKAnalysisTypeVisualSearch;
}

std::pair<RetainPtr<NSData>, RetainPtr<CFStringRef>> imageDataForRemoveBackground(CGImageRef, StringImpl* sourceMIMEType);

#if PLATFORM(IOS_FAMILY)
using PlatformImageAnalysisObject = VKCImageAnalysisInteraction;
#else
using PlatformImageAnalysisObject = VKCImageAnalysisOverlayView;
#endif
void prepareImageAnalysisForOverlayView(PlatformImageAnalysisObject *);

#endif // ENABLE(IMAGE_ANALYSIS)

#if HAVE(VISION)
void requestPayloadForQRCode(CGImageRef, CompletionHandler<void(NSString *)>&&);

enum class TextRecognitionLevel : bool { Accurate, Fast };
void recognizeText(CGImageRef, std::optional<TextRecognitionLevel>, CompletionHandler<void(NSString *, NSError *)>&&);

struct RecognizedTextLine {
    RefPtr<StringImpl> text;
    WebCore::FloatRect rect;
};
void recognizeTextLines(CGImageRef, std::optional<TextRecognitionLevel>, CompletionHandler<void(Vector<RecognizedTextLine>&&, NSError *)>&&);
#endif

} // namespace WebKit

#endif // ENABLE(IMAGE_ANALYSIS) || HAVE(VISION)
