/*
 * Copyright (C) 2006, 2007, 2009 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies).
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

#include "HTMLInputElement.h"
#include "RenderTextControl.h"

namespace WebCore {
class RenderTextControlInnerBlock;

namespace Paint {
class FormControlHitTester;
}

class RenderTextControlSingleLine : public RenderTextControl {
    WTF_MAKE_TZONE_ALLOCATED(RenderTextControlSingleLine);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderTextControlSingleLine);
    friend class Paint::FormControlHitTester;
public:
    RenderTextControlSingleLine(Type, HTMLInputElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderTextControlSingleLine();

    bool innerTextElementHasNonVisibleOverflow() const;

    void setSizeInCharacters(size_t, bool sizeIncludesDecoration);
    void setIsNumberField(bool isNumberField) { m_isNumberField = isNumberField; }
    bool isNumberField() const { return m_isNumberField; }
    void setHasAutofillStrongPasswordButton(bool);

    RenderBox* containerRenderer() const;
    RenderBox* innerBlockRenderer() const;
    RenderBox* autoFillButtonRenderer() const;
    RenderBox* spinButtonRenderer() const;
    void setContainerRenderer(RenderBox&);
    void setInnerBlockRenderer(RenderBox&);
    void setAutoFillButtonRenderer(RenderBox&);
    void setSpinButtonRenderer(RenderBox&);

    virtual LayoutUnit decorationWidth(LayoutUnit inputWidth) const;

protected:
    NODELETE HTMLInputElement& inputElement() const;

private:
    void textFormControlElement() const = delete;

    bool hasControlClip() const override;
    LayoutRect controlClipRect(const LayoutPoint&) const override;

    void layout() override;

    void autoscroll(const IntPoint&) override;

    // Subclassed to forward to our inner div.
    int scrollLeft() const override;
    int scrollTop() const override;
    int scrollWidth() const override;
    int scrollHeight() const override;
    void setScrollLeft(int, const ScrollPositionChangeOptions&) override;
    void setScrollTop(int, const ScrollPositionChangeOptions&) override;
    void setScrollPosition(const ScrollPosition&, const ScrollPositionChangeOptions&) override;
    bool scroll(ScrollDirection, ScrollGranularity, unsigned stepCount = 1, Element** stopElement = nullptr, RenderBox* startBox = nullptr, const IntPoint& wheelEventAbsolutePoint = IntPoint()) final;
    bool logicalScroll(ScrollLogicalDirection, ScrollGranularity, unsigned stepCount = 1, Element** stopElement = nullptr) final;

    int textBlockWidth() const;
    float getAverageCharWidth() override;
    LayoutUnit preferredContentLogicalWidth(float charWidth) const override;
    LayoutUnit computeControlLogicalHeight(LayoutUnit lineHeight, LayoutUnit nonContentHeight) const override;

    SingleThreadWeakPtr<RenderBox> m_containerRenderer;
    SingleThreadWeakPtr<RenderBox> m_innerBlockRenderer;
    SingleThreadWeakPtr<RenderBox> m_autoFillButtonRenderer;
    SingleThreadWeakPtr<RenderBox> m_spinButtonRenderer;

    size_t m_sizeInCharacters { 0 };
    bool m_sizeIncludesDecoration { false };
    bool m_isNumberField { false };
    bool m_hasAutofillStrongPasswordButton { false };
};

// ----------------------------

class RenderTextControlInnerBlock final : public RenderBlockFlow {
    WTF_MAKE_TZONE_ALLOCATED(RenderTextControlInnerBlock);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderTextControlInnerBlock);
public:
    RenderTextControlInnerBlock(Element&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderTextControlInnerBlock();

    bool requiresLayerForScreenCaptureProtection() const { return m_requiresLayerForScreenCaptureProtection; }
    bool shouldHideFromScreenCapture() const { return m_shouldHideFromScreenCapture; }
    void setScreenCaptureProtection(bool requiresLayer, bool shouldHide);
    void setIsInStrongPasswordField(bool isInStrongPasswordField) { m_isInStrongPasswordField = isInStrongPasswordField; }

private:
    bool hasLineIfEmpty() const override { return true; }
    bool canBeProgramaticallyScrolled() const override { return !m_isInStrongPasswordField; }

    bool m_requiresLayerForScreenCaptureProtection { false };
    bool m_shouldHideFromScreenCapture { false };
    bool m_isInStrongPasswordField { false };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderTextControlSingleLine, isRenderTextControlSingleLine())
SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderTextControlInnerBlock, isRenderTextControlInnerBlock())
