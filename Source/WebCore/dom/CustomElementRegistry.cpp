/*
 * Copyright (C) 2015, 2016 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CustomElementRegistry.h"

#include "ContextDestructionObserverInlines.h"
#include "CustomElementReactionQueue.h"
#include "Document.h"
#include "DocumentQuirks.h"
#include "ElementRareData.h"
#include "ElementTraversal.h"
#include "HTMLElementFactory.h"
#include "JSCustomElementInterface.h"
#include "JSDOMPromiseDeferred.h"
#include "MathMLNames.h"
#include "QualifiedName.h"
#include "ShadowRoot.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

Ref<CustomElementRegistry> CustomElementRegistry::createGlobal(Document& document)
{
    return adoptRef(*new CustomElementRegistry(document, IsScoped::No));
}

Ref<CustomElementRegistry> CustomElementRegistry::create(ScriptExecutionContext& scriptExecutionContext)
{
    return adoptRef(*new CustomElementRegistry(scriptExecutionContext, IsScoped::Yes));
}

CustomElementRegistry::CustomElementRegistry(ScriptExecutionContext& scriptExecutionContext, IsScoped isScoped)
    : ContextDestructionObserver(&scriptExecutionContext)
    , m_isScoped(isScoped == IsScoped::Yes)
{
}

CustomElementRegistry::~CustomElementRegistry() = default;

Document* CustomElementRegistry::document() const
{
    auto* document = m_isScoped ? nullptr : downcast<Document>(scriptExecutionContext());
    return document && document->window() ? document : nullptr;
}

void CustomElementRegistry::didAssociateWithDocument(Document& document)
{
    m_associatedDocuments.add(document);
}

// https://dom.spec.whatwg.org/#concept-shadow-including-tree-order
static bool enqueueUpgradeInShadowIncludingTreeOrder(ContainerNode& node, JSCustomElementInterface& elementInterface, CustomElementRegistry& registry)
{
    bool hasRemainingCandidate = false;
    for (auto* element = ElementTraversal::firstWithin(node); element; element = ElementTraversal::next(*element)) {
        if (element->isCustomElementUpgradeCandidate() && element->localName() == elementInterface.name().localName()) {
            if (CustomElementRegistry::registryForElement(*element) == &registry && element->tagQName().matches(elementInterface.name()))
                element->enqueueToUpgrade(elementInterface);
            else
                hasRemainingCandidate = true;
        }
        if (auto* shadowRoot = element->shadowRoot()) {
            if (shadowRoot->mode() != ShadowRootMode::UserAgent)
                hasRemainingCandidate |= enqueueUpgradeInShadowIncludingTreeOrder(*shadowRoot, elementInterface, registry);
        }
    }
    return hasRemainingCandidate;
}

static void enqueueUpgradeInDocument(Document& document, JSCustomElementInterface& elementInterface, CustomElementRegistry& registry)
{
    auto& localName = elementInterface.name().localName();
    if (!document.mayHaveCustomElementUpgradeCandidate(localName))
        return;
    if (!enqueueUpgradeInShadowIncludingTreeOrder(document, elementInterface, registry))
        document.removeCustomElementUpgradeCandidateLocalName(localName);
}

RefPtr<DeferredPromise> CustomElementRegistry::addElementDefinition(Ref<JSCustomElementInterface>&& elementInterfaceMoveIn)
{
    const Ref elementInterface = WTF::move(elementInterfaceMoveIn);
    static NeverDestroyed<const AtomString> extendsLi("extends-li"_s);

    AtomString localName = elementInterface->name().localName();
    ASSERT(!m_nameMap.contains(localName));
    m_nameMap.add(localName, elementInterface.copyRef());
    {
        Locker locker { m_constructorMapLock };
        m_constructorMap.add(elementInterface->constructor(), elementInterface.ptr());
    }

    if (elementInterface->isShadowDisabled())
        m_disabledShadowSet.add(localName);

    // Global custom element registry.
    if (auto* document = this->document()) {
        // ungap/@custom-elements detection for quirk (rdar://problem/111008826).
        if (localName == extendsLi.get())
            document->quirks().setNeedsConfigurableIndexedPropertiesQuirk();
        enqueueUpgradeInDocument(*document, elementInterface.get(), *this);
    }

    for (auto& weakDocument : m_associatedDocuments) {
        if (auto* document = weakDocument.get(); document && document->hasBrowsingContext())
            enqueueUpgradeInDocument(*document, elementInterface.get(), *this);
    }

    return m_promiseMap.take(localName);
}

JSCustomElementInterface* CustomElementRegistry::findInterface(const Element& element) const
{
    return findInterface(element.tagQName());
}

JSCustomElementInterface* CustomElementRegistry::findInterface(const QualifiedName& name) const
{
    if (name.namespaceURI() != HTMLNames::xhtmlNamespaceURI)
        return nullptr;
    return m_nameMap.get(name.localName());
}

JSCustomElementInterface* CustomElementRegistry::findInterface(const AtomString& name) const
{
    return m_nameMap.get(name);
}

RefPtr<JSCustomElementInterface> CustomElementRegistry::findInterface(const JSC::JSObject* constructor) const
{
    Locker locker { m_constructorMapLock };
    return m_constructorMap.get(constructor);
}

bool CustomElementRegistry::containsConstructor(const JSC::JSObject* constructor) const
{
    Locker locker { m_constructorMapLock };
    return m_constructorMap.contains(constructor);
}

JSC::JSValue CustomElementRegistry::get(const AtomString& name)
{
    if (auto* elementInterface = m_nameMap.get(name))
        return elementInterface->constructor();
    return JSC::jsUndefined();
}

ExceptionOr<const AtomString&> CustomElementRegistry::getName(JSC::JSValue constructorValue)
{
    if (!constructorValue.isCallable())
        return Exception { ExceptionCode::TypeError, "The argument must be a function"_s };
    RefPtr elementInterface = findInterface(constructorValue.getObject());
    if (!elementInterface)
        return nullAtom();
    return elementInterface->name().localName();
}

static void upgradeElementsInShadowIncludingDescendants(CustomElementRegistry& registry, ContainerNode& root)
{
    for (auto& element : descendantsOfType<Element>(root)) {
        if (element.isCustomElementUpgradeCandidate() && CustomElementRegistry::registryForElement(element) == &registry)
            CustomElementReactionQueue::tryToUpgradeElement(element);
        if (auto* shadowRoot = element.shadowRoot())
            upgradeElementsInShadowIncludingDescendants(registry, *shadowRoot);
    }
}

void CustomElementRegistry::upgrade(Node& root)
{
    auto* containerNode = dynamicDowncast<ContainerNode>(root);
    if (!containerNode)
        return;

    auto* element = dynamicDowncast<Element>(*containerNode);
    if (element && element->isCustomElementUpgradeCandidate() && CustomElementRegistry::registryForElement(*element) == this)
        CustomElementReactionQueue::tryToUpgradeElement(*element);

    upgradeElementsInShadowIncludingDescendants(*this, *containerNode);
}

ExceptionOr<void> CustomElementRegistry::initialize(Node& root)
{
    if (!isScoped() && (is<Document>(root) || this != root.document().customElementRegistry()))
        return Exception { ExceptionCode::NotSupportedError };

    auto* containerRoot = dynamicDowncast<ContainerNode>(root);
    if (!containerRoot) {
        ASSERT(!root.usesNullCustomElementRegistry()); // Flag is only set on ShadowRoot and Element.
        return { };
    }

    if (auto* document = dynamicDowncast<Document>(*containerRoot); document && document->usesNullCustomElementRegistry()) {
        document->resetCustomElementRegistryType();
        document->setCustomElementRegistry(*this);
    } else if (auto* shadowRoot = dynamicDowncast<ShadowRoot>(*containerRoot); shadowRoot && shadowRoot->usesNullCustomElementRegistry()) {
        shadowRoot->resetCustomElementRegistryType();
        shadowRoot->setCustomElementRegistry(*this);
        if (shadowRoot->isConnected())
            didAssociateWithDocument(shadowRoot->document());
    } else if (auto* documentFragment = dynamicDowncast<DocumentFragment>(*containerRoot); documentFragment && documentFragment->usesNullCustomElementRegistry())
        documentFragment->resetCustomElementRegistryType();

    RefPtr registryOfTreeScope = root.isInTreeScope() ? root.treeScope().customElementRegistry() : nullptr;
    auto updateRegistryIfNeeded = [&](Element& element) {
        if (element.usesNullCustomElementRegistry())
            element.resetCustomElementRegistryType();
        else if (registryForElement(element))
            return;
        if (this != registryOfTreeScope) {
            if (isScoped())
                addToScopedCustomElementRegistryMap(element, *this);
            else
                element.setUsesGlobalCustomElementRegistry();
        }
    };
    auto upgradeElementIfPossible = [&](Element& element) {
        if (element.isCustomElementUpgradeCandidate() && CustomElementRegistry::registryForElement(element) == this)
            CustomElementReactionQueue::tryToUpgradeElement(element);
    };

    if (auto* element = dynamicDowncast<Element>(*containerRoot)) {
        updateRegistryIfNeeded(*element);
        upgradeElementIfPossible(*element);
    }
    for (auto& element : descendantsOfType<Element>(*containerRoot)) {
        updateRegistryIfNeeded(element);
        upgradeElementIfPossible(element);
    }
    return { };
}

void CustomElementRegistry::addToScopedCustomElementRegistryMap(Element& element, CustomElementRegistry& registry)
{
    ASSERT(!element.usesScopedCustomElementRegistryMap() || scopedCustomElementRegistryMap().get(element) == &registry);
    if (element.usesScopedCustomElementRegistryMap())
        return;
    element.setUsesScopedCustomElementRegistryMap();
    registry.didAssociateWithDocument(element.document());
    auto result = scopedCustomElementRegistryMap().add(element, registry);
    ASSERT_UNUSED(result, result.isNewEntry);
}

void CustomElementRegistry::removeFromScopedCustomElementRegistryMap(Element& element)
{
    ASSERT(element.usesScopedCustomElementRegistryMap());
    element.resetCustomElementRegistryType();
    auto didRemove = scopedCustomElementRegistryMap().remove(element);
    ASSERT_UNUSED(didRemove, didRemove);
}

GCWeakHashMap<Element, Ref<CustomElementRegistry>, WeakPtrImplWithEventTargetData>& CustomElementRegistry::scopedCustomElementRegistryMap()
{
    static NeverDestroyed<GCWeakHashMap<Element, Ref<CustomElementRegistry>, WeakPtrImplWithEventTargetData>> map;
    return map.get();
}

CustomElementRegistry* CustomElementRegistry::effectiveGlobalCustomElementRegistry(const Node& node)
{
    return node.document().effectiveGlobalCustomElementRegistry();
}

// HTML has one map per similar-origin window agent. Entries only last while a constructor runs, so one map for the main thread is equivalent.
HashMap<uintptr_t, RefPtr<CustomElementRegistry>>& CustomElementRegistry::activeCustomElementConstructorMap()
{
    ASSERT(isMainThread());
    static NeverDestroyed<HashMap<uintptr_t, RefPtr<CustomElementRegistry>>> map;
    return map.get();
}

CustomElementRegistry* CustomElementRegistry::activeCustomElementConstructorRegistry(JSC::JSObject* constructor)
{
    return activeCustomElementConstructorMap().get(reinterpret_cast<uintptr_t>(constructor));
}

void CustomElementRegistry::addToActiveCustomElementConstructorMap(JSC::JSObject* constructor, CustomElementRegistry& registry)
{
    activeCustomElementConstructorMap().set(reinterpret_cast<uintptr_t>(constructor), registry);
}

void CustomElementRegistry::removeFromActiveCustomElementConstructorMap(JSC::JSObject* constructor)
{
    activeCustomElementConstructorMap().remove(reinterpret_cast<uintptr_t>(constructor));
}

template<typename Visitor>
void CustomElementRegistry::visitJSCustomElementInterfacesInGCThread(Visitor& visitor) const
{
    Locker locker { m_constructorMapLock };
    for (const auto& iterator : m_constructorMap) {
        // Cannot ref iterator.value here since this may get called on a GC thread.
        SUPPRESS_UNCOUNTED_ARG iterator.value->visitJSFunctionsInGCThread(visitor);
    }
}

template void CustomElementRegistry::visitJSCustomElementInterfacesInGCThread(JSC::AbstractSlotVisitor&) const;
template void CustomElementRegistry::visitJSCustomElementInterfacesInGCThread(JSC::SlotVisitor&) const;

}
