/*
 * Copyright (C) 2024-2026 Apple Inc. All rights reserved.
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
#import "VideoTargetCocoa.h"

#if ENABLE(LINEAR_MEDIA_PLAYER)

#import <AVFoundation/AVFoundation.h>
#import <pal/cocoa/MediaToolboxSoftLink.h>
#import <pal/spi/cocoa/AVFoundationSPI.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(VideoTargetCocoa);

RefPtr<VideoTargetCocoa> VideoTargetCocoa::create(xpc_object_t endpoint)
{
    FigVideoTargetRef target;
    OSStatus status = PAL::softLink_MediaToolbox_FigVideoTargetCreateWithVideoReceiverEndpointID(kCFAllocatorDefault, endpoint, nullptr, &target);
    if (status != noErr)
        return nullptr;

    return adoptRef(*new VideoTargetCocoa(adoptCF(target)));
}

VideoTargetCocoa::VideoTargetCocoa(RetainPtr<FigVideoTargetRef>&& target)
    : m_target(WTF::move(target))
{
}

VideoTargetCocoa::~VideoTargetCocoa()
{
    detach();
}

void VideoTargetCocoa::attach(AVPlayer *player)
{
    detach();
    m_player = player;
    [player addVideoTarget:m_target.get()];
}

void VideoTargetCocoa::attach(AVSampleBufferVideoRenderer *renderer)
{
    detach();
    m_renderer = renderer;
    [renderer addVideoTarget:m_target.get()];
}

void VideoTargetCocoa::detach()
{
    if (RetainPtr player = m_player.get())
        [player removeVideoTarget:m_target.get()];
    if (RetainPtr renderer = m_renderer.get()) {
        if ([renderer respondsToSelector:@selector(removeAllVideoTargets)])
            [renderer removeAllVideoTargets];
    }
    m_player = nullptr;
    m_renderer = nullptr;
}

bool VideoTargetCocoa::isAttached() const
{
    return m_player.get() || m_renderer.get();
}

bool VideoTargetCocoa::hasEnded() const
{
    // A FigVideoTarget stays usable until it is released.
    return false;
}

} // namespace WebCore

#endif // ENABLE(LINEAR_MEDIA_PLAYER)
