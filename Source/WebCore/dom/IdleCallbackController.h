/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#include "IdleRequestCallback.h"
#include <wtf/CheckedRef.h>
#include <wtf/Deque.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class Document;
class WeakPtrImplWithEventTargetData;

class IdleCallbackController final : public CanMakeWeakPtr<IdleCallbackController>, public CanMakeCheckedPtr<IdleCallbackController> {
    WTF_MAKE_TZONE_ALLOCATED(IdleCallbackController);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(IdleCallbackController);
public:
    explicit IdleCallbackController(Document&);

    unsigned queueIdleCallback(Ref<IdleRequestCallback>&&, Seconds timeout);
    void removeIdleCallback(unsigned);

    void startIdlePeriod();
    bool isEmpty() const { return !(m_idleRequestCallbacks.size() - m_staleRequestCount); }

private:
    bool invokeIdleCallbacks();
    void invokeIdleCallbackTimeout(unsigned identifier);

    unsigned m_idleCallbackIdentifier { 0 };

    struct IdleRequest {
        unsigned identifier { 0 };
        RefPtr<IdleRequestCallback> callback;
        std::optional<MonotonicTime> timeout;
    };
    Deque<IdleRequest> m_idleRequestCallbacks;
    size_t m_runnableRequestCount { 0 };
    std::optional<IdleRequest> takeFirstRunnableNonStaleRequest();
    std::optional<MonotonicTime> computeEarliestTimeout() const;
    IdleRequest* findRequest(unsigned identifier);
    // Stale requests were either cancelled or have already been serviced by invokeIdleCallbackTimeout():
    size_t m_staleRequestCount { 0 };
    std::optional<MonotonicTime> m_earliestTimeout;

    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_document;
};

} // namespace WebCore
