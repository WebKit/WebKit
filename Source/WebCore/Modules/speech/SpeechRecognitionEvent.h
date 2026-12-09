/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#include "Event.h"

namespace WebCore {

class SpeechRecognitionResultList;

class SpeechRecognitionEvent final : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(SpeechRecognitionEvent);
public:
    struct Init : EventInit {
        uint32_t resultIndex;
        Ref<SpeechRecognitionResultList> results;
    };

    NODELETE static Ref<SpeechRecognitionEvent> create(const AtomString&, Init&&, IsTrusted = IsTrusted::No);
    NODELETE static Ref<SpeechRecognitionEvent> create(const AtomString&, uint32_t resultIndex, RefPtr<SpeechRecognitionResultList>&&);

    virtual ~SpeechRecognitionEvent();

    uint32_t resultIndex() const { return m_resultIndex; }
    const SpeechRecognitionResultList* results() const LIFETIME_BOUND { return m_results.get(); }

private:
    SpeechRecognitionEvent(const AtomString&, Init&&, IsTrusted);
    SpeechRecognitionEvent(const AtomString&, uint32_t resultIndex, RefPtr<SpeechRecognitionResultList>&&);

    uint32_t m_resultIndex;
    const RefPtr<SpeechRecognitionResultList> m_results;
};

} // namespace WebCore
