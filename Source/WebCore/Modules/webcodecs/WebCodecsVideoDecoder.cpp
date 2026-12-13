/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include "WebCodecsVideoDecoder.h"

#if ENABLE(WEB_CODECS)

#include "AV1Utilities.h"
#include "CSSStyleImageValue.h"
#include "ContextDestructionObserverInlines.h"
#include "DOMException.h"
#include "HTMLCanvasElement.h"
#include "HTMLImageElement.h"
#include "HTMLVideoElement.h"
#include "ImageBitmap.h"
#include "JSDOMConvertDictionary.h"
#include "JSDOMPromiseDeferred.h"
#include "JSWebCodecsVideoDecoderSupport.h"
#include "OffscreenCanvas.h"
#include "SVGImageElement.h"
#include "Settings.h"
#include "ScriptExecutionContextInlines.h"
#include "VP9Utilities.h"
#include "WebCodecsControlMessage.h"
#include "WebCodecsEncodedVideoChunk.h"
#include "WebCodecsErrorCallback.h"
#include "WebCodecsUtilities.h"
#include "WebCodecsVideoFrame.h"
#include "WebCodecsVideoFrameAlgorithms.h"
#include "WebCodecsVideoFrameOutputCallback.h"
#include <wtf/ASCIICType.h>
#include <wtf/Borrow.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebCodecsVideoDecoder);

Ref<WebCodecsVideoDecoder> WebCodecsVideoDecoder::create(ScriptExecutionContext& context, Init&& init)
{
    auto decoder = adoptRef(*new WebCodecsVideoDecoder(context, WTF::move(init)));
    decoder->suspendIfNeeded();
    return decoder;
}

WebCodecsVideoDecoder::WebCodecsVideoDecoder(ScriptExecutionContext& context, Init&& init)
    : WebCodecsBase(context)
    , m_output(init.output.releaseNonNull())
    , m_error(init.error.releaseNonNull())
{
}

WebCodecsVideoDecoder::~WebCodecsVideoDecoder() = default;

static bool isSupportedVP9DecoderCodec(const String& codec, const SettingsValues& settings)
{
#if !ENABLE(WEB_RTC)
    UNUSED_PARAM(settings);
#endif
    auto parameters = parseVPCodecParametersIgnoringColorFields(codec);
    if (!parameters)
        return false;

    bool is420 = parameters->chromaSubsampling <= VPConfigurationChromaSubsampling::Subsampling_420_Colocated;
    switch (parameters->profile) {
    case 0:
        return parameters->bitDepth == 8 && is420;
#if ENABLE(WEB_RTC)
    case 2:
        return settings.webRTCVP9Profile2CodecEnabled && parameters->bitDepth == 10 && is420;
#endif
    default:
        return false;
    }
}

static bool isSupportedAV1DecoderCodec(const String& codec, const SettingsValues& settings)
{
    if (!settings.webCodecsAV1Enabled)
        return false;
    auto parameters = parseAV1CodecParameters(codec);
    if (!parameters || !VideoDecoder::isAV1Supported(*parameters))
        return false;
    if (settings.extendedAV1SoftwareDecoderEnabled)
        return true;
    return parameters->profile == AV1ConfigurationProfile::Main;
}

static bool isSupportedDecoderCodec(const String& codec, const SettingsValues& settings)
{
    return codec.startsWith("vp8"_s) || codec.startsWith("avc1."_s)
        || (codec.startsWith("vp09."_s) && isSupportedVP9DecoderCodec(codec, settings))
        || (codec.startsWith("hev1."_s) && settings.webCodecsHEVCEnabled)
        || (codec.startsWith("hvc1."_s) && settings.webCodecsHEVCEnabled)
        || (codec.startsWith("av01."_s) && isSupportedAV1DecoderCodec(codec, settings));
}

