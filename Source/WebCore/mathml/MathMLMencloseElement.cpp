/*
 * Copyright (C) 2014 Gurpreet Kaur (k.gurpreet@samsung.com). All rights reserved.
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

#include "config.h"
#include "MathMLMencloseElement.h"

#if ENABLE(MATHML)

#include "ElementInlines.h"
#include "JSMathMLElement.h"
#include "MathMLNames.h"
#include "RenderMathMLMenclose.h"
#include "SpaceSplitString.h"
#include "StyleComputedStyle.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(MathMLMencloseElement, MathMLElement);

using namespace MathMLNames;

MathMLMencloseElement::MathMLMencloseElement(const QualifiedName& tagName, Document& document)
    : MathMLRowElement(tagName, document)
{
}

MathMLMencloseElement& MathMLMencloseElement::create(const QualifiedName& tagName, Document& document)
{
    return *new MathMLMencloseElement(tagName, document);
}

RenderPtr<RenderElement> MathMLMencloseElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    return createRenderer<RenderMathMLMenclose>(*this, WTF::move(style));
}

static uint16_t notationFlagsForName(StringView notation)
{
    using enum MathMLMencloseElement::MencloseNotationFlag;
    if (notation == "longdiv"_s)
        return LongDiv;
    if (notation == "roundedbox"_s)
        return RoundedBox;
    if (notation == "circle"_s)
        return Circle;
    if (notation == "left"_s)
        return Left;
    if (notation == "right"_s)
        return Right;
    if (notation == "top"_s)
        return Top;
    if (notation == "bottom"_s)
        return Bottom;
    if (notation == "updiagonalstrike"_s)
        return UpDiagonalStrike;
    if (notation == "downdiagonalstrike"_s)
        return DownDiagonalStrike;
    if (notation == "verticalstrike"_s)
        return VerticalStrike;
    if (notation == "horizontalstrike"_s)
        return HorizontalStrike;
    if (notation == "updiagonalarrow"_s)
        return UpDiagonalArrow;
    if (notation == "phasorangle"_s)
        return PhasorAngle;
    if (notation == "box"_s)
        return Left | Right | Top | Bottom;
    if (notation == "actuarial"_s)
        return Right | Top;
    if (notation == "madruwb"_s)
        return Right | Bottom;
    return 0;
}

uint16_t MathMLMencloseElement::notationFlags() const
{
    if (!hasAttributeWithoutSynchronization(notationAttr))
        return LongDiv; // The default value is longdiv.
    // We parse the list of whitespace-separated notation names.
    uint16_t flags = 0;
    for (auto& notation : SpaceSplitString { attributeWithoutSynchronization(notationAttr), SpaceSplitString::ShouldFoldCase::No })
        flags |= notationFlagsForName(notation);
    return flags;
}

String MathMLMencloseElement::supportedNotations() const
{
    if (!hasAttributeWithoutSynchronization(notationAttr))
        return "longdiv"_s;

    const auto notations = [&] {
        Vector<AtomString> result;
        for (auto& notation : SpaceSplitString { attributeWithoutSynchronization(notationAttr), SpaceSplitString::ShouldFoldCase::No }) {
            if (notationFlagsForName(notation))
                result.appendIfNotContains(notation);
        }
        return result;
    }();

    StringBuilder builder;
    for (const auto& notation : notations) {
        if (!builder.isEmpty())
            builder.append(' ');
        builder.append(notation);
    }
    return builder.toString();
}

void MathMLMencloseElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (name == notationAttr)
        invalidateRendererState();

    MathMLRowElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

}
#endif // ENABLE(MATHML)
