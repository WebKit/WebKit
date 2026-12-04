/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "config.h"
#include "MediaSamplesDecoder.h"

#include "AV1Utilities.h"
#include "AudioDecoder.h"
#include "AudioSampleFormat.h"
#include "Logging.h"
#include "PlatformRawAudioData.h"
#include "SharedBuffer.h"
#include "SharedMemory.h"
#include "TrackInfo.h"
#include "VP9Utilities.h"
#include "VideoDecoder.h"
#include "VideoFrame.h"
#include <wtf/PointerComparison.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(COCOA)
#include "PlanarImageConverterCV.h"
#endif

#if PLATFORM(COCOA) && ENABLE(AV1)
#include "AV1UtilitiesCocoa.h"
#endif

#if PLATFORM(COCOA) && ENABLE(VP9)
#include "VP9UtilitiesCocoa.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MediaSamplesDecoder);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(MediaSamplesDecoder::InFlightFrame);

static constexpr uint32_t microsecondsTimeScale = 1000000;

static constexpr FourCC lpcmCodecName { "lpcm" };
static constexpr FourCC avc1CodecName { "avc1" };
static constexpr FourCC avc3CodecName { "avc3" };
static constexpr FourCC vpcCAtomType { "vpcC" };
static constexpr FourCC vp9CodecName { "vp09" };
#if ENABLE(VP9)
static constexpr FourCC vp8CodecName { "vp08" };
#endif
#if ENABLE(AV1)
static constexpr FourCC av1CodecName { "av01" };
static constexpr FourCC av1CAtomType { "av1C" };
#endif

static bool isProtected(const TrackInfo& info)
{
#if ENABLE(ENCRYPTED_MEDIA)
    return !!info.encryptionDataCollection();
#else
    UNUSED_PARAM(info);
    return false;
#endif
}

// FIXME: only in-process software decoding is supported.
// The GPU process, hardware decoding and non-Cocoa platforms are not supported yet.
static bool canUseInProcessDecoder(const TrackInfo& info, MediaSamplesDecoder::Filters filters)
{
#if PLATFORM(COCOA)
    using Filter = MediaSamplesDecoder::Filter;
    return filters.containsAll({ Filter::InProcess, Filter::SoftwareAllowed }) && !isProtected(info);
#else
    UNUSED_PARAM(info);
    UNUSED_PARAM(filters);
    return false;
#endif
}

static bool canDecodeAudio(const AudioInfo& info, MediaSamplesDecoder::Filters filters)
{
    return canUseInProcessDecoder(info, filters) && AudioDecoder::canDecode(info);
}

static RefPtr<SharedBuffer> extensionAtom(const VideoInfo& info, FourCC atomType)
{
    for (auto& [type, data] : info.extensionAtoms()) {
        if (type == atomType)
            return RefPtr<SharedBuffer> { data.ptr() };
    }
    return nullptr;
}

#if ENABLE(VP9)
static std::optional<uint8_t> vp9Profile(const VideoInfo& info)
{
    if (RefPtr atom = extensionAtom(info, vpcCAtomType)) {
        if (auto record = createVPCodecConfigurationRecordFromVPCC(atom->span()))
            return record->profile;
    }
    if (auto record = parseVPCodecParametersIgnoringColorFields(info.codecString()))
        return record->profile;
    return { };
}
#endif

#if ENABLE(AV1)
// The software AV1 decoder only outputs 8-bit 4:2:0, which is the Main profile without monochrome.
static bool isSoftwareDecodableAV1(const VideoInfo& info)
{
    auto record = [&] -> std::optional<AV1CodecConfigurationRecord> {
        if (RefPtr atom = extensionAtom(info, av1CAtomType)) {
            if (auto record = parseAV1DecoderConfigurationRecord(atom->span()))
                return record;
        }
        return parseAV1CodecParameters(info.codecString());
    }();
    return record && record->profile == AV1ConfigurationProfile::Main && !record->monochrome;
}
#endif

// FIXME: ask the GPU process which codecs it decodes in hardware instead of using a static list.
bool MediaSamplesDecoder::isHardwareDecodable(const TrackInfo& info)
{
    if (!info.isVideo())
        return false;
    auto codecName = info.codecName();
    if (codecName == avc1CodecName || codecName == avc3CodecName)
        return true;
#if PLATFORM(COCOA) && ENABLE(VP9)
    if (codecName == vp9CodecName)
        return vp9HardwareDecoderAvailable();
#endif
#if PLATFORM(COCOA) && ENABLE(AV1)
    if (codecName == av1CodecName)
        return av1HardwareDecoderAvailable();
#endif
    return false;
}

