/*
 * Copyright (C) 2009 Alex Milowski (alex@milowski.com). All rights reserved.
 * Copyright (C) 2010 François Sausset (sausset@gmail.com). All rights reserved.
 * Copyright (C) 2016 Igalia S.L.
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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(MATHML)

#include "MathMLFractionElement.h"
#include "RenderMathMLRow.h"

namespace WebCore {

class MathMLFractionElement;
class RenderTreeUpdater;

namespace Paint {
class MathMLPainter;
}

class RenderMathMLFraction final : public RenderMathMLRow {
    WTF_MAKE_TZONE_ALLOCATED(RenderMathMLFraction);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderMathMLFraction);
    friend class Paint::MathMLPainter;
    friend class RenderTreeUpdater;
public:
    RenderMathMLFraction(MathMLFractionElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderMathMLFraction();

    struct Attributes {
        MathMLElement::Length lineThickness;
        MathMLFractionElement::FractionAlignment numeratorAlignment { MathMLFractionElement::FractionAlignment::Center };
        MathMLFractionElement::FractionAlignment denominatorAlignment { MathMLFractionElement::FractionAlignment::Center };

        bool operator==(const Attributes&) const = default;
    };

    LayoutUnit defaultLineThickness() const;
    LayoutUnit lineThickness() const;
    float relativeLineThickness() const;

private:
    void setAttributes(const Attributes&);

    ASCIILiteral renderName() const final { return "RenderMathMLFraction"_s; }

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidthContributions() final;
    void layoutBlock(RelayoutChildren, LayoutUnit pageLogicalHeight = 0_lu) final;
    std::optional<LayoutUnit> firstLineBaseline() const final;
    CheckedPtr<RenderMathMLOperator> unembellishedOperator() const final;
    bool isMathContentCentered() const final { return true; }

    NODELETE bool isValid() const;
    NODELETE RenderBox& numerator() const;
    NODELETE RenderBox& denominator() const;
    LayoutUnit horizontalOffset(RenderBox&, MathMLFractionElement::FractionAlignment) const;
    struct FractionParameters {
        LayoutUnit numeratorShiftUp;
        LayoutUnit denominatorShiftDown;
    };
    FractionParameters fractionParameters() const;
    FractionParameters stackParameters() const;
    LayoutUnit fractionAscent() const;

    Attributes m_attributes;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderMathMLFraction, isRenderMathMLFraction())

#endif // ENABLE(MATHML)
