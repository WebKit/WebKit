/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#include "GridTypeAliases.h"
#include "LayoutIntegrationGridContent.h"
#include "LayoutState.h"
#include <wtf/CheckedPtr.h>

namespace WTF {
class TextStream;
}

namespace WebCore {

class RenderGrid;

namespace Layout {
class ElementBox;
struct GridContainerBaselines;
struct GridLayoutConstraints;
struct UsedTrackPositions;
}

namespace LayoutIntegration {

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(LayoutIntegration_GridLayout);

class GridLayout {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(GridLayout, LayoutIntegration_GridLayout);
public:
    GridLayout(RenderGrid&);
    ~GridLayout();

    void updateFormattingContextGeometries();

    void layout();

    static void invalidateFormattingContextRootRenderer(RenderGrid&);

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicWidths();

    std::optional<LayoutUnit> firstLineBaseline() const
    {
        ASSERT(m_hasUpdatedGridContent);
        return m_gridContent.firstBaseline;
    }
    std::optional<LayoutUnit> lastLineBaseline() const
    {
        ASSERT(m_hasUpdatedGridContent);
        return m_gridContent.lastBaseline;
    }

    friend WTF::TextStream& operator<<(WTF::TextStream&, const GridLayout&);

private:
    using GridItemBorderBoxRects = Vector<LayoutRect, 4>;
    GridItemBorderBoxRects gridItemBorderBoxRects() const;

    void updateGridContent(const Layout::GridContainerBaselines&);
    void updateGridItemRenderers(const GridItemBorderBoxRects& previousGridItemRects);
    void updateFormattingContextRootRendererBeforeLayout();
    void clearGridItemGridAreas();
    void updateGridItemGridAreas(const Layout::UsedTrackPositions&, const Layout::GridItemRects&);
    void updateOverridingSizesForStretchedGridItems(const Layout::GridItemRects&);
    void updateFormattingContextRootRenderer(LayoutUnit usedBlockContentSize, const Layout::GridItemRects&, size_t autoRepeatColumnsCount, size_t autoRepeatRowsCount, size_t leadingImplicitColumnsCount, size_t leadingImplicitRowsCount, const BitVector& collapsedColumnTracks, const BitVector& collapsedRowTracks);
    void layoutOutOfFlowBoxes(const Layout::UsedTrackPositions&);
    void updateOverflow(RenderGrid&);
    void populateGridPositionsForOutOfFlowLayout(const Layout::UsedTrackPositions&);

    const Layout::ElementBox& gridBox() const LIFETIME_BOUND { return *m_gridBox; }
    Layout::ElementBox& gridBox() LIFETIME_BOUND { return *m_gridBox; }

    const RenderGrid& gridBoxRenderer() const { return downcast<RenderGrid>(*m_gridBox->rendererForIntegration()); }
    RenderGrid& gridBoxRenderer() { return downcast<RenderGrid>(*m_gridBox->rendererForIntegration()); }

    Layout::LayoutState& layoutState() LIFETIME_BOUND { return m_layoutState; }
    const Layout::LayoutState& layoutState() const LIFETIME_BOUND { return m_layoutState; }

    const CheckedPtr<Layout::ElementBox> m_gridBox;
    CheckedRef<Layout::LayoutState> m_layoutState;
    GridContent m_gridContent;
#if ASSERT_ENABLED
    bool m_hasUpdatedGridContent { false };
#endif
};

WTF::TextStream& operator<<(WTF::TextStream&, const GridLayout&);

} // namespace LayoutIntegration

} // namespace WebCore