struct VideoDecoderConfiguration {
    String codec;
    VideoDecoder::Config config;
};

#if ENABLE(VP9) || ENABLE(AV1)
static VideoDecoderConfiguration videoDecoderConfiguration(const VideoInfo& info, String&& codec, FourCC atomType)
{
    RefPtr atom = extensionAtom(info, atomType);
    return { WTF::move(codec), {
        .description = atom ? Vector<uint8_t>(atom->span()) : Vector<uint8_t> { },
        .colorSpace = info.colorSpace()
    } };
}
#endif

static std::optional<VideoDecoderConfiguration> videoDecoderConfiguration(const VideoInfo& info)
{
    auto codecName = info.codecName();

#if ENABLE(VP9)
    if (codecName == vp8CodecName)
        return videoDecoderConfiguration(info, "vp8"_s, vpcCAtomType);
    // FIXME: Use the track's actual VP9 codec string once VideoDecoder::create supports profiles other than 0.
    if (codecName == vp9CodecName && vp9Profile(info))
        return videoDecoderConfiguration(info, "vp09.00"_s, vpcCAtomType);
#endif
#if ENABLE(AV1)
    if (codecName == av1CodecName && isSoftwareDecodableAV1(info))
        return videoDecoderConfiguration(info, "av01."_s, av1CAtomType);
#endif

    UNUSED_VARIABLE(codecName);
    return { };
}

static std::optional<VideoDecoderConfiguration> decoderConfiguration(const VideoInfo& info, MediaSamplesDecoder::Filters filters)
{
    if (!canUseInProcessDecoder(info, filters))
        return { };

    // VP8 is 8-bit only, and the AV1 decoder only outputs 8-bit frames.
    if (info.isDecoded() || info.size().isEmpty() || (info.bitDepth() != 8 && info.codecName() != vp9CodecName))
        return { };

    auto configuration = videoDecoderConfiguration(info);
    if (!configuration || !VideoDecoder::isVPXSupported())
        return { };
    if (!filters.contains(MediaSamplesDecoder::Filter::ForceSoftware) && MediaSamplesDecoder::isHardwareDecodable(info))
        return { };
    return configuration;
}

static Ref<AudioInfo> outputAudioInfo(const AudioInfo& inputInfo, MediaChannelLayout channelLayout)
{
    return AudioInfo::create({
        {
            .codecName = lpcmCodecName,
            .trackID = inputInfo.trackID()
        }, {
            .rate = inputInfo.rate(),
            .channels = inputInfo.channels(),
            .framesPerPacket = 1,
            .bitDepth = 32,
            .sampleFormat = AudioSampleFormat::F32,
            .channelLayout = channelLayout
        }
    });
}

static Ref<VideoInfo> outputVideoInfo(const VideoInfo& inputInfo, FloatSize size, VideoPixelFormat format)
{
    auto layout = planarYUVFormatLayout(format);
    return VideoInfo::create({
        {
            .trackID = inputInfo.trackID()
        }, {
            .size = size,
            .displaySize = inputInfo.displaySize(),
            .bitDepth = layout ? layout->format.bitDepth : PlanarImageConverter::eightBit.bitDepth,
            .colorSpace = inputInfo.colorSpace(),
            .pixelFormat = format
        }
    });
}

static std::optional<VideoPixelFormat> outputFormat(const VideoFrame& frame, bool hasAlpha)
{
#if PLATFORM(COCOA)
    auto description = PlanarImageConverter::pixelFormatDescription(frame.pixelFormat());
    if (!description || description->alpha)
        return { };
    return planarYUVVideoPixelFormat(description->subsampling, description->color.bitDepth, hasAlpha);
#else
    UNUSED_PARAM(frame);
    UNUSED_PARAM(hasAlpha);
    return { };
#endif
}

static std::optional<uint64_t> durationInMicroseconds(const MediaSamplesBlock::MediaSampleItem& item)
{
    if (item.duration.isValid() && item.duration > MediaTime::zeroTime())
        return static_cast<uint64_t>(item.duration.toMicroseconds());
    return std::nullopt;
}

#if PLATFORM(COCOA) && ENABLE(VP9)
static bool isAlphaKeyframe(const VideoInfo& info, std::span<const uint8_t> alphaData)
{
    return vpxFrameIsKeyframe(info.codecName().value, alphaData);
}
#else
static bool isAlphaKeyframe(const VideoInfo&, std::span<const uint8_t>)
{
    return false;
}
#endif

