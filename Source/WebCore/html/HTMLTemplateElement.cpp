/*
 * Copyright (C) 2012, 2013 Google Inc. All rights reserved.
 * Copyright (C) 2013-2026 Apple Inc. All rights reserved.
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
#include "HTMLTemplateElement.h"

#include "Document.h"
#include "DocumentFragment.h"
#include "ElementInlines.h"
#include "ElementRareData.h"
#include "HTMLNames.h"
#include "JSHTMLTemplateElement.h"
#include "NodeTraversal.h"
#include "SerializedNode.h"
#include "ShadowRoot.h"
#include "ShadowRootInit.h"
#include "ShadowRootMode.h"
#include "SlotAssignmentMode.h"
#include "TemplateContentDocumentFragment.h"
#include "markup.h"
#include <wtf/TZoneMallocInlines.h>

#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <JavaScriptCore/SlotVisitorInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLTemplateElement);

using namespace HTMLNames;

inline HTMLTemplateElement::HTMLTemplateElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document, TypeFlag::HasDidMoveToNewDocument)
{
}

HTMLTemplateElement::~HTMLTemplateElement() = default;

HTMLTemplateElement& HTMLTemplateElement::create(const QualifiedName& tagName, Document& document)
{
    return *new HTMLTemplateElement(tagName, document);
}

DocumentFragment* HTMLTemplateElement::contentIfAvailable() const
{
    return m_content.get();
}

DocumentFragment& HTMLTemplateElement::fragmentForInsertion() const
{
    if (auto* shadowRoot = m_declarativeShadowRoot.get())
        return *shadowRoot;
    return content();
}

DocumentFragment& HTMLTemplateElement::content() const
{
    ASSERT(!m_declarativeShadowRoot);
    if (!m_content)
        m_content.set(*this, TemplateContentDocumentFragment::create(document().ensureTemplateDocument(), *this));
    return *m_content;
}

void HTMLTemplateElement::adoptDeserializedContent(TemplateContentDocumentFragment& content)
{
    m_content.set(*this, content);
}

const AtomString& HTMLTemplateElement::shadowRootMode() const
{
    auto modeString = attributeWithoutSynchronization(HTMLNames::shadowrootmodeAttr);
    auto mode = parseShadowRootMode(modeString);
    if (!mode)
        return emptyAtom();
    return serializeShadowRootMode(*mode);
}

const AtomString& HTMLTemplateElement::shadowRootSlotAssignment() const
{
    auto value = attributeWithoutSynchronization(HTMLNames::shadowrootslotassignmentAttr);
    return serializeSlotAssignmentMode(parseSlotAssignmentMode(value));
}

void HTMLTemplateElement::setDeclarativeShadowRoot(ShadowRoot& shadowRoot)
{
    m_declarativeShadowRoot = shadowRoot;
}

Node& HTMLTemplateElement::cloneNodeInternal(Document& document, CloningOperation type, CustomElementRegistry* registry) const
{
    Node* clone = nullptr;
    switch (type) {
    case CloningOperation::SelfWithShadowTree:
        return cloneElementWithoutChildren(document, registry);
    case CloningOperation::SelfWithTemplateContent:
        clone = &cloneElementWithoutChildren(document, registry);
        break;
    case CloningOperation::Everything:
        clone = &cloneElementWithChildren(document, registry);
        break;
    }
    if (m_content) {
        auto& templateElement = downcast<HTMLTemplateElement>(*clone);
        auto& fragment = templateElement.content();
        m_content->cloneChildNodes(fragment.document(), nullptr, fragment);
    }
    return *clone;
}

SerializedNode HTMLTemplateElement::serializeNode(CloningOperation type) const
{
    Vector<SerializedNode> children;
    std::optional<SerializedNode::ShadowRoot> shadowRoot;
    switch (type) {
    case CloningOperation::SelfWithShadowTree:
        shadowRoot = serializeShadowRoot<SerializedNode::ShadowRoot>();
        break;
    case CloningOperation::SelfWithTemplateContent:
        break;
    case CloningOperation::Everything:
        shadowRoot = serializeShadowRoot<SerializedNode::ShadowRoot>();
        children = serializeChildNodes();
        break;
    }

    auto contentChildren = m_content && type != CloningOperation::SelfWithShadowTree
        ? std::optional(SerializedNode::DocumentFragment { m_content->serializeChildNodes() })
        : std::nullopt;

    return { SerializedNode::HTMLTemplateElement {
        SerializedNode::Element {
            { WTF::move(children) },
            { tagQName() },
            serializeAttributes<SerializedNode::Element::Attribute>(),
            WTF::move(shadowRoot)
        }, WTF::move(contentChildren)
    } };
}

void HTMLTemplateElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    HTMLElement::didMoveToNewDocument(oldDocument, newDocument);
    if (!m_content)
        return;
    ASSERT_WITH_SECURITY_IMPLICATION(&document() == &newDocument);
    m_content->setTreeScopeRecursively(newDocument.ensureTemplateDocument());
}

void HTMLTemplateElement::finishParsingChildren()
{
    if (auto* shadowRoot = m_declarativeShadowRoot.get())
        shadowRoot->finishParsingChildren();

    HTMLElement::finishParsingChildren();
}
template<typename Visitor>
void HTMLTemplateElement::visitGCMembers(Visitor& visitor) const
{
    HTMLElement::visitGCMembers(visitor);
    m_content.visit(visitor, *this);
}

template void HTMLTemplateElement::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void HTMLTemplateElement::visitGCMembers(JSC::SlotVisitor&) const;

} // namespace WebCore
