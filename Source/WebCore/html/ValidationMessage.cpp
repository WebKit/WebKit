/*
 * Copyright (C) 2010, 2012 Google Inc. All rights reserved.
 * Copyright (C) 2019-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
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
#include "ValidationMessage.h"

#include "AXObjectCache.h"
#include "ContainerNodeInlines.h"
#include "CSSPropertyNames.h"
#include "CSSValueKeywords.h"
#include "DocumentPage.h"
#include "ElementInlines.h"
#include "HTMLBRElement.h"
#include "HTMLDivElement.h"
#include "HTMLFormControlElement.h"
#include "HTMLNames.h"
#include "Page.h"
#include "RenderBlock.h"
#include "RenderBoxModelObjectInlines.h"
#include "ScriptDisallowedScope.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "StyleResolver.h"
#include "Text.h"
#include "UserAgentParts.h"
#include "ValidationMessageClient.h"
#include <wtf/TZoneMalloc.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ValidationMessage);

using namespace HTMLNames;

Ref<ValidationMessage> ValidationMessage::create(HTMLElement& element)
{
    return adoptRef(*new ValidationMessage(element));
}

ValidationMessage::ValidationMessage(HTMLElement& element)
    : m_element(element)
{
    ASSERT(m_element);
}

ValidationMessage::~ValidationMessage()
{
    if (isInGCDestructor())
        return;
    auto* element = m_element.get();
    if (!element)
        return;
    if (ValidationMessageClient* client = validationMessageClient()) {
        client->hideValidationMessage(*element);
        return;
    }

    deleteBubbleTree();
}

ValidationMessageClient* ValidationMessage::validationMessageClient() const
{
    auto* element = m_element.get();
    if (!element)
        return nullptr;
    if (Page* page = element->document().page())
        return page->validationMessageClient();
    return 0;
}

void ValidationMessage::updateValidationMessage(HTMLElement& element, const String& message)
{
    // We want to hide the validation message as soon as the user starts
    // typing, even if a constraint is still violated. Thefore, we hide the message instead
    // of updating it if it is already visible.
    if (isVisible()) {
        requestToHideMessage();
        return;
    }

    String updatedMessage = message;
    if (!validationMessageClient()) {
        // HTML5 specification doesn't ask UA to show the title attribute value
        // with the validationMessage. However, this behavior is same as Opera
        // and the specification describes such behavior as an example.
        if (!updatedMessage.isEmpty()) {
            if (auto* currentElement = m_element.get()) {
                const AtomString& title = currentElement->attributeWithoutSynchronization(titleAttr);
                if (!title.isEmpty())
                    updatedMessage = makeString(updatedMessage, '\n', title);
            }
        }
    }

    if (updatedMessage.isEmpty()) {
        requestToHideMessage();
        return;
    }

    m_element = element;
    setMessage(WTF::move(updatedMessage));
}

void ValidationMessage::setMessage(String&& message)
{
    if (ValidationMessageClient* client = validationMessageClient()) {
        if (auto* element = m_element.get()) {
#if PLATFORM(IOS_FAMILY)
            if (CheckedPtr cache = element->document().existingAXObjectCache())
                cache->onValidationMessageShown(*element, message);
#endif
            client->showValidationMessage(*element, WTF::move(message));
        }
        return;
    }

    // Don't modify the DOM tree in this context.
    // If so, an assertion in Element::isFocusable() fails.
    ASSERT(!message.isEmpty());
    m_message = WTF::move(message);
    if (!m_bubble)
        m_timer = makeUnique<Timer>(*this, &ValidationMessage::buildBubbleTree);
    else
        m_timer = makeUnique<Timer>(*this, &ValidationMessage::setMessageDOMAndStartTimer);
    m_timer->startOneShot(0_s);
}

void ValidationMessage::setMessageDOMAndStartTimer()
{
    ASSERT(!validationMessageClient());
    auto* messageHeading = m_messageHeading.get();
    auto* messageBody = m_messageBody.get();
    ASSERT(messageHeading);
    ASSERT(messageBody);
    if (!messageHeading || !messageBody)
        return;
    messageHeading->removeChildren();
    messageBody->removeChildren();

    auto& document = messageHeading->document();
    auto lines = StringView(m_message).split('\n');
    auto it = lines.begin();
    if (it != lines.end()) {
        messageHeading->setInnerText((*it).toString());
        auto firstBodyLineIterator = ++it;
        for (; it != lines.end(); ++it) {
            if (it != firstBodyLineIterator)
                messageBody->appendChild(HTMLBRElement::create(document));
            messageBody->appendChild(Text::create(document, (*it).toString()));
        }
    }

    int magnification = document.page() ? document.page()->settings().validationMessageTimerMagnification() : -1;
    if (magnification <= 0)
        m_timer = nullptr;
    else {
        m_timer = makeUnique<Timer>(*this, &ValidationMessage::deleteBubbleTree);
        m_timer->startOneShot(std::max(5_s, 1_ms * static_cast<double>(m_message.length()) * magnification));
    }
}

void ValidationMessage::adjustBubblePosition()
{
    auto* bubble = m_bubble.get();
    if (!bubble)
        return;
    auto* element = m_element.get();
    if (!element || !element->renderer())
        return;
    LayoutRect hostRect = protect(element->renderer())->absoluteBoundingBoxRect();
    if (hostRect.isEmpty())
        return;
    double hostX = hostRect.x();
    double hostY = hostRect.y();
    if (CheckedPtr renderer = bubble->renderer()) {
        if (CheckedPtr container = renderer->containingBlock()) {
            FloatPoint containerLocation = container->localToAbsolute();
            hostX -= containerLocation.x() + container->borderLeft();
            hostY -= containerLocation.y() + container->borderTop();
        }
    }

    bubble->setInlineStyleProperty(CSSPropertyID::Top, hostY + hostRect.height(), CSSUnitType::Px);
    // The 'left' value of ::-webkit-validation-bubble-arrow.
    const int bubbleArrowTopOffset = 32;
    double bubbleX = hostX;
    if (hostRect.width() / 2 < bubbleArrowTopOffset)
        bubbleX = std::max(hostX + hostRect.width() / 2 - bubbleArrowTopOffset, 0.0);
    bubble->setInlineStyleProperty(CSSPropertyID::Left, bubbleX, CSSUnitType::Px);
}

void ValidationMessage::buildBubbleTree()
{
    ASSERT(!validationMessageClient());

    auto* element = m_element.get();
    if (!element || !element->renderer())
        return;

    auto& shadowRoot = element->ensureUserAgentShadowRoot();

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    ScriptDisallowedScope::EventAllowedScope allowedScope(shadowRoot);

    auto& document = element->document();
    auto& bubble = HTMLDivElement::create(document);
    m_bubble = &bubble;
    shadowRoot.appendChild(bubble);
    bubble.setUserAgentPart(UserAgentParts::webkitValidationBubble());
    // Need to force position:absolute because RenderMenuList doesn't assume it
    // contains non-absolute or non-fixed renderers as children.
    bubble.setInlineStyleProperty(CSSPropertyID::Position, CSSValueID::Absolute);

    auto& clipper = HTMLDivElement::create(document);
    bubble.appendChild(clipper);
    clipper.setUserAgentPart(UserAgentParts::webkitValidationBubbleArrowClipper());
    auto& bubbleArrow = HTMLDivElement::create(document);
    clipper.appendChild(bubbleArrow);
    bubbleArrow.setUserAgentPart(UserAgentParts::webkitValidationBubbleArrow());

    auto& message = HTMLDivElement::create(document);
    bubble.appendChild(message);
    message.setUserAgentPart(UserAgentParts::webkitValidationBubbleMessage());
    auto& icon = HTMLDivElement::create(document);
    message.appendChild(icon);
    icon.setUserAgentPart(UserAgentParts::webkitValidationBubbleIcon());
    auto& textBlock = HTMLDivElement::create(document);
    message.appendChild(textBlock);
    textBlock.setUserAgentPart(UserAgentParts::webkitValidationBubbleTextBlock());
    auto& messageHeading = HTMLDivElement::create(document);
    m_messageHeading = &messageHeading;
    textBlock.appendChild(messageHeading);
    messageHeading.setUserAgentPart(UserAgentParts::webkitValidationBubbleHeading());
    auto& messageBody = HTMLDivElement::create(document);
    m_messageBody = &messageBody;
    textBlock.appendChild(messageBody);
    messageBody.setUserAgentPart(UserAgentParts::webkitValidationBubbleBody());

    setMessageDOMAndStartTimer();

    // FIXME: Use transition to show the bubble.
    document.scheduleToAdjustValidationMessagePosition(*this);
}

void ValidationMessage::requestToHideMessage()
{
    if (ValidationMessageClient* client = validationMessageClient()) {
        if (auto* element = m_element.get())
            client->hideValidationMessage(*element);
        return;
    }

    // We must not modify the DOM tree in this context by the same reason as setMessage().
    m_timer = makeUnique<Timer>(*this, &ValidationMessage::deleteBubbleTree);
    m_timer->startOneShot(0_s);
}

bool ValidationMessage::shadowTreeContains(const Node& node) const
{
    auto* bubble = m_bubble.get();
    if (validationMessageClient() || !bubble)
        return false;
    return &bubble->treeScope() == &node.treeScope();
}

void ValidationMessage::deleteBubbleTree()
{
    ASSERT(!validationMessageClient());
    if (auto* bubble = m_bubble.get()) {
        if (auto* element = m_element.get()) {
            auto& shadowRoot = *element->userAgentShadowRoot();
            ScriptDisallowedScope::EventAllowedScope allowedScope(shadowRoot);
            m_messageHeading = nullptr;
            m_messageBody = nullptr;
            shadowRoot.removeChild(*bubble);
            m_bubble = nullptr;
        }
    }
    m_message = String();
}

bool ValidationMessage::isVisible() const
{
    if (ValidationMessageClient* client = validationMessageClient()) {
        auto* element = m_element.get();
        return element && client->isValidationMessageVisible(*element);
    }
    return !m_message.isEmpty();
}

} // namespace WebCore
