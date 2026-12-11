/*
 * Copyright (C) 2017-2026 Apple Inc. All rights reserved.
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

#include "config.h"
#include "RenderTreeBuilderFormControls.h"

#include "ContainerNodeInlines.h"
#include "HTMLInputElement.h"
#include "HTMLOptionElement.h"
#include "HTMLSelectElement.h"
#include "InputType.h"
#include "RenderBlockFlow.h"
#include "RenderBlockInlines.h"
#include "RenderButton.h"
#include "RenderImage.h"
#include "RenderMenuList.h"
#include "RenderTreeBuilderBlock.h"
#include "RenderTreeUpdaterGeneratedContent.h"
#include "SelectPopoverElement.h"
#include "Settings.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTreeBuilder::FormControls);

RenderTreeBuilder::FormControls::FormControls(RenderTreeBuilder& builder)
    : m_builder(builder)
{
}

void RenderTreeBuilder::FormControls::attach(RenderButton& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild)
{
    m_builder.blockBuilder().attach(findOrCreateParentForChild(parent), WTF::move(child), beforeChild);
}

RenderPtr<RenderObject> RenderTreeBuilder::FormControls::detach(RenderButton& parent, RenderObject& child, RenderTreeBuilder::WillBeDestroyed willBeDestroyed)
{
    CheckedPtr innerRenderer = parent.innerRenderer();
    if (!innerRenderer || &child == innerRenderer || child.parent() == &parent) {
        ASSERT(&child == innerRenderer || !innerRenderer);
        return m_builder.blockBuilder().detach(parent, child, willBeDestroyed);
    }
    return m_builder.detach(*innerRenderer, child, willBeDestroyed);
}

CheckedRef<RenderBlock> RenderTreeBuilder::FormControls::findOrCreateParentForChild(RenderButton& parent)
{
    CheckedPtr innerRenderer = parent.innerRenderer();
    if (innerRenderer)
        return innerRenderer.releaseNonNull();

    auto newStyle = Style::ComputedStyle::createAnonymousStyleWithDisplay(protect(parent.style()), Style::DisplayType::BlockFlow);
    parent.updateAnonymousChildStyle(newStyle);

    auto wrapper = createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, protect(parent.document()), WTF::move(newStyle));
    wrapper->initializeStyle();

    innerRenderer = wrapper.get();
    m_builder.blockBuilder().attach(parent, WTF::move(wrapper), nullptr);
    parent.setInnerRenderer(*innerRenderer);
    return innerRenderer.releaseNonNull();
}

void RenderTreeBuilder::FormControls::updateAfterDescendants(RenderElement& renderer)
{
    if (RefPtr inputElement = dynamicDowncast<HTMLInputElement>(renderer.element())) {
        if (inputElement->isCheckable())
            updatePseudoElement(PseudoElementType::Checkmark, renderer, renderer.style().usedAppearance());
        return;
    }

    if (RefPtr optionElement = dynamicDowncast<HTMLOptionElement>(renderer.element())) {
        RefPtr selectElement = optionElement->ownerSelectElement();
        if (!selectElement)
            return;

        RefPtr container = selectElement->optionContainer();
        CheckedPtr containerRenderer = container ? container->renderer() : nullptr;
        if (containerRenderer)
            updatePseudoElement(PseudoElementType::Checkmark, renderer, containerRenderer->style().usedAppearance(), PseudoElementPosition::FirstChild);

        return;
    }

    if (RefPtr select = dynamicDowncast<HTMLSelectElement>(renderer.element()); select && select->isDropdownBox(&renderer.style())) {
        updatePseudoElement(PseudoElementType::PickerIcon, renderer, renderer.style().usedAppearance());
        return;
    }
}

void RenderTreeBuilder::FormControls::updatePseudoElement(PseudoElementType type, RenderElement& renderer, StyleAppearance usedAppearance, PseudoElementPosition position)
{
    WeakPtr existingPseudoElement = renderer.pseudoElementRenderer(type);

    if (usedAppearance != StyleAppearance::Base && !existingPseudoElement)
        return;

    CheckedPtr pseudoStyle = renderer.style().pseudoElementStyle({ type });
    if (!pseudoStyle)
        return;

    auto shouldHavePseudoElementRenderer = [&] -> bool {
        return usedAppearance == StyleAppearance::Base && pseudoStyle->display() != Style::DisplayType::None;
    };

    if (!shouldHavePseudoElementRenderer()) {
        if (existingPseudoElement)
            // The renderer is destroyed by this call, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG m_builder.destroy(*existingPseudoElement);
        return;
    }

    RefPtr replacementImage = pseudoStyle->contentReplacementImage(renderer.document().settings());

    if (existingPseudoElement && existingPseudoElement->style().content() == pseudoStyle->content() && is<RenderImage>(*existingPseudoElement) == !!replacementImage) {
        CheckedRef pseudoElementRenderer = *existingPseudoElement;
        auto pseudoElementStyle = Style::ComputedStyle::clone(*pseudoStyle);
        pseudoElementRenderer->setStyle(WTF::move(pseudoElementStyle));
        RenderTreeUpdater::GeneratedContent::updateStyleForContentRenderers(pseudoElementRenderer, protect(pseudoElementRenderer->style()));
        return;
    }

    if (existingPseudoElement) {
        // The renderer is destroyed by this call, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG m_builder.destroy(*existingPseudoElement);
    }

    if (!renderer.canHaveChildren())
        return;

    Ref document = renderer.document();
    auto pseudoElementStyle = Style::ComputedStyle::clone(*pseudoStyle);

    RenderPtr<RenderBox> pseudoElement;
    if (replacementImage)
        pseudoElement = createRenderer<RenderImage>(RenderObject::Type::Image, document, WTF::move(pseudoElementStyle), replacementImage.get());
    else
        pseudoElement = createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, document, WTF::move(pseudoElementStyle));
    pseudoElement->initializeStyle();

    if (!renderer.isChildAllowed(*pseudoElement, protect(pseudoElement->style())))
        return;

    if (!replacementImage && pseudoElement->style().content().isData())
        RenderTreeUpdater::GeneratedContent::createContentRenderers(m_builder, *pseudoElement, protect(pseudoElement->style()), type);

    renderer.setPseudoElementRenderer(type, *pseudoElement.get());

    CheckedPtr beforeChild = position == PseudoElementPosition::FirstChild ? renderer.firstChild() : nullptr;
    m_builder.attach(renderer, WTF::move(pseudoElement), beforeChild);
}

} // namespace WebCore
