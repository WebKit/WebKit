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
#include "WebCodecsVideoEncoder.h"

#if ENABLE(WEB_CODECS)

#include "ContextDestructionObserverInlines.h"
#include "DOMException.h"
#include "ExceptionOr.h"
#include "HEVCUtilities.h"
#include "JSDOMConvertDictionary.h"
#include "JSDOMPromiseDeferred.h"
#include "JSWebCodecsVideoEncoderSupport.h"
#include "Logging.h"
#include "Settings.h"
#include "ScriptExecutionContextInlines.h"
#include "VP9Utilities.h"
#include "WebCodecsControlMessage.h"
#include "WebCodecsEncodedVideoChunk.h"
#include "WebCodecsEncodedVideoChunkMetadata.h"
#include "WebCodecsEncodedVideoChunkOutputCallback.h"
#include "WebCodecsErrorCallback.h"
#include "WebCodecsUtilities.h"
#include "WebCodecsVideoEncoderConfig.h"
#include "WebCodecsVideoEncoderEncodeOptions.h"
#include "WebCodecsVideoFrame.h"
#include <JavaScriptCore/ArrayBuffer.h>
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/Borrow.h>
#include <wtf/Scope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebCodecsVideoEncoder);

Ref<WebCodecsVideoEncoder> WebCodecsVideoEncoder::create(ScriptExecutionContext& context, Init&& init)
{
    auto encoder = adoptRef(*new WebCodecsVideoEncoder(context, WTF::move(init)));
    encoder->suspendIfNeeded();
    return encoder;
}


WebCodecsVideoEncoder::WebCodecsVideoEncoder(ScriptExecutionContext& context, Init&& init)
    : WebCodecsBase(context)
    , m_output(init.output.releaseNonNull())
    , m_error(init.error.releaseNonNull())
{
}

WebCodecsVideoEncoder::~WebCodecsVideoEncoder() = default;

static bool isSupportedVP9EncoderCodec(const String& codec, const SettingsValues& settings)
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

static bool isSupportedHEVCEncoderCodec(const String& codec, const SettingsValues& settings)
{
    if (!settings.webCodecsHEVCEnabled)
        return false;
#if PLATFORM(COCOA)
    auto parameters = parseHEVCCodecParameters(codec);
    if (!parameters)
        return false;
    // Main 4:2:2 10 is the only range extensions profile VideoToolbox encodes.
    constexpr uint8_t rangeExtensionsProfileIDC = 4;
    return parameters->generalProfileIDC != rangeExtensionsProfileIDC || isHEVCMain42210Profile(*parameters);
#else
    UNUSED_PARAM(codec);
    return true;
#endif
}

static bool isSupportedEncoderCodec(const WebCodecsVideoEncoderConfig& config, const SettingsValues& settings)
{
    constexpr size_t maxFrameDimension = 32767;
    if (config.width > maxFrameDimension || config.height > maxFrameDimension)
        return false;

    return config.codec.startsWith("vp8"_s) || config.codec.startsWith("avc1."_s)
        || (config.codec.startsWith("vp09."_s) && isSupportedVP9EncoderCodec(config.codec, settings))
        || ((config.codec.startsWith("hev1."_s) || config.codec.startsWith("hvc1."_s)) && isSupportedHEVCEncoderCodec(config.codec, settings))
        || (config.codec.startsWith("av01.0"_s) && settings.webCodecsAV1Enabled);
}

static bool isValidEncoderConfig(const WebCodecsVideoEncoderConfig& config)
{
    if (StringView(config.codec).trim(isASCIIWhitespace<char16_t>).isEmpty())
        return false;

    if (!config.width || !config.height)
        return false;
    if (!config.displayWidth.value_or(config.width) || !config.displayHeight.value_or(config.height))
        return false;

    if (config.bitrate && !*config.bitrate)
        return false;

    return true;
}