static bool isValidDecoderConfig(const WebCodecsVideoDecoderConfig& config)
{
    // https://w3c.github.io/webcodecs/#valid-videodecoderconfig
    // 1. If codec is empty after stripping leading and trailing ASCII whitespace, return false.
    if (StringView(config.codec).trim(isASCIIWhitespace<char16_t>).isEmpty())
        return false;

    // 2. If one of codedWidth or codedHeight is provided but the other isn’t, return false.
    if (!!config.codedWidth != !!config.codedHeight)
        return false;

    // 3. If codedWidth = 0 or codedHeight = 0, return false.
    if (config.codedWidth && !*config.codedWidth)
        return false;
    if (config.codedHeight && !*config.codedHeight)
        return false;

    // 4. If one of displayAspectWidth or displayAspectHeight is provided but the other isn’t, return false.
    if (!!config.displayAspectWidth != !!config.displayAspectHeight)
        return false;

    // 5. If displayAspectWidth = 0 or displayAspectHeight = 0, return false.
    if (config.displayAspectWidth && !*config.displayAspectWidth)
        return false;
    if (config.displayAspectHeight && !*config.displayAspectHeight)
        return false;

    // 6. If description is [detached], return false.
    if (config.description && config.description->switchOn([](auto& buffer) { return buffer->isDetached(); }))
        return false;

    // 7. Return true.
    return true;
}

static VideoDecoder::Config createVideoDecoderConfig(const WebCodecsVideoDecoderConfig& config)
{
    Vector<uint8_t> description;
    if (config.description) {
        auto data = config.description->span();
        if (!data.empty())
            description = data;
    }

    return {
        .description = description,
        .width = config.codedWidth.value_or(0),
        .height = config.codedHeight.value_or(0),
        .colorSpace = config.colorSpace,
        .decoding = config.hardwareAcceleration == HardwareAcceleration::PreferSoftware ? VideoDecoder::HardwareAcceleration::No : VideoDecoder::HardwareAcceleration::Yes,
        .rotation = parseVideoFrameRotation(config.rotation),
        .isMirrored = config.flip
    };
}