MediaSamplesDecoder::MediaSamplesDecoder(Ref<const TrackInfo>&& inputInfo, Filters filters)
    : m_queue(WorkQueue::create("MediaSamplesDecoder queue"_s))
    , m_inputInfo(WTF::move(inputInfo))
    , m_filters(filters)
{
}

MediaSamplesDecoder::~MediaSamplesDecoder()
{
    if (RefPtr audioDecoder = std::exchange(m_audioDecoder, { }))
        audioDecoder->close();
    if (RefPtr videoDecoder = std::exchange(m_videoDecoder, { }))
        videoDecoder->close();
    if (RefPtr alphaDecoder = std::exchange(m_alphaDecoder, { }))
        alphaDecoder->close();
}

bool MediaSamplesDecoder::canDecode(const TrackInfo& info, Filters filters)
{
    if (RefPtr audioInfo = dynamicDowncast<AudioInfo>(info))
        return canDecodeAudio(*audioInfo, filters);
    if (RefPtr videoInfo = dynamicDowncast<VideoInfo>(info))
        return !!decoderConfiguration(*videoInfo, filters);
    return false;
}

Ref<MediaSamplesDecoder::CreatePromise> MediaSamplesDecoder::create(const TrackInfo& info, Filters filters)
{
    if (RefPtr audioInfo = dynamicDowncast<AudioInfo>(info))
        return createAudio(*audioInfo, filters);
    if (RefPtr videoInfo = dynamicDowncast<VideoInfo>(info))
        return createVideo(*videoInfo, filters);
    return CreatePromise::createAndReject(isProtected(info) ? PlatformMediaError::ProtectedContent : PlatformMediaError::NotSupportedError);
}

Ref<MediaSamplesDecoder::CreatePromise> MediaSamplesDecoder::createAudio(const AudioInfo& audioInfo, Filters filters)
{
    if (!canDecodeAudio(audioInfo, filters))
        return CreatePromise::createAndReject(isProtected(audioInfo) ? PlatformMediaError::ProtectedContent : PlatformMediaError::NotSupportedError);

    Ref decoder = adoptRef(*new MediaSamplesDecoder(Ref<const TrackInfo> { audioInfo }, filters));

    auto outputCallback = [weakDecoder = ThreadSafeWeakPtr { decoder.get() }](std::expected<AudioDecoder::DecodedData, String>&& result) {
        RefPtr protectedDecoder = weakDecoder;
        if (!protectedDecoder)
            return;
        protectedDecoder->m_queue->dispatch([protectedDecoder, result = WTF::move(result)] mutable {
            if (!result) {
                protectedDecoder->didFailDecoding();
                return;
            }
            protectedDecoder->didDecodeAudio(WTF::move(result->data));
        });
    };

    return AudioDecoder::create(audioInfo, WTF::move(outputCallback))->whenSettled(decoder->m_queue.get(), [decoder](auto&& result) -> Ref<CreatePromise> {
        if (!result)
            return CreatePromise::createAndReject(PlatformMediaError::DecoderCreationError);
        assertIsCurrent(decoder->m_queue.get());
        decoder->m_audioDecoder = WTF::move(*result);
        return CreatePromise::createAndResolve(decoder);
    });
}

