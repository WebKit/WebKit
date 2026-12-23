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
#include "RemoteVideoToolboxPluginDecoder.h"

#if ENABLE(GPU_PROCESS) && PLATFORM(MAC)

#include "Connection.h"
#include "Logging.h"
#include "RemoteVideoToolboxPluginDecoderIdentifier.h"
#include "RemoteVideoToolboxPluginDecoderProxyMessages.h"
#include <WebCore/CMUtilities.h>
#include <WebCore/IntSize.h>
#include <WebCore/MediaSamplesBlock.h>
#include <WebCore/PlatformMediaError.h>
#include <WebCore/TrackInfo.h>
#include <new>
#include <wtf/Borrow.h>
#include <wtf/Condition.h>
#include <wtf/Deque.h>
#include <wtf/HashMap.h>
#include <wtf/Lock.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RetainPtr.h>
#include <wtf/Scope.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/UniqueRef.h>
#include <wtf/WorkQueue.h>
#include <wtf/cf/TypeCastsCF.h>
#include <wtf/text/StringBuilder.h>

#include <pal/cf/VideoToolboxSoftLink.h>
#include <pal/cf/CoreMediaSoftLink.h>

namespace WebKit {
using namespace WebCore;

static constexpr float maximumDecodedDimension = 16384;

// AVPlayer copies its logging identifier into a 10-byte buffer for streamed media.
static constexpr size_t maximumRoutingIdentifierLength = 9;
static constexpr auto routingIdentifierPrefix = "wk"_s;

static Lock routingLock;
static uint64_t nextRoutingIdentifier WTF_GUARDED_BY_LOCK(routingLock) { 1 };

static HashMap<String, IPC::Connection::UniqueID>& routingTable() WTF_REQUIRES_LOCK(routingLock)
{
    static NeverDestroyed<HashMap<String, IPC::Connection::UniqueID>> table;
    return table;
}

String registerVideoDecoderRoutingIdentifier(IPC::Connection::UniqueID connection)
{
    Locker locker { routingLock };
    StringBuilder builder;
    builder.append(routingIdentifierPrefix);
    std::array<char, 16> digits;
    size_t digitCount = 0;
    for (uint64_t value = nextRoutingIdentifier++; value; value /= 36)
        digits[digitCount++] = "0123456789abcdefghijklmnopqrstuvwxyz"[value % 36];
    if (routingIdentifierPrefix.length() + digitCount > maximumRoutingIdentifierLength)
        return { };
    while (digitCount)
        builder.append(digits[--digitCount]);
    auto identifier = builder.toString();
    routingTable().add(identifier, connection);
    return identifier;
}

void unregisterVideoDecoderRoutingIdentifier(const String& identifier)
{
    if (identifier.isEmpty())
        return;
    Locker locker { routingLock };
    routingTable().remove(identifier);
}

static RefPtr<IPC::Connection> connectionForRoutingIdentifier(StringView identifier)
{
    if (!identifier.startsWith(routingIdentifierPrefix) || identifier.length() > maximumRoutingIdentifierLength)
        return nullptr;
    std::optional<IPC::Connection::UniqueID> connection;
    {
        Locker locker { routingLock };
        auto iterator = routingTable().find(identifier.toString());
        if (iterator != routingTable().end())
            connection = iterator->value;
    }
    return connection ? IPC::Connection::connection(*connection) : nullptr;
}

static RefPtr<IPC::Connection> connectionFromDestinationPixelBufferAttributes(VTVideoDecoderSession session)
{
    if (!PAL::canLoad_VideoToolbox_VTDecoderSessionGetDestinationPixelBufferAttributes())
        return nullptr;

    RetainPtr attributes = PAL::VTDecoderSessionGetDestinationPixelBufferAttributes(session);
    if (!attributes)
        return nullptr;

    RetainPtr attachments = dynamic_cf_cast<CFDictionaryRef>(CFDictionaryGetValue(attributes, kCVBufferNonPropagatedAttachmentsKey));
    if (!attachments)
        return nullptr;

    RetainPtr number = dynamic_cf_cast<CFNumberRef>(CFDictionaryGetValue(attachments, videoDecoderRoutingIdentifierAttachmentKey()));
    uint64_t value = 0;
    if (!number || !CFNumberGetValue(number, kCFNumberSInt64Type, &value) || !IPC::Connection::UniqueID::isValidIdentifier(value))
        return nullptr;
    return IPC::Connection::connection(IPC::Connection::UniqueID { value });
}

// The logging identifier of an AVPlayer's decoder session is "<player>:<item>.t<track>", and a
// second player of an overlapping pair is named "<player>.2".
static RefPtr<IPC::Connection> connectionFromLoggingIdentifier(const String& loggingIdentifier)
{
    StringView identifier = loggingIdentifier;
    if (auto separator = identifier.find(':'); separator != notFound)
        identifier = identifier.left(separator);
    if (auto suffix = identifier.find('.'); suffix != notFound)
        identifier = identifier.left(suffix);
    return connectionForRoutingIdentifier(identifier);
}

class RemoteVideoToolboxPluginDecoder final : public ThreadSafeRefCounted<RemoteVideoToolboxPluginDecoder> {
public:
    static Ref<RemoteVideoToolboxPluginDecoder> create() { return adoptRef(*new RemoteVideoToolboxPluginDecoder); }