ExceptionOr<void> WebCodecsVideoDecoder::configure(ScriptExecutionContext& context, WebCodecsVideoDecoderConfig&& config)
{
    if (!isValidDecoderConfig(config))
        return Exception { ExceptionCode::TypeError, "Config is not valid"_s };

    if (state() == WebCodecsCodecState::Closed || !scriptExecutionContext())
        return Exception { ExceptionCode::InvalidStateError, "VideoDecoder is closed"_s };

    setState(WebCodecsCodecState::Configured);
    m_isKeyChunkRequired = true;

    queueControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }] mutable {
        RefPtr internalDecoder = m_internalDecoder;
        if (!internalDecoder)
            return WebCodecsControlMessageOutcome::Processed;
        blockControlMessageQueue();
        protect(scriptExecutionContext())->enqueueTaskWhenSettled(internalDecoder->flush(), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }](auto&&) {
            if (RefPtr protectedThis = weakThis)
                protectedThis->unblockControlMessageQueue();
        });
        return WebCodecsControlMessageOutcome::Processed;
    } });

    bool isSupportedCodec = isSupportedDecoderCodec(config.codec, context.settingsValues());
    queueControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }, codec = config.codec, config = createVideoDecoderConfig(config), isSupportedCodec]() mutable {
        auto rotation = config.rotation;
        auto isMirrored = config.isMirrored;
        RefPtr context = scriptExecutionContext();

        auto identifier = context->identifier();

        blockControlMessageQueue();
        if (!isSupportedCodec) {
            postTaskToCodec<WebCodecsVideoDecoder>(identifier, *this, [] (auto& decoder) {
                decoder.closeDecoder(Exception { ExceptionCode::NotSupportedError, "Codec is not supported"_s });
                decoder.unblockControlMessageQueue();
            });
            return WebCodecsControlMessageOutcome::Processed;
        }

        Ref createDecoderPromise = VideoDecoder::create(codec, WTF::move(config), [identifier, weakThis = ThreadSafeWeakPtr { *this }, decoderCount = ++m_decoderCount, rotation, isMirrored](auto&& result) {
            postTaskToCodec<WebCodecsVideoDecoder>(identifier, weakThis, [result = WTF::move(result), decoderCount, rotation, isMirrored](auto& decoder) mutable {
                if (decoder.state() != WebCodecsCodecState::Configured || decoder.m_decoderCount != decoderCount)
                    return;

                if (!result) {
                    decoder.closeDecoder(Exception { ExceptionCode::EncodingError, WTF::move(result).error() });
                    return;
                }

                auto decodedResult = WTF::move(result).value();
                Ref frame = WTF::move(decodedResult.frame);
                // Decoders should create frames with the orientation of the configuration, we override for decoders that do not know about orientation.
                frame = frame->updateOrientation(rotation, isMirrored, VideoFrame::ShouldClone::No);
                auto presentationSize = frame->presentationSize();
                Ref context = *decoder.scriptExecutionContext();
                WebCodecsVideoFrame::BufferInit init {
                    .format = WebCodecsVideoFrame::videoPixelFormatForContext(context, frame),
                    .codedWidth = static_cast<size_t>(presentationSize.width()),
                    .codedHeight = static_cast<size_t>(presentationSize.height()),
                    .timestamp = decodedResult.timestamp,
                    .duration = decodedResult.duration,
                    .displayWidth = static_cast<size_t>(frame->rotatedSize().width()),
                    .displayHeight = static_cast<size_t>(frame->rotatedSize().height()),
                    .colorSpace = frame->colorSpace()
                };

                auto videoFrame = WebCodecsVideoFrame::create(context, WTF::move(frame), WTF::move(init));
                decoder.m_output->invoke(WTF::move(videoFrame));
            });
        });

        context->enqueueTaskWhenSettled(WTF::move(createDecoderPromise), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }] (auto&& result) mutable {
            auto protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            auto scopeExit = makeScopeExit([protectedThis] {
                protectedThis->unblockControlMessageQueue();
            });
            if (!result) {
                protectedThis->closeDecoder(Exception { ExceptionCode::NotSupportedError, WTF::move(result.error()) });
                return;
            }
            protectedThis->setInternalDecoder(WTF::move(*result));
        });

        return WebCodecsControlMessageOutcome::Processed;
    } });
    return { };
}

ExceptionOr<void> WebCodecsVideoDecoder::decode(Ref<WebCodecsEncodedVideoChunk>&& chunkMoveIn)
{
    const Ref chunk = WTF::move(chunkMoveIn);
    if (state() != WebCodecsCodecState::Configured)
        return Exception { ExceptionCode::InvalidStateError, "VideoDecoder is not configured"_s };

    if (m_isKeyChunkRequired) {
        if (chunk->type() != WebCodecsEncodedVideoChunkType::Key)
            return Exception { ExceptionCode::DataError, "Key frame is required"_s };
        m_isKeyChunkRequired = false;
    }

    queueCodecControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }, data = chunk->encodedData()] mutable {
        incrementCodecOperationCount();
        Ref internalDecoder = *m_internalDecoder;
        // An empty chunk is a decoding error, see https://github.com/w3c/webcodecs/issues/983.
        auto decodePromise = data.data->isEmpty() ? VideoDecoder::DecodePromise::createAndReject("Empty chunk"_s) : internalDecoder->decode(WTF::move(data));
        protect(scriptExecutionContext())->enqueueTaskWhenSettled(WTF::move(decodePromise), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }, pendingActivity = makePendingActivity(*this)](auto&& result) {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            if (!result) {
                protectedThis->closeDecoder(Exception { ExceptionCode::EncodingError, WTF::move(result.error()) });
                return;
            }
            protectedThis->decrementCodecOperationCountAndMaybeProcessControlMessageQueue();
        });
        return WebCodecsControlMessageOutcome::Processed;
    } });
    return { };
}

