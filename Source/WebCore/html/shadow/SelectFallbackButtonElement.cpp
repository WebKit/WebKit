/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "SelectFallbackButtonElement.h"

#include "AXObjectCache.h"
#include "ContainerNodeInlines.h"
#include "CSSValueKeywords.h"
#include "Document.h"
#include "HTMLOptionElement.h"
#include "HTMLSelectElement.h"
#include "JSHTMLDivElement.h"
#include "PlatformRenderTheme.h"
#include "RenderTheme.h"
#include "ResolvedStyle.h"
#include "ScriptDisallowedScope.h"
#include "ShadowRoot.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleKeyword+Mappings.h"
#include "StyleResolver.h"
#include "StyleTextAlign.h"
#include "Text.h"
#include "UserAgentParts.h"
#include <ranges>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(SelectFallbackButtonElement, HTMLDivElement);

// During style resolution computedStyle() would build on the old styles of the select and its ancestors.
static std::unique_ptr<Style::ComputedStyle> resolveOptionStyle(HTMLOptionElement& option, const HTMLSelectElement& select, const Style::ComputedStyle& selectStyle)
{
    Vector<Ref<Element>, 4> lineage;
    for (Element* element = &option; element && element != &select; element = element->parentElementInComposedTree())
        lineage.append(*element);

    GCKeepAliveRef document = option.document();
    std::unique_ptr<Style::ComputedStyle> style;
    CheckedPtr parentStyle = &selectStyle;
    for (auto& element : lineage | std::views::reverse) {
        auto elementStyle = document->styleForElementIgnoringPendingStylesheets(element, parentStyle.get());
        parentStyle = elementStyle.get();
        style = WTF::move(elementStyle);
    }
    return style;
}

SelectFallbackButtonElement& SelectFallbackButtonElement::create(Document& document)
{
    GCKeepAliveRef element = *new SelectFallbackButtonElement(document);
    ScriptDisallowedScope::EventAllowedScope scope { element };
    element->setUserAgentPart(UserAgentParts::fieldContent());
    element->appendChild(Text::create(document, "\n"_s));
    return element;
}

SelectFallbackButtonElement::SelectFallbackButtonElement(Document& document)
    : HTMLDivElement(document, TypeFlag::HasCustomStyleResolveCallbacks)
{
}

HTMLSelectElement& SelectFallbackButtonElement::selectElement() const
{
    return downcast<HTMLSelectElement>(*containingShadowRoot()->host());
}

void SelectFallbackButtonElement::updateText(HTMLOptionElement* selectedOption, int optionIndex)
{
    auto& selectElement = this->selectElement();

    if (optionIndex < 0)
        optionIndex = selectElement.selectedIndex();

    setText(selectElement.buttonText(HTMLSelectElement::ForAccessibility::No, selectedOption, optionIndex));
    invalidateStyle();
    selectElement.didUpdateActiveOption(optionIndex);
}

void SelectFallbackButtonElement::setText(const String& text)
{
    String textToUse = text.isEmpty() ? "\n"_s : text;
    GCKeepAliveRef textNode = downcast<Text>(*firstChild());
    if (textNode->data() == textToUse)
        return;
    textNode->setData(textToUse);

    // The accessibility value of a dropdown box can be the text of its button.
    GCKeepAliveRef selectElement = this->selectElement();
    if (CheckedPtr cache = document().existingAXObjectCache(); cache && selectElement->isDropdownBox())
        cache->deferMenuListValueChange(selectElement.ptr());
}

std::optional<Style::UnadjustedStyle> SelectFallbackButtonElement::resolveCustomStyle(const Style::ResolutionContext& resolutionContext, const Style::ComputedStyle* hostStyle)
{
    if (!hostStyle)
        return std::nullopt;

    auto elementStyle = resolveStyle(resolutionContext);
    CheckedRef style = *elementStyle.style;

    GCKeepAliveRef selectElement = this->selectElement();

    if (hostStyle->usedAppearance() == StyleAppearance::Base && selectElement->buttonElement()) {
        style->setDisplay(Style::DisplayType::None);
        return elementStyle;
    }

    auto hostTextAlign = hostStyle->textAlign();
    if (hostTextAlign == Style::TextAlign::Start)
        style->setTextAlign(hostStyle->writingMode().isBidiLTR() ? Style::TextAlign::Left : Style::TextAlign::Right);
    else if (hostTextAlign == Style::TextAlign::End)
        style->setTextAlign(hostStyle->writingMode().isBidiLTR() ? Style::TextAlign::Right : Style::TextAlign::Left);
    else
        style->setTextAlign(hostTextAlign);

    // Apply direction and unicodeBidi from the selected option for proper bidirectional text rendering.
    for (auto& item : selectElement->listItems()) {
        GCKeepAlivePtr option = dynamicDowncast<HTMLOptionElement>(item.get());
        if (!option || !option->selected())
            continue;

        auto optionStyle = resolveOptionStyle(*option, selectElement, *hostStyle);
        style->setDirection(optionStyle->writingMode().bidiDirection());
        style->setUnicodeBidi(optionStyle->unicodeBidi());
        break;
    }

    if (hostStyle->usedAppearance() != StyleAppearance::Base) {
        style->setFlexGrow(1);
        style->setFlexShrink(1);
        // min-width: 0; is needed for correct shrinking.
        style->setLogicalMinWidth(0_css_px);

        style->setMarginBefore(CSS::Keyword::Auto { });
        style->setMarginAfter(CSS::Keyword::Auto { });
        style->setAlignSelf(CSS::Keyword::FlexStart { });

        auto paddingBox = RenderTheme::singleton().popupInternalPaddingBox(*hostStyle, document().deviceScaleFactor());
        style->setPaddingBox(WTF::move(paddingBox));
    }

    return elementStyle;
}

} // namespace WebCore
