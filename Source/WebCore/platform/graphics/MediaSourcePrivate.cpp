/*
 * Copyright (C) 2023-2026 Apple Inc. All rights reserved.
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
#include "MediaSourcePrivate.h"

#if ENABLE(MEDIA_SOURCE)

#include "MediaPlayerPrivate.h"
#include "MediaSource.h"
#include "MediaSourcePrivateClient.h"
#include "PlatformTimeRanges.h"
#include "SourceBufferPrivate.h"
#include <ranges>
#include <wtf/Threading.h>

namespace WebCore {

bool MediaSourcePrivate::hasFutureTime(const MediaTime& currentTime) const
{
    return hasFutureTime(currentTime, futureDataThreshold());
}

bool MediaSourcePrivate::hasFutureTime() const
{
    if (m_readyState.load() == MediaSourceReadyState::Closed)
        return false;
    auto threshold = timeIsProgressing() ? MediaTime::zeroTime() : futureDataThreshold();
    return hasFutureTime(currentTime(), threshold);
}

bool MediaSourcePrivate::hasFutureTime(const MediaTime& currentTime, const MediaTime& threshold) const
{
    if (currentTime >= duration())
        return false;

    auto ranges = buffered();
    MediaTime nearest = ranges.nearest(currentTime);
    if (abs(nearest - currentTime) > gapToleranceAtTime(currentTime))
        return false;

    size_t found = ranges.find(nearest);
    if (found == notFound)
        return false;

    MediaTime localEnd = ranges.end(found);

    if (localEnd == duration())
        return true;

    // https://html.spec.whatwg.org/multipage/media.html#dom-media-have_future_data
    // "Data for the immediate current playback position is available, as well as enough data
    // for the user agent to advance the current playback position in the direction of playback
    // at least a little without immediately reverting to the HAVE_METADATA state."
    // So we check if currentTime could progress further from its current value by at least one
    // video frame if paused, or if currentTime could go still progress.
    return localEnd - currentTime > threshold;
}

bool MediaSourcePrivate::hasBufferedTime(const MediaTime& time) const
{
    if (m_readyState.load() == MediaSourceReadyState::Closed)
        return false;

    if (time.isInvalid())
        return false;

    if (time > duration())
        return false;

    auto ranges = buffered();
    if (!ranges.length())
        return false;

    return abs(ranges.nearest(time) - time) <= gapToleranceAtTime(time);
}

bool MediaSourcePrivate::hasCurrentTime() const
{
    auto time = currentTime();
    if (hasBufferedTime(time))
        return true;
    // Per MSE 2 §presentation-start-time: the user agent may treat a current
    // playback position at or after time 0 and before the first buffered
    // range as covered, provided the first range starts within a small
    // window after presentation start. Affects readyState only;
    // HTMLMediaElement.buffered reported to JS is unchanged.
    return m_readyState.load() != MediaSourceReadyState::Closed && isWithinStartGapAllowance(time);
}

bool MediaSourcePrivate::isBuffered(const PlatformTimeRanges& ranges) const
{
    if (m_readyState.load() == MediaSourceReadyState::Closed)
        return false;

    return buffered().containWithEpsilon(ranges, [&](const MediaTime& time) {
        return gapToleranceAtTime(time);
    });
}

MediaSourcePrivate::MediaSourcePrivate(MediaSourcePrivateClient& client)
    : MediaSourcePrivate(client, WorkQueue::mainSingleton())
{
}

MediaSourcePrivate::MediaSourcePrivate(MediaSourcePrivateClient& client, WorkQueue& dispatcher)
    : m_readyState(MediaSourceReadyState::Closed)
    , m_dispatcher(dispatcher)
    , m_client(client)
{
}

MediaSourcePrivate::~MediaSourcePrivate() = default;

RefPtr<MediaSourcePrivateClient> MediaSourcePrivate::client() const
{
    return m_client.get();
}

MediaTime MediaSourcePrivate::duration() const
{
    Locker locker { m_lock };

    return m_duration;
}

Ref<MediaTimePromise> MediaSourcePrivate::waitForTarget(const SeekTarget& target)
{
    m_reenqueuePending = true;

    return invokeAsync(m_dispatcher, [weakThis = ThreadSafeWeakPtr { *this }, target]() -> Ref<MediaTimePromise> {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return MediaTimePromise::createAndReject(PlatformMediaError::SourceRemoved);
        assertIsCurrent(protectedThis->m_dispatcher.get());

        protectedThis->m_waitForTargetPromise.emplace(PlatformMediaError::Cancelled);
        Ref promise = protectedThis->m_waitForTargetPromise->promise();

        {
            Locker locker { protectedThis->m_lock };
            protectedThis->m_pendingSeekTarget = target;
        }

        protectedThis->tryCompleteWaitForTarget();

        if (protectedThis->m_waitForTargetPromise) {
            // There's no data at the seek target: run the SourceBuffer Monitoring algorithm so that
            // the readyState is lowered and a ManagedMediaSource resumes streaming, letting the
            // content be appended and this seek complete.
            if (RefPtr client = protectedThis->client())
                client->monitorSourceBuffers();
        }

        return promise;
    })->whenSettled(RunLoop::mainSingleton(), [weakThis = ThreadSafeWeakPtr { *this }](auto&& result) {
        RefPtr protectedThis = weakThis.get();
        if (!result && protectedThis)
            protectedThis->m_reenqueuePending = false;
        return MediaTimePromise::createAndSettle(WTF::move(result));
    });
}

void MediaSourcePrivate::cancelPendingWaitForTarget()
{
    ensureOnDispatcher([protectedThis = Ref { *this }] {
        assertIsCurrent(protectedThis->m_dispatcher.get());
        {
            Locker locker { protectedThis->m_lock };
            protectedThis->m_pendingSeekTarget.reset();
        }
        protectedThis->m_waitForTargetPromise.reset();
    });
}

bool MediaSourcePrivate::canCompleteWaitForTarget() const
{
    assertIsCurrent(m_dispatcher.get());
    MediaTime targetTime;
    {
        Locker locker { m_lock };
        if (!m_pendingSeekTarget)
            return false;
        targetTime = m_pendingSeekTarget->time;
    }
    return hasBufferedTime(targetTime);
}

void MediaSourcePrivate::completeWaitForTarget()
{
    assertIsCurrent(m_dispatcher.get());
    if (!m_waitForTargetPromise)
        return;

    SeekTarget target;
    {
        Locker locker { m_lock };
        if (!m_pendingSeekTarget)
            return;
        target = *std::exchange(m_pendingSeekTarget, std::nullopt);
    }
    auto producer = std::exchange(m_waitForTargetPromise, std::nullopt);

    // Pick the per-track seek time furthest from the target — mirrors
    // the prior MediaSource::completeSeek behaviour.
    auto seekTime = target.time;
    for (RefPtr sourceBuffer : m_activeSourceBuffers) {
        if (!sourceBuffer)
            continue;
        auto candidate = sourceBuffer->computeSeekTime(target);
        if (abs(target.time - candidate) > abs(target.time - seekTime))
            seekTime = candidate;
    }
    producer->resolve(seekTime);
}

void MediaSourcePrivate::tryCompleteWaitForTarget()
{
    assertIsCurrent(m_dispatcher.get());
    if (!m_waitForTargetPromise)
        return;
    if (canCompleteWaitForTarget())
        completeWaitForTarget();
}

Ref<GenericPromise> MediaSourcePrivate::reenqueueMediaForTime(const MediaTime& time)
{
    assertIsMainThread();

    auto process = [protectedThis = Ref { *this }, time] {
        assertIsCurrent(protectedThis->m_dispatcher.get());
        protectedThis->m_reenqueuePending = false;
        for (RefPtr sourceBuffer : protectedThis->m_activeSourceBuffers)
            sourceBuffer->reenqueueMediaForTime(time);
        return GenericPromise::createAndResolve();
    };
    if (m_dispatcher->isCurrent())
        return process();

    return invokeAsync(m_dispatcher, WTF::move(process));
}

void MediaSourcePrivate::removeSourceBuffer(SourceBufferPrivate& sourceBuffer)
{
    assertIsCurrent(m_dispatcher.get());

    if (auto it = m_bufferedRanges.find(&sourceBuffer); it != m_bufferedRanges.end()) {
        m_bufferedRanges.remove(it);
        updateBufferedRanges();
    }

    size_t pos = m_activeSourceBuffers.find(&sourceBuffer);
    if (pos != notFound) {
        m_activeSourceBuffers.removeAt(pos);
        notifyActiveSourceBuffersChanged();
    }

    m_tracksTypes.remove(&sourceBuffer);
    updateTracksType();

    {
        Locker locker { m_lock };
        ASSERT(m_sourceBuffers.contains(&sourceBuffer));
        m_sourceBuffers.removeFirst(&sourceBuffer);
    }
}

Vector<Ref<SourceBufferPrivate>> MediaSourcePrivate::sourceBuffers() const
{
    Locker locker { m_lock };
    return m_sourceBuffers.map([](auto& sourceBuffer) -> Ref<SourceBufferPrivate> {
        return *sourceBuffer;
    });
}

void MediaSourcePrivate::sourceBufferPrivateDidChangeActiveState(SourceBufferPrivate& sourceBuffer, bool active)
{
    assertIsCurrent(m_dispatcher.get());

    size_t position = m_activeSourceBuffers.find(&sourceBuffer);
    if (active && position == notFound) {
        m_activeSourceBuffers.append(&sourceBuffer);
        notifyActiveSourceBuffersChanged();
        return;
    }

    if (active || position == notFound)
        return;

    m_activeSourceBuffers.removeAt(position);
    notifyActiveSourceBuffersChanged();
}

bool MediaSourcePrivate::hasAudio() const
{
    return m_tracksCombinedTypes.load().contains(TrackInfoTrackType::Audio);
}

bool MediaSourcePrivate::hasVideo() const
{
    return m_tracksCombinedTypes.load().contains(TrackInfoTrackType::Video);
}

void MediaSourcePrivate::tracksTypeChanged(SourceBufferPrivate& sourceBuffer, TracksType type)
{
    assertIsCurrent(m_dispatcher.get());

    m_tracksTypes.set(&sourceBuffer, type);
    updateTracksType();
}

void MediaSourcePrivate::updateTracksType()
{
    assertIsCurrent(m_dispatcher.get());

    TracksType tracksCombinedTypes;
    for (auto type : m_tracksTypes.values())
        tracksCombinedTypes |= type;
    if (m_tracksCombinedTypes.exchange(tracksCombinedTypes) != tracksCombinedTypes) {
        ensureOnMainThread([weakThis = ThreadSafeWeakPtr { *this }] {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            if (RefPtr player = protectedThis->player())
                player->characteristicsFromMediaSourceChanged();
        });
    }
}

void MediaSourcePrivate::durationChanged(const MediaTime& duration)
{
    {
        Locker locker { m_lock };
        m_duration = duration;
    }
    // seekable also moved, but HTMLMediaElement::durationChanged() covers that for every engine.
    for (Ref sourceBuffer : sourceBuffers())
        sourceBuffer->setMediaSourceDuration(duration);
}

void MediaSourcePrivate::bufferedChanged(PlatformTimeRanges&& buffered)
{
    {
        Locker locker { m_lock };
        m_buffered = WTF::move(buffered);
    }
    notifySeekableRangesChanged();
}

// seekable is computed from m_duration, m_buffered and m_liveSeekable. Duration is handled by
// HTMLMediaElement::durationChanged(); the other two end up here. Must be called with m_lock
// released: ensureOnMainThread runs the lambda inline when already on the main thread, and
// seekable() takes the lock.
void MediaSourcePrivate::notifySeekableRangesChanged()
{
    ensureOnMainThread([weakThis = ThreadSafeWeakPtr { *this }] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        if (RefPtr player = protectedThis->player())
            player->seekableRangesFromMediaSourceChanged();
    });
}

void MediaSourcePrivate::trackBufferedChanged(SourceBufferPrivate& sourceBuffer, Vector<PlatformTimeRanges>&& ranges)
{
    assertIsCurrent(m_dispatcher);

    auto it = m_bufferedRanges.find(&sourceBuffer);
    if (it == m_bufferedRanges.end())
        m_bufferedRanges.add(&sourceBuffer, WTF::move(ranges));
    else
        it->value = WTF::move(ranges);
    updateBufferedRanges();
}

void MediaSourcePrivate::updateBufferedRanges()
{
    assertIsCurrent(m_dispatcher.get());

    // Recompute each active SourceBuffer's aggregate from its per-track ranges,
    // then run the HTMLMediaElement.buffered cross-buffer step on those.
    const bool ended = m_readyState.load() == MediaSourceReadyState::Ended;
    Vector<PlatformTimeRanges> activeRanges(m_activeSourceBuffers.size(), [&](size_t index) {
        assertIsCurrent(m_dispatcher.get());
        auto it = m_bufferedRanges.find(m_activeSourceBuffers[index].get());
        return it == m_bufferedRanges.end()
            ? PlatformTimeRanges { }
            : SourceBufferPrivate::computeBufferedRanges(it->value, ended);
    });

    auto newBuffered = MediaSourcePrivate::computeBufferedRanges(activeRanges, ended);

    // Aggregate audio-only buffered ranges across active SourceBuffers so
    // the canplaythrough gap policy can ask "does any audio bridge this
    // gap?" — see MediaSourcePrivate::gapToleranceAtTime.
    PlatformTimeRanges newAudioBuffered;
    for (RefPtr sourceBuffer : m_activeSourceBuffers) {
        if (sourceBuffer)
            newAudioBuffered.unionWith(sourceBuffer->audioBufferedRanges());
    }
    {
        Locker locker { m_lock };
        m_audioBuffered = WTF::move(newAudioBuffered);
    }

    if (isBufferedEqual(newBuffered))
        return;
    bufferedChanged(WTF::move(newBuffered));

    // Buffered ranges advanced — a previously-blocked waitForTarget may now be satisfiable.
    tryCompleteWaitForTarget();
}

PlatformTimeRanges MediaSourcePrivate::computeBufferedRanges(const Vector<PlatformTimeRanges>& activeRanges, bool ended)
{
    // 10.2 HTMLMediaElement Extensions - HTMLMediaElement's buffered
    // https://w3c.github.io/media-source/#htmlmediaelement-extensions-buffered

    // 1. If activeSourceBuffers.length equals 0 then return an empty TimeRanges
    //    object and abort these steps.
    if (activeRanges.isEmpty())
        return { };

    // 2. Let active ranges be the ranges returned by buffered for each
    //    SourceBuffer object in activeSourceBuffers.
    // 3. Let highest end time be the largest range end time in the active ranges.
    MediaTime highestEndTime = MediaTime::zeroTime();
    for (auto& ranges : activeRanges) {
        if (auto span = ranges.span(); !span.empty())
            highestEndTime = std::max(highestEndTime, span.back().end);
    }

    // Return an empty range if all ranges are empty.
    if (!highestEndTime)
        return { };

    // 4. Let intersection ranges equal a TimeRange object containing a single
    //    range from 0 to highest end time.
    PlatformTimeRanges buffered { MediaTime::zeroTime(), highestEndTime };

    // 5. For each SourceBuffer object in activeSourceBuffers run the following
    //    steps:
    for (auto& sourceRanges : activeRanges) {
        // 5.1 Let source ranges equal the ranges returned by the buffered
        //     attribute on the current SourceBuffer.
        // 5.2 If readyState is "ended", then set the end time on the last
        //     range in source ranges to highest end time.
        // 5.3 Let new intersection ranges equal the intersection between
        //     the intersection ranges and the source ranges.
        // 5.4 Replace the ranges in intersection ranges with the new
        //     intersection ranges.
        if (ended && sourceRanges.length()) {
            auto adjusted = sourceRanges;
            adjusted.add(adjusted.maximumBufferedTime(), highestEndTime);
            buffered.intersectWith(adjusted);
        } else
            buffered.intersectWith(sourceRanges);
    }

    return buffered;
}

PlatformTimeRanges MediaSourcePrivate::buffered() const
{
    Locker locker { m_lock };

    return m_buffered;
}

bool MediaSourcePrivate::hasBufferedData() const
{
    Locker locker { m_lock };

    return m_buffered.length();
}

bool MediaSourcePrivate::isBufferedEqual(const PlatformTimeRanges& other) const
{
    Locker locker { m_lock };

    return m_buffered == other;
}

MediaPlayer::ReadyState MediaSourcePrivate::mediaPlayerReadyState() const
{
    return m_mediaPlayerReadyState;
}

void MediaSourcePrivate::setMediaPlayerReadyState(MediaPlayer::ReadyState readyState)
{
    if (m_mediaPlayerReadyState == readyState)
        return;

    m_mediaPlayerReadyState = readyState;
    ensureOnMainThread([weakThis = ThreadSafeWeakPtr { *this }] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        if (RefPtr player = protectedThis->player())
            player->readyStateFromMediaSourceChanged();
    });
}

void MediaSourcePrivate::markEndOfStream(EndOfStreamStatus status)
{
    m_isEnded = true;
    if (status != EndOfStreamStatus::NoError)
        return;
    ensureOnMainThread([weakThis = ThreadSafeWeakPtr { *this }] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        if (RefPtr player = protectedThis->player())
            player->mediaSourceHasRetrievedAllData();
    });
}

PlatformTimeRanges MediaSourcePrivate::seekable() const
{
    MediaTime duration;
    PlatformTimeRanges buffered;
    PlatformTimeRanges liveSeekable;
    {
        Locker locker { m_lock };
        duration = m_duration;
        buffered = m_buffered;
        liveSeekable = m_liveSeekable;
    }

    // 6. HTMLMediaElement Extensions, seekable
    // W3C Editor's Draft 16 September 2016
    // https://rawgit.com/w3c/media-source/45627646344eea0170dd1cbc5a3d508ca751abb8/media-source-respec.html#htmlmediaelement-extensions

    // ↳ If duration equals NaN:
    // Return an empty TimeRanges object.
    if (duration.isInvalid())
        return PlatformTimeRanges::emptyRanges();

    // ↳ If duration equals positive Infinity:
    if (duration.isPositiveInfinite()) {
        // If live seekable range is not empty:
        if (liveSeekable.length()) {
            // Let union ranges be the union of live seekable range and the HTMLMediaElement.buffered attribute.
            buffered.unionWith(liveSeekable);
            // Return a single range with a start time equal to the earliest start time in union ranges
            // and an end time equal to the highest end time in union ranges and abort these steps.
            buffered.add(buffered.start(0), buffered.maximumBufferedTime());
            return buffered;
        }

        // If the HTMLMediaElement.buffered attribute returns an empty TimeRanges object, then return
        // an empty TimeRanges object and abort these steps.
        if (!buffered.length())
            return PlatformTimeRanges::emptyRanges();

        // Return a single range with a start time of 0 and an end time equal to the highest end time
        // reported by the HTMLMediaElement.buffered attribute.
        return PlatformTimeRanges { MediaTime::zeroTime(), buffered.maximumBufferedTime() };
    }

    // ↳ Otherwise:
    // Return a single range with a start time of 0 and an end time equal to duration.
    return PlatformTimeRanges { MediaTime::zeroTime(), duration };
}

void MediaSourcePrivate::setLiveSeekableRange(const PlatformTimeRanges& ranges)
{
    {
        Locker locker { m_lock };
        m_liveSeekable = ranges;
    }
    notifySeekableRangesChanged();
}

void MediaSourcePrivate::clearLiveSeekableRange()
{
    {
        Locker locker { m_lock };
        m_liveSeekable.clear();
    }
    notifySeekableRangesChanged();
}

const PlatformTimeRanges& MediaSourcePrivate::liveSeekableRange() const
{
    Locker locker { m_lock };

    IGNORE_CLANG_WARNINGS_BEGIN("thread-safety-reference-return")
    return m_liveSeekable;
    IGNORE_CLANG_WARNINGS_END
}

void MediaSourcePrivate::ensureOnDispatcher(Function<void()>&& function) const
{
    Ref dispatcher = m_dispatcher;
    if (dispatcher->isCurrent()) {
        function();
        return;
    }
    dispatcher->dispatch(WTF::move(function));
}

void MediaSourcePrivate::ensureOnDispatcherSync(NOESCAPE Function<void()>&& function) const
{
    if (m_dispatcher->isCurrent())
        function();
    else
        m_dispatcher->dispatchSync(WTF::move(function));
}

MediaTime MediaSourcePrivate::currentTime() const
{
    {
        Locker locker { m_lock };
        if (m_pendingSeekTarget)
            return m_pendingSeekTarget->time;
    }
    return platformCurrentTime();
}

MediaTime MediaSourcePrivate::platformCurrentTime() const
{
    if (RefPtr player = this->player())
        return player->currentOrPendingSeekTime();
    return MediaTime::zeroTime();
}

bool MediaSourcePrivate::timeIsProgressing() const
{
    if (RefPtr player = this->player())
        return player->timeIsProgressing();
    return false;
}

void MediaSourcePrivate::shutdown()
{
}

MediaTime MediaSourcePrivate::nextStallTime(const MediaTime& currentTime) const
{
    return nextStallTime(currentTime, buffered());
}

MediaTime MediaSourcePrivate::nextStallTime(const MediaTime& currentTime, const PlatformTimeRanges& ranges) const
{
    auto stallAtTime = duration();
    size_t index = ranges.find(currentTime);
    if (index == notFound)
        return stallAtTime;

    // Find the next gap (or end of media).
    auto remaining = ranges.span().subspan(index);
    for (size_t i = 0; i < remaining.size(); i++) {
        auto rangeEnd = remaining[i].end;
        if (i + 1 < remaining.size()) {
            if (remaining[i + 1].start - rangeEnd > gapToleranceAtTime(rangeEnd)) {
                stallAtTime = rangeEnd;
                break;
            }
            continue;
        }
        // Final range.
        if (rangeEnd > currentTime)
            stallAtTime = rangeEnd;
        break;
    }
    return stallAtTime;
}

MediaTime MediaSourcePrivate::gapToleranceAtTime(const MediaTime& time, std::optional<TrackID> excluded) const
{
    // Start-of-stream allowance: gap is before the first buffered range and
    // close to presentation start time.
    if (isWithinStartGapAllowance(time))
        return startGapAllowance();

    // Mid-stream: widen to audioCoveredGapTolerance() when an audio track
    // bridges the gap, otherwise midStreamGapTolerance().
    //
    // When called with an `excluded` track the caller is on the dispatcher
    // (TrackBuffer's IsCoveredByOtherTracks lambda runs from
    // SourceBufferPrivate methods that assert dispatcher); walk
    // m_activeSourceBuffers directly.
    if (excluded) {
        assertIsCurrent(m_dispatcher.get());
        for (RefPtr sourceBuffer : m_activeSourceBuffers) {
            if (sourceBuffer && sourceBuffer->isAudioBufferedAt(time, *excluded))
                return audioCoveredGapTolerance();
        }
        return midStreamGapTolerance();
    }

    // Other callers read the cached audio union.
    Locker locker { m_lock };
    return m_audioBuffered.contain(time) ? audioCoveredGapTolerance() : midStreamGapTolerance();
}



bool MediaSourcePrivate::isWithinStartGapAllowance(const MediaTime& time) const
{
    // MSE 2 §presentation-start-time:
    // "For the purposes of determining if HTMLMediaElement's buffered contains
    // a TimeRanges that includes the current playback position, implementations
    // MAY choose to allow a current playback position at or after presentation
    // start time and before the first TimeRanges to play the first TimeRanges
    // if that TimeRanges starts within a reasonably short time, like 1 second,
    // after presentation start time. This allowance accommodates the reality
    // that muxed streams commonly do not begin all tracks precisely at
    // presentation start time. Implementations MUST report the actual buffered
    // range, regardless of this allowance."
    if (time < MediaTime::zeroTime() || time >= startGapAllowance())
        return false;
    auto ranges = buffered();
    if (!ranges.length())
        return false;
    return ranges.start(0) <= startGapAllowance() && time < ranges.start(0);
}

} // namespace WebCore

#endif
