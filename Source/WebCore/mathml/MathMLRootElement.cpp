/*
 * Copyright (C) 2017 Igalia S.L. All rights reserved.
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
#include "MathMLRootElement.h"

#if ENABLE(MATHML)

#include "ContainerNodeInlines.h"
#include "JSMathMLElement.h"
#include "RenderMathMLRoot.h"
#include "RenderObjectInlines.h"
#include "StyleComputedStyle.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(MathMLRootElement, MathMLElement);

using namespace MathMLNames;

NODELETE static RootType rootTypeOf(const QualifiedName& tagName)
{
    if (tagName.matches(msqrtTag))
        return RootType::SquareRoot;
    ASSERT(tagName.matches(mrootTag));
    return RootType::RootWithIndex;
}

inline MathMLRootElement::MathMLRootElement(const QualifiedName& tagName, Document& document)
    : MathMLRowElement(tagName, document)
    , m_rootType(rootTypeOf(tagName))
{
}

MathMLRootElement& MathMLRootElement::create(const QualifiedName& tagName, Document& document)
{
    return *new MathMLRootElement(tagName, document);
}

RenderPtr<RenderElement> MathMLRootElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    ASSERT(hasTagName(msqrtTag) || hasTagName(mrootTag));
    return createRenderer<RenderMathMLRoot>(*this, WTF::move(style));
}

void MathMLRootElement::childrenChanged(const ChildChange& change)
{
    MathMLRowElement::childrenChanged(change);

    if (CheckedPtr rootRenderer = dynamicDowncast<RenderMathMLRoot>(this->renderer())) {
        rootRenderer->resetRadicalOperator();
        rootRenderer->setNeedsLayoutAndInvalidateContentLogicalWidths();
    }
}

}

#endif // ENABLE(MATHML)