    OSStatus startSession(VTVideoDecoderSession, CMVideoFormatDescriptionRef);
    void setSessionOptions(CFDictionaryRef);
    OSStatus decodeFrame(VTVideoDecoderFrame, CMSampleBufferRef, VTDecodeFrameFlags, VTDecodeInfoFlags*);
    OSStatus finishDelayedFrames();
    void invalidate();

private:
    RemoteVideoToolboxPluginDecoder()
        : m_queue(WorkQueue::create("RemoteVideoToolboxPluginDecoder"_s, WorkQueue::QOS::UserInteractive))
        , m_identifier(RemoteVideoToolboxPluginDecoderIdentifier::generate())
    {
    }

    enum class State : uint8_t { Idle, Connecting, Ready, Failed, Invalidated };

    struct OutstandingFrame {
        VTVideoDecoderFrame frame { nullptr };
        Vector<MediaTime> presentationTimes;
        bool isSynchronous { false };
        bool wasDecoded { false };
    };

    void connect(Ref<IPC::Connection>&&);
    void didCreateDecoder(bool success);
    void sendQueuedFrames();
    void didDecode(uint64_t frameIdentifier, std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&&);
    void drain();
    void didDrain(uint64_t lastSentFrameIdentifier, std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&&);
    void emitDecodedBlocks(Vector<MediaSamplesBlock>&&);
    void emitDecodedBlock(VTVideoDecoderFrame, const MediaSamplesBlock&);
    RetainPtr<CVPixelBufferRef> createSessionPixelBuffer(VTVideoDecoderFrame, OSType pixelFormatType, IntSize);
    void releaseDecoder();
    void fail(OSStatus);
    Vector<VTVideoDecoderFrame> takeOutstandingFrames(State) WTF_REQUIRES_LOCK(m_lock);
    bool hasOutstandingFrameUpTo(uint64_t frameIdentifier) const WTF_REQUIRES_LOCK(m_lock);
    void emit(VTVideoDecoderFrame, OSStatus, VTDecodeInfoFlags, CVPixelBufferRef = nullptr);

    const Ref<WorkQueue> m_queue;
    const RemoteVideoToolboxPluginDecoderIdentifier m_identifier;

    // Set by setSessionOptions() and startSession() before any other access.
    String m_loggingIdentifier;
    VTVideoDecoderSession m_session { nullptr };
    RefPtr<const VideoInfo> m_info;

    RefPtr<IPC::Connection> m_connection WTF_GUARDED_BY_CAPABILITY(m_queue.get());
    bool m_decoderCreated WTF_GUARDED_BY_CAPABILITY(m_queue.get()) { false };
    bool m_drainPending WTF_GUARDED_BY_CAPABILITY(m_queue.get()) { false };
    OSType m_sessionPixelFormatType WTF_GUARDED_BY_CAPABILITY(m_queue.get()) { 0 };
    IntSize m_sessionPixelBufferSize WTF_GUARDED_BY_CAPABILITY(m_queue.get());

