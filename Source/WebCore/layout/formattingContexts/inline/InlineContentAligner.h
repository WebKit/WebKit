/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#include <WebCore/InlineDisplayContent.h>
#include <WebCore/InlineDisplayLine.h>
#include <WebCore/InlineLineRun.h>
#include <WebCore/LayoutUnits.h>

namespace WebCore::Layout {

class ElementBox;
class PlacedFloats;

class InlineContentAligner {
public:
    static InlineLayoutUnit applyTextAlignJustify(LineRunList&, InlineLayoutUnit spaceToDistribute, size_t hangingTrailingWhitespaceLength);

    static InlineLayoutUnit applyRubyAlign(RubyAlign, std::span<LineRun>, InlineLayoutUnit spaceToDistribute);

    // No value when align-content leaves the content where inline layout put it.
    static std::optional<LayoutUnit> alignContentOffset(const ElementBox& rootBox, LayoutUnit contentBoxLogicalHeight, LayoutUnit contentLogicalHeight);
    static void moveContentInBlockDirection(const ElementBox& rootBox, LayoutUnit offset, InlineDisplay::Content&, PlacedFloats&);

    enum class AdjustContentOnlyInsideRubyBase : bool { No, Yes };
    static void adjustRubyBaseContentWithAlignmentOffset(std::span<InlineDisplay::Box>, const HashMap<const Box*, InlineLayoutUnit>& alignmentOffsetList, InlineFormattingContext&);
    static void adjustAnnotationContentWithAlignmentOffset(std::span<InlineDisplay::Box>, InlineLayoutUnit alignmentOffset, InlineFormattingContext&);

private:
    NODELETE static InlineLayoutUnit applyExpansionOnRange(std::span<LineRun>, const ExpansionInfo&, InlineLayoutUnit spaceToDistribute);
};

}