static ExceptionOr<VideoEncoder::Config> createVideoEncoderConfig(const WebCodecsVideoEncoderConfig& config)
{
    bool keepAlpha = config.alpha == WebCodecsAlphaOption::Keep;
    if (keepAlpha && !config.codec.startsWith("hev1."_s) && !config.codec.startsWith("hvc1."_s))
        return Exception { ExceptionCode::NotSupportedError, "Alpha keep is not supported"_s };

    VideoEncoder::ScalabilityMode scalabilityMode = VideoEncoder::ScalabilityMode::L1T1;
    if (!config.scalabilityMode.isNull()) {
        if (config.scalabilityMode == "L1T3"_s)
            scalabilityMode = VideoEncoder::ScalabilityMode::L1T3;
        else if (config.scalabilityMode == "L1T2"_s)
            scalabilityMode = VideoEncoder::ScalabilityMode::L1T2;
        else if (config.scalabilityMode != "L1T1"_s)
            return Exception { ExceptionCode::TypeError, "Scalabilty mode is not supported"_s };
    }

    if (config.codec.startsWith("avc1."_s) && (!!(config.width % 2) || !!(config.height % 2)))
        return Exception { ExceptionCode::TypeError, "H264 only supports even sized frames"_s };

    bool useAnnexB = (config.avc && config.avc->format == AvcBitstreamFormat::AnnexB) || (config.hevc && config.hevc->format == HevcBitstreamFormat::AnnexB);
    return VideoEncoder::Config { config.width, config.height, useAnnexB, config.bitrate.value_or(0), config.framerate.value_or(0), config.latencyMode == LatencyMode::Realtime, scalabilityMode, keepAlpha };
}

void WebCodecsVideoEncoder::updateRates(const WebCodecsVideoEncoderConfig& config)
{
    auto bitrate = config.bitrate.value_or(0);
    auto framerate = config.framerate.value_or(0);

    blockControlMessageQueue();
    protect(scriptExecutionContext())->enqueueTaskWhenSettled(protect(*m_internalEncoder)->setRates(bitrate, framerate), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }, bitrate, framerate] (auto&&) mutable {
        auto protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (protectedThis->state() == WebCodecsCodecState::Closed || !protectedThis->scriptExecutionContext())
            return;

        if (bitrate)
            protectedThis->m_baseConfiguration.bitrate = bitrate;
        if (framerate)
            protectedThis->m_baseConfiguration.framerate = framerate;
        protectedThis->unblockControlMessageQueue();
    });
}

