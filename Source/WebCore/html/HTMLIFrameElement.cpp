/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Simon Hausmann (hausmann@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2019 Apple Inc. All rights reserved.
 * Copyright (C) 2009 Ericsson AB. All rights reserved.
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
 */

#include "config.h"
#include "HTMLIFrameElement.h"

#include "CSSPropertyNames.h"
#include "CommonAtomStrings.h"
#include "DOMTokenList.h"
#include "DocumentQuirks.h"
#include "DocumentView.h"
#include "ElementInlines.h"
#include "HTMLNames.h"
#include "HTMLParserIdioms.h"
#include "JSHTMLIFrameElement.h"
#include "LazyLoadElementObserver.h"
#include "LazyLoading.h"
#include "NodeName.h"
#include "RenderIFrame.h"
#include "ScriptableDocumentParser.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleDisplay.h"
#include "TrustedType.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include "FrameDestructionObserverInlines.h"

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLIFrameElement);

using namespace HTMLNames;

inline HTMLIFrameElement::HTMLIFrameElement(const QualifiedName& tagName, Document& document)
    : HTMLFrameElementBase(tagName, document)
{
    ASSERT(hasTagName(iframeTag));

#if ENABLE(CONTENT_EXTENSIONS)
    if (document.settings().iFrameResourceMonitoringEnabled())
        setInitiatorSourceURL(document.currentSourceURL());
#endif
}

HTMLIFrameElement::~HTMLIFrameElement() = default;

HTMLIFrameElement& HTMLIFrameElement::create(const QualifiedName& tagName, Document& document)
{
    return *new HTMLIFrameElement(tagName, document);
}

int HTMLIFrameElement::defaultTabIndex() const
{
    return 0;
}

DOMTokenList& HTMLIFrameElement::sandbox()
{
    if (!m_sandbox) {
        m_sandbox.set(*this, DOMTokenList::create(*this, sandboxAttr, [](Document&, StringView token) {
            return SecurityContext::isSupportedSandboxPolicy(token);
        }));
    }
    return *m_sandbox;
}

bool HTMLIFrameElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    switch (name.nodeName()) {
    case AttributeNames::widthAttr:
    case AttributeNames::heightAttr:
    case AttributeNames::frameborderAttr:
        return true;
    default:
        break;
    }
    return HTMLFrameElementBase::hasPresentationalHintsForAttribute(name);
}

void HTMLIFrameElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    switch (name.nodeName()) {
    case AttributeNames::widthAttr:
        addHTMLLengthToStyle(style, CSSPropertyID::Width, value);
        break;
    case AttributeNames::heightAttr:
        addHTMLLengthToStyle(style, CSSPropertyID::Height, value);
        break;
    case AttributeNames::alignAttr:
        applyAlignmentAttributeToStyle(value, style);
        break;
    case AttributeNames::frameborderAttr:
        // Frame border doesn't really match the HTML4 spec definition for iframes. It simply adds
        // a presentational hint that the border should be off if set to zero.
        if (!parseHTMLInteger(value).value_or(0)) {
            // Add a rule that nulls out our border width.
            addPropertyToPresentationalHintStyle(style, CSSPropertyID::BorderWidth, 0, CSSUnitType::Px);
        }
        break;
    default:
        HTMLFrameElementBase::collectPresentationalHintsForAttribute(name, value, style);
        break;
    }
}

void HTMLIFrameElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    switch (name.nodeName()) {
    case AttributeNames::sandboxAttr: {
        if (m_sandbox)
            m_sandbox->associatedAttributeValueChanged();

        String invalidTokens;
        setSandboxFlags(newValue.isNull() ? SandboxFlags { } : SecurityContext::parseSandboxPolicy(newValue, invalidTokens));
        if (!invalidTokens.isNull())
            document().addConsoleMessage(MessageSource::Security, MessageLevel::Error, makeString("Error while parsing the 'sandbox' attribute: "_s, invalidTokens));
        break;
    }
    case AttributeNames::allowAttr:
    case AttributeNames::allowfullscreenAttr:
    case AttributeNames::webkitallowfullscreenAttr:
        break;
    case AttributeNames::loadingAttr:
        // Allow loading=eager to load the frame immediately if the lazy load was started, but
        // do not allow the reverse situation since the eager load is already started.
        if (m_isLazyLoading && !LazyLoading::hasLazyAttributeValue(newValue)) {
            LazyLoadElementObserver::unobserve(*this, document());
            loadDeferredFrame();
        }
        break;
    case AttributeNames::srcdocAttr:
    case AttributeNames::srcAttr:
        [[fallthrough]];
    default:
        HTMLFrameElementBase::attributeChanged(name, oldValue, newValue, attributeModificationReason);
        break;
    }
}

