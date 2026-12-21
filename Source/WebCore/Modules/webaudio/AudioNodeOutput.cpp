/*
 * Copyright (C) 2010-2014 Google Inc. All rights reserved.
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#include "config.h"

#if ENABLE(WEB_AUDIO)

#include "AudioNodeOutput.h"

#include "AudioBus.h"
#include "AudioContext.h"
#include "AudioNodeInput.h"
#include "AudioParam.h"
#include "AudioUtilities.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Threading.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(AudioNodeOutput);

AudioNodeOutput::AudioNodeOutput(AudioNode* node, unsigned numberOfChannels)
    : m_node(node, EnableWeakPtrThreadingAssertions::No) // WebAudio code uses locking when accessing the context.
    , m_numberOfChannels(numberOfChannels)
    , m_desiredNumberOfChannels(numberOfChannels)
    , m_internalBus { AudioBus::create(numberOfChannels, AudioUtilities::renderQuantumSize) }
{
    ASSERT(numberOfChannels <= AudioContext::maxNumberOfChannels);
}

void AudioNodeOutput::setNumberOfChannels(unsigned numberOfChannels)
{
    ASSERT(numberOfChannels <= AudioContext::maxNumberOfChannels);
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    m_desiredNumberOfChannels = numberOfChannels;

    Ref context = this->context();
    if (context->isAudioThread()) {
        // If we're in the audio thread then we can take care of it right away (we should be at the very start or end of a rendering quantum).
        updateNumberOfChannels();
    } else {
        // Let the context take care of it in the audio thread in the pre and post render tasks.
        context->markAudioNodeOutputDirty(this);
    }
}

void AudioNodeOutput::updateInternalBus()
{
    if (numberOfChannels() == m_internalBus->numberOfChannels())
        return;

    // Heap allocations are forbidden on the audio thread for performance reasons so we need to
    // explicitly allow the following allocation(s).
    DisableMallocRestrictionsForCurrentThreadScope disableMallocRestrictions;
    m_internalBus = AudioBus::create(numberOfChannels(), AudioUtilities::renderQuantumSize);
}

void AudioNodeOutput::updateRenderingState()
{
    updateNumberOfChannels();
    m_renderingFanOutCount = fanOutCount();
    m_renderingParamFanOutCount = paramFanOutCount();
}

void AudioNodeOutput::updateNumberOfChannels()
{
    RELEASE_ASSERT(protect(context())->isAudioThread() && protect(context())->isGraphOwner());

    if (m_numberOfChannels != m_desiredNumberOfChannels) {
        m_numberOfChannels = m_desiredNumberOfChannels;
        updateInternalBus();
        propagateChannelCount();
    }
}

void AudioNodeOutput::propagateChannelCount()
{
    RELEASE_ASSERT(protect(context())->isAudioThread() && protect(context())->isGraphOwner());
    
    if (isChannelCountKnown()) {
        // Announce to any nodes we're connected to that we changed our channel count for its input.
        for (auto& input : borrow(m_inputs).keys())
            protect(input->node())->checkNumberOfChannelsForInput(input);
    }
}

AudioBus& AudioNodeOutput::pull(AudioBus* inPlaceBus, size_t framesToProcess)
{
    ASSERT_WITH_SECURITY_IMPLICATION(context().isAudioThread());
    ASSERT(m_renderingFanOutCount > 0 || m_renderingParamFanOutCount > 0);
    
    // Causes our AudioNode to process if it hasn't already for this render quantum.
    // We try to do in-place processing (using inPlaceBus) if at all possible,
    // but we can't process in-place if we're connected to more than one input (fan-out > 1).
    // In this case pull() is called multiple times per rendering quantum, and the processIfNecessary() call below will
    // cause our node to process() only the first time, caching the output in m_internalOutputBus for subsequent calls.    
    
    bool isInPlace = inPlaceBus && inPlaceBus->numberOfChannels() == numberOfChannels() && (m_renderingFanOutCount + m_renderingParamFanOutCount) == 1;

    m_inPlaceBus = isInPlace ? inPlaceBus : nullptr;

    protect(node())->processIfNecessary(framesToProcess);
    return bus();
}

AudioBus& AudioNodeOutput::bus() const LIFETIME_BOUND
{
    ASSERT_WITH_SECURITY_IMPLICATION(const_cast<AudioNodeOutput*>(this)->context().isAudioThread());
    return m_inPlaceBus ? *m_inPlaceBus : m_internalBus.get();
}

unsigned AudioNodeOutput::fanOutCount()
{
    ASSERT(context().isGraphOwner());
    return m_inputs.size();
}

unsigned AudioNodeOutput::paramFanOutCount()
{
    ASSERT(context().isGraphOwner());
    return m_params.size();
}

void AudioNodeOutput::addInput(AudioNodeInput* input)
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    ASSERT(input);
    if (!input)
        return;

    m_inputs.add(input, input->node());
}

void AudioNodeOutput::removeInput(AudioNodeInput* input)
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    ASSERT(input);
    if (!input)
        return;

    m_inputs.remove(input);
}

void AudioNodeOutput::forEachInputNode(NOESCAPE const Function<void(AudioNode&)>& callback) const
{
    for (auto& node : borrow(m_inputs).values()) {
        if (node)
            callback(*CheckedPtr { node.get() });
    }
}

void AudioNodeOutput::disconnectAllInputs()
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());
    
    // AudioNodeInput::disconnect() changes m_inputs by calling removeInput().
    while (!m_inputs.isEmpty()) {
        RefPtr input = m_inputs.begin()->key;
        input->disconnect(this);
    }
}

void AudioNodeOutput::addParam(AudioParam* param)
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    ASSERT(param);
    if (param)
        m_params.add(*param);
}

void AudioNodeOutput::removeParam(AudioParam* param)
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    ASSERT(param);
    if (param)
        m_params.remove(param);
}

void AudioNodeOutput::disconnectAllParams()
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    // AudioParam::disconnect() changes m_params by calling removeParam().
    while (!m_params.isEmpty()) {
        Ref param = m_params.begin()->get();
        param->disconnect(this);
    }
}

void AudioNodeOutput::disconnectAll()
{
    disconnectAllInputs();
    disconnectAllParams();
}

void AudioNodeOutput::disable()
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    if (m_isEnabled) {
        m_isEnabled = false;
        for (auto& input : borrow(m_inputs).keys())
            input->disable(this);
    }
}

void AudioNodeOutput::enable()
{
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    if (!m_isEnabled) {
        m_isEnabled = true;
        for (auto& input : borrow(m_inputs).keys())
            input->enable(this);
    }
}

} // namespace WebCore

#endif // ENABLE(WEB_AUDIO)