Ref<MediaSamplesDecoder::CreatePromise> MediaSamplesDecoder::createVideo(const VideoInfo& videoInfo, Filters filters)
{
    auto configuration = decoderConfiguration(videoInfo, filters);
    if (!configuration)
        return CreatePromise::createAndReject(isProtected(videoInfo) ? PlatformMediaError::ProtectedContent : PlatformMediaError::NotSupportedError);

    Ref decoder = adoptRef(*new MediaSamplesDecoder(Ref<const TrackInfo> { videoInfo }, filters));

    auto outputCallback = [weakDecoder = ThreadSafeWeakPtr { decoder.get() }](std::expected<VideoDecoder::DecodedFrame, String>&& result) {
        RefPtr protectedDecoder = weakDecoder;
        if (!protectedDecoder)
            return;
        protectedDecoder->m_queue->dispatch([protectedDecoder, result = WTF::move(result)] mutable {
            if (!result) {
                protectedDecoder->didFailDecoding();
                return;
            }
            protectedDecoder->didDecodeVideo(WTF::move(result->frame), result->timestamp);
        });
    };

    auto alphaOutputCallback = [weakDecoder = ThreadSafeWeakPtr { decoder.get() }](std::expected<VideoDecoder::DecodedFrame, String>&& result) {
        RefPtr protectedDecoder = weakDecoder;
        if (!protectedDecoder || !result)
            return;
        protectedDecoder->m_queue->dispatch([protectedDecoder, frame = WTF::move(result->frame), timestamp = result->timestamp] mutable {
            protectedDecoder->didDecodeAlpha(WTF::move(frame), timestamp);
        });
    };

    auto createDecoder = [](const VideoDecoderConfiguration& configuration, VideoDecoder::OutputCallback&& callback) {
        VideoDecoder::CreatePromise::Producer producer;
        Ref promise = producer.promise();
        VideoDecoder::createLocalDecoder(configuration.codec, configuration.config, [producer = WTF::move(producer)](VideoDecoder::CreateResult&& result) mutable {
            producer.settle(WTF::move(result));
        }, WTF::move(callback));
        return promise;
    };

    Vector<Ref<VideoDecoder::CreatePromise>> promises;
    promises.append(createDecoder(*configuration, WTF::move(outputCallback)));
    if (videoInfo.hasSeparateAlphaStream())
        promises.append(createDecoder(*configuration, WTF::move(alphaOutputCallback)));

    // Only the colour decoder is required; without an alpha decoder, the decoded frames are output opaque.
    return VideoDecoder::CreatePromise::allSettled(promises)->whenSettled(decoder->m_queue.get(), [decoder](auto&& settled) -> Ref<CreatePromise> {
        assertIsCurrent(decoder->m_queue.get());
        if (!settled || !settled->at(0))
            return CreatePromise::createAndReject(PlatformMediaError::DecoderCreationError);
        decoder->m_videoDecoder = settled->at(0)->ptr();
        if (settled->size() > 1 && settled->at(1))
            decoder->m_alphaDecoder = settled->at(1)->ptr();
        return CreatePromise::createAndResolve(decoder);
    });
}

bool MediaSamplesDecoder::canContinueWith(const TrackInfo& info) const
{
    if (RefPtr videoInfo = dynamicDowncast<VideoInfo>(info)) {
        RefPtr currentInfo = dynamicDowncast<VideoInfo>(m_inputInfo);
        if (!currentInfo)
            return false;

        return videoInfo->codecName() == currentInfo->codecName()
            && videoInfo->codecString() == currentInfo->codecString()
            && videoInfo->size() == currentInfo->size()
            && videoInfo->displaySize() == currentInfo->displaySize()
            && videoInfo->bitDepth() == currentInfo->bitDepth()
            && videoInfo->colorSpace() == currentInfo->colorSpace()
            && videoInfo->hasSeparateAlphaStream() == currentInfo->hasSeparateAlphaStream()
            && arePointingToEqualData(extensionAtom(*videoInfo, vpcCAtomType), extensionAtom(*currentInfo, vpcCAtomType));
    }

    RefPtr audioInfo = dynamicDowncast<AudioInfo>(info);
    RefPtr currentInfo = dynamicDowncast<AudioInfo>(m_inputInfo);
    if (!audioInfo || !currentInfo)
        return false;

    return audioInfo->codecName() == currentInfo->codecName()
        && audioInfo->codecString() == currentInfo->codecString()
        && audioInfo->rate() == currentInfo->rate()
        && audioInfo->channels() == currentInfo->channels()
        && audioInfo->bitDepth() == currentInfo->bitDepth()
        && arePointingToEqualData(audioInfo->cookieData(), currentInfo->cookieData());
}

Ref<MediaSamplesDecoder::DecodePromise> MediaSamplesDecoder::decode(MediaSamplesBlock&& block)
{
    return invokeAsync(m_queue.get(), [protectedThis = Ref { *this }, block = WTF::move(block)] mutable {
        return protectedThis->enqueueOperation<DecodePromise>([protectedThis, block = WTF::move(block)] mutable {
            return protectedThis->decodeOnQueue(WTF::move(block));
        });
    });
}

Ref<MediaSamplesDecoder::DecodePromise> MediaSamplesDecoder::drain()
{
    return invokeAsync(m_queue.get(), [protectedThis = Ref { *this }] {
        return protectedThis->enqueueOperation<DecodePromise>([protectedThis] {
            return protectedThis->drainOnQueue();
        });
    });
}

