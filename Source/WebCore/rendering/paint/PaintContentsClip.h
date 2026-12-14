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

#include "PaintInfo.h"
#include <optional>

namespace WebCore {

class RenderBox;

namespace Paint {

// A box's overflow or control clip applies to its contents, not to its own background and outline. When the box
// clips, a phase that paints both is split: the box's own part is painted without the clip, the rest with it.
struct ContentsClipPhases {
    std::optional<PaintPhase> unclippedBefore;
    PaintPhase clipped;
    std::optional<PaintPhase> unclippedAfter;
};

constexpr ContentsClipPhases contentsClipPhases(PaintPhase phase)
{
    switch (phase) {
    case PaintPhase::ChildBlockBackground:
        return { PaintPhase::BlockBackground, PaintPhase::ChildBlockBackgrounds, std::nullopt };
    case PaintPhase::Outline:
        return { std::nullopt, PaintPhase::ChildOutlines, PaintPhase::SelfOutline };
    default:
        return { std::nullopt, phase, std::nullopt };
    }
}

// Painting leaves an overflow clip to the box's self-painting layer, the event region ignores the control clip, and hit
// testing includes the overlay scrollbars.
enum class ContentsClipUse : uint8_t { Painting, EventRegion, HitTesting };

bool clipsContents(const RenderBox&, ContentsClipUse);
LayoutRect contentsClipRect(const RenderBox&, const LayoutPoint& origin, ContentsClipUse, PaintPhase = PaintPhase::BlockBackground);

LayoutRect physicalVisualOverflowRect(const RenderBox&, const LayoutPoint& origin);

// Whether the box clips its contents in the phase.
bool hasContentsClip(const RenderBox&, PaintPhase);
void pushContentsClip(const RenderBox&, PaintInfo&, const LayoutPoint& paintOffset);
void popContentsClip(const RenderBox&, PaintInfo&);

// Calls paintPhase(paintInfo) for each part of the current phase, with the box's contents clip around the clipped part.
template<typename PaintPhaseFunction>
void paintWithContentsClip(const RenderBox& box, PaintInfo& paintInfo, const LayoutPoint& paintOffset, NOESCAPE const PaintPhaseFunction& paintPhase)
{
    auto phase = paintInfo.phase;
    if (!hasContentsClip(box, phase)) {
        paintPhase(paintInfo);
        return;
    }
    auto phases = contentsClipPhases(phase);
    if (phases.unclippedBefore) {
        paintInfo.phase = *phases.unclippedBefore;
        paintPhase(paintInfo);
    }
    paintInfo.phase = phases.clipped;
    pushContentsClip(box, paintInfo, paintOffset);
    paintPhase(paintInfo);
    popContentsClip(box, paintInfo);
    if (phases.unclippedAfter) {
        paintInfo.phase = *phases.unclippedAfter;
        paintPhase(paintInfo);
    }
    paintInfo.phase = phase;
}

} // namespace Paint
} // namespace WebCore
