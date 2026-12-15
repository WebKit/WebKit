/*
 * This file is part of the select element renderer in WebCore.
 *
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies).
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include "LayoutRect.h"
#include "RenderFlexibleBox.h"

namespace WebCore {

class HTMLSelectElement;

class RenderMenuList final : public RenderFlexibleBox {
    WTF_MAKE_TZONE_ALLOCATED(RenderMenuList);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderMenuList);
    friend class RenderTreeUpdater;
    friend class StyleChangeInvalidation;
public:
    // The state of the <select> that the menu list shows. RenderTreeUpdater transfers it.
    struct SelectState {
        // The labels the button can show, which determine its width.
        Vector<String> labels;
        // The label of a multiple select without a selection, which size containment uses.
        String labelWithoutOptions;
        bool isMultiple { false };

        bool operator==(const SelectState&) const = default;
    };

    RenderMenuList(HTMLSelectElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderMenuList();

    NODELETE HTMLSelectElement& selectElement() const;

    // CheckedPtr interface.
    uint32_t checkedPtrCount() const { return RenderFlexibleBox::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const { return RenderFlexibleBox::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const { RenderFlexibleBox::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const { RenderFlexibleBox::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() { RenderFlexibleBox::setDidBeginCheckedPtrDeletion(); }

    bool isMultiple() const
    {
        ASSERT(selectStateIsCurrent());
        return m_selectState.isMultiple;
    }
#if ASSERT_ENABLED
    // Whether the state matches the <select>, unless an update is pending.
    bool selectStateIsCurrent() const;
#endif

#if PLATFORM(WIN)
    LayoutUnit clientPaddingLeft() const;
    LayoutUnit clientPaddingRight() const;
#endif

    void updateFromElement() final;

private:
    void element() const = delete;

    LayoutRect controlClipRect(const LayoutPoint&) const override;
    bool hasControlClip() const override { return true; }
    bool canHaveGeneratedChildren() const override { return false; }

    ASCIILiteral renderName() const override { return "RenderMenuList"_s; }

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidths() const override;
    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidthContributions() override;


    bool hasLineIfEmpty() const override { return true; }

    std::optional<LayoutUnit> firstLineBaseline() const override { return RenderBlock::firstLineBaseline(); }

    void setSelectState(SelectState&&);
    void setOptionsChanged(bool changed) { m_needsOptionsWidthUpdate = changed; }
    void updateOptionsWidth();

    bool isFlexibleBoxImpl() const override { return true; }

    SelectState m_selectState;
    bool m_needsOptionsWidthUpdate;
    int m_optionsWidth;
    int m_widthWithoutOptions { 0 };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderMenuList, isRenderMenuList())