Ref<MediaPromise> MediaSamplesDecoder::flush()
{
    return invokeAsync(m_queue.get(), [protectedThis = Ref { *this }] {
        // The flush starts immediately and settles once the operations it cancels have.
        Ref promise = protectedThis->flushOnQueue();
        return protectedThis->enqueueOperation<MediaPromise>([promise = WTF::move(promise)] {
            return promise;
        });
    });
}

// Runs `operation` once all previously enqueued operations have settled, unless a flush has since cancelled it.
template<typename PromiseType>
Ref<PromiseType> MediaSamplesDecoder::enqueueOperation(Function<Ref<PromiseType>()>&& operation)
{
    assertIsCurrent(m_queue.get());

    GenericPromise::Producer completion;
    RefPtr previousOperation = std::exchange(m_lastOperation, completion.promise().ptr());
    Ref previous = previousOperation ? previousOperation.releaseNonNull() : GenericPromise::createAndResolve();
    return previous->whenSettled(m_queue.get(), [protectedThis = Ref { *this }, generation = m_generation, operation = WTF::move(operation), completion = WTF::move(completion)](auto&&) mutable -> Ref<PromiseType> {
        assertIsCurrent(protectedThis->m_queue.get());
        if (generation != protectedThis->m_generation) {
            completion.resolve();
            return PromiseType::createAndReject(PlatformMediaError::Cancelled);
        }
        return operation()->whenSettled(protectedThis->m_queue.get(), [completion = WTF::move(completion)](auto&& result) {
            completion.resolve();
            return PromiseType::createAndSettle(WTF::move(result));
        });
    });
}

Ref<MediaSamplesDecoder::DecodePromise> MediaSamplesDecoder::decodeOnQueue(MediaSamplesBlock&& block)
{
    assertIsCurrent(m_queue.get());

    if (m_error)
        return DecodePromise::createAndReject(*m_error);

    if ((!m_audioDecoder && !m_videoDecoder) || !block.info() || !canContinueWith(*protect(block.info())))
        return DecodePromise::createAndReject(PlatformMediaError::InvalidState);

    if (std::ranges::any_of(block, [](auto& item) { return !item.data; }))
        return DecodePromise::createAndReject(PlatformMediaError::InvalidState);

    if (block.isProtected())
        return DecodePromise::createAndReject(PlatformMediaError::ProtectedContent);

    if (block.discontinuity().value_or(false))
        m_discontinuity = true;

    // Items before the first sync item can't be decoded; a block without one produces no output.
    if (m_needsSyncSample && !block.isEmpty()) {
        auto sync = std::ranges::find_if(block, [](auto& item) {
            return item.isSync();
        });
        if (sync == block.end())
            return settleWithPendingOutput(true, m_generation);
        if (size_t skipped = sync - block.begin()) {
            auto samples = block.takeSamples();
            samples.removeAt(0, skipped);
            block.append(WTF::move(samples));
        }
        m_needsSyncSample = false;
    }

    if (RefPtr videoDecoder = m_videoDecoder) {
        RefPtr alphaDecoder = m_alphaDecoder;
        Ref inputInfo = downcast<VideoInfo>(m_inputInfo);
        int64_t firstSequence = m_nextSequence;
        Vector<Ref<VideoDecoder::DecodePromise>> promises(ReserveCapacityTag { }, block.size());
        for (auto& item : block) {
            int64_t sequence = m_nextSequence++;
            RefPtr alphaData = item.alphaData;
            MediaSamplesBlock::MediaSampleItem metadata {
                .presentationTime = item.presentationTime,
                .decodeTime = item.decodeTime,
                .duration = item.duration,
                .trimInterval = item.trimInterval,
                .hdrMetadata = item.hdrMetadata,
                .hdrMetadataType = item.hdrMetadataType,
                .flags = MediaSample::IsSync | (item.flags & MediaSample::IsNonDisplaying)
            };
            m_inFlight.add(sequence, makeUniqueRef<InFlightFrame>(WTF::move(metadata)));
            promises.append(videoDecoder->decode({ protect(item.data)->makeContiguous(), item.isSync(), sequence, durationInMicroseconds(item) }));

            if (!alphaDecoder || !alphaData)
                continue;
            // The alpha stream's keyframes need not align with the colour stream's; its frames are opaque until its first keyframe.
            Ref alpha = alphaData->makeContiguous();
            bool isKeyframe = isAlphaKeyframe(inputInfo, alpha->span());
            if (m_needsAlphaKeyframe && !isKeyframe)
                continue;
            m_needsAlphaKeyframe = false;
            // An alpha decoding error doesn't fail the block, its frames are output opaque.
            promises.append(alphaDecoder->decode({ WTF::move(alpha), isKeyframe, sequence, durationInMicroseconds(item) })->whenSettled(m_queue.get(), [](auto&&) {
                return VideoDecoder::DecodePromise::createAndResolve();
            }));
        }

        return VideoDecoder::DecodePromise::all(promises)->whenSettled(m_queue.get(), [protectedThis = Ref { *this }, generation = m_generation, firstSequence, endSequence = m_nextSequence](auto&& result) {
            assertIsCurrent(protectedThis->m_queue.get());
            protectedThis->emitDecodedVideo(firstSequence, endSequence);
            for (int64_t sequence = firstSequence; sequence < endSequence; ++sequence)
                protectedThis->m_inFlight.remove(sequence);
            return protectedThis->settleWithPendingOutput(!!result, generation);
        });
    }

    RefPtr audioDecoder = m_audioDecoder;
    Vector<Ref<AudioDecoder::DecodePromise>> promises(ReserveCapacityTag { }, block.size());
    for (auto& item : block) {
        auto [trimAtStart, trimAtEnd] = item.trimInterval;
        auto startTime = item.presentationTime - trimAtStart;
        auto fullDuration = item.duration + trimAtStart + trimAtEnd;
        std::optional<uint64_t> duration;
        if (fullDuration.isValid() && fullDuration > MediaTime::zeroTime())
            duration = static_cast<uint64_t>(fullDuration.toMicroseconds());
        if (trimAtStart > MediaTime::zeroTime())
            m_trimmedRanges.append({ startTime, item.presentationTime });
        if (trimAtEnd > MediaTime::zeroTime() && duration) {
            auto endTime = item.presentationTime + item.duration;
            m_trimmedRanges.append({ endTime, endTime + trimAtEnd });
        }
        promises.append(audioDecoder->decode({ protect(item.data)->makeContiguous(), item.isSync(), startTime.toMicroseconds(), duration }));
    }

    return AudioDecoder::DecodePromise::all(promises)->whenSettled(m_queue.get(), [protectedThis = Ref { *this }, generation = m_generation](auto&& result) {
        assertIsCurrent(protectedThis->m_queue.get());
        if (!result && protectedThis->m_filters.contains(Filter::IgnoreAudioDecodingErrors)) {
            RELEASE_LOG_ERROR(Media, "MediaSamplesDecoder ignoring audio decoding error: %s", makeUTF8CString(result.error()));
            return protectedThis->settleWithPendingOutput(true, generation);
        }
        return protectedThis->settleWithPendingOutput(!!result, generation);
    });
}

