/*
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) 2020-2026 Apple Inc. All rights reserved.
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

#include "AudioBufferSourceNode.h"

#include "AudioBuffer.h"
#include "AudioContext.h"
#include "AudioNodeOutput.h"
#include "AudioParam.h"
#include "AudioUtilities.h"
#include "ExceptionOr.h"
#include "FloatConversion.h"
#include "ScriptExecutionContext.h"
#include <JavaScriptCore/JSGenericTypedArrayViewInlines.h>
#include <algorithm>
#include <cmath>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(AudioBufferSourceNode);

constexpr double DefaultGrainDuration = 0.020; // 20ms

// Arbitrary upper limit on playback rate.
// Higher than expected rates can be useful when playing back oversampled buffers
// to minimize linear interpolation aliasing.
const double MaxRate = 1024;

// Converts a time to a sample frame, keeping any genuine sub-sample position but snapping values
// that are only off by floating-point round-off (sampleRate * (k / sampleRate) != k for integer k).
NODELETE SUPPRESS_NODELETE static double timeToFractionalSampleFrame(double time, double sampleRate)
{
    constexpr double oversampleFactor = 1024;
    return std::round(time * sampleRate * oversampleFactor) / oversampleFactor;
}

// duration is seconds of buffer content. pitch is signed buffer samples per output frame.
// The budget is spent at abs(pitch). A spent budget stops playback even at pitch 0.
// A zero pitch with budget remaining does not spend it.
static size_t framesBeforeSourceBudget(double elapsed, double budget, double pitch, size_t maxFrames)
{
    if (!(elapsed < budget))
        return 0;
    double rate = std::abs(pitch);
    if (!(rate > 0))
        return maxFrames;

    double ratio = (budget - elapsed) / rate;
    if (!(ratio > 0))
        return 0;
    if (ratio >= static_cast<double>(maxFrames))
        return maxFrames;
    return static_cast<size_t>(std::ceil(ratio));
}

NODELETE static float computeSampleUsingLinearInterpolation(std::span<const float> source, unsigned readIndex, unsigned readIndex2, float interpolationFactor)
{
    if (readIndex == readIndex2 && readIndex >= 1) {
        // We're at the end of the buffer, so just linearly extrapolate from the last two samples.
        float sample1 = source[readIndex - 1];
        float sample2 = source[readIndex];
        return sample2 + (sample2 - sample1) * interpolationFactor;
    }
    float sample1 = source[readIndex];
    float sample2 = source[readIndex2];
    return sample1 + interpolationFactor * (sample2 - sample1);
}

ExceptionOr<Ref<AudioBufferSourceNode>> AudioBufferSourceNode::create(BaseAudioContext& context, AudioBufferSourceOptions&& options)
{
    auto node = adoptRef(*new AudioBufferSourceNode(context));
    node->suspendIfNeeded();

    node->setBufferForBindings(WTF::move(options.buffer));
    node->detune().setValue(options.detune);
    node->setLoopForBindings(options.loop);
    node->setLoopEndForBindings(options.loopEnd);
    node->setLoopStartForBindings(options.loopStart);
    node->playbackRate().setValue(options.playbackRate);

    return node;
}

AudioBufferSourceNode::AudioBufferSourceNode(BaseAudioContext& context)
    : AudioScheduledSourceNode(context, NodeTypeAudioBufferSource)
    , m_detune(AudioParam::create(context, "detune"_s, 0.0, -FLT_MAX, FLT_MAX, AutomationRate::KRate, AutomationRateMode::Fixed))
    , m_playbackRate(AudioParam::create(context, "playbackRate"_s, 1.0, -FLT_MAX, FLT_MAX, AutomationRate::KRate, AutomationRateMode::Fixed))
    , m_grainDuration(DefaultGrainDuration)
{
    // Default to mono.  A call to setBuffer() will set the number of output channels to that of the buffer.
    addOutput(1);

    initialize();
}

AudioBufferSourceNode::~AudioBufferSourceNode()
{
    uninitialize();
}

void AudioBufferSourceNode::process(size_t framesToProcess)
{
    CheckedPtr firstOutput = output(0);
    Ref outputBus = firstOutput->bus();

    if (!isInitialized()) {
        outputBus->zero();
        return;
    }

    // The audio thread can't block on this lock, so we use tryLock() instead.
    if (!m_processLock.tryLock()) {
        // Too bad - tryLock() failed. We must be in the middle of changing buffers and were already outputting silence anyway.
        outputBus->zero();
        return;
    }
    Locker locker { AdoptLock, m_processLock };

    if (!m_buffer) {
        outputBus->zero();
        // The playback algorithm sets stop to the current time when buffer is null,
        // so a source started without a buffer ends instead of staying silent until
        // the context does.
        if (m_playbackState != UNSCHEDULED_STATE && !hasFinished())
            finish();
        return;
    }

    if (m_sourceChannels.size() != m_buffer->numberOfChannels()) {
        outputBus->zero();
        if (m_playbackState != UNSCHEDULED_STATE && !hasFinished())
            finish();
        return;
    }

    // After calling setBuffer() with a buffer having a different number of channels, there can in rare cases be a slight delay
    // before the output bus is updated to the new number of channels because of use of tryLocks() in the context's updating system.
    // In this case, if the buffer has just been changed and we're not quite ready yet, then just output silence.
    if (numberOfChannels() != m_buffer->numberOfChannels()) {
        outputBus->zero();
        return;
    }

    size_t quantumFrameOffset = 0;
    size_t bufferFramesToProcess = 0;
    double startFrameOffset = 0;
    updateSchedulingInfo(framesToProcess, outputBus, quantumFrameOffset, bufferFramesToProcess, startFrameOffset);

    if (!bufferFramesToProcess) {
        outputBus->zero();
        return;
    }

    for (unsigned i = 0; i < outputBus->numberOfChannels(); ++i)
        m_destinationChannels[i] = outputBus->channel(i)->mutableSpan();

    size_t framesToRender = bufferFramesToProcess;
    bool grainStopsPlayback = false;
    double pitch = 0;
    if (m_wasGrainDurationGiven) {
        pitch = totalPitchRate();
        double budget = m_grainDuration * m_buffer->sampleRate();
        framesToRender = framesBeforeSourceBudget(m_sourceFramesElapsed, budget, pitch, bufferFramesToProcess);
        grainStopsPlayback = framesToRender < bufferFramesToProcess;
    }

    if (framesToRender) {
        if (!renderFromBuffer(outputBus, quantumFrameOffset, framesToRender, startFrameOffset)) {
            outputBus->zero();
            return;
        }
        m_sourceFramesElapsed += static_cast<double>(framesToRender) * std::abs(pitch);
        outputBus->clearSilentFlag();
    }

    if (!grainStopsPlayback)
        return;

    size_t zeroStart = quantumFrameOffset + framesToRender;
    size_t framesToZero = bufferFramesToProcess - framesToRender;
    for (unsigned i = 0; i < outputBus->numberOfChannels(); ++i)
        zeroSpan(outputBus->channel(i)->mutableSpan().subspan(zeroStart, framesToZero));
    if (!hasFinished())
        finish();
}

// Returns true if we're finished.
bool AudioBufferSourceNode::renderSilenceAndFinishIfNotLooping(AudioBus&, unsigned index, size_t framesToProcess)
{
    if (!m_isLooping) {
        // If we're not looping, then stop playing when we get to the end.

        if (framesToProcess > 0) {
            // We're not looping and we've reached the end of the sample data, but we still need to provide more output,
            // so generate silence for the remaining.
            for (unsigned i = 0; i < numberOfChannels(); ++i) 
                zeroSpan(m_destinationChannels[i].subspan(index, framesToProcess));
        }

        if (!hasFinished())
            finish();
        return true;
    }
    return false;
}

bool AudioBufferSourceNode::renderFromBuffer(AudioBus& bus, unsigned destinationFrameOffset, size_t numberOfFrames, double startFrameOffset)
{
    ASSERT(context().isAudioThread());

    // Basic sanity checking
    ASSERT(m_buffer);
    RefPtr buffer = m_buffer;
    if (!buffer || m_sourceChannels.size() != this->numberOfChannels())
        return false;

    unsigned numberOfChannels = this->numberOfChannels();
    unsigned busNumberOfChannels = bus.numberOfChannels();

    bool channelCountGood = numberOfChannels && numberOfChannels == busNumberOfChannels;
    ASSERT(channelCountGood);
    if (!channelCountGood)
        return false;

    // Sanity check destinationFrameOffset, numberOfFrames.
    size_t destinationLength = bus.length();

    bool isLengthGood = destinationLength <= 4096 && numberOfFrames <= 4096;
    ASSERT(isLengthGood);
    if (!isLengthGood)
        return false;

    bool isOffsetGood = destinationFrameOffset <= destinationLength && destinationFrameOffset + numberOfFrames <= destinationLength;
    ASSERT(isOffsetGood);
    if (!isOffsetGood)
        return false;

    // Potentially zero out initial frames leading up to the offset.
    if (destinationFrameOffset) {
        for (unsigned i = 0; i < numberOfChannels; ++i) 
            zeroSpan(m_destinationChannels[i].first(destinationFrameOffset));
    }

    // Offset the pointers to the correct offset frame.
    unsigned writeIndex = destinationFrameOffset;

    size_t bufferLength = buffer->length();
    double bufferSampleRate = buffer->sampleRate();
    double pitchRate = totalPitchRate();
    bool reverse = pitchRate < 0;

    if (!bufferLength)
        return false;

    // Avoid converting from time to sample-frames twice by computing
    // the grain end time first before computing the sample frame.
    // When looping, the loop points bound the playhead. The grain duration must
    // not clamp maxFrame here; otherwise a loopStart past the grain end collapses
    // the loop range. Clamp to the buffer length before narrowing: a huge duration
    // does not fit in an unsigned frame index.
    size_t maxFrame = bufferLength;
    if (m_isGrain && !m_isLooping)
        maxFrame = std::min(AudioUtilities::timeToSampleFrame(m_grainOffset + m_grainDuration, bufferSampleRate), bufferLength);

    // Defaults to the entire buffer, which is also the fallback when the loop points below do not
    // describe a usable range.
    double virtualMaxFrame = maxFrame;
    double virtualMinFrame = 0;
    double virtualDeltaFrames = maxFrame;

    // Compute the effective loop points by clamping both endpoints into the buffer, then falling
    // back to looping the entire buffer unless what is left is a range of positive length. Clamping
    // before validating keeps an out-of-range endpoint from producing an inverted range.
    // https://webaudio.github.io/web-audio-api/#playback-AudioBufferSourceNode
    if (m_isLooping) {
        double bufferDuration = buffer->duration();
        double loopStart = std::clamp(m_loopStart, 0.0, bufferDuration);
        double loopEnd = m_loopEnd <= 0 ? 0 : std::min(m_loopEnd, bufferDuration);

        if (loopStart < loopEnd) {
            virtualMinFrame = loopStart * bufferSampleRate;
            virtualMaxFrame = std::min(loopEnd * bufferSampleRate, virtualMaxFrame);
            virtualDeltaFrames = virtualMaxFrame - virtualMinFrame;
        }
    }

    if (!reverse) {
        if (m_virtualReadIndex >= virtualMaxFrame) {
            // Early exit to avoid going past the end of the source buffer.
            if (!m_isLooping)
                return false;

            // Wrap back to the beginning of the loop.
            m_virtualReadIndex = virtualMinFrame;
        }
    } else if (m_isLooping && m_virtualReadIndex < virtualMinFrame) {
        // https://webaudio.github.io/web-audio-api/#playback-AudioBufferSourceNode
        // For a negative playback rate, only an offset before the loop start is clamped, to the
        // loop start. An offset past the loop end is left alone so playback descends into the loop.
        m_virtualReadIndex = virtualMinFrame;
    }

    // Sanity check that our playback rate isn't larger than the loop size.
    if (std::abs(pitchRate) > virtualDeltaFrames)
        return false;

    // Get local copy.
    double virtualReadIndex = m_virtualReadIndex;

    int framesToProcess = numberOfFrames;

    // Adjust the read index by the startFrameOffset (compensated by the pitch rate) because
    // we always start output on a frame boundary with interpolation if necessary.
    if (startFrameOffset < 0 && pitchRate) {
        double skippedFrames = std::abs(startFrameOffset * pitchRate);
        virtualReadIndex += reverse ? -skippedFrames : skippedFrames;
    }

    // With a negative playback rate the playhead can start at or past the end of the buffer, since
    // offset is only clamped to [0, duration]. Those frames are outside the buffer and so are
    // silent; playback picks up once the playhead descends into the buffer.
    // https://webaudio.github.io/web-audio-api/#playback-AudioBufferSourceNode
    if (reverse) {
        while (framesToProcess > 0 && virtualReadIndex >= bufferLength) {
            for (unsigned i = 0; i < numberOfChannels; ++i)
                m_destinationChannels[i][writeIndex] = 0;
            ++writeIndex;
            --framesToProcess;
            virtualReadIndex += pitchRate;
        }
    }

    bool needsInterpolation = virtualReadIndex != floor(virtualReadIndex)
        || virtualDeltaFrames != floor(virtualDeltaFrames)
        || virtualMaxFrame != floor(virtualMaxFrame)
        || virtualMinFrame != floor(virtualMinFrame);

    // Render loop - reading from the source buffer to the destination using linear interpolation.

    // Optimize for the very common case of playing back with pitchRate == 1.
    // We can avoid the linear interpolation.
    if (pitchRate == 1 && !needsInterpolation) {
        unsigned readIndex = static_cast<unsigned>(virtualReadIndex);
        unsigned deltaFrames = static_cast<unsigned>(virtualDeltaFrames);
        maxFrame = static_cast<unsigned>(virtualMaxFrame);
        while (framesToProcess > 0) {
            int framesToEnd = maxFrame - readIndex;
            int framesThisTime = std::min(framesToProcess, framesToEnd);
            framesThisTime = std::max(0, framesThisTime);

            for (unsigned i = 0; i < numberOfChannels; ++i) 
                memcpySpan(m_destinationChannels[i].subspan(writeIndex), m_sourceChannels[i].subspan(readIndex).first(framesThisTime));

            writeIndex += framesThisTime;
            readIndex += framesThisTime;
            framesToProcess -= framesThisTime;

            // Wrap-around.
            if (readIndex >= maxFrame) {
                readIndex -= deltaFrames;
                if (renderSilenceAndFinishIfNotLooping(bus, writeIndex, framesToProcess))
                    break;
            }
        }
        virtualReadIndex = readIndex;
    } else if (pitchRate == -1 && !needsInterpolation) {
        int readIndex = static_cast<int>(virtualReadIndex);
        int deltaFrames = static_cast<int>(virtualDeltaFrames);
        readIndex = std::min(readIndex, static_cast<int>(bufferLength) - 1);

        int minFrame = static_cast<int>(virtualMinFrame) - 1;
        while (framesToProcess > 0) {
            int framesToEnd = readIndex - minFrame;
            int framesThisTime = std::min<int>(framesToProcess, framesToEnd);
            framesThisTime = std::max<int>(0, framesThisTime);

            while (framesThisTime--) {
                for (unsigned i = 0; i < numberOfChannels; ++i) {
                    auto destination = m_destinationChannels[i];
                    auto source = m_sourceChannels[i];

                    destination[writeIndex] = source[readIndex];
                }

                ++writeIndex;
                --readIndex;
                --framesToProcess;
            }

            // Wrap-around.
            if (readIndex <= minFrame) {
                readIndex += deltaFrames;
                if (renderSilenceAndFinishIfNotLooping(bus, writeIndex, framesToProcess))
                    break;
            }
        }
        virtualReadIndex = readIndex;
    } else if (!pitchRate) {
        unsigned readIndex = static_cast<unsigned>(virtualReadIndex);
        int deltaFrames = static_cast<int>(virtualDeltaFrames);
        maxFrame = static_cast<unsigned>(virtualMaxFrame);

        if (readIndex >= maxFrame)
            readIndex -= deltaFrames;

        if (readIndex >= bufferLength)
            return false;

        for (unsigned i = 0; i < numberOfChannels; ++i)
            std::ranges::fill(m_destinationChannels[i].subspan(writeIndex).first(framesToProcess), m_sourceChannels[i][readIndex]);

        virtualReadIndex = readIndex;
    } else if (reverse) {
        unsigned maxFrame = static_cast<unsigned>(virtualMaxFrame);
        unsigned minFrame = static_cast<unsigned>(std::floor(virtualMinFrame));

        while (framesToProcess--) {
            unsigned readIndex = static_cast<unsigned>(std::floor(virtualReadIndex));
            float interpolationFactor = virtualReadIndex - readIndex;

            unsigned readIndex2 = readIndex + 1;
            if (readIndex2 >= maxFrame)
                readIndex2 = m_isLooping ? minFrame : readIndex;

            // Final sanity check on buffer access.
            // FIXME: as an optimization, try to get rid of this inner-loop check and
            // put assertions and guards before the loop.
            if (readIndex >= bufferLength || readIndex2 >= bufferLength)
                break;

            // Linear interpolation.
            for (unsigned i = 0; i < numberOfChannels; ++i) {
                auto destination = m_destinationChannels[i];
                auto source = m_sourceChannels[i];

                destination[writeIndex] = computeSampleUsingLinearInterpolation(source, readIndex, readIndex2, interpolationFactor);
            }

            writeIndex++;

            virtualReadIndex += pitchRate;

            // Wrap-around, retaining sub-sample position since virtualReadIndex is floating-point.
            if (virtualReadIndex < virtualMinFrame) {
                virtualReadIndex += virtualDeltaFrames;
                if (renderSilenceAndFinishIfNotLooping(bus, writeIndex, framesToProcess))
                    break;
            }
        }
    } else {
        while (framesToProcess--) {
            unsigned readIndex = static_cast<unsigned>(virtualReadIndex);
            float interpolationFactor = virtualReadIndex - readIndex;

            // For linear interpolation we need the next sample-frame too.
            unsigned readIndex2 = readIndex + 1;
            if (readIndex2 >= bufferLength) {
                if (m_isLooping) {
                    // Make sure to wrap around at the end of the buffer.
                    readIndex2 = static_cast<unsigned>(virtualReadIndex + 1 - virtualDeltaFrames);
                } else
                    readIndex2 = readIndex;
            }

            // Final sanity check on buffer access.
            // FIXME: as an optimization, try to get rid of this inner-loop check and put assertions and guards before the loop.
            if (readIndex >= bufferLength || readIndex2 >= bufferLength)
                break;

            // Linear interpolation.
            for (unsigned i = 0; i < numberOfChannels; ++i) {
                auto destination = m_destinationChannels[i];
                auto source = m_sourceChannels[i];

                destination[writeIndex] = computeSampleUsingLinearInterpolation(source, readIndex, readIndex2, interpolationFactor);
            }
            writeIndex++;

            virtualReadIndex += pitchRate;

            // Wrap-around, retaining sub-sample position since virtualReadIndex is floating-point.
            if (virtualReadIndex >= virtualMaxFrame) {
                virtualReadIndex -= virtualDeltaFrames;
                if (renderSilenceAndFinishIfNotLooping(bus, writeIndex, framesToProcess))
                    break;
            }
        }
    }

    bus.clearSilentFlag();

    m_virtualReadIndex = virtualReadIndex;

    return true;
}

void AudioBufferSourceNode::acquireBufferContent()
{
    ASSERT(isMainThread());
    ASSERT(m_processLock.isHeld());

    RefPtr buffer = m_buffer;
    if (!buffer)
        return;

    if (!buffer->acquireContents(m_acquiredChannels)) {
        m_acquiredChannels = { };
        m_sourceChannels = { };
        return;
    }

    m_sourceChannels = FixedVector<std::span<const float>>(m_acquiredChannels.size());
    for (unsigned i = 0; i < m_acquiredChannels.size(); ++i)
        m_sourceChannels[i] = m_acquiredChannels[i]->typedSpan();
}

ExceptionOr<void> AudioBufferSourceNode::setBufferForBindings(RefPtr<AudioBuffer>&& bufferMoveIn)
{
    RefPtr buffer = WTF::move(bufferMoveIn);
    assertIsMainThread();
    DEBUG_LOG(LOGIDENTIFIER);

    // This synchronizes with process(), it is important to acquire the processLock before the
    // graphLock to avoid a deadlock given that this is the order process() acquires the locks
    // in.
    Locker locker { m_processLock };

    // The context must be locked since changing the buffer can re-configure the number of channels that are output.
    Locker contextLocker { context().graphLock() };

    if (buffer && m_wasBufferSet)
        return Exception { ExceptionCode::InvalidStateError, "The buffer was already set"_s };

    if (buffer) {
        m_wasBufferSet = true;

        // Do any necesssary re-configuration to the buffer's number of channels.
        unsigned numberOfChannels = buffer->numberOfChannels();
        ASSERT(numberOfChannels <= AudioContext::maxNumberOfChannels);

        m_sourceChannels = FixedVector<std::span<const float>>(numberOfChannels);
        m_destinationChannels = FixedVector<std::span<float>>(numberOfChannels);

        for (unsigned i = 0; i < numberOfChannels; ++i) {
            RefPtr channelData = buffer->channelData(i);
            m_sourceChannels[i] = channelData->typedSpan();
            channelData->setDetachable(false);
        }
    } else {
        m_sourceChannels = { };
        m_destinationChannels = { };
    }

    m_virtualReadIndex = 0;
    m_buffer = WTF::move(buffer);

    updateOutputChannelCount();

    // In case the buffer gets set after playback has started, we need to clamp the grain parameters now.
    if (m_isGrain)
        adjustGrainParameters();

    // Acquire only after start(). Until then the page can still edit the buffer.
    if (m_playbackState != UNSCHEDULED_STATE)
        acquireBufferContent();

    return { };
}

// https://webaudio.github.io/web-audio-api/#AudioNode-actively-processing
// https://webaudio.github.io/web-audio-api/#AudioBufferSourceNode
void AudioBufferSourceNode::updateOutputChannelCount()
{
    ASSERT(isMainThread());
    RELEASE_ASSERT(m_processLock.isHeld());
    RELEASE_ASSERT(protect(context())->isGraphOwner());

    unsigned numberOfChannels = 1;
    if (m_buffer && isPlayingOrScheduled())
        numberOfChannels = m_buffer->numberOfChannels();

    ASSERT(numberOfChannels <= AudioContext::maxNumberOfChannels);
    if (numberOfChannels == output(0)->numberOfChannels())
        return;

    protect(output(0))->setNumberOfChannels(numberOfChannels);
}

unsigned AudioBufferSourceNode::numberOfChannels()
{
    return output(0)->numberOfChannels();
}

ExceptionOr<void> AudioBufferSourceNode::startLater(double when, double grainOffset, std::optional<double> grainDuration)
{
    return startPlaying(when, grainOffset, grainDuration);
}

void AudioBufferSourceNode::setLoopForBindings(bool looping)
{
    ASSERT(isMainThread());
    Locker locker { m_processLock };
    m_isLooping = looping;
}

void AudioBufferSourceNode::setLoopStartForBindings(double loopStart)
{
    ASSERT(isMainThread());
    Locker locker { m_processLock };
    m_loopStart = loopStart;
}

void AudioBufferSourceNode::setLoopEndForBindings(double loopEnd)
{
    ASSERT(isMainThread());
    Locker locker { m_processLock };
    m_loopEnd = loopEnd;
}

ExceptionOr<void> AudioBufferSourceNode::startPlaying(double when, double grainOffset, std::optional<double> grainDuration)
{
    ASSERT(isMainThread());
    ALWAYS_LOG(LOGIDENTIFIER, "when = ", when, ", offset = ", grainOffset, ", duration = ", grainDuration.value_or(0));

    if (m_playbackState != UNSCHEDULED_STATE)
        return Exception { ExceptionCode::InvalidStateError, "Cannot call start more than once."_s };

    if (!std::isfinite(when) || (when < 0))
        return Exception { ExceptionCode::RangeError, "when value should be positive"_s };

    if (!std::isfinite(grainOffset) || (grainOffset < 0))
        return Exception { ExceptionCode::RangeError, "offset value should be positive"_s };

    if (grainDuration && (!std::isfinite(*grainDuration) || (*grainDuration < 0)))
        return Exception { ExceptionCode::RangeError, "duration value should be positive"_s };

    Ref context = this->context();
    context->sourceNodeWillBeginPlayback(*this);

    // This synchronizes with process(), it is important to acquire the processLock before the
    // graphLock to avoid a deadlock given that this is the order process() acquires the locks in.
    Locker locker { m_processLock };

    // Changing the number of output channels below re-configures the graph.
    Locker contextLocker { context->graphLock() };

    m_isGrain = true;
    m_grainOffset = grainOffset;
    m_grainDuration = grainDuration.value_or(0);
    m_wasGrainDurationGiven = !!grainDuration;
    m_sourceFramesElapsed = 0;

    // If 0 is passed in for |when| or if the value is less than currentTime, then the sound will start playing immediately.
    // https://webaudio.github.io/web-audio-api/#dom-audiobuffersourcenode-start-when-offset-duration-when
    m_startTime = std::max(when, context->currentTime());

    adjustGrainParameters();

    acquireBufferContent();
    m_playbackState = SCHEDULED_STATE;

    // The node is now playing, so the output takes the buffer's channel count.
    updateOutputChannelCount();

    return { };
}

void AudioBufferSourceNode::adjustGrainParameters()
{
    ASSERT(m_processLock.isHeld());

    RefPtr buffer = m_buffer;
    if (!buffer)
        return;

    // Do sanity checking of grain parameters versus buffer size.
    double bufferDuration = buffer->duration();

    m_grainOffset = std::min(bufferDuration, m_grainOffset);

    if (!m_wasGrainDurationGiven)
        m_grainDuration = bufferDuration - m_grainOffset;
    else
        m_grainDuration = std::max(0.0, m_grainDuration);

    // The playhead starts at offset, whatever the sign of the playback rate.
    // https://webaudio.github.io/web-audio-api/#playback-AudioBufferSourceNode
    // A whole-frame offset stays whole so that playback at |rate| == 1 is a straight copy of the
    // PCM data rather than a quality-degrading interpolation at a sub-sample position.
    m_virtualReadIndex = timeToFractionalSampleFrame(m_grainOffset, buffer->sampleRate());
}

double AudioBufferSourceNode::totalPitchRate()
{
    // Incorporate buffer's sample-rate versus AudioContext's sample-rate.
    // Normally it's not an issue because buffers are loaded at the AudioContext's sample-rate, but we can handle it in any case.
    double sampleRateFactor = 1.0;
    if (m_buffer)
        sampleRateFactor = m_buffer->sampleRate() / static_cast<double>(sampleRate());
    
    double basePitchRate = playbackRate().finalValue();
    double detune = pow(2, m_detune->finalValue() / 1200);

    double totalRate = sampleRateFactor * basePitchRate * detune;

    totalRate = std::clamp(totalRate, -MaxRate, MaxRate);
    
    bool isTotalRateValid = std::isfinite(totalRate);
    ASSERT(isTotalRateValid);
    if (!isTotalRateValid)
        totalRate = 1.0;

    return totalRate;
}

bool AudioBufferSourceNode::propagatesSilence() const
{
    ASSERT(context().isAudioThread());
    // A playing source with a null buffer must still be processed so it can finish.
    return !isPlayingOrScheduled() || hasFinished();
}

float AudioBufferSourceNode::noiseInjectionMultiplier() const
{
    Locker locker { m_processLock };

    RefPtr buffer = m_buffer;
    if (!buffer)
        return 0;

    auto multiplier = buffer->noiseInjectionMultiplier();
    if (m_isLooping && m_loopStart < m_loopEnd) {
        static constexpr auto noiseMultiplierPerLoop = 0.005;
        auto loopCount = buffer->duration() / (m_loopEnd - m_loopStart);
        multiplier *= std::max(1.0, noiseMultiplierPerLoop * loopCount);
    }
    return multiplier;
}

} // namespace WebCore

#endif // ENABLE(WEB_AUDIO)
