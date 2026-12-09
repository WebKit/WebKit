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
#include "SelectPopoverElement.h"

#include "AXObjectCache.h"
#include "Document.h"
#include "HTMLSelectElement.h"
#include "JSHTMLDivElement.h"
#include "NodeDocument.h"
#include "PopoverData.h"
#include "PseudoClassChangeInvalidation.h"
#include "ShadowRoot.h"
#include "StyleAppearance.h"
#include "StyleChange.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(SelectPopoverElement, HTMLDivElement);

SelectPopoverElement& SelectPopoverElement::create(Document& document)
{
    return *new SelectPopoverElement(document);
}

SelectPopoverElement::SelectPopoverElement(Document& document)
    : HTMLDivElement(document, TypeFlag::HasCustomStyleResolveCallbacks)
{
}

HTMLSelectElement* SelectPopoverElement::selectElement() const
{
    auto* shadowRoot = containingShadowRoot();
    if (!shadowRoot)
        return nullptr;
    return dynamicDowncast<HTMLSelectElement>(shadowRoot->host());
}

bool SelectPopoverElement::supportsBaseAppearance(StyleAppearance appearance) const
{
    return appearance == StyleAppearance::Base || appearance == StyleAppearance::BaseSelect;
}

void SelectPopoverElement::didAttachRenderers()
{
    HTMLDivElement::didAttachRenderers();

    if (auto* select = selectElement())
        select->closePickerIfNoLongerBaseAppearance();
}

void SelectPopoverElement::didRecalcStyle(OptionSet<Style::Change> styleChange)
{
    HTMLDivElement::didRecalcStyle(styleChange);

    if (!styleChange.contains(Style::Change::Renderer))
        return;
    GCKeepAlivePtr select = selectElement();
    if (CheckedPtr cache = document().existingAXObjectCache(); cache && select)
        cache->onSelectPickerStyleChange(*select);
}

void SelectPopoverElement::setPopoverVisibilityState(PopoverVisibilityState visibilityState)
{
    std::optional<Style::PseudoClassChangeInvalidation> styleInvalidation;
    if (auto* select = selectElement())
        styleInvalidation.emplace(*select, CSSSelector::PseudoClass::Open, visibilityState == PopoverVisibilityState::Showing);
    HTMLDivElement::setPopoverVisibilityState(visibilityState);
}

void SelectPopoverElement::popoverWasHidden()
{
    if (auto* select = selectElement()) {
        select->clearPickerOpeningMouseLocation();
        select->focus();
    }
}

} // namespace WebCore