Ref<MediaSamplesDecoder::DecodePromise> MediaSamplesDecoder::drainOnQueue()
{
    assertIsCurrent(m_queue.get());

    if (m_error)
        return DecodePromise::createAndReject(*m_error);

    if (!m_audioDecoder && !m_videoDecoder)
        return DecodePromise::createAndReject(PlatformMediaError::InvalidState);

    m_needsSyncSample = true;
    return flushDecoders()->whenSettled(m_queue.get(), [protectedThis = Ref { *this }, generation = m_generation](auto&& result) {
        assertIsCurrent(protectedThis->m_queue.get());
        if (generation == protectedThis->m_generation)
            protectedThis->m_trimmedRanges.clear();
        return protectedThis->settleWithPendingOutput(!!result, generation);
    });
}

Ref<MediaPromise> MediaSamplesDecoder::flushOnQueue()
{
    assertIsCurrent(m_queue.get());

    ++m_generation;
    m_inFlight.clear();

    if (m_error)
        return MediaPromise::createAndReject(*m_error);

    m_needsSyncSample = true;

    if (!m_audioDecoder && !m_videoDecoder)
        return MediaPromise::createAndResolve();

    return flushDecoders()->whenSettled(m_queue.get(), [protectedThis = Ref { *this }](auto&& result) {
        return protectedThis->finishFlush(!!result);
    });
}

Ref<GenericPromise> MediaSamplesDecoder::flushDecoders()
{
    assertIsCurrent(m_queue.get());

    if (RefPtr audioDecoder = m_audioDecoder)
        return audioDecoder->flush();

    Ref videoFlush = protect(m_videoDecoder)->flush();
    RefPtr alphaDecoder = m_alphaDecoder;
    if (!alphaDecoder)
        return videoFlush;
    m_needsAlphaKeyframe = true;
    return alphaDecoder->flush()->whenSettled(m_queue.get(), [videoFlush = WTF::move(videoFlush)](auto&&) {
        return videoFlush;
    });
}

