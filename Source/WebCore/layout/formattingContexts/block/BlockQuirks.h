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

#include "AdjoiningMargins.h"
#include "LayoutUnit.h"
#include "WritingMode.h"
#include <optional>
#include <wtf/CheckedRef.h>
#include <wtf/Vector.h>

namespace WebCore {

class RenderBox;

namespace Layout {

class BoxGeometry;
struct ConstraintsForBlockContent;

// Quirks mode block layout where it differs from the spec.
class BlockQuirks {
public:
    // The body drops the quirky margins of its children, the user agent's default margins like p's, at its block-start and block-end sides.
    static bool isQuirkContainer(const RenderBox&);
    // "The body element fills the html element quirk" (Quirks Mode Standard §3.7): its border box fills the content box of its parent less its margins, its collapsed ones here rather than only its own.
    static LayoutUnit bodyFillingBorderBoxBlockSize(LayoutUnit collapsedBlockStartMargin, LayoutUnit collapsedBlockEndMargin, const ConstraintsForBlockContent&);
    // The block-end margins of its children that collapse with its own count too.
    static LayoutUnit bodyFillingContentBoxBlockSize(const BoxGeometry&, const AdjoiningMargins& collapsedBlockStartMargins, AdjoiningMargins childrenBlockEndMargins, const ConstraintsForBlockContent&);
    // "The percentage height calculation quirk" (Quirks Mode Standard §3.5): the percentage block sizes of the children of a box with an auto block size resolve against its containing block's, less its margins, border and padding when it is the body or the root element, and within its min and max block sizes when it is the body that fills the root element.
    static std::optional<LayoutUnit> contentBoxBlockSizeForPercentages(const RenderBox&, const BoxGeometry&, const ConstraintsForBlockContent&, WritingMode);
};

// Quirks mode margin collapsing: at the block-start side of a quirk container, until content in it separates margins, the margins of its children are kept here, apart from the adjoining margins.
class QuirkContainerMargins {
public:
    // Whether the margins that are not zero are all quirky.
    enum class NonZeroMargins : uint8_t { None, AllQuirky, NotAllQuirky };

    class BoxQuirks {
    public:
        bool collapsedBlockStartMarginsAreQuirky() const { return m_collapsedBlockStartNonZeroMargins == NonZeroMargins::None ? m_blockStartMarginIsQuirky : m_collapsedBlockStartNonZeroMargins == NonZeroMargins::AllQuirky; }
        bool blockEndMarginIsQuirky() const { return m_blockEndMarginIsQuirky; }
        void addCollapsedBlockStartMargin(LayoutUnit, bool isQuirky);
        void addCollapsedBlockStartMargins(const BoxQuirks&);

    private:
        friend class QuirkContainerMargins;
        NonZeroMargins m_collapsedBlockStartNonZeroMargins { NonZeroMargins::None };
        bool m_blockStartMarginIsQuirky { false };
        bool m_blockEndMarginIsQuirky { false };
        // m_endsWithQuirk before the box, which a box whose margins collapse through it leaves as it was.
        bool m_endsWithQuirkBefore { false };
    };

    explicit QuirkContainerMargins(const RenderBox& root);

    // Returns whether the block-start margin of the box collapses at the block-start side of the innermost quirk container, apart from the adjoining margins.
    bool addBlockStartMargin(const RenderBox&, BoxQuirks&, const RenderBox& parent, LayoutUnit);
    // The same for the block-end margin of a box whose margins collapse through it, which is quirky when the margins that collapse with its block-start edge are.
    bool addCollapsedThroughBlockEndMargin(const BoxQuirks&, LayoutUnit);
    // Returns whether the margins that collapse with it are quirky.
    bool addBlockEndMargin(const BoxQuirks&, LayoutUnit, bool collapsesWithChildren, const AdjoiningMargins&);
    // A quirk container drops the margins that collapse with the block-start edge of a child when they are all quirky.
    static bool dropsCollapsedBlockStartMargins(const BoxQuirks&, const RenderBox& parent);
    // A quirk container ends its own block-start side if content did not. When every child collapsed through, it keeps their margins.
    void endBlockContainer(const RenderBox&, AdjoiningMargins&);
    // Ends the block-start sides of the quirk containers around the box.
    void separateMargins(const RenderBox&, AdjoiningMargins&);
    AdjoiningMargins blockStartSidesMargins() const;
    // A quirk container leaves a quirky block-end margin of its last child out of its content.
    bool leavesOutLastChildBlockEndMargin(const RenderBox&) const;

private:
    struct MarginsWithQuirk {
        void add(LayoutUnit, bool isQuirky);
        bool areQuirky() const { return nonZeroMargins != NonZeroMargins::NotAllQuirky; }

        AdjoiningMargins margins;
        NonZeroMargins nonZeroMargins { NonZeroMargins::None };
    };
    enum class BlockStartSideEnd : bool { AtContent, AtBlockEnd };
    // When the margins of the children collapse with the quirk container's own block-start margin, the quirky ones of each child are dropped. Otherwise they are all dropped when the last child with margins has quirky ones, and the children whose margins collapse through them are placed below all of them. The ones it keeps go to the child of the quirk container around it, if it is at its block-start side too.
    struct BlockStartSide {
        void endChild();
        // The margins it adds to the ones around its quirk container.
        AdjoiningMargins end(BlockStartSideEnd);

        CheckedRef<const RenderBox> quirkContainer;
        AdjoiningMargins childrenMargins;
        // The margins that collapse with the block-start edge of the current child.
        MarginsWithQuirk childMargins;
        bool lastMarginsAreQuirky { false };
        bool marginsCollapseWithQuirkContainer { true };
    };

    static void addNonZeroMargins(NonZeroMargins&, NonZeroMargins);
    static void addQuirk(NonZeroMargins&, LayoutUnit, bool isQuirky);
    static void addInnerQuirkContainerMargins(MarginsWithQuirk& childMargins, const AdjoiningMargins&);
    bool isInnermostQuirkContainerAtBlockStartSide(const RenderBox&) const;
    void endInnermostBlockStartSide(BlockStartSideEnd, AdjoiningMargins&);
    void endBlockStartSides(AdjoiningMargins&);

    // Whether the margin after the last box that did not collapse through is quirky.
    bool m_endsWithQuirk { false };
    // From the outermost quirk container to the innermost one.
    Vector<BlockStartSide, 1> m_blockStartSides;
};

}
}
