/*
 * Copyright (C) 2016-2025 Apple Inc. All rights reserved.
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


#import "config.h"
#import "MockAudioCaptureUnit.h"

#if ENABLE(MEDIA_STREAM)
#import "AudioSampleBufferList.h"
#import "AudioSession.h"
#import "BaseAudioCaptureUnit.h"
#import "CAAudioStreamDescription.h"
#import "CoreAudioCaptureSource.h"
#import "MediaConstraints.h"
#import "MediaSampleAVFObjC.h"
#import "MockRealtimeMediaSourceCenter.h"
#import "NotImplemented.h"
#import "RealtimeMediaSourceSettings.h"
#import "WebAudioBufferList.h"
#import "WebAudioSourceProviderCocoa.h"
#import <AVFoundation/AVAudioBuffer.h>
#import <AudioToolbox/AudioConverter.h>
#import <CoreAudio/CoreAudioTypes.h>
#import <numbers>
#import <pal/cf/CoreAudioExtras.h>
#import <wtf/IndexedRange.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RunLoop.h>
#import <wtf/StdLibExtras.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/Vector.h>
#import <wtf/WorkQueue.h>
#import <wtf/ZippedRange.h>

#import <pal/cf/AudioToolboxSoftLink.h>
#import <pal/cf/CoreMediaSoftLink.h>

namespace WebCore {

NODELETE static inline size_t alignTo16Bytes(size_t size)
{
    return (size + 15) & ~15;
}

static constexpr double Tau = 2 * std::numbers::pi;
static constexpr double BipBopDuration = 0.07;
static constexpr double BipBopVolume = 0.5;
static constexpr double BipFrequency = 1500;
static constexpr double BopFrequency = 500;
static constexpr double HumFrequency = 150;
static constexpr double HumVolume = 0.1;
static constexpr double NoiseFrequency = 3000;
static constexpr double NoiseVolume = 0.05;

template <typename AudioSampleType>
static void addHum(float amplitude, float frequency, float sampleRate, uint64_t start, std::span<AudioSampleType> p)
{
    float humPeriod = sampleRate / frequency;
    for (auto [i, pValue] : indexedRange(p)) {
        AudioSampleType a = amplitude * sin((start + i) * Tau / humPeriod);
        pValue += a;
    }
}

CaptureSourceOrError MockRealtimeAudioSource::create(String&& deviceID, AtomString&& name, MediaDeviceHashSalts&& hashSalts, const MediaConstraints* constraints, std::optional<PageIdentifier> pageIdentifier)
{
    auto device = MockRealtimeMediaSourceCenter::mockDeviceWithPersistentID(deviceID);
    ASSERT(device);
    if (!device)
        return CaptureSourceOrError({ "No mock microphone device"_s , MediaAccessDenialReason::PermissionDenied });

    return CoreAudioCaptureSource::createForTesting(WTF::move(deviceID), std::get<MockMicrophoneProperties>(device->properties).deviceID, WTF::move(name), WTF::move(hashSalts), constraints, pageIdentifier, std::get<MockMicrophoneProperties>(device->properties).echoCancellation);
}

class MockAudioCaptureInternalUnitState : public ThreadSafeRefCounted<MockAudioCaptureInternalUnitState> {
public:
    NODELETE static Ref<MockAudioCaptureInternalUnitState> create() { return adoptRef(*new MockAudioCaptureInternalUnitState()); }

    NODELETE bool isProducingData() const { return m_isProducingData; }
    NODELETE void setIsProducingData(bool value) { m_isProducingData = value; }
    uint64_t deactivationRequestCountAtStart() const { return m_deactivationRequestCountAtStart; }
    void setDeactivationRequestCountAtStart(uint64_t count) { m_deactivationRequestCountAtStart = count; }

private:
    bool m_isProducingData { false };
    uint64_t m_deactivationRequestCountAtStart { 0 };
};

#if PLATFORM(IOS_FAMILY)
static Vector<Ref<MockAudioCaptureInternalUnitState>>& internalUnitStates()
{
    static NeverDestroyed<Vector<Ref<MockAudioCaptureInternalUnitState>>> states;
    return states;
}

class MockAudioSessionDeactivationObserver final : public AudioSessionInterruptionObserver, public RefCounted<MockAudioSessionDeactivationObserver> {
public:
    static void ensureRegistered()
    {
        static NeverDestroyed<Ref<MockAudioSessionDeactivationObserver>> observer = [] {
            Ref observer = adoptRef(*new MockAudioSessionDeactivationObserver);
            AudioSession::addInterruptionObserver(observer);
            return observer;
        }();
    }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    void beginAudioSessionInterruption() final { }
    void endAudioSessionInterruption(AudioSession::MayResume) final { }

    // Like iOS, stop the I/O of units that were started before the audio session deactivation was requested.
    void audioSessionActiveStateChanged() final
    {
        if (AudioSession::singleton().isActive())
            return;
        auto deactivationRequestCount = AudioSession::singleton().deactivationRequestCountForTesting();
        for (Ref state : internalUnitStates()) {
            if (state->deactivationRequestCountAtStart() < deactivationRequestCount)
                state->setIsProducingData(false);
        }
    }
};
#endif

class MockAudioCaptureInternalUnit :  public CoreAudioCaptureUnit::InternalUnit {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(MockAudioCaptureInternalUnit);
public:
    explicit MockAudioCaptureInternalUnit(bool enableEchoCancellation);
    ~MockAudioCaptureInternalUnit();

private:
    OSStatus initialize() final;
    OSStatus uninitialize() final;
    OSStatus start() final;
    OSStatus stop() final;
    OSStatus set(AudioUnitPropertyID, AudioUnitScope, AudioUnitElement, const void*, UInt32) final;
    OSStatus get(AudioUnitPropertyID, AudioUnitScope, AudioUnitElement, void*, UInt32*) final;
    OSStatus render(AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32, AudioBufferList*) final;
    OSStatus defaultInputDevice(uint32_t*) final;
    OSStatus defaultOutputDevice(uint32_t*) final;
    void delaySamples(Seconds) final;
    Seconds verifyCaptureInterval(bool) const final { return 1_s; }
    bool setVoiceActivityDetection(bool) final;
    bool canRenderAudio() const final { return false; }

    NODELETE int sampleRate() const { return m_streamFormat.mSampleRate; }
    void tick();

    void generateSampleBuffers(MonotonicTime);
    void emitSampleBuffers(uint32_t frameCount);
    void reconfigure();

    void voiceDetected();

    NODELETE static Seconds renderInterval() { return 20_ms; }

    std::unique_ptr<WebAudioBufferList> m_audioBufferList;

    size_t m_maximiumFrameCount;
    uint64_t m_samplesEmitted { 0 };
    uint64_t m_samplesRendered { 0 };

    RetainPtr<CMFormatDescriptionRef> m_formatDescription;
    AudioStreamBasicDescription m_outputStreamFormat;
    AudioStreamBasicDescription m_streamFormat;

    Vector<float> m_bipBopBuffer;
    bool m_hasAudioUnit { false };
    const Ref<MockAudioCaptureInternalUnitState> m_internalState;
    bool m_enableEchoCancellation { true };
    bool m_isOutputMuted { false };
    bool m_voiceActivityDetectionEnabled { false };
    RunLoop::Timer m_timer;
    RunLoop::Timer m_voiceDetectionTimer;
    MonotonicTime m_lastRenderTime { MonotonicTime::nan() };
    MonotonicTime m_delayUntil;

    const Ref<WorkQueue> m_workQueue;
    unsigned m_channelCount { 2 };

    AURenderCallbackStruct m_microphoneCallback;
    AURenderCallbackStruct m_speakerCallback;
};

static void mockAudioUnit(CoreAudioCaptureUnit& unit)
{
    unit.setSampleRateRange({ 44100, 96000 });
    unit.setInternalUnitCreationCallback([](bool enableEchoCancellation) {
        UniqueRef<CoreAudioCaptureUnit::InternalUnit> result = makeUniqueRef<MockAudioCaptureInternalUnit>(enableEchoCancellation);
        return result;
    });
    unit.setInternalUnitGetSampleRateCallback([] { return 44100; });
}

static void unmockAudioUnit(CoreAudioCaptureUnit& unit)
{
    unit.setSampleRateRange({ 8000, 96000 });
    unit.setInternalUnitCreationCallback({ });
    unit.setInternalUnitGetSampleRateCallback({ });
    unit.setSampleRateRange({ 44100, 96000 });
}

static bool s_shouldIncreaseBufferSize;
void MockAudioCaptureUnit::enable()
{
    s_shouldIncreaseBufferSize = false;
    CoreAudioCaptureUnit::forEach([](auto& unit) {
        mockAudioUnit(unit);
    });
    CoreAudioCaptureUnit::forNewUnit([](auto& unit) {
        mockAudioUnit(unit);
    });
}

void MockAudioCaptureUnit::disable()
{
    CoreAudioCaptureUnit::forEach([](auto& unit) {
        unmockAudioUnit(unit);
    });
    CoreAudioCaptureUnit::forNewUnit({ });
}


void MockAudioCaptureUnit::increaseBufferSize()
{
    s_shouldIncreaseBufferSize = true;
}

NODELETE static AudioStreamBasicDescription createAudioFormat(Float64 sampleRate, UInt32 channelCount)
{
    AudioStreamBasicDescription format;
    const int bytesPerFloat = sizeof(Float32);
    const int bitsPerByte = 8;
    const bool isFloat = true;
    const bool isBigEndian = false;
    const bool isNonInterleaved = true;
    FillOutASBDForLPCM(format, sampleRate, channelCount, bitsPerByte * bytesPerFloat, bitsPerByte * bytesPerFloat, isFloat, isBigEndian, isNonInterleaved);
    return format;
}

MockAudioCaptureInternalUnit::MockAudioCaptureInternalUnit(bool enableEchoCancellation)
    : m_internalState(MockAudioCaptureInternalUnitState::create())
    , m_enableEchoCancellation(enableEchoCancellation)
    , m_timer(RunLoop::currentSingleton(), "MockAudioCaptureInternalUnit::Timer"_s, [this] { this->start(); })
    , m_voiceDetectionTimer(RunLoop::currentSingleton(), "MockAudioCaptureInternalUnit::VoiceDetectionTimer"_s, [this] { this->voiceDetected(); })
    , m_workQueue(WorkQueue::create("MockAudioCaptureInternalUnit Capture Queue"_s, WorkQueue::QOS::UserInteractive))
{
    m_streamFormat = m_outputStreamFormat = createAudioFormat(44100, 2);
#if PLATFORM(IOS_FAMILY)
    MockAudioSessionDeactivationObserver::ensureRegistered();
    internalUnitStates().append(m_internalState);
#endif
}

MockAudioCaptureInternalUnit::~MockAudioCaptureInternalUnit()
{
    ASSERT(!m_internalState->isProducingData());
#if PLATFORM(IOS_FAMILY)
    internalUnitStates().removeFirstMatching([&](auto& state) {
        return state.ptr() == m_internalState.ptr();
    });
#endif
}

OSStatus MockAudioCaptureInternalUnit::initialize()
{
    ASSERT(m_outputStreamFormat.mSampleRate == m_streamFormat.mSampleRate);
    if (m_outputStreamFormat.mSampleRate != m_streamFormat.mSampleRate)
        return -1;

    return 0;
}

OSStatus MockAudioCaptureInternalUnit::start()
{
    if (!m_hasAudioUnit)
        m_hasAudioUnit = true;

    m_lastRenderTime = MonotonicTime::now();

    m_internalState->setDeactivationRequestCountAtStart(AudioSession::singleton().deactivationRequestCountForTesting());
    m_internalState->setIsProducingData(true);
    m_workQueue->dispatch([this, renderTime = m_lastRenderTime] {
        generateSampleBuffers(renderTime);
    });
    return 0;
}

OSStatus MockAudioCaptureInternalUnit::stop()
{
    m_internalState->setIsProducingData(false);
    if (m_hasAudioUnit)
        m_lastRenderTime = MonotonicTime::nan();

    m_workQueue->dispatchSync([] { });

    return 0;
}

OSStatus MockAudioCaptureInternalUnit::uninitialize()
{
    ASSERT(!m_internalState->isProducingData());
    return 0;
}

void MockAudioCaptureInternalUnit::delaySamples(Seconds delta)
{
    stop();
    m_timer.startOneShot(delta);
}

bool MockAudioCaptureInternalUnit::setVoiceActivityDetection(bool shouldEnable)
{
    m_voiceActivityDetectionEnabled = shouldEnable;
    if (!m_voiceActivityDetectionEnabled || !m_isOutputMuted)
        m_voiceDetectionTimer.stop();
    else
        m_voiceDetectionTimer.startRepeating(100_ms);

    return true;
}

void MockAudioCaptureInternalUnit::voiceDetected()
{
    if (!m_internalState->isProducingData())
        return;
    CoreAudioCaptureUnit::defaultSingleton().voiceActivityDetected();
    CoreAudioCaptureUnit::defaultSingleton().disableVoiceActivityThrottleTimerForTesting();
}

void MockAudioCaptureInternalUnit::reconfigure()
{
    assertIsCurrent(m_workQueue.get());

    auto rate = sampleRate();
    ASSERT(rate);

    m_maximiumFrameCount = roundUpToPowerOfTwo<size_t>(renderInterval().seconds() * rate * 2);
    ASSERT(m_maximiumFrameCount);

    m_audioBufferList = makeUnique<WebAudioBufferList>(m_streamFormat, m_maximiumFrameCount);

    // This is an out-parameter which is immediately adopted below.
    SUPPRESS_UNRETAINED_LOCAL CMFormatDescriptionRef formatDescription;
    PAL::CMAudioFormatDescriptionCreate(NULL, &m_streamFormat, 0, NULL, 0, NULL, NULL, &formatDescription);
    m_formatDescription = adoptCF(formatDescription);

    size_t sampleCount = 2 * rate;
    m_bipBopBuffer.fill(0, sampleCount);

    size_t bipBopSampleCount = ceil(BipBopDuration * rate);
    size_t bipStart = 0;
    size_t bopStart = rate;

    addHum(BipBopVolume, BipFrequency, rate, 0, m_bipBopBuffer.mutableSpan().subspan(bipStart, bipBopSampleCount));
    addHum(BipBopVolume, BopFrequency, rate, 0, m_bipBopBuffer.mutableSpan().subspan(bopStart, bipBopSampleCount));
    if (!m_enableEchoCancellation)
        addHum(NoiseVolume, NoiseFrequency, rate, 0, m_bipBopBuffer.mutableSpan().first(sampleCount));
}

void MockAudioCaptureInternalUnit::emitSampleBuffers(uint32_t frameCount)
{
    assertIsCurrent(m_workQueue.get());
    ASSERT(m_formatDescription);

    CMTime startTime = PAL::CMTimeMake(m_samplesEmitted, sampleRate());
    auto sampleTime = PAL::CMTimeGetSeconds(startTime);
    m_samplesEmitted += frameCount;

    auto* bufferList = m_audioBufferList->list();
    AudioUnitRenderActionFlags ioActionFlags = 0;

    AudioTimeStamp timeStamp;
    zeroBytes(timeStamp);
    timeStamp.mSampleTime = sampleTime;
    timeStamp.mHostTime = static_cast<UInt64>(sampleTime);

    auto exposedFrameCount = s_shouldIncreaseBufferSize ? 10 * frameCount : frameCount;
    if (m_microphoneCallback.inputProc)
        m_microphoneCallback.inputProc(m_microphoneCallback.inputProcRefCon, &ioActionFlags, &timeStamp, 1, exposedFrameCount, nullptr);

    ioActionFlags = 0;
    if (m_speakerCallback.inputProc)
        m_speakerCallback.inputProc(m_speakerCallback.inputProcRefCon, &ioActionFlags, &timeStamp, 1, frameCount, bufferList);
}

void MockAudioCaptureInternalUnit::generateSampleBuffers(MonotonicTime renderTime)
{
    auto delta = renderInterval();
    auto currentTime = MonotonicTime::now();
    auto nextRenderTime = renderTime + delta;
    Seconds nextRenderDelay = nextRenderTime.secondsSinceEpoch() - currentTime.secondsSinceEpoch();
    if (nextRenderDelay.seconds() < 0) {
        nextRenderTime = currentTime;
        nextRenderDelay = 0_s;
    }

    m_workQueue->dispatchAfter(nextRenderDelay, [this, nextRenderTime, state = m_internalState] {
        if (state->isProducingData())
            generateSampleBuffers(nextRenderTime);
    });

    if (!m_audioBufferList || !m_bipBopBuffer.size())
        reconfigure();

    uint32_t totalFrameCount = alignTo16Bytes(delta.seconds() * sampleRate());
    uint32_t frameCount = std::min(totalFrameCount, static_cast<uint32_t>(AudioSession::singleton().bufferSize()));

    while (frameCount) {
        uint32_t bipBopStart = m_samplesRendered % m_bipBopBuffer.size();
        uint32_t bipBopRemain = m_bipBopBuffer.size() - bipBopStart;
        uint32_t bipBopCount = std::min(frameCount, bipBopRemain);
        for (auto& audioBuffer : m_audioBufferList->buffers()) {
            audioBuffer.mDataByteSize = frameCount * m_streamFormat.mBytesPerFrame;
            auto audioBufferSpan = mutableSpan<float>(audioBuffer);
            memcpySpan(audioBufferSpan, m_bipBopBuffer.subspan(bipBopStart, bipBopCount));
            addHum(HumVolume, HumFrequency, sampleRate(), m_samplesRendered, mutableSpan<float>(audioBuffer).first(bipBopCount));
        }
        emitSampleBuffers(bipBopCount);
        m_samplesRendered += bipBopCount;
        totalFrameCount -= bipBopCount;
        frameCount = std::min(totalFrameCount, static_cast<uint32_t>(AudioSession::singleton().bufferSize()));
    }
}

OSStatus MockAudioCaptureInternalUnit::render(AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 frameCount, AudioBufferList* buffer)
{
    auto destinationBuffers = span(*buffer);
    if (s_shouldIncreaseBufferSize) {
        auto copySize = frameCount * m_streamFormat.mBytesPerPacket;
        if (buffer->mNumberBuffers && copySize <= destinationBuffers[0].mDataByteSize)
            s_shouldIncreaseBufferSize = false;
        // We still return an error in case s_shouldIncreaseBufferSize is false since we do not have enough data to write.
        return kAudio_ParamError;
    }

    auto sourceBuffers = span(*m_audioBufferList->list());
    if (destinationBuffers.size() > sourceBuffers.size())
        return kAudio_ParamError;

    sourceBuffers = sourceBuffers.first(destinationBuffers.size());
    auto copySize = frameCount * m_streamFormat.mBytesPerPacket;
    for (auto [sourceBuffer, destinationBuffer] : zippedRange(sourceBuffers, destinationBuffers)) {
        ASSERT(copySize <= sourceBuffer.mDataByteSize);
        if (copySize > destinationBuffer.mDataByteSize)
            return kAudio_ParamError;
        memcpySpan(mutableSpan<uint8_t>(destinationBuffer), span<uint8_t>(sourceBuffer).first(copySize));
    }

    return 0;
}

OSStatus MockAudioCaptureInternalUnit::set(AudioUnitPropertyID property, AudioUnitScope scope, AudioUnitElement bus, const void* value, UInt32)
{
    if (property == kAudioUnitProperty_StreamFormat) {
        auto& typedValue = *static_cast<const AudioStreamBasicDescription*>(value);
        if (scope == kAudioUnitScope_Input)
            m_streamFormat = typedValue;
        else
            m_outputStreamFormat = typedValue;
        return 0;
    }
    if (property == kAudioOutputUnitProperty_SetInputCallback) {
        m_microphoneCallback = *static_cast<const AURenderCallbackStruct*>(value);
        return 0;
    }
    if (property == kAudioUnitProperty_SetRenderCallback) {
        m_speakerCallback = *static_cast<const AURenderCallbackStruct*>(value);
        return 0;
    }
    if (property == kAudioOutputUnitProperty_CurrentDevice) {
        uint32_t deviceID = *static_cast<const uint32_t*>(value);
        static const AudioUnitElement outputBus = 0;
        if (bus == outputBus) {
            ASSERT(!deviceID);
            return 0;
        }

        ASSERT(deviceID);
        auto device = MockRealtimeMediaSourceCenter::mockMicrophoneFromDeviceID(deviceID);
        if (!device)
            return -1;

        m_streamFormat.mSampleRate = m_outputStreamFormat.mSampleRate = std::get<MockMicrophoneProperties>(device->properties).defaultSampleRate;
        return 0;
    }
    if (property == kAUVoiceIOProperty_MuteOutput) {
        m_isOutputMuted = *static_cast<const bool*>(value);
        setVoiceActivityDetection(m_voiceActivityDetectionEnabled);
        return 0;
    }

    return 0;
}

OSStatus MockAudioCaptureInternalUnit::get(AudioUnitPropertyID property, AudioUnitScope scope, AudioUnitElement, void* value, UInt32* valueSize)
{
    if (property == kAudioUnitProperty_StreamFormat) {
        auto& typedValue = *static_cast<AudioStreamBasicDescription*>(value);
        if (scope == kAudioUnitScope_Input)
            typedValue = m_streamFormat;
        else
            typedValue = m_outputStreamFormat;
        *valueSize = sizeof(AudioStreamBasicDescription);
        return 0;
    }

    return 0;
}

OSStatus MockAudioCaptureInternalUnit::defaultInputDevice(uint32_t* device)
{
    *device = 1;
    return 0;
}

OSStatus MockAudioCaptureInternalUnit::defaultOutputDevice(uint32_t* device)
{
    *device = 0;
    return 0;
}

} // namespace WebCore

#endif // ENABLE(MEDIA_STREAM)