Ref<MediaPromise> MediaSamplesDecoder::finishFlush(bool succeeded)
{
    assertIsCurrent(m_queue.get());

    m_completedOutput.clear();
    m_pendingOutput.clear();
    m_trimmedRanges.clear();
    m_discontinuity = std::nullopt;
    if (!succeeded && !m_error)
        m_error = decodingError();
    if (m_error)
        return MediaPromise::createAndReject(*m_error);
    return MediaPromise::createAndResolve();
}

Ref<MediaSamplesDecoder::DecodePromise> MediaSamplesDecoder::settleWithPendingOutput(bool succeeded, uint32_t generation)
{
    assertIsCurrent(m_queue.get());

    if (generation != m_generation)
        return DecodePromise::createAndReject(PlatformMediaError::Cancelled);

    if (!succeeded && !m_error)
        m_error = decodingError();
    if (m_error)
        return DecodePromise::createAndReject(*m_error);

    auto blocks = std::exchange(m_completedOutput, { });
    if (!m_pendingOutput.isEmpty()) {
        ASSERT(m_audioOutputInfo);
        blocks.append({ m_audioOutputInfo, std::exchange(m_pendingOutput, { }) });
    }
    if (m_discontinuity && !blocks.isEmpty())
        blocks.first().setDiscontinuity(*std::exchange(m_discontinuity, std::nullopt));
    return DecodePromise::createAndResolve(WTF::move(blocks));
}

PlatformMediaError MediaSamplesDecoder::decodingError() const
{
    assertIsCurrent(m_queue.get());

    return m_videoDecoder ? PlatformMediaError::VideoDecodingError : PlatformMediaError::AudioDecodingError;
}

void MediaSamplesDecoder::didFailDecoding()
{
    assertIsCurrent(m_queue.get());

    if (!m_error)
        m_error = decodingError();
}

void MediaSamplesDecoder::didDecodeAudio(Ref<PlatformRawAudioData>&& data)
{
    assertIsCurrent(m_queue.get());

    size_t frames = data->numberOfFrames();
    size_t channels = data->numberOfChannels();
    uint32_t rate = data->sampleRate();
    if (!frames || !channels || !rate)
        return;

    // The output info changes only with the channel layout; the frames decoded until then keep the previous info.
    auto channelLayout = data->channelLayout();
    RefPtr outputInfo = m_audioOutputInfo;
    if (!outputInfo || outputInfo->channelLayout() != channelLayout) {
        if (!m_pendingOutput.isEmpty())
            m_completedOutput.append({ m_audioOutputInfo, std::exchange(m_pendingOutput, { }) });
        m_audioOutputInfo = outputAudioInfo(downcast<AudioInfo>(m_inputInfo), channelLayout);
    }

    auto startTime = MediaTime(data->timestamp(), microsecondsTimeScale);
    auto endTime = startTime + MediaTime(frames, rate);
    auto frameAt = [&](const MediaTime& time) -> size_t {
        return std::clamp<int64_t>((time - startTime).toTimeScale(rate).timeValue(), 0, static_cast<int64_t>(frames));
    };

    while (!m_trimmedRanges.isEmpty() && m_trimmedRanges.first().second <= startTime)
        m_trimmedRanges.removeFirst();

    Vector<std::pair<size_t, size_t>, 2> keptRanges;
    size_t cursor = 0;
    for (auto& [trimStart, trimEnd] : m_trimmedRanges) {
        size_t trimStartFrame = frameAt(trimStart);
        if (trimStartFrame >= frames)
            break;
        if (trimStartFrame > cursor)
            keptRanges.append({ cursor, trimStartFrame });
        cursor = std::max(cursor, frameAt(trimEnd));
    }
    if (cursor < frames)
        keptRanges.append({ cursor, frames });

    while (!m_trimmedRanges.isEmpty() && m_trimmedRanges.first().second <= endTime)
        m_trimmedRanges.removeFirst();

    for (auto [firstFrame, endFrame] : keptRanges) {
        size_t frameCount = endFrame - firstFrame;
        size_t sampleCount = frameCount * channels;
        size_t byteSize = sampleCount * sizeof(float);
        RefPtr<SharedBuffer> buffer;
        if (m_filters.contains(Filter::UseSharedMemory) && byteSize >= FragmentedSharedBuffer::minimumSharedMemoryIPCSize) {
            RefPtr memory = SharedMemory::allocate(byteSize);
            if (!memory) {
                if (!m_error)
                    m_error = PlatformMediaError::MemoryError;
                return;
            }
            data->copyTo(memory->mutableSpan(), AudioSampleFormat::F32, 0, firstFrame, std::nullopt, sampleCount);
            buffer = memory->createSharedBuffer(byteSize);
        } else {
            Vector<uint8_t> bytes(byteSize);
            data->copyTo(bytes.mutableSpan(), AudioSampleFormat::F32, 0, firstFrame, std::nullopt, sampleCount);
            buffer = SharedBuffer::create(WTF::move(bytes));
        }

        m_pendingOutput.append({
            .presentationTime = startTime + MediaTime(firstFrame, rate),
            .duration = MediaTime(frameCount, rate),
            .data = WTF::move(buffer),
            .flags = MediaSample::IsSync
        });
    }
}