    Lock m_lock;
    Condition m_condition;
    State m_state WTF_GUARDED_BY_LOCK(m_lock) { State::Idle };
    uint64_t m_nextFrameIdentifier WTF_GUARDED_BY_LOCK(m_lock) { 1 };
    uint64_t m_lastSentFrameIdentifier WTF_GUARDED_BY_LOCK(m_lock) { 0 };
    HashMap<uint64_t, OutstandingFrame> m_outstandingFrames WTF_GUARDED_BY_LOCK(m_lock);
    Deque<std::pair<uint64_t, UniqueRef<MediaSamplesBlock>>> m_queuedFrames WTF_GUARDED_BY_LOCK(m_lock);
};

OSStatus RemoteVideoToolboxPluginDecoder::startSession(VTVideoDecoderSession session, CMVideoFormatDescriptionRef formatDescription)
{
    RefPtr info = createVideoInfoFromFormatDescription(formatDescription);
    if (!info) {
        RELEASE_LOG_ERROR(Media, "RemoteVideoToolboxPluginDecoder %" PRIu64 ": unsupported format description", m_identifier.toUInt64());
        return kVTVideoDecoderUnsupportedDataFormatErr;
    }

    // FIXME: Identify the session's content process through an official VideoToolbox client context (rdar://195856864).
    RefPtr connection = connectionFromDestinationPixelBufferAttributes(session);
    if (!connection)
        connection = connectionFromLoggingIdentifier(m_loggingIdentifier);
    if (!connection) {
        RELEASE_LOG_ERROR(Media, "RemoteVideoToolboxPluginDecoder %" PRIu64 ": no content process to decode in", m_identifier.toUInt64());
        return kVTVideoDecoderUnsupportedDataFormatErr;
    }

    RELEASE_LOG(Media, "RemoteVideoToolboxPluginDecoder %" PRIu64 ": starting session, forwarding to connection %" PRIu64, m_identifier.toUInt64(), connection->uniqueID().toUInt64());

    {
        Locker locker { m_lock };
        if (m_state != State::Idle)
            return kVTVideoDecoderMalfunctionErr;
        m_state = State::Connecting;
    }

    m_session = session;
    m_info = WTF::move(info);
    m_queue->dispatch([protectedThis = Ref { *this }, connection = connection.releaseNonNull()] mutable {
        protectedThis->connect(WTF::move(connection));
    });
    return noErr;
}

void RemoteVideoToolboxPluginDecoder::setSessionOptions(CFDictionaryRef options)
{
    if (RetainPtr loggingIdentifier = dynamic_cf_cast<CFStringRef>(CFDictionaryGetValue(options, CFSTR("LoggingIdentifier"))))
        m_loggingIdentifier = String { loggingIdentifier };
}

void RemoteVideoToolboxPluginDecoder::connect(Ref<IPC::Connection>&& connection)
{
    assertIsCurrent(m_queue.get());

    connection->sendWithAsyncReplyOnDispatcher(Messages::RemoteVideoToolboxPluginDecoderProxy::CreateDecoder(m_identifier, Ref<const TrackInfo> { *m_info }), m_queue, [protectedThis = Ref { *this }](bool success) {
        protectedThis->didCreateDecoder(success);
    });
    m_connection = WTF::move(connection);
}

void RemoteVideoToolboxPluginDecoder::didCreateDecoder(bool success)
{
    assertIsCurrent(m_queue.get());

    if (!success) {
        RELEASE_LOG_ERROR(Media, "RemoteVideoToolboxPluginDecoder %" PRIu64 ": the content process failed to create a decoder", m_identifier.toUInt64());
        fail(kVTVideoDecoderMalfunctionErr);
        return;
    }

    m_decoderCreated = true;
    {
        Locker locker { m_lock };
        if (m_state == State::Connecting)
            m_state = State::Ready;
    }
    sendQueuedFrames();
    if (std::exchange(m_drainPending, false))
        drain();
    releaseDecoder();
}

void RemoteVideoToolboxPluginDecoder::sendQueuedFrames()
{
    assertIsCurrent(m_queue.get());

    Deque<std::pair<uint64_t, UniqueRef<MediaSamplesBlock>>> frames;
    {
        Locker locker { m_lock };
        if (m_state != State::Ready)
            return;
        frames = std::exchange(m_queuedFrames, { });
        if (!frames.isEmpty())
            m_lastSentFrameIdentifier = frames.last().first;
    }

    RefPtr connection = m_connection;
    if (!connection || !connection->isValid()) {
        fail(kVTVideoDecoderMalfunctionErr);
        return;
    }

    for (auto& [frameIdentifier, block] : frames) {
        connection->sendWithAsyncReplyOnDispatcher(Messages::RemoteVideoToolboxPluginDecoderProxy::Decode(m_identifier, WTF::move(block.get())), m_queue, [protectedThis = Ref { *this }, frameIdentifier](std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&& result) mutable {
            protectedThis->didDecode(frameIdentifier, WTF::move(result));
        });
    }
}

void RemoteVideoToolboxPluginDecoder::didDecode(uint64_t frameIdentifier, std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&& result)
{
    assertIsCurrent(m_queue.get());

    auto notifyWaiters = makeScopeExit([&] {
        m_condition.notifyAll();
    });

    if (!result) {
        std::optional<VTVideoDecoderFrame> frame;
        {
            Locker locker { m_lock };
            auto iterator = m_outstandingFrames.find(frameIdentifier);
            if (iterator == m_outstandingFrames.end())
                return;
            frame = iterator->value.frame;
            m_outstandingFrames.remove(iterator);
        }
        emit(*frame, kVTVideoDecoderBadDataErr, 0);
        return;
    }

    emitDecodedBlocks(WTF::move(*result));

    bool needsDrain = false;
    {
        Locker locker { m_lock };
        auto iterator = m_outstandingFrames.find(frameIdentifier);
        if (iterator != m_outstandingFrames.end()) {
            iterator->value.wasDecoded = true;
            needsDrain = iterator->value.isSynchronous;
        }
    }
    // The decoder holds this frame until it gets more input, which a synchronous decode doesn't provide.
    if (needsDrain)
        drain();
}

void RemoteVideoToolboxPluginDecoder::drain()
{
    assertIsCurrent(m_queue.get());

    if (!m_decoderCreated) {
        m_drainPending = true;
        return;
    }

    sendQueuedFrames();

    uint64_t lastSentFrameIdentifier = 0;
    {
        Locker locker { m_lock };
        if (m_state != State::Ready)
            return;
        lastSentFrameIdentifier = m_lastSentFrameIdentifier;
    }

    RefPtr connection = m_connection;
    if (!connection)
        return;
    connection->sendWithAsyncReplyOnDispatcher(Messages::RemoteVideoToolboxPluginDecoderProxy::Drain(m_identifier), m_queue, [protectedThis = Ref { *this }, lastSentFrameIdentifier](std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&& result) mutable {
        protectedThis->didDrain(lastSentFrameIdentifier, WTF::move(result));
    });
}

void RemoteVideoToolboxPluginDecoder::didDrain(uint64_t lastSentFrameIdentifier, std::expected<Vector<MediaSamplesBlock>, PlatformMediaError>&& result)
{
    assertIsCurrent(m_queue.get());

    auto notifyWaiters = makeScopeExit([&] {
        m_condition.notifyAll();
    });

    if (result)
        emitDecodedBlocks(WTF::move(*result));

    // Once drained, the decoder will output nothing more for the frames sent before the drain.
    Vector<VTVideoDecoderFrame> remainingFrames;
    {
        Locker locker { m_lock };
        m_outstandingFrames.removeIf([&](auto& entry) {
            if (entry.key > lastSentFrameIdentifier)
                return false;
            remainingFrames.append(entry.value.frame);
            return true;
        });
    }
    for (auto frame : borrow(remainingFrames)) {
        if (result)
            emit(frame, noErr, kVTDecodeInfo_FrameDropped);
        else
            emit(frame, kVTVideoDecoderBadDataErr, 0);
    }
}

void RemoteVideoToolboxPluginDecoder::emitDecodedBlocks(Vector<MediaSamplesBlock>&& blocks)
{
    assertIsCurrent(m_queue.get());

    for (auto& decoded : borrow(blocks)) {
        if (decoded.isEmpty())
            continue;
        auto presentationTime = decoded.first().presentationTime;

        std::optional<VTVideoDecoderFrame> frame;
        Vector<VTVideoDecoderFrame> droppedFrames;
        {
            Locker locker { m_lock };
            m_outstandingFrames.removeIf([&](auto& entry) {
                auto& outstanding = entry.value;
                if (!frame && outstanding.presentationTimes.contains(presentationTime)) {
                    frame = outstanding.frame;
                    return true;
                }
                // The decoder outputs frames in presentation order, so it will never output a frame it has
                // already decoded that is presented before this one.
                if (outstanding.wasDecoded && std::ranges::all_of(outstanding.presentationTimes, [&](auto& time) { return time < presentationTime; })) {
                    droppedFrames.append(outstanding.frame);
                    return true;
                }
                return false;
            });
        }

        for (auto droppedFrame : borrow(droppedFrames))
            emit(droppedFrame, noErr, kVTDecodeInfo_FrameDropped);

        if (!frame) {
            RELEASE_LOG_ERROR(Media, "RemoteVideoToolboxPluginDecoder %" PRIu64 ": decoded frame at %f matches no frame", m_identifier.toUInt64(), presentationTime.toDouble());
            continue;
        }
        emitDecodedBlock(*frame, decoded);
    }
}

void RemoteVideoToolboxPluginDecoder::emitDecodedBlock(VTVideoDecoderFrame frame, const MediaSamplesBlock& decoded)
{
    assertIsCurrent(m_queue.get());

    RefPtr info = dynamicDowncast<VideoInfo>(decoded.info());
    if (!info || !info->isDecoded() || info->size().width() > maximumDecodedDimension || info->size().height() > maximumDecodedDimension) {
        emit(frame, kVTVideoDecoderBadDataErr, 0);
        return;
    }

    RetainPtr<CVPixelBufferRef> destination;
    if (auto pixelFormatType = pixelFormatTypeForDecodedVideo(*info))
        destination = createSessionPixelBuffer(frame, *pixelFormatType, IntSize { static_cast<int>(info->size().width()), static_cast<int>(info->size().height()) });

    auto pixelBuffer = createPixelBufferFromDecodedVideo(decoded, *info, destination);
    if (!pixelBuffer && destination)
        pixelBuffer = createPixelBufferFromDecodedVideo(decoded, *info);
    if (!pixelBuffer) {
        RELEASE_LOG_ERROR(Media, "RemoteVideoToolboxPluginDecoder %" PRIu64 ": %s", m_identifier.toUInt64(), pixelBuffer.error().characters());
        emit(frame, kVTVideoDecoderBadDataErr, 0);
        return;
    }
    emit(frame, noErr, 0, *pixelBuffer);
}

// Buffers from the session's pool meet the destination's attributes, so VideoToolbox emits them without a pixel transfer.
RetainPtr<CVPixelBufferRef> RemoteVideoToolboxPluginDecoder::createSessionPixelBuffer(VTVideoDecoderFrame frame, OSType pixelFormatType, IntSize size)
{
    assertIsCurrent(m_queue.get());

    if (!PAL::canLoad_VideoToolbox_VTDecoderSessionSetPixelBufferAttributes() || !PAL::canLoad_VideoToolbox_VTDecoderSessionCreatePixelBuffer())
        return nullptr;

    if (pixelFormatType != m_sessionPixelFormatType || size != m_sessionPixelBufferSize) {
        int width = size.width();
        int height = size.height();
        RetainPtr pixelFormatNumber = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &pixelFormatType));
        RetainPtr widthNumber = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &width));
        RetainPtr heightNumber = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &height));
        RetainPtr surfaceProperties = adoptCF(CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
        RetainPtr attributes = adoptCF(CFDictionaryCreateMutable(kCFAllocatorDefault, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
        CFDictionarySetValue(attributes, kCVPixelBufferPixelFormatTypeKey, pixelFormatNumber);
        CFDictionarySetValue(attributes, kCVPixelBufferWidthKey, widthNumber);
        CFDictionarySetValue(attributes, kCVPixelBufferHeightKey, heightNumber);
        CFDictionarySetValue(attributes, kCVPixelBufferIOSurfacePropertiesKey, surfaceProperties);
        if (PAL::VTDecoderSessionSetPixelBufferAttributes(m_session, attributes) != noErr)
            return nullptr;
        m_sessionPixelFormatType = pixelFormatType;
        m_sessionPixelBufferSize = size;
    }

    CVPixelBufferRef pixelBuffer = nullptr;
    if (PAL::VTDecoderSessionCreatePixelBuffer(m_session, frame, &pixelBuffer) != noErr || !pixelBuffer)
        return nullptr;
    return adoptCF(pixelBuffer);
}

OSStatus RemoteVideoToolboxPluginDecoder::decodeFrame(VTVideoDecoderFrame frame, CMSampleBufferRef sampleBuffer, VTDecodeFrameFlags decodeFlags, VTDecodeInfoFlags* infoFlagsOut)
{
    bool synchronous = !(decodeFlags & (kVTDecodeFrame_EnableAsynchronousDecompression | kVTDecodeFrame_EnableTemporalProcessing));
    if (infoFlagsOut && !synchronous)
        *infoFlagsOut |= kVTDecodeInfo_Asynchronous;

    auto block = samplesBlockFromCMSampleBuffer(sampleBuffer, m_info);
    Vector<MediaTime> presentationTimes;
    for (auto& item : block.get())
        presentationTimes.append(item.presentationTime);

    bool ready = false;
    std::optional<uint64_t> frameIdentifier;
    {
        Locker locker { m_lock };
        if (m_state == State::Connecting || m_state == State::Ready) {
            ready = m_state == State::Ready;
            frameIdentifier = m_nextFrameIdentifier++;
            m_outstandingFrames.add(*frameIdentifier, OutstandingFrame { frame, WTF::move(presentationTimes), synchronous });
            m_queuedFrames.append({ *frameIdentifier, WTF::move(block) });
        }
    }

    if (!frameIdentifier) {
        emit(frame, kVTVideoDecoderMalfunctionErr, 0);
        return kVTVideoDecoderMalfunctionErr;
    }

    if (ready) {
        m_queue->dispatch([protectedThis = Ref { *this }] {
            protectedThis->sendQueuedFrames();
        });
    }

    if (!synchronous)
        return noErr;

    Locker locker { m_lock };
    while (m_outstandingFrames.contains(*frameIdentifier))
        m_condition.wait(m_lock);
    return noErr;
}

OSStatus RemoteVideoToolboxPluginDecoder::finishDelayedFrames()
{
    uint64_t lastFrameIdentifier = 0;
    {
        Locker locker { m_lock };
        if (m_state != State::Connecting && m_state != State::Ready)
            return noErr;
        lastFrameIdentifier = m_nextFrameIdentifier - 1;
        if (!hasOutstandingFrameUpTo(lastFrameIdentifier))
            return noErr;
    }

    m_queue->dispatch([protectedThis = Ref { *this }] {
        protectedThis->drain();
    });

    Locker locker { m_lock };
    while (hasOutstandingFrameUpTo(lastFrameIdentifier) && (m_state == State::Connecting || m_state == State::Ready))
        m_condition.wait(m_lock);
    return noErr;
}

bool RemoteVideoToolboxPluginDecoder::hasOutstandingFrameUpTo(uint64_t frameIdentifier) const
{
    for (auto identifier : m_outstandingFrames.keys()) {
        if (identifier <= frameIdentifier)
            return true;
    }
    return false;
}

void RemoteVideoToolboxPluginDecoder::invalidate()
{
    Vector<VTVideoDecoderFrame> frames;
    {
        Locker locker { m_lock };
        if (m_state == State::Invalidated)
            return;
        frames = takeOutstandingFrames(State::Invalidated);
    }

    for (auto frame : borrow(frames))
        emit(frame, noErr, kVTDecodeInfo_FrameDropped);
    m_condition.notifyAll();

    m_queue->dispatch([protectedThis = Ref { *this }] {
        protectedThis->releaseDecoder();
    });
}

void RemoteVideoToolboxPluginDecoder::releaseDecoder()
{
    assertIsCurrent(m_queue.get());

    {
        Locker locker { m_lock };
        if (m_state != State::Invalidated && m_state != State::Failed)
            return;
    }

    if (!m_decoderCreated)
        return;
    m_decoderCreated = false;
    if (RefPtr connection = m_connection)
        connection->send(Messages::RemoteVideoToolboxPluginDecoderProxy::ReleaseDecoder(m_identifier), 0);
}

void RemoteVideoToolboxPluginDecoder::fail(OSStatus status)
{
    Vector<VTVideoDecoderFrame> frames;
    {
        Locker locker { m_lock };
        if (m_state == State::Invalidated || m_state == State::Failed)
            return;
        frames = takeOutstandingFrames(State::Failed);
    }

    for (auto frame : borrow(frames))
        emit(frame, status, 0);
    m_condition.notifyAll();

    m_queue->dispatch([protectedThis = Ref { *this }] {
        protectedThis->releaseDecoder();
    });
}

Vector<VTVideoDecoderFrame> RemoteVideoToolboxPluginDecoder::takeOutstandingFrames(State state)
{
    m_state = state;
    m_queuedFrames.clear();
    Vector<VTVideoDecoderFrame> frames;
    frames.reserveInitialCapacity(m_outstandingFrames.size());
    for (auto& outstanding : m_outstandingFrames.values())
        frames.append(outstanding.frame);
    m_outstandingFrames.clear();
    return frames;
}

void RemoteVideoToolboxPluginDecoder::emit(VTVideoDecoderFrame frame, OSStatus status, VTDecodeInfoFlags infoFlags, CVPixelBufferRef pixelBuffer)
{
    PAL::VTDecoderSessionEmitDecodedFrame(m_session, frame, status, infoFlags, pixelBuffer);
}

struct DerivedStorage {
    RefPtr<RemoteVideoToolboxPluginDecoder> decoder;
};

static DerivedStorage* derivedStorage(CMBaseObjectRef object)
{
    return static_cast<DerivedStorage*>(PAL::CMBaseObjectGetDerivedStorage(object));
}

static RefPtr<RemoteVideoToolboxPluginDecoder> decoderFromVideoDecoder(VTVideoDecoderRef videoDecoder)
{
    auto* storage = derivedStorage(reinterpret_cast<CMBaseObjectRef>(videoDecoder));
    return storage ? storage->decoder : nullptr;
}

static OSStatus invalidateDecoder(CMBaseObjectRef object)
{
    if (auto* storage = derivedStorage(object); storage && storage->decoder)
        RefPtr { storage->decoder }->invalidate();
    return noErr;
}

static void finalizeDecoder(CMBaseObjectRef object)
{
    invalidateDecoder(object);
    if (auto* storage = derivedStorage(object))
        storage->~DerivedStorage();
}

static CFStringRef copyDecoderDebugDescription(CMBaseObjectRef)
{
    return CFSTR("WebKit RemoteVideoToolboxPluginDecoder");
}

// VideoToolbox gives every decoder the session's creation options before starting the session.
static OSStatus setDecoderProperty(CMBaseObjectRef object, CFStringRef key, CFTypeRef value)
{
    auto* storage = derivedStorage(object);
    if (!storage || !storage->decoder || !key || !CFEqual(key, CFSTR("DecompressionSessionOptions")))
        return kVTPropertyNotSupportedErr;
    RetainPtr options = dynamic_cf_cast<CFDictionaryRef>(value);
    if (!options)
        return kVTParameterErr;
    RefPtr { storage->decoder }->setSessionOptions(options);
    return noErr;
}

static OSStatus startDecoderSession(VTVideoDecoderRef videoDecoder, VTVideoDecoderSession session, CMVideoFormatDescriptionRef formatDescription)
{
    RefPtr decoder = decoderFromVideoDecoder(videoDecoder);
    if (!decoder)
        return kVTParameterErr;
    return decoder->startSession(session, formatDescription);
}

static OSStatus decodeDecoderFrame(VTVideoDecoderRef videoDecoder, VTVideoDecoderFrame frame, CMSampleBufferRef sampleBuffer, VTDecodeFrameFlags decodeFlags, VTDecodeInfoFlags* infoFlagsOut)
{
    RefPtr decoder = decoderFromVideoDecoder(videoDecoder);
    if (!decoder)
        return kVTParameterErr;
    return decoder->decodeFrame(frame, sampleBuffer, decodeFlags, infoFlagsOut);
}

static OSStatus finishDecoderDelayedFrames(VTVideoDecoderRef videoDecoder)
{
    RefPtr decoder = decoderFromVideoDecoder(videoDecoder);
    if (!decoder)
        return kVTParameterErr;
    return decoder->finishDelayedFrames();
}

// The classes are declared with 4-byte packing; when CMBaseClassVersion is 32 bits, the leading
// padding keeps the function pointers that follow it pointer-aligned.
#pragma pack(push, 4)
template<typename Class>
struct alignas(sizeof(void*)) PointerAlignedClass {
#if !COREMEDIA_CMBASECLASS_VERSION_IS_POINTER_ALIGNED
    int32_t padding { 0 };
#endif
    Class value;
};
#pragma pack(pop)

static_assert(!((offsetof(PointerAlignedClass<CMBaseClass>, value) + offsetof(CMBaseClass, derivedStorageSize)) % alignof(void*)));
static_assert(!((offsetof(PointerAlignedClass<VTVideoDecoderClass>, value) + offsetof(VTVideoDecoderClass, startSession)) % alignof(void*)));

static const PointerAlignedClass<CMBaseClass> decoderBaseClass {
    .value = {
        kCMBaseObject_ClassVersion_1,
        sizeof(DerivedStorage),
        nullptr, // equal
        invalidateDecoder,
        finalizeDecoder,
        copyDecoderDebugDescription,
        nullptr, // copyProperty
        setDecoderProperty,
        nullptr, // notificationBarrier
        nullptr, // protocolTable
    }
};

static const PointerAlignedClass<VTVideoDecoderClass> decoderClass {
    .value = {
        kVTVideoDecoder_ClassVersion_2,
        startDecoderSession,
        decodeDecoderFrame,
        nullptr, // copySupportedPropertyDictionary
        nullptr, // setProperties
        nullptr, // copySerializableProperties
        nullptr, // canAcceptFormatDescription
        finishDecoderDelayedFrames,
    }
};

static const VTVideoDecoderVTable decoderVTable {
    { nullptr, &decoderBaseClass.value },
    &decoderClass.value
};

static OSStatus createDecoderInstance(CMVideoCodecType, CFAllocatorRef allocator, VTVideoDecoderRef* videoDecoderOut)
{
    if (!videoDecoderOut)
        return kVTParameterErr;

    CMBaseObjectRef object = nullptr;
    auto status = PAL::CMDerivedObjectCreate(allocator, &decoderVTable.base, PAL::VTVideoDecoderGetClassID(), &object);
    if (status || !object) {
        if (object)
            CFRelease(object);
        return status ? status : kVTAllocationFailedErr;
    }

    new (derivedStorage(object)) DerivedStorage { RemoteVideoToolboxPluginDecoder::create() };
    *videoDecoderOut = reinterpret_cast<VTVideoDecoderRef>(object);
    return noErr;
}

bool registerRemoteVideoToolboxPluginDecoder(CMVideoCodecType codecType)
{
    if (!PAL::canLoad_VideoToolbox_VTRegisterVideoDecoder() || !PAL::canLoad_VideoToolbox_VTVideoDecoderGetClassID() || !PAL::canLoad_VideoToolbox_VTDecoderSessionEmitDecodedFrame()) {
        RELEASE_LOG_ERROR(Media, "registerRemoteVideoToolboxPluginDecoder: VideoToolbox decoder registration functions are unavailable");
        return false;
    }
    auto status = PAL::VTRegisterVideoDecoder(codecType, createDecoderInstance);
    RELEASE_LOG(Media, "registerRemoteVideoToolboxPluginDecoder: registered with status %d", static_cast<int>(status));
    return status == noErr;
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && PLATFORM(MAC)
