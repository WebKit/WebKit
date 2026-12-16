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

#if ENABLE(VIDEO_TARGET) && PLATFORM(COCOA)

#import <wtf/MainThread.h>
#import <wtf/RetainPtr.h>
#import <wtf/TZoneMallocInlines.h>

#if ENABLE(LINEAR_MEDIA_PLAYER)
#import <pal/spi/cocoa/AVFoundationSPI.h>
#endif

#if HAVE(SWIFT_MEDIA_FRAMEWORK)
#import "WebCore-Swift.h"
#endif

#if ENABLE(LINEAR_MEDIA_PLAYER)
#import <pal/cocoa/MediaToolboxSoftLink.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(VideoTargetCocoa);

RefPtr<VideoTargetCocoa> VideoTargetCocoa::create(xpc_object_t endpoint)
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    FigVideoTargetRef target;
    OSStatus status = PAL::softLink_MediaToolbox_FigVideoTargetCreateWithVideoReceiverEndpointID(kCFAllocatorDefault, endpoint, nullptr, &target);
    if (status != noErr)
        return nullptr;

    return adoptRef(*new VideoTargetCocoa(adoptCF(target)));
#elif HAVE(SWIFT_MEDIA_FRAMEWORK)
    auto wrapper = WTF::makeUniqueWithoutFastMallocCheck<MediaTargetWrapper>(MediaTargetWrapper::make(endpoint));
    if (!wrapper->isValid())
        return nullptr;
    return adoptRef(*new VideoTargetCocoa(WTF::move(wrapper)));
#else
    UNUSED_PARAM(endpoint);
    return nullptr;
#endif
}

#if ENABLE(LINEAR_MEDIA_PLAYER)
VideoTargetCocoa::VideoTargetCocoa(RetainPtr<FigVideoTargetRef>&& target)
    : m_target(WTF::move(target))
{
}
#elif HAVE(SWIFT_MEDIA_FRAMEWORK)
VideoTargetCocoa::VideoTargetCocoa(std::unique_ptr<MediaTargetWrapper>&& wrapper)
    : m_wrapper(WTF::move(wrapper))
{
}
#endif

VideoTargetCocoa::~VideoTargetCocoa()
{
    detach();
}

void VideoTargetCocoa::attach(AVPlayer *player)
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    detach();
    m_player = player;
    [player addVideoTarget:m_target.get()];
#elif HAVE(SWIFT_MEDIA_FRAMEWORK)
    // Attaching is isolated to the main actor.
    assertIsMainThread();
    m_wrapper->attachToPlayer(player);
#else
    UNUSED_PARAM(player);
#endif
}

void VideoTargetCocoa::attach(AVSampleBufferVideoRenderer *renderer)
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    detach();
    m_renderer = renderer;
    [renderer addVideoTarget:m_target.get()];
#elif HAVE(SWIFT_MEDIA_FRAMEWORK)
    // FIXME: <rdar://193738752> Make this method @MainActor once doing so is allowed on @_expose(Cxx) classes, and drop assumeIsolated.
    // FIXME: <rdar://194122664> Drop sending, and the reference the caller passes, once the attach overloads are no longer @MainActor.
    // Either of the two above radars being fixed will let us avoid this "pass in a retained bare pointer" behavior below
    assertIsMainThread();
    m_wrapper->attachToVideoRenderer(retainPtr(renderer).leakRef());
#else
    UNUSED_PARAM(renderer);
#endif
}

void VideoTargetCocoa::detach()
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    if (RetainPtr player = m_player.get())
        [player removeVideoTarget:m_target.get()];
    if (RetainPtr renderer = m_renderer.get()) {
        if ([renderer respondsToSelector:@selector(removeAllVideoTargets)])
            [renderer removeAllVideoTargets];
    }
    m_player = nullptr;
    m_renderer = nullptr;
#elif HAVE(SWIFT_MEDIA_FRAMEWORK)
    m_wrapper->detach();
#endif
}

bool VideoTargetCocoa::isAttached() const
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    return m_player.get() || m_renderer.get();
#elif HAVE(SWIFT_MEDIA_FRAMEWORK)
    return m_wrapper->isAttached();
#else
    return false;
#endif
}

bool VideoTargetCocoa::hasEnded() const
{
#if HAVE(SWIFT_MEDIA_FRAMEWORK)
    return m_wrapper->hasEnded();
#else
    // A FigVideoTarget stays usable until it is released.
    return false;
#endif
}

} // namespace WebCore

#endif // ENABLE(VIDEO_TARGET) && PLATFORM(COCOA)