ExceptionOr<void> WebCodecsVideoEncoder::configure(ScriptExecutionContext& context, WebCodecsVideoEncoderConfig&& config)
{
    if (!isValidEncoderConfig(config))
        return Exception { ExceptionCode::TypeError, "Config is invalid"_s };

    if (state() == WebCodecsCodecState::Closed || !scriptExecutionContext())
        return Exception { ExceptionCode::InvalidStateError, "VideoEncoder is closed"_s };

    setState(WebCodecsCodecState::Configured);
    m_isKeyChunkRequired = true;
    m_activeOrientation = std::nullopt;

    queueControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }, config] mutable {
        if (!m_internalEncoder)
            return WebCodecsControlMessageOutcome::Processed;

        if (isSameConfigurationExceptBitrateAndFramerate(m_baseConfiguration, config)) {
            updateRates(config);
            return WebCodecsControlMessageOutcome::Processed;
        }

        blockControlMessageQueue();
        protect(scriptExecutionContext())->enqueueTaskWhenSettled(protect(*m_internalEncoder)->flush(), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }, config = WTF::move(config), pendingActivity = makePendingActivity(*this)](auto&&) mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;

            if (protectedThis->state() == WebCodecsCodecState::Closed || !protectedThis->scriptExecutionContext())
                return;

            protectedThis->unblockControlMessageQueue();
        });
        return WebCodecsControlMessageOutcome::Processed;
    } });

    bool isSupportedCodec = isSupportedEncoderCodec(config, context.settingsValues());
    queueControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }, config = WTF::move(config), isSupportedCodec]() mutable {
        if (isSupportedCodec && m_internalEncoder && isSameConfigurationExceptBitrateAndFramerate(m_baseConfiguration, config)) {
            updateRates(config);
            return WebCodecsControlMessageOutcome::Processed;
        }

        auto identifier = scriptExecutionContext()->identifier();

        blockControlMessageQueue();

        if (!isSupportedCodec) {
            postTaskToCodec<WebCodecsVideoEncoder>(identifier, *this, [] (auto& encoder) {
                encoder.closeEncoder(Exception { ExceptionCode::NotSupportedError, "Codec is not supported"_s });
                encoder.unblockControlMessageQueue();
            });
            return WebCodecsControlMessageOutcome::Processed;
        }

        auto encoderConfig = createVideoEncoderConfig(config);
        if (encoderConfig.hasException()) {
            postTaskToCodec<WebCodecsVideoEncoder>(identifier, *this, [message = encoderConfig.releaseException().message()] (auto& encoder) mutable {
                encoder.closeEncoder(Exception { ExceptionCode::NotSupportedError, WTF::move(message) });
                encoder.unblockControlMessageQueue();
            });
            return WebCodecsControlMessageOutcome::Processed;
        }

        m_baseConfiguration = config;

        Ref createEncoderPromise = VideoEncoder::create(config.codec, encoderConfig.releaseReturnValue(), [identifier, weakThis = ThreadSafeWeakPtr { *this }] (auto&& configuration) {
            postTaskToCodec<WebCodecsVideoEncoder>(identifier, weakThis, [configuration = WTF::move(configuration)] (auto& encoder) mutable {
                encoder.m_activeConfiguration = WTF::move(configuration);
                encoder.m_hasNewActiveConfiguration = true;
            });
        }, [identifier, weakThis = ThreadSafeWeakPtr { *this }, encoderCount = ++m_encoderCount](auto&& result) {
            postTaskToCodec<WebCodecsVideoEncoder>(identifier, weakThis, [result = WTF::move(result), encoderCount] (auto& encoder) mutable {
                if (encoder.state() != WebCodecsCodecState::Configured || encoder.m_encoderCount != encoderCount)
                    return;

                auto chunk = WebCodecsEncodedVideoChunk::create(
                    result.isKeyFrame ? WebCodecsEncodedVideoChunkType::Key : WebCodecsEncodedVideoChunkType::Delta,
                    result.timestamp,
                    result.duration,
                    SharedBuffer::create(WTF::move(result.data)));
                encoder.m_output->invoke(WTF::move(chunk), encoder.createEncodedChunkMetadata(result.temporalIndex, { static_cast<double>(result.rotation), result.isMirrored }));
            });
        });

        protect(scriptExecutionContext())->enqueueTaskWhenSettled(WTF::move(createEncoderPromise), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }](auto&& result) mutable {
            auto protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            auto scopeExit = makeScopeExit([protectedThis] {
                protectedThis->unblockControlMessageQueue();
            });
            if (!result) {
                protectedThis->closeEncoder(Exception { ExceptionCode::NotSupportedError, WTF::move(result.error()) });
                return;
            }
            protectedThis->setInternalEncoder(WTF::move(*result));
            protectedThis->m_hasNewActiveConfiguration = true;
        });

        return WebCodecsControlMessageOutcome::Processed;
    } });
    return { };
}

