/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(WEB_AUDIO)

#include "ActiveDOMObject.h"
#include "AudioNode.h"
#include "ExceptionDetails.h"
#include <optional>
#include <wtf/Lock.h>
#include <wtf/RobinHoodHashMap.h>
#include <wtf/ThreadAssertions.h>

namespace JSC {
class JSGlobalObject;
} // namespace JSC

namespace WTF {
class Thread;
}

namespace WebCore {

class AudioParamMap;
class AudioWorkletProcessor;
class MessagePort;

struct AudioParamDescriptor;
struct AudioWorkletNodeOptions;

template<typename> class AudioArray;
typedef AudioArray<float> AudioFloatArray;

class AudioWorkletNode final : public AudioNode, public ActiveDOMObject {
    WTF_MAKE_TZONE_ALLOCATED(AudioWorkletNode);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(AudioWorkletNode);
public:
    static ExceptionOr<Ref<AudioWorkletNode>> create(JSC::JSGlobalObject&, BaseAudioContext&, RefPtr<StringImpl>&& name, AudioWorkletNodeOptions&&);
    ~AudioWorkletNode();

    // ActiveDOMObject.
    void ref() const final { AudioNode::ref(); }
    void deref() const final { AudioNode::deref(); }

    AudioParamMap& parameters() LIFETIME_BOUND { return m_parameters.get(); }
    MessagePort& port() LIFETIME_BOUND { return m_port.get(); }

    void setProcessor(RefPtr<AudioWorkletProcessor>&&);
    RefPtr<AudioWorkletProcessor> takeProcessorForThreadShutdown();
    void initializeAudioParameters(const Vector<AudioParamDescriptor>&, const std::optional<Vector<KeyValuePair<RefPtr<StringImpl>, double>>>& paramValues);

private:
    AudioWorkletNode(BaseAudioContext&, StringImpl* name, AudioWorkletNodeOptions&&, Ref<MessagePort>&&);

    enum class ProcessorError { ConstructorError, ProcessError };
    void fireProcessorErrorOnMainThread(ProcessorError, std::optional<ExceptionDetails>&& = std::nullopt);
    void didFinishProcessingOnRenderingThread(std::optional<ExceptionDetails>&&) WTF_REQUIRES_LOCK(m_processLock);

    // AudioNode.
    void process(size_t framesToProcess) final;
    double tailTime() const final { return m_tailTime; }
    double latencyTime() const final { return 0; }
    bool requiresTailProcessing() const final { return true; }
    void checkNumberOfChannelsForInput(AudioNodeInput*) final;
    void updatePullStatus() final;

    // ActiveDOMObject.
    bool virtualHasPendingActivity() const final;

    RefPtr<StringImpl> m_name;
    const Ref<AudioParamMap> m_parameters;
    const Ref<MessagePort> m_port;
    Lock m_processLock;

    // Bound to the rendering (worklet) thread the first time a processor is installed; guards the
    // members below that must only be touched while rendering. Reset to anyThreadLike in the
    // destructor since the node is destroyed on the main thread.
    NO_UNIQUE_ADDRESS ThreadLikeAssertion m_renderingThread { noneThreadLike };

    RefPtr<AudioWorkletProcessor> m_processor WTF_GUARDED_BY_LOCK(m_processLock); // Should only be used on the rendering thread.
    MemoryCompactLookupOnlyRobinHoodHashMap<RefPtr<StringImpl>, std::unique_ptr<AudioFloatArray>> m_paramValuesMap;
    RefPtr<WTF::Thread> m_workletThread WTF_GUARDED_BY_LOCK(m_processLock);

    // Keeps the reference of AudioBus objects from AudioNodeInput and AudioNodeOutput in order
    // to pass them to AudioWorkletProcessor.
    Vector<RefPtr<AudioBus>> m_inputs WTF_GUARDED_BY_CAPABILITY(m_renderingThread);
    Vector<Ref<AudioBus>> m_outputs WTF_GUARDED_BY_CAPABILITY(m_renderingThread);

    double m_tailTime { std::numeric_limits<double>::infinity() };
    bool m_wasOutputChannelCountGiven { false };

    // The processor's process() method acts as an active source as long as it returns true. Once
    // it returns false, the processor's lifetime is governed by its active inputs.
    bool m_isActiveSource WTF_GUARDED_BY_CAPABILITY(m_renderingThread) { true };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_AUDIONODE(AudioWorkletNode, NodeTypeWorklet);

#endif // ENABLE(WEB_AUDIO)
