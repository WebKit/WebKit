/*
 * Copyright (C) 2014-2023 Apple Inc. All rights reserved.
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

#include "config.h"
#include "PlatformCAAnimationRemoteProperties.h"

#include <wtf/Borrow.h>
#include <wtf/text/TextStream.h>

namespace WebKit {

using namespace WebCore;

TextStream& operator<<(TextStream& ts, const PlatformCAAnimationRemoteProperties& animation)
{
    ts << "type="_s;
    ts << animation.animationType;
    ts << " keyPath="_s;
    ts << animation.keyPath;

    if (animation.beginTime)
        ts.dumpProperty("beginTime"_s, animation.beginTime);

    if (animation.duration)
        ts.dumpProperty("duration"_s, animation.duration);

    if (animation.timeOffset)
        ts.dumpProperty("timeOffset"_s, animation.timeOffset);

    ts.dumpProperty("repeatCount"_s, animation.repeatCount);

    if (animation.speed != 1)
        ts.dumpProperty("speed"_s, animation.speed);

    ts.dumpProperty("fillMode"_s, animation.fillMode);
    ts.dumpProperty("valueFunction"_s, animation.valueFunction);
    if (animation.timingFunction)
        ts.dumpProperty<const TimingFunction&>("timing function"_s, Ref { *animation.timingFunction });

    if (animation.autoReverses)
        ts.dumpProperty("autoReverses"_s, animation.autoReverses);

    if (!animation.removedOnCompletion)
        ts.dumpProperty("removedOnCompletion"_s, animation.removedOnCompletion);

    if (animation.additive)
        ts.dumpProperty("additive"_s, animation.additive);

    if (animation.reverseTimingFunctions)
        ts.dumpProperty("reverseTimingFunctions"_s, animation.reverseTimingFunctions);

    if (animation.hasExplicitBeginTime)
        ts.dumpProperty("hasExplicitBeginTime"_s, animation.hasExplicitBeginTime);

    ts << '\n';
    ts.increaseIndent();
    ts.writeIndent();
    ts << '(' << "keyframes"_s;
    ts.increaseIndent();

    size_t maxFrames = std::max(animation.keyValues.size(), animation.keyTimes.size());
    maxFrames = std::max(maxFrames, animation.timingFunctions.size());

    for (size_t i = 0; i < maxFrames; ++i) {
        ts << '\n';
        ts.writeIndent();
        ts << "(keyframe "_s << unsigned(i);
        if (i < animation.keyTimes.size())
            ts.dumpProperty("time"_s, borrow(animation.keyTimes)[i]);

        if (i < animation.timingFunctions.size())
            ts.dumpProperty<const TimingFunction&>("timing function"_s, protect(animation.timingFunctions[i]));

        if (i < animation.keyValues.size()) {
            ts.startGroup();
            ts << "value "_s;
            WTF::switchOn(borrow(animation.keyValues)[i],
                [&](const float number) { ts << "number="_s << number; },
                [&](const WebCore::Color color) { ts << "color="_s << color; },
                [&](const WebCore::FloatPoint3D point) { ts << "point="_s << point; },
                [&](const WebCore::TransformationMatrix matrix) { ts << "transform="_s << matrix; },
                [&](const Ref<WebCore::FilterOperation> filter) { ts << "filter="_s << filter; }
            );
            ts.endGroup();
        }
        ts << ')';
    }

    ts.decreaseIndent();
    ts.decreaseIndent();

    if (!animation.animations.isEmpty()) {
        ts << '\n';
        ts.increaseIndent();
        ts.writeIndent();
        ts << '(' << "animations"_s;
        ts.increaseIndent();

        for (auto& childAnimation : borrow(animation.animations)) {
            ts << '\n';
            ts.writeIndent();
            ts << "(animation "_s << childAnimation;
            ts << ')';
        }

        ts.decreaseIndent();
        ts.decreaseIndent();
    }

    return ts;
}

} // namespace WebKit
