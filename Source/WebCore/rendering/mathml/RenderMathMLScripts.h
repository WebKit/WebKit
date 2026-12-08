/*
 * Copyright (C) 2010 Alex Milowski (alex@milowski.com). All rights reserved.
 * Copyright (C) 2013 The MathJax Consortium.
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

#include "MathMLScriptsElement.h"
#include "RenderMathMLRow.h"

namespace WebCore {

class RenderTreeUpdater;

// Render a base with scripts.
class RenderMathMLScripts : public RenderMathMLRow {
    WTF_MAKE_TZONE_ALLOCATED(RenderMathMLScripts);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderMathMLScripts);
    friend class RenderTreeUpdater;
public:
    RenderMathMLScripts(Type, MathMLScriptsElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderMathMLScripts();

    struct ScriptShifts {
        MathMLElement::Length subscriptShift;
        MathMLElement::Length superscriptShift;

        bool operator==(const ScriptShifts&) const = default;
    };

    CheckedPtr<RenderMathMLOperator> unembellishedOperator() const final;

protected:
    bool isRenderMathMLScripts() const override { return true; }
    ASCIILiteral renderName() const override { return "RenderMathMLScripts"_s; }
    NODELETE MathMLScriptsElement::ScriptType scriptType() const;
    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidthContributions() override;
    void layoutBlock(RelayoutChildren, LayoutUnit pageLogicalHeight = 0_lu) override;

private:
    void setScriptShifts(const ScriptShifts&);

    NODELETE MathMLScriptsElement& element() const;
    std::optional<LayoutUnit> firstLineBaseline() const final;
    struct ReferenceChildren {
        const CheckedPtr<RenderBox> base;
        const CheckedPtr<RenderBox> prescriptDelimiter;
        const CheckedPtr<RenderBox> firstPostScript;
        const CheckedPtr<RenderBox> firstPreScript;
    };
    NODELETE std::optional<ReferenceChildren> validateAndGetReferenceChildren() const;
    LayoutUnit spaceAfterScript();
    LayoutUnit italicCorrection(const ReferenceChildren&);
    struct VerticalParameters {
        LayoutUnit subscriptShiftDown;
        LayoutUnit superscriptShiftUp;
        LayoutUnit subscriptBaselineDropMin;
        LayoutUnit superScriptBaselineDropMax;
        LayoutUnit subSuperscriptGapMin;
        LayoutUnit superscriptBottomMin;
        LayoutUnit subscriptTopMax;
        LayoutUnit superscriptBottomMaxWithSubscript;
    };
    VerticalParameters verticalParameters() const;
    struct VerticalMetrics {
        LayoutUnit subShift;
        LayoutUnit supShift;
        LayoutUnit ascent;
        LayoutUnit descent;
    };
    VerticalMetrics verticalMetrics(const ReferenceChildren&);

    ScriptShifts m_scriptShifts;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderMathMLScripts, isRenderMathMLScripts())

#endif // ENABLE(MATHML)
