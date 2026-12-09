/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
 * Copyright (C) 2016 Igalia S.L. All rights reserved.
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
 *
 */

#include "config.h"
#include "MathMLFractionElement.h"

#if ENABLE(MATHML)

#include "ContainerNodeInlines.h"
#include "ElementInlines.h"
#include "JSMathMLElement.h"
#include "NodeName.h"
#include "RenderMathMLFraction.h"
#include "RenderObjectInlines.h"
#include "Settings.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(MathMLFractionElement, MathMLElement);

using namespace MathMLNames;

inline MathMLFractionElement::MathMLFractionElement(const QualifiedName& tagName, Document& document)
    : MathMLRowElement(tagName, document)
{
}

MathMLFractionElement& MathMLFractionElement::create(const QualifiedName& tagName, Document& document)
{
    return *new MathMLFractionElement(tagName, document);
}

MathMLElement::Length MathMLFractionElement::lineThickness() const
{
    auto& thickness = attributeWithoutSynchronization(linethicknessAttr);
    if (document().settings().coreMathMLEnabled())
        return parseMathMLLength(thickness, false);

    // The MathML3 recommendation states that "medium" is the default thickness.
    // However, it only states that "thin" and "thick" are respectively thiner and thicker.
    // The MathML in HTML5 implementation note suggests 50% and 200% and these values are also used in Gecko.
    if (equalLettersIgnoringASCIICase(thickness, "thin"_s))
        return { LengthType::UnitLess, .5f };
    if (equalLettersIgnoringASCIICase(thickness, "medium"_s))
        return { LengthType::UnitLess, 1.f };
    if (equalLettersIgnoringASCIICase(thickness, "thick"_s))
        return { LengthType::UnitLess, 2.f };
    return parseMathMLLength(thickness, true);
}

MathMLFractionElement::FractionAlignment MathMLFractionElement::fractionAlignment(const QualifiedName& name) const
{
    if (document().settings().coreMathMLEnabled())
        return FractionAlignment::Center;

    auto& value = attributeWithoutSynchronization(name);
    if (equalLettersIgnoringASCIICase(value, "left"_s))
        return FractionAlignment::Left;
    if (equalLettersIgnoringASCIICase(value, "right"_s))
        return FractionAlignment::Right;
    return FractionAlignment::Center;
}

MathMLFractionElement::FractionAlignment MathMLFractionElement::numeratorAlignment() const
{
    return fractionAlignment(numalignAttr);
}

MathMLFractionElement::FractionAlignment MathMLFractionElement::denominatorAlignment() const
{
    return fractionAlignment(denomalignAttr);
}

void MathMLFractionElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    switch (name.nodeName()) {
    case AttributeNames::linethicknessAttr:
    case AttributeNames::numalignAttr:
    case AttributeNames::denomalignAttr:
        invalidateRendererState();
        break;
    default:
        break;
    }

    MathMLElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

RenderPtr<RenderElement> MathMLFractionElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    ASSERT(hasTagName(MathMLNames::mfracTag));
    return createRenderer<RenderMathMLFraction>(*this, WTF::move(style));
}

}

#endif // ENABLE(MATHML)
