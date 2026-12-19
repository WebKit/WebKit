/*
 * This file is part of the select element renderer in WebCore.
 *
 * Copyright (C) 2006-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2014 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "RenderBlockFlow.h"

namespace WebCore {

class HTMLSelectElement;

// A <select> shown as a list box with its default appearance: a scroll container of its options and optgroups,
// as tall as its preferred number of rows.
class RenderListBox final : public RenderBlockFlow {
    WTF_MAKE_TZONE_ALLOCATED(RenderListBox);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderListBox);
    friend class RenderTreeUpdater;
public:
    // The state of the <select> that the list box is sized with. RenderTreeUpdater transfers it.
    struct SelectState {
        unsigned size { 0 };

        bool operator==(const SelectState&) const = default;
    };

    RenderListBox(HTMLSelectElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderListBox();

    const SelectState& selectState() const LIFETIME_BOUND { return m_selectState; }
    NODELETE HTMLSelectElement& selectElement() const;

private:
    void element() const = delete;

    ASCIILiteral renderName() const override { return "RenderListBox"_s; }

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidths() const override;
    LogicalExtentComputedValues computeLogicalHeight(LayoutUnit logicalHeight, LayoutUnit logicalTop) const override;

    void setSelectState(SelectState&&);
#if ASSERT_ENABLED
    // Whether the state matches the <select>, unless an update is pending.
    bool selectStateIsCurrent() const;
#endif

    std::optional<LayoutUnit> rowsLogicalHeight() const;

    SelectState m_selectState;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderListBox, isRenderListBox())