WebCodecsEncodedVideoChunkMetadata WebCodecsVideoEncoder::createEncodedChunkMetadata(std::optional<unsigned> temporalIndex, Orientation orientation)
{
    WebCodecsEncodedVideoChunkMetadata metadata;

    if (m_hasNewActiveConfiguration || m_activeOutputOrientation != orientation) {
        m_hasNewActiveConfiguration = false;
        m_activeOutputOrientation = orientation;
        // FIXME: Provide more accurate decoder configuration
        metadata.decoderConfig = WebCodecsVideoDecoderConfig {
            !m_activeConfiguration.codec.isEmpty() ? String { m_activeConfiguration.codec } : String { m_baseConfiguration.codec },
            { },
            m_activeConfiguration.visibleWidth ? m_activeConfiguration.visibleWidth : m_baseConfiguration.width,
            m_activeConfiguration.visibleHeight ? m_activeConfiguration.visibleHeight : m_baseConfiguration.height,
            m_activeConfiguration.displayWidth ? m_activeConfiguration.displayWidth : m_baseConfiguration.displayWidth,
            m_activeConfiguration.displayHeight ? m_activeConfiguration.displayHeight : m_baseConfiguration.displayHeight,
            m_activeConfiguration.colorSpace,
            HardwareAcceleration::NoPreference,
            { }
        };

        metadata.decoderConfig->rotation = orientation.rotation;
        metadata.decoderConfig->flip = orientation.flip;

        if (m_activeConfiguration.description && m_activeConfiguration.description->size()) {
            auto arrayBuffer = ArrayBuffer::tryCreateUninitialized(m_activeConfiguration.description->size(), 1);
            RELEASE_LOG_ERROR_IF(!arrayBuffer, Media, "Cannot create array buffer for WebCodecs encoder description");
            if (arrayBuffer) {
                memcpySpan(arrayBuffer->mutableSpan(), m_activeConfiguration.description->span());
                metadata.decoderConfig->description = arrayBuffer.releaseNonNull();
            }
        }

    }

    if (temporalIndex)
        metadata.svc = WebCodecsSvcOutputMetadata { *temporalIndex };

    return metadata;
}

ExceptionOr<void> WebCodecsVideoEncoder::encode(Ref<WebCodecsVideoFrame>&& frame, WebCodecsVideoEncoderEncodeOptions&& options)
{
    auto internalFrame = frame->internalFrame();
    if (!internalFrame) {
        ASSERT(frame->isDetached());
        return Exception { ExceptionCode::TypeError, "VideoFrame is detached"_s };
    }
    ASSERT(!frame->isDetached());

    if (state() != WebCodecsCodecState::Configured)
        return Exception { ExceptionCode::InvalidStateError, "VideoEncoder is not configured"_s };

    Orientation orientation { frame->rotation(), frame->flip() };
    if (m_activeOrientation) {
        if (*m_activeOrientation != orientation)
            return Exception { ExceptionCode::DataError, "VideoFrame rotation or flip does not match the previous frames"_s };
    } else
        m_activeOrientation = orientation;

    queueCodecControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }, internalFrame = internalFrame.releaseNonNull(), timestamp = frame->timestamp(), duration = frame->duration(), options = WTF::move(options)]() mutable {
        incrementCodecOperationCount();
        protect(scriptExecutionContext())->enqueueTaskWhenSettled(protect(*m_internalEncoder)->encode({ WTF::move(internalFrame), timestamp, duration }, options.keyFrame), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }, pendingActivity = makePendingActivity(*this)] (auto&& result) {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            if (!result) {
                if (RefPtr context = protectedThis->scriptExecutionContext())
                    context->addConsoleMessage(MessageSource::Media, MessageLevel::Error, makeString("VideoEncoder encode failed: "_s, result.error()));
                protectedThis->closeEncoder(Exception { ExceptionCode::EncodingError, WTF::move(result.error()) });
                return;
            }
            protectedThis->decrementCodecOperationCountAndMaybeProcessControlMessageQueue();
        });
        return WebCodecsControlMessageOutcome::Processed;
    } });
    return { };
}

void WebCodecsVideoEncoder::flush(Ref<DeferredPromise>&& promise)
{
    if (state() != WebCodecsCodecState::Configured) {
        promise->reject(Exception { ExceptionCode::InvalidStateError, "VideoEncoder is not configured"_s });
        return;
    }

    m_pendingFlushPromises.append(promise);
    queueControlMessageAndProcess({ *this, [this, protectedThis = Ref { *this }, promise = WTF::move(promise)]() mutable {
        protect(scriptExecutionContext())->enqueueTaskWhenSettled(protect(*m_internalEncoder)->flush(), TaskSource::MediaElement, [weakThis = ThreadSafeWeakPtr { *this }, pendingActivity = makePendingActivity(*this), promise = WTF::move(promise)] (auto&&) {
            promise->resolve();
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->m_pendingFlushPromises.removeFirstMatching([&](auto& flushPromise) { return promise.ptr() == flushPromise.ptr(); });
        });
        return WebCodecsControlMessageOutcome::Processed;
    } });
}

