/*
 * Copyright (C) 2008 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/) 
 * Copyright (C) 2009 Apple Inc. All rights reserved.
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

#include "ContainerNodeInlines.h"
#include "HTMLTextAreaElement.h"
#include "RenderTextControl.h"

namespace WebCore {

class RenderTreeUpdater;

namespace Paint {
class FormControlHitTester;
}

class RenderTextControlMultiLine final : public RenderTextControl {
    WTF_MAKE_TZONE_ALLOCATED(RenderTextControlMultiLine);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderTextControlMultiLine);
    friend class Paint::FormControlHitTester;
    friend class RenderTreeUpdater;
public:
    RenderTextControlMultiLine(HTMLTextAreaElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderTextControlMultiLine();

    NODELETE HTMLTextAreaElement& textAreaElement() const;

private:
    void setColsAndRows(unsigned cols, unsigned rows);

    void element() const = delete;

    float getAverageCharWidth() override;
    LayoutUnit preferredContentLogicalWidth(float charWidth) const override;
    LayoutUnit computeControlLogicalHeight(LayoutUnit lineHeight, LayoutUnit nonContentHeight) const override;

    void layoutExcludedChildren(RelayoutChildren) override;

    unsigned m_cols { 0 };
    unsigned m_rows { 0 };
};

inline RenderTextControlMultiLine* HTMLTextAreaElement::renderer() const
{
    return downcast<RenderTextControlMultiLine>(HTMLTextFormControlElement::renderer());
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderTextControlMultiLine, isRenderTextControlMultiLine())
