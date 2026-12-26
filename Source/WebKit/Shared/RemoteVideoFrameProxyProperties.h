/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#if ENABLE(GPU_PROCESS) && ENABLE(VIDEO)

#include "RemoteVideoFrameIdentifier.h"
#include "WebKitSharedExportMacros.h"
#include <WebCore/VideoFrame.h>
#include <wtf/Forward.h>
#include <wtf/MediaTime.h>

namespace WebKit {

struct RemoteVideoFrameProxyProperties {
    MediaTime presentationTime;
    bool isMirrored { false };
    WebCore::VideoFrameRotation rotation { WebCore::VideoFrameRotation::None };
    WebCore::IntSize size;
    uint32_t pixelFormat { 0 };
    WebCore::PlatformVideoColorSpace colorSpace;
    bool shouldIgnoreAlpha;
    bool hasPremultipliedAlpha { false };
};

inline RemoteVideoFrameProxyProperties remoteVideoFrameProxyProperties(const WebCore::VideoFrame& videoFrame)
{
    return {
        videoFrame.presentationTime(),
        videoFrame.isMirrored(),
        videoFrame.rotation(),
        expandedIntSize(videoFrame.presentationSize()),
        videoFrame.pixelFormat(),
        videoFrame.colorSpace(),
        videoFrame.shouldIgnoreAlpha(),
        videoFrame.hasPremultipliedAlpha()
    };
}

WEBKIT_SHARED_EXPORT WTF::TextStream& operator<<(WTF::TextStream&, const RemoteVideoFrameProxyProperties&);

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && ENABLE(VIDEO)
