/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(SPEECH_SYNTHESIS)

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/ContextDestructionObserver.h>
#include <WebCore/EventTarget.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/PlatformSpeechSynthesisUtterance.h>
#include <WebCore/SpeechSynthesisErrorCode.h>
#include <WebCore/SpeechSynthesisVoice.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class WEBCORE_EXPORT SpeechSynthesisUtterance final : public PlatformSpeechSynthesisUtteranceClient, public RefCounted<SpeechSynthesisUtterance>, public ActiveDOMObject, public ScriptWrappableEventTarget {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(SpeechSynthesisUtterance, WEBCORE_EXPORT);
public:
    using UtteranceCompletionHandler = Function<void(const SpeechSynthesisUtterance&)>;
    static Ref<SpeechSynthesisUtterance> create(ScriptExecutionContext&, const String&, UtteranceCompletionHandler&&);
    static Ref<SpeechSynthesisUtterance> create(ScriptExecutionContext&, const String&);

    // Create an empty default constructor so SpeechSynthesisEventInit compiles.
    SpeechSynthesisUtterance();

    virtual ~SpeechSynthesisUtterance();

    // ContextDestructionObserver, PlatformSpeechSynthesisUtteranceClient.
    NODELETE void ref() const final;
    void deref() const final;
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    const String& text() const LIFETIME_BOUND { return m_platformUtterance->text(); }
    void setText(const String& text) { m_platformUtterance->setText(text); }

    const String& lang() const LIFETIME_BOUND { return m_platformUtterance->lang(); }
    void setLang(const String& lang) { m_platformUtterance->setLang(lang); }

    NODELETE SpeechSynthesisVoice* voice() const;
    void setVoice(SpeechSynthesisVoice*);

    float volume() const { return m_platformUtterance->volume(); }
    void setVolume(float volume) { m_platformUtterance->setVolume(volume); }

    float rate() const { return m_platformUtterance->rate(); }
    void setRate(float rate) { m_platformUtterance->setRate(rate); }

    float pitch() const { return m_platformUtterance->pitch(); }
    void setPitch(float pitch) { m_platformUtterance->setPitch(pitch); }

    MonotonicTime startTime() const { return m_platformUtterance->startTime(); }
    void setStartTime(MonotonicTime startTime) { m_platformUtterance->setStartTime(startTime); }

    PlatformSpeechSynthesisUtterance& platformUtterance() const LIFETIME_BOUND { return m_platformUtterance.get(); }

    void eventOccurred(const AtomString& type, uint32_t charIndex, uint32_t charLength, const String& name) final;
    void errorEventOccurred(const AtomString& type, SpeechSynthesisErrorCode);
    void setIsActiveForEventDispatch(bool);

private:
    SpeechSynthesisUtterance(ScriptExecutionContext&, const String&, UtteranceCompletionHandler&&);

    bool isSpeechSynthesisUtterance() const final { return true; }

    void dispatchEventAndUpdateState(Event&);
    NODELETE void incrementActivityCountForEventDispatch();
    NODELETE void decrementActivityCountForEventDispatch();

    // ActiveDOMObject
    NODELETE bool virtualHasPendingActivity() const final;

    // EventTarget
    NODELETE ScriptExecutionContext* scriptExecutionContext() const final;
    EventTargetInterfaceType eventTargetInterface() const final;
    void refEventTarget() final { ref(); }
    void derefEventTarget() final { deref(); }

    friend class SpeechSynthesisUtteranceActivity;
    const Ref<PlatformSpeechSynthesisUtterance> m_platformUtterance;
    RefPtr<SpeechSynthesisVoice> m_voice;
    UtteranceCompletionHandler m_completionHandler;
    unsigned m_activityCountForEventDispatch { 0 };
};

class SpeechSynthesisUtteranceActivity {
    WTF_MAKE_TZONE_ALLOCATED(SpeechSynthesisUtteranceActivity);
public:
    SpeechSynthesisUtteranceActivity(Ref<SpeechSynthesisUtterance>&& utterance)
        : m_utterance(utterance)
    {
        m_utterance->incrementActivityCountForEventDispatch();
    }

    ~SpeechSynthesisUtteranceActivity()
    {
        m_utterance->decrementActivityCountForEventDispatch();
    }

    SpeechSynthesisUtterance& utterance() LIFETIME_BOUND { return m_utterance.get(); }

private:
    const Ref<SpeechSynthesisUtterance> m_utterance;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::SpeechSynthesisUtterance)
    static bool isType(const WebCore::EventTarget& context)
    {
        return context.eventTargetInterface() == WebCore::EventTargetInterfaceType::SpeechSynthesisUtterance;
    }
    static bool isType(const WebCore::PlatformSpeechSynthesisUtteranceClient& client)
    {
        return client.isSpeechSynthesisUtterance();
    }
SPECIALIZE_TYPE_TRAITS_END()

#endif // ENABLE(SPEECH_SYNTHESIS)
