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

#pragma once

#if USE(CG)

#include "IntPoint.h"
#include "IntRect.h"
#include "TileGridIdentifier.h"
#include "TiledBacking.h"
#include "Timer.h"
#include <wtf/CheckedPtr.h>
#include <wtf/MonotonicObjectIdentifier.h>
#include <wtf/ThreadSafeWeakPtr.h>

namespace WebCore {

class IOSurface;
class TileController;

enum class TileContentsGenerationType { };
using TileContentsGeneration = MonotonicObjectIdentifier<TileContentsGenerationType>;

struct TilePaintRequest {
    TileGridIdentifier gridIdentifier;
    TileIndex tileIndex;
    TileContentsGeneration generation;
    IntRect tileRect;
    float tilingScale { 1 };
    float deviceScaleFactor { 1 };
};

struct TilePaintResult {
    TilePaintRequest request;
    std::unique_ptr<IOSurface> surface;
};

enum class TilePaintOutcome : uint8_t { Dropped, Ready, ReadyAndVisible };

class TilePaintQueue final : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<TilePaintQueue, WTF::DestructionThread::Main> {
public:
    static Ref<TilePaintQueue> create(TileController& controller) { return adoptRef(*new TilePaintQueue(controller)); }
    ~TilePaintQueue();

    void invalidate();

    // Schedules once the current CA commit is done so that every dirty rect of the commit is applied first.
    void setNeedsScheduling();

    bool hasSwapDeadlinePassed() const { return m_hasSwapDeadlinePassed; }
    void didSwapTileContents();

    unsigned paintsInFlight() const { return m_paintsInFlight; }
    uint64_t paintCount() const { return m_paintCount; }

private:
    explicit TilePaintQueue(TileController&);

    void schedule();
    void enqueuePaint(TilePaintRequest&&, TilePainter&&);
    void didPaint(TilePaintResult&&);
    void swapDeadlineTimerFired();

    CheckedPtr<TileController> m_controller;
    Timer m_swapDeadlineTimer;
    unsigned m_paintsInFlight { 0 };
    uint64_t m_paintCount { 0 };
    bool m_hasPendingScheduling { false };
    bool m_hasSwapDeadlinePassed { false };
};

} // namespace WebCore

#endif // USE(CG)
