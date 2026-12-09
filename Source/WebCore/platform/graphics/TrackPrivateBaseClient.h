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

#if ENABLE(VIDEO)

#include <WebCore/GCWeakPtrFactoryVerifier.h>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/Forward.h>

namespace WebCore {

using TrackID = uint64_t;

class TrackPrivateBaseClient : public AbstractRefCountedAndCanMakeWeakPtr<TrackPrivateBaseClient> {
public:
    // WTF/WeakPtrFactory.h hook: a GC weak pointer base of the GC tracks (GCWeakPtrFactoryVerifier.h).
    void weakPtrFactoryDidCreateImpl() const { gcWeakPtrFactoryDidCreateImpl(&weakPtrFactory()); }
    using Task = Function<void()>;
    using Dispatcher = Function<void(Task&&)>;

    virtual ~TrackPrivateBaseClient() = default;
    enum Type { Text, Audio, Video };
    virtual constexpr Type type() const = 0;
    virtual void idChanged(TrackID) = 0;
    virtual void labelChanged(const String&) = 0;
    virtual void languageChanged(const String&) = 0;
    virtual void willRemove() = 0;
};

}

#endif
