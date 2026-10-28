/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#import <Foundation/Foundation.h>

#ifdef __cplusplus

#if HAVE(VK_IMAGE_ANALYSIS)

#import "InstanceMethodSwizzler.h"
#import <pal/spi/cocoa/VisionKitCoreSPI.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>

@class TestWKWebView;
@class VKImageAnalysis;
@class VKQuad;
@class VKWKTextInfo;
@class VKWKLineInfo;

namespace TestWebKitAPI {

RetainPtr<VKImageAnalysis> createImageAnalysisWithSimpleFixedResults();

RetainPtr<VKQuad> createQuad(CGPoint topLeft, CGPoint topRight, CGPoint bottomLeft, CGPoint bottomRight);
RetainPtr<VKWKTextInfo> createTextInfo(NSString *text, VKQuad *);
RetainPtr<VKWKLineInfo> createLineInfo(NSString *text, VKQuad *, NSArray<VKWKTextInfo *> *);
RetainPtr<VKImageAnalysis> createImageAnalysis(NSArray<VKWKLineInfo *> *);
RetainPtr<VKImageAnalyzerRequest> createRequest(CGImageRef, VKImageOrientation, VKAnalysisTypes);

class ImageAnalysisRequestSwizzler {
public:
    enum class Result : bool { Analysis, Error };
    explicit ImageAnalysisRequestSwizzler(Result = Result::Analysis);

    size_t processedRequestCount() const { return m_processedRequests.size(); }
    const Vector<RetainPtr<VKImageAnalyzerRequest>>& processedRequests() const { return m_processedRequests; }

private:
    Vector<RetainPtr<VKImageAnalyzerRequest>> m_processedRequests;
    InstanceMethodSwizzler m_processRequestSwizzler;
    InstanceMethodSwizzler m_makeRequestSwizzler;
};

void waitForImageAnalysisRequests(TestWKWebView *, const ImageAnalysisRequestSwizzler&, unsigned numberOfRequests);

#if ENABLE(IMAGE_ANALYSIS)

class RemoveBackgroundSwizzler {
public:
    RemoveBackgroundSwizzler(CGImageRef, CGRect);

    std::optional<CGSize> lastRequestImageSize() const { return m_lastRequestImageSize; }

private:
    std::optional<CGSize> m_lastRequestImageSize;
    InstanceMethodSwizzler m_removeBackgroundRequestSwizzler;
};

#endif // ENABLE(IMAGE_ANALYSIS)

Class getImageAnalyzerClass();

} // namespace TestWebKitAPI

#endif // HAVE(VK_IMAGE_ANALYSIS)

#endif // __cplusplus
