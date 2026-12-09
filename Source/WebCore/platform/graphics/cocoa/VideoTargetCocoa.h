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

#pragma once

#if ENABLE(VIDEO_TARGET) && PLATFORM(COCOA)

#include <memory>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <xpc/xpc.h>

#if ENABLE(LINEAR_MEDIA_PLAYER)
#include <wtf/RetainPtr.h>
#include <wtf/WeakObjCPtr.h>
typedef struct OpaqueFigVideoTarget *FigVideoTargetRef;
#endif

OBJC_CLASS AVPlayer;
OBJC_CLASS AVSampleBufferVideoRenderer;

namespace WebCore {

#if HAVE(SWIFT_MEDIA_FRAMEWORK)
class MediaTargetWrapper;
#endif

class VideoTargetCocoa : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<VideoTargetCocoa, WTF::DestructionThread::Main> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(VideoTargetCocoa, WEBCORE_EXPORT);
public:
    WEBCORE_EXPORT static RefPtr<VideoTargetCocoa> create(xpc_object_t endpoint);

    WEBCORE_EXPORT ~VideoTargetCocoa();

    WEBCORE_EXPORT void attach(AVPlayer *);
    WEBCORE_EXPORT void attach(AVSampleBufferVideoRenderer *);
    WEBCORE_EXPORT void detach();

    WEBCORE_EXPORT bool isAttached() const;
    WEBCORE_EXPORT bool hasEnded() const;

private:
#if ENABLE(LINEAR_MEDIA_PLAYER)
    explicit VideoTargetCocoa(RetainPtr<FigVideoTargetRef>&&);

    RetainPtr<FigVideoTargetRef> m_target;
    WeakObjCPtr<AVPlayer> m_player;
    WeakObjCPtr<AVSampleBufferVideoRenderer> m_renderer;
#elif HAVE(SWIFT_MEDIA_FRAMEWORK)
    explicit VideoTargetCocoa(std::unique_ptr<MediaTargetWrapper>&&);

    std::unique_ptr<MediaTargetWrapper> m_wrapper;
#endif
};

} // namespace WebCore

#endif // ENABLE(VIDEO_TARGET) && PLATFORM(COCOA)
