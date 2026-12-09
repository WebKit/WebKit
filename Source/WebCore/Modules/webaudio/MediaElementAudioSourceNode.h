/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2020 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(WEB_AUDIO) && ENABLE(VIDEO)

#include "AudioNode.h"
#include "AudioSourceProviderClient.h"
#include "MultiChannelResampler.h"
#include <memory>
#include <wtf/Lock.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class AudioContext;
class HTMLMediaElement;
struct MediaElementAudioSourceOptions;
    
class MediaElementAudioSourceNode final : public AudioNode, public AudioSourceProviderClient {
    WTF_MAKE_TZONE_ALLOCATED(MediaElementAudioSourceNode);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MediaElementAudioSourceNode);
public:
    static ExceptionOr<Ref<MediaElementAudioSourceNode>> create(BaseAudioContext&, MediaElementAudioSourceOptions&&);

    virtual ~MediaElementAudioSourceNode();

    USING_CAN_MAKE_WEAKPTR(AudioNode);

    // Main thread. JS reaches the node only through its own wrapper, which keeps the element alive.
    HTMLMediaElement& mediaElement() LIFETIME_BOUND { return *m_mediaElement; }
    // GC thread: the element whose opaque root the JS wrapper adds. Only read while the wrapper is
    // being visited; the element is then held by its own wrapper, which this wrapper has kept alive
    // since the node was created (the element came from JS), or by the context reference pin.
    HTMLMediaElement* mediaElementForGCMarkingInGCThread() const { return m_mediaElement.get(); }

    // AudioNode
    void process(size_t framesToProcess) final;
    
    // AudioSourceProviderClient
    void setFormat(size_t numberOfChannels, float sampleRate) final;
    void ref() const final { AudioNode::ref(); }
    void deref() const final { AudioNode::deref(); }

    // AudioNode. The context no longer references this node (its audio thread has finished).
    void didLoseContextReference() final;

    Lock& processLock() LIFETIME_BOUND WTF_RETURNS_LOCK(m_processLock) { return m_processLock; }

private:
    MediaElementAudioSourceNode(BaseAudioContext&, Ref<HTMLMediaElement>&&);
    void provideInput(AudioBus&, size_t framesToProcess);
    void updateResamplerIfNeeded() WTF_REQUIRES_LOCK(m_processLock);

    double tailTime() const override { return 0; }
    double latencyTime() const override { return 0; }
    bool requiresTailProcessing() const final { return false; }

    // As an audio source, we will never propagate silence.
    bool propagatesSilence() const override { return false; }

    bool wouldTaintOrigin();

    // GC DOM Phase 2 (must-convert #40, fix 2T): this refcounted node, whose lifetime JS controls,
    // holds its element weakly, and its JS wrapper keeps the element alive
    // (JSMediaElementAudioSourceNode::visitAdditionalChildrenInGCThread()). JS gets the node only from
    // createMediaElementSource() and the constructor, which take the element from JS, and no API
    // returns an existing node, so the wrapper lives from the node's creation on and keeps the
    // element's wrapper (which holds the element) alive for as long as JS can reach the node.
    WeakPtr<HTMLMediaElement> m_mediaElement;
    Lock m_processLock;
    // A pin while the context references this node (from creation until the context's audio thread
    // has finished, see BaseAudioContext::sourceNodeWillBeginPlayback()), whether or not JS does: the
    // node renders the element's audio, on the audio thread, which uses this pointer.
    RefPtr<HTMLMediaElement> m_mediaElementWhileReferencedByContext WTF_GUARDED_BY_LOCK(m_processLock);

    unsigned m_sourceNumberOfChannels WTF_GUARDED_BY_LOCK(m_processLock) { 0 };
    double m_sourceSampleRate WTF_GUARDED_BY_LOCK(m_processLock) { 0 };
    bool m_muted WTF_GUARDED_BY_LOCK(m_processLock) { false };

    std::unique_ptr<MultiChannelResampler> m_multiChannelResampler WTF_GUARDED_BY_LOCK(m_processLock);
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_AUDIONODE(MediaElementAudioSourceNode, NodeTypeMediaElementAudioSource);

#endif // ENABLE(WEB_AUDIO) && ENABLE(VIDEO)