bool HTMLIFrameElement::rendererIsNeeded(const Style::ComputedStyle& style)
{
    return style.display() != Style::DisplayType::None && canLoad();
}

RenderPtr<RenderElement> HTMLIFrameElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    return createRenderer<RenderIFrame>(*this, WTF::move(style));
}

String HTMLIFrameElement::referrerPolicyForBindings() const
{
    return referrerPolicyToString(referrerPolicy());
}

ReferrerPolicy HTMLIFrameElement::referrerPolicy() const
{
    if (m_isLazyLoading)
        return m_deferredReferrerPolicy;
    return referrerPolicyFromAttribute();
}

String HTMLIFrameElement::srcdoc() const
{
    return attributeWithoutSynchronization(srcdocAttr);
}

ExceptionOr<void> HTMLIFrameElement::setSrcdoc(Variant<Ref<TrustedHTML>, String>&& value, SubstituteData::SessionHistoryVisibility sessionHistoryVisibility)
{
    auto stringValueHolder = trustedTypeCompliantString(document().contextDocument(), WTF::move(value), "HTMLIFrameElement srcdoc"_s);

    if (stringValueHolder.hasException())
        return stringValueHolder.releaseException();

    setAttributeWithoutSynchronization(srcdocAttr, AtomString { stringValueHolder.releaseReturnValue() });
    m_srcdocSessionHistoryVisibility = sessionHistoryVisibility;
    return { };
}

ReferrerPolicy HTMLIFrameElement::referrerPolicyFromAttribute() const
{
    return parseReferrerPolicy(attributeWithoutSynchronization(referrerpolicyAttr), ReferrerPolicySource::ReferrerPolicyAttribute).value_or(ReferrerPolicy::EmptyString);
}

static bool isFrameLazyLoadable(const HTMLIFrameElement& element, const URL& url)
{
    if (!url.isValid() || url.isAboutBlank())
        return false;

    return LazyLoading::isLazyLoadable(element);
}

bool HTMLIFrameElement::shouldLoadFrameLazily()
{
    auto& document = this->document();
    if (!LazyLoading::isLazyLoadingEnabled(*this))
        return false;
    URL completeURL = document.encodingParseURL(frameURL());
    auto referrerPolicy = referrerPolicyFromAttribute();
    if (!m_isLazyLoading) {
        if (isFrameLazyLoadable(*this, completeURL)) {
            m_deferredFrameURL = AtomString { completeURL.string() };
            m_deferredReferrerPolicy = referrerPolicy;
            m_isLazyLoading = true;
            LazyLoadElementObserver::observe(*this);
            return true;
        }
    } else {
        m_deferredFrameURL = AtomString { completeURL.string() };
        m_deferredReferrerPolicy = referrerPolicy;
    }
    return false;
}

bool HTMLIFrameElement::shouldDelayOwnerDocumentLoadEvent() const
{
    return !LazyLoading::isLazyLoadable(*this);
}

void HTMLIFrameElement::loadDeferredFrame()
{
    AtomString currentURL = frameURL();
    setFrameURL(m_deferredFrameURL);
    if (isConnected())
        openURL();
    setFrameURL(currentURL);
    m_isLazyLoading = false;
    m_deferredFrameURL = nullAtom();
    m_deferredReferrerPolicy = ReferrerPolicy::EmptyString;
}

void HTMLIFrameElement::lazyLoadIntersectionCallbackInvoked(bool isIntersecting)
{
    if (!isIntersecting)
        return;
    LazyLoadElementObserver::unobserve(*this, document());
    loadDeferredFrame();
}

template<typename Visitor>
void HTMLIFrameElement::visitGCMembers(Visitor& visitor) const
{
    HTMLFrameElementBase::visitGCMembers(visitor);
    m_sandbox.visit(visitor, *this);
}

template void HTMLIFrameElement::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void HTMLIFrameElement::visitGCMembers(JSC::SlotVisitor&) const;

}