ExceptionOr<void> WebCodecsVideoEncoder::reset()
{
    return resetEncoder(Exception { ExceptionCode::AbortError, "Reset called"_s });
}

ExceptionOr<void> WebCodecsVideoEncoder::close()
{
    return closeEncoder(Exception { ExceptionCode::AbortError, "Close called"_s });
}

void WebCodecsVideoEncoder::isConfigSupported(ScriptExecutionContext& context, WebCodecsVideoEncoderConfig&& config, Ref<DeferredPromise>&& promise)
{
    if (!isValidEncoderConfig(config)) {
        promise->reject(Exception { ExceptionCode::TypeError, "Config is not valid"_s });
        return;
    }

    if (!isSupportedEncoderCodec(config, context.settingsValues())) {
        promise->template resolve<IDLDictionary<WebCodecsVideoEncoderSupport>>(WebCodecsVideoEncoderSupport { false, WTF::move(config) });
        return;
    }

    auto encoderConfig = createVideoEncoderConfig(config);
    if (encoderConfig.hasException()) {
        promise->template resolve<IDLDictionary<WebCodecsVideoEncoderSupport>>(WebCodecsVideoEncoderSupport { false, WTF::move(config) });
        return;
    }

    Ref createEncoderPromise = VideoEncoder::create(config.codec, encoderConfig.releaseReturnValue(), [] (auto&&) { }, [] (auto&&) { });
    context.enqueueTaskWhenSettled(WTF::move(createEncoderPromise), TaskSource::MediaElement, [config, promise = WTF::move(promise)](auto&& result) mutable {
        promise->template resolve<IDLDictionary<WebCodecsVideoEncoderSupport>>(WebCodecsVideoEncoderSupport { !!result, WTF::move(config) });
    });
}

ExceptionOr<void> WebCodecsVideoEncoder::closeEncoder(Exception&& exception)
{
    auto result = resetEncoder(exception);
    if (result.hasException())
        return result;
    setState(WebCodecsCodecState::Closed);
    m_internalEncoder = nullptr;
    if (exception.code() != ExceptionCode::AbortError)
        m_error->invoke(DOMException::create(WTF::move(exception)));

    return { };
}

ExceptionOr<void> WebCodecsVideoEncoder::resetEncoder(const Exception& exception)
{
    if (state() == WebCodecsCodecState::Closed)
        return Exception { ExceptionCode::InvalidStateError, "VideoEncoder is closed"_s };

    setState(WebCodecsCodecState::Unconfigured);
    m_activeOutputOrientation = std::nullopt;
    if (RefPtr internalEncoder = std::exchange(m_internalEncoder, { }))
        internalEncoder->reset();
    clearControlMessageQueueAndMaybeScheduleDequeueEvent();

    auto promises = std::exchange(m_pendingFlushPromises, { });
    for (auto& promise : borrow(promises))
        promise->reject(exception);

    return { };
}

void WebCodecsVideoEncoder::setInternalEncoder(Ref<VideoEncoder>&& internalEncoder)
{
    m_internalEncoder = WTF::move(internalEncoder);
}

void WebCore::WebCodecsVideoEncoder::suspend(ReasonForSuspension)
{
}

void WebCodecsVideoEncoder::stop()
{
    setState(WebCodecsCodecState::Closed);
    m_internalEncoder = nullptr;
    clearControlMessageQueue();
    m_pendingFlushPromises.clear();
}

} // namespace WebCore

#endif // ENABLE(WEB_CODECS)