ExceptionOr<void> WebCodecsVideoDecoder::flush(Ref<DeferredPromise>&& promise)
{
    if (state() != WebCodecsCodecState::Configured)
        return Exception { ExceptionCode::InvalidStateError, "VideoDecoder is not configured"_s };

    m_isKeyChunkRequired = true;
    m_pendingFlushPromises.append(promise);
    queueControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }, promise = WTF::move(promise)]() mutable {
        Ref internalDecoder = *m_internalDecoder;
        protect(scriptExecutionContext())->enqueueTaskWhenSettled(internalDecoder->flush(), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }, pendingActivity = makePendingActivity(*this), promise = WTF::move(promise)] (auto&&) {
            promise->resolve();
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->m_pendingFlushPromises.removeFirstMatching([&](auto& flushPromise) { return promise.ptr() == flushPromise.ptr(); });
        });
        return WebCodecsControlMessageOutcome::Processed;
    } });
    return { };
}

ExceptionOr<void> WebCodecsVideoDecoder::reset()
{
    return resetDecoder(Exception { ExceptionCode::AbortError, "Reset called"_s });
}

ExceptionOr<void> WebCodecsVideoDecoder::close()
{
    return closeDecoder(Exception { ExceptionCode::AbortError, "Close called"_s });
}

void WebCodecsVideoDecoder::isConfigSupported(ScriptExecutionContext& context, WebCodecsVideoDecoderConfig&& config, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    if (!isValidDecoderConfig(config)) {
        promise->reject(Exception { ExceptionCode::TypeError, "Config is not valid"_s });
        return;
    }

    // https://w3c.github.io/webcodecs/#clone-configuration
    if (config.description)
        config.description = BufferSource { config.description->span() };

    if (!isSupportedDecoderCodec(config.codec, context.settingsValues())) {
        promise->template resolve<IDLDictionary<WebCodecsVideoDecoderSupport>>(WebCodecsVideoDecoderSupport { false, WTF::move(config) });
        return;
    }

    Ref createDecoderPromise = VideoDecoder::create(config.codec, createVideoDecoderConfig(config), [] (auto&&) { });
    context.enqueueTaskWhenSettled(WTF::move(createDecoderPromise), TaskSource::MediaElement, [config = WTF::move(config), promise = WTF::move(promise)](auto&& result) mutable {
        promise->template resolve<IDLDictionary<WebCodecsVideoDecoderSupport>>(WebCodecsVideoDecoderSupport { !!result, WTF::move(config) });
    });
}

ExceptionOr<void> WebCodecsVideoDecoder::closeDecoder(Exception&& exception)
{
    auto result = resetDecoder(exception);
    if (result.hasException())
        return result;
    setState(WebCodecsCodecState::Closed);
    m_internalDecoder = nullptr;
    if (exception.code() != ExceptionCode::AbortError)
        m_error->invoke(DOMException::create(WTF::move(exception)));

    return { };
}

ExceptionOr<void> WebCodecsVideoDecoder::resetDecoder(const Exception& exception)
{
    if (state() == WebCodecsCodecState::Closed)
        return Exception { ExceptionCode::InvalidStateError, "VideoDecoder is closed"_s };

    setState(WebCodecsCodecState::Unconfigured);
    ++m_decoderCount;
    if (RefPtr internalDecoder = std::exchange(m_internalDecoder, { }))
        internalDecoder->reset();
    clearControlMessageQueueAndMaybeScheduleDequeueEvent();

    auto promises = std::exchange(m_pendingFlushPromises, { });
    for (auto& promise : borrow(promises))
        promise->reject(exception);

    return { };
}

void WebCodecsVideoDecoder::setInternalDecoder(Ref<VideoDecoder>&& internalDecoder)
{
    m_internalDecoder = WTF::move(internalDecoder);
}

void WebCore::WebCodecsVideoDecoder::suspend(ReasonForSuspension)
{
}

void WebCodecsVideoDecoder::stop()
{
    setState(WebCodecsCodecState::Closed);
    m_internalDecoder = nullptr;
    clearControlMessageQueue();
    m_pendingFlushPromises.clear();
}

} // namespace WebCore

#endif // ENABLE(WEB_CODECS)