void MediaSamplesDecoder::didDecodeVideo(Ref<VideoFrame>&& frame, int64_t sequence)
{
    assertIsCurrent(m_queue.get());

    auto iterator = m_inFlight.find(sequence);
    if (iterator != m_inFlight.end())
        iterator->value->colorFrame = WTF::move(frame);
}

void MediaSamplesDecoder::didDecodeAlpha(Ref<VideoFrame>&& frame, int64_t sequence)
{
    assertIsCurrent(m_queue.get());

    auto iterator = m_inFlight.find(sequence);
    if (iterator != m_inFlight.end())
        iterator->value->alphaFrame = WTF::move(frame);
}

// A block outputs only the last frame decoded from it.
void MediaSamplesDecoder::emitDecodedVideo(int64_t firstSequence, int64_t endSequence)
{
    assertIsCurrent(m_queue.get());

    for (int64_t sequence = endSequence - 1; sequence >= firstSequence; --sequence) {
        auto iterator = m_inFlight.find(sequence);
        if (iterator == m_inFlight.end())
            continue;
        auto& [metadata, colorFrame, alphaFrame] = iterator->value.get();
        if (!colorFrame || (metadata.flags & MediaSample::IsNonDisplaying))
            continue;

        Ref color = *colorFrame;
        auto size = color->presentationSize();
        if (!size.width() || !size.height()) {
            didFailDecoding();
            return;
        }

        Ref inputInfo = downcast<VideoInfo>(m_inputInfo);
        auto pixelFormat = outputFormat(color, inputInfo->hasSeparateAlphaStream() && m_alphaDecoder);
        auto byteSize = pixelFormat ? VideoFrame::planarBufferSize(size, *pixelFormat) : std::nullopt;
        if (!byteSize) {
            didFailDecoding();
            return;
        }
        RefPtr outputInfo = m_videoOutputInfo;
        if (!outputInfo || FloatSize { size } != outputInfo->size() || pixelFormat != outputInfo->pixelFormat())
            m_videoOutputInfo = outputVideoInfo(inputInfo, size, *pixelFormat);

        RefPtr alpha = alphaFrame;
        if (alpha && alpha->presentationSize() != size)
            alpha = nullptr;
        RefPtr<SharedBuffer> buffer;
        if (m_filters.contains(Filter::UseSharedMemory) && *byteSize >= FragmentedSharedBuffer::minimumSharedMemoryIPCSize) {
            RefPtr memory = SharedMemory::allocate(*byteSize);
            if (!memory) {
                if (!m_error)
                    m_error = PlatformMediaError::MemoryError;
                return;
            }
            if (color->copyToPlanarBuffer(memory->mutableSpan(), *pixelFormat, alpha.get()))
                buffer = memory->createSharedBuffer(*byteSize);
        } else {
            Vector<uint8_t> bytes(*byteSize);
            if (color->copyToPlanarBuffer(bytes.mutableSpan(), *pixelFormat, alpha.get()))
                buffer = SharedBuffer::create(WTF::move(bytes));
        }
        if (!buffer) {
            didFailDecoding();
            return;
        }

        auto item = WTF::move(metadata);
        item.data = WTF::move(buffer);
        MediaSamplesBlock::SamplesVector items;
        items.append(WTF::move(item));
        m_completedOutput.append({ m_videoOutputInfo, WTF::move(items) });
        return;
    }
}

} // namespace WebCore
