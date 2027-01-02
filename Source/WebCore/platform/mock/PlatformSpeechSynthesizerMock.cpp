/*
 * Copyright (C) 2013-2022 Apple Inc. All rights reserved.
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

#include "config.h"
#include "PlatformSpeechSynthesizerMock.h"

#include "PlatformSpeechSynthesisUtterance.h"
#include <wtf/MainThread.h>

#if ENABLE(SPEECH_SYNTHESIS)

namespace WebCore {

Ref<PlatformSpeechSynthesizerMock> PlatformSpeechSynthesizerMock::create(PlatformSpeechSynthesizerClient& client)
{
    return adoptRef(*new PlatformSpeechSynthesizerMock(client));
}

PlatformSpeechSynthesizerMock::PlatformSpeechSynthesizerMock(PlatformSpeechSynthesizerClient& client)
    : PlatformSpeechSynthesizer(client)
    , m_speakingFinishedTimer(*this, &PlatformSpeechSynthesizerMock::speakingFinished)
{
}

PlatformSpeechSynthesizerMock::~PlatformSpeechSynthesizerMock() = default;

void PlatformSpeechSynthesizerMock::speakingFinished()
{
    ASSERT(m_utterance.get());
    RefPtr<PlatformSpeechSynthesisUtterance> protect(m_utterance);
    m_utterance = nullptr;

    if (RefPtr client = this->client())
        client->didFinishSpeaking(*protect);
}

void PlatformSpeechSynthesizerMock::initializeVoiceList()
{
    if (m_initialVoiceListShouldBeEmpty)
        return;
    m_voiceList.append(PlatformSpeechSynthesisVoice::create("mock.voice.bruce"_s, "bruce"_s, "en-US"_s, true, true));
    m_voiceList.append(PlatformSpeechSynthesisVoice::create("mock.voice.clark"_s, "clark"_s, "en-US"_s, true, false));
    m_voiceList.append(PlatformSpeechSynthesisVoice::create("mock.voice.logan"_s, "logan"_s, "fr-CA"_s, true, true));
}

void PlatformSpeechSynthesizerMock::speak(RefPtr<PlatformSpeechSynthesisUtterance>&& utteranceMoveIn)
{
    const RefPtr utterance = WTF::move(utteranceMoveIn);
    ASSERT(!m_utterance);
    m_utterance = utterance;
    if (RefPtr client = this->client()) {
        client->didStartSpeaking(*utterance);

        // Fire a fake word and then sentence boundary event. Since the entire sentence is the full length, pick arbitrary (3) length for the word.
        client->boundaryEventOccurred(*utterance, SpeechBoundary::SpeechWordBoundary, 0, 3);
        client->boundaryEventOccurred(*utterance, SpeechBoundary::SpeechSentenceBoundary, 0, utterance->text().length());
    }

    // Give the fake speech job some time so that pause and other functions have time to be called.
    m_speakingFinishedTimer.startOneShot(m_utteranceDuration);
}

void PlatformSpeechSynthesizerMock::cancel()
{
    if (!m_utterance)
        return;

    m_speakingFinishedTimer.stop();

    // Schedule the error callback asynchronously to simulate platform behavior
    // This allows new utterances to be queued before the callback fires.
    RefPtr utterance = std::exchange(m_utterance, nullptr);
    m_canceledUtterance = utterance;
    callOnMainThread([protectedThis = Ref { *this }, utterance]() {
        if (RefPtr client = protectedThis->client())
            client->speakingErrorOccurred(*utterance);
    });
}

void PlatformSpeechSynthesizerMock::simulateBoundaryEventForCanceledUtterance()
{
    // Platform synthesizers can deliver callbacks for an utterance after it was canceled.
    RefPtr utterance = std::exchange(m_canceledUtterance, nullptr);
    if (!utterance)
        return;

    if (RefPtr client = this->client())
        client->boundaryEventOccurred(*utterance, SpeechBoundary::SpeechWordBoundary, 0, 1);
}

void PlatformSpeechSynthesizerMock::pause()
{
    if (RefPtr utterance = m_utterance) {
        if (RefPtr client = this->client())
            client->didPauseSpeaking(*utterance);
    }
}

void PlatformSpeechSynthesizerMock::resume()
{
    if (RefPtr utterance = m_utterance) {
        if (RefPtr client = this->client())
            client->didResumeSpeaking(*utterance);
    }
}

} // namespace WebCore

#endif // ENABLE(SPEECH_SYNTHESIS)
