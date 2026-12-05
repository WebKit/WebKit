/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2015-2024 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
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
#include "ShadowRoot.h"

#include "AXObjectCache.h"
#include "CSSStyleSheet.h"
#include "ChildListMutationScope.h"
#include "ContainerNodeInlines.h"
#include "CustomElementRegistry.h"
#include "ElementInlines.h"
#include "ElementTraversal.h"
#include "ExceptionCode.h"
#include "FrameDestructionObserverInlines.h"
#include "GetHTMLOptions.h"
#include "HTMLSlotElement.h"
#if ENABLE(PICTURE_IN_PICTURE_API)
#include "NotImplemented.h"
#endif
#include "RenderElement.h"
#include "Sanitizer.h"
#include "SerializedNode.h"
#include "SetHTMLOptions.h"
#include "SetHTMLUnsafeOptions.h"
#include "Settings.h"
#include "SlotAssignment.h"
#include "StyleResolver.h"
#include "StyleScope.h"
#include "StyleSheetList.h"
#include "TrustedType.h"
#include "UnsafeHTMLParserOptions.h"
#include "WebAnimation.h"
#include "WritableStream.h"
#include "markup.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ShadowRoot);

struct SameSizeAsShadowRoot : public DocumentFragment, public TreeScope {
    uint8_t flagsAndModes[4];
    WeakPtr<Element, WeakPtrImplWithEventTargetData> host;
    void* styleSheetList;
    void* styleScope;
    void* slotAssignment;
    std::optional<HashMap<AtomString, AtomString>> partMappings;
    AtomString referenceTarget;
};

static_assert(sizeof(ShadowRoot) == sizeof(SameSizeAsShadowRoot), "shadowroot should stay small");
#if !ASSERT_ENABLED && ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
static_assert(sizeof(WeakPtr<Element, WeakPtrImplWithEventTargetData>) == sizeof(void*), "WeakPtr should be same size as raw pointer");
#endif

ShadowRoot::ShadowRoot(Document& document, ShadowRootMode mode, SlotAssignmentMode assignmentMode, ShadowRootDelegatesFocus delegatesFocus, Clonable clonable, ShadowRootSerializable serializable, ShadowRootAvailableToElementInternals availableToElementInternals, RefPtr<CustomElementRegistry>&& registry, ShadowRootKeepsCustomElementRegistryNull keepsRegistryNull, const AtomString& referenceTarget)
    : DocumentFragment(document, TypeFlag::IsShadowRootOrFormControlElement)
    , TreeScope(*this, document, WTF::move(registry))
    , m_delegatesFocus(delegatesFocus == ShadowRootDelegatesFocus::Yes)
    , m_isClonable(clonable == Clonable::Yes)
    , m_serializable(serializable == ShadowRootSerializable::Yes)
    , m_availableToElementInternals(availableToElementInternals == ShadowRootAvailableToElementInternals::Yes)
    , m_keepsCustomElementRegistryNull(keepsRegistryNull == ShadowRootKeepsCustomElementRegistryNull::Yes)
    , m_mode(mode)
    , m_slotAssignmentMode(assignmentMode)
    , m_styleScope(makeUnique<Style::Scope>(*this))
    , m_referenceTarget(referenceTarget)
{
    setEventTargetFlag(EventTargetFlag::IsInShadowTree);
    if (m_mode == ShadowRootMode::UserAgent)
        setEventTargetFlag(EventTargetFlag::HasBeenInUserAgentShadowTree);
    else if (!customElementRegistry())
        setUsesNullCustomElementRegistry();
}


ShadowRoot::ShadowRoot(Document& document, std::unique_ptr<SlotAssignment>&& slotAssignment)
    : DocumentFragment(document, TypeFlag::IsShadowRootOrFormControlElement)
    , TreeScope(*this, document, nullptr)
    , m_mode(ShadowRootMode::UserAgent)
    , m_styleScope(makeUnique<Style::Scope>(*this))
    , m_slotAssignment(WTF::move(slotAssignment))
{
    setEventTargetFlag(EventTargetFlag::IsInShadowTree);
    setEventTargetFlag(EventTargetFlag::HasBeenInUserAgentShadowTree);
}


ShadowRoot::~ShadowRoot()
{
    if (isConnected())
        protect(document())->didRemoveInDocumentShadowRoot(*this);

    if (RefPtr styleSheetList = m_styleSheetList)
        styleSheetList->detach();

    // We cannot let ContainerNode destructor call willBeDeletedFrom()
    // for this ShadowRoot instance because TreeScope destructor
    // clears Node::m_treeScope thus ContainerNode is no longer able
    // to access it Document reference after that.
    willBeDeletedFrom(protect(document()));

    RELEASE_ASSERT(!m_hasBegunDeletingDetachedChildren);
    m_hasBegunDeletingDetachedChildren = true;

    // We must remove all of our children first before the TreeScope destructor
    // runs so we don't go through Node::setTreeScopeRecursively for each child with a
    // destructed tree scope in each descendant.
    removeDetachedChildren();
}

Node::NeedsPostConnectionSteps ShadowRoot::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    DocumentFragment::insertionSteps(insertionType, parentOfInsertedTree);
    if (insertionType.connectedToDocument) {
        protect(document())->didInsertInDocumentShadowRoot(*this);
        if (RefPtr registry = customElementRegistry(); registry && registry->isScoped())
            registry->didAssociateWithDocument(protect(document()));
    }
    if (!adoptedStyleSheets().empty() && document().frame())
        protect(styleScope())->didChangeActiveStyleSheetCandidates();
    return NeedsPostConnectionSteps::No;
}

void ShadowRoot::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    DocumentFragment::removingSteps(removalType, oldParentOfRemovedTree);
    if (removalType.disconnectedFromDocument)
        protect(document())->didRemoveInDocumentShadowRoot(*this);
}

void ShadowRoot::childrenChanged(const ChildChange& childChange)
{
    DocumentFragment::childrenChanged(childChange);

    if (!m_host || m_mode == ShadowRootMode::UserAgent)
        return; // Don't support first-child, nth-of-type, etc... in UA shadow roots as an optimization.

    // FIXME: Avoid always invalidating style just for first-child, etc... as done in Element::childrenChanged.
    switch (childChange.type) {
    case ChildChange::Type::ElementInserted:
    case ChildChange::Type::ElementAndTextInserted:
    case ChildChange::Type::ElementRemoved:
        protect(m_host)->invalidateStyleForSubtree();
        break;
    case ChildChange::Type::ElementMovedFrom:
    case ChildChange::Type::ElementMovedInto:
    case ChildChange::Type::TextInserted:
    case ChildChange::Type::TextRemoved:
    case ChildChange::Type::TextChanged:
    case ChildChange::Type::TextMovedFrom:
    case ChildChange::Type::TextMovedInto:
    case ChildChange::Type::AllChildrenRemoved:
    case ChildChange::Type::NonContentsChildRemoved:
    case ChildChange::Type::NonContentsChildInserted:
    case ChildChange::Type::NonContentsChildMovedFrom:
    case ChildChange::Type::NonContentsChildMovedInto:
    case ChildChange::Type::AllChildrenReplaced:
        break;
    }
}

void ShadowRoot::moveShadowRootToNewParentScope(TreeScope& newScope, Document& newDocument)
{
    Ref oldDocument = documentScope();
    setParentTreeScope(newScope);
    moveShadowRootToNewDocument(oldDocument, newDocument);
}

void ShadowRoot::moveShadowRootToNewDocument(Document& oldDocument, Document& newDocument)
{
    if (oldDocument.templateDocumentHost() != &newDocument && newDocument.templateDocumentHost() != &oldDocument)
        setAdoptedStyleSheets({ });

    setDocumentScope(newDocument);
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(!parentTreeScope() || &parentTreeScope()->documentScope() == &newDocument);

    // Style scopes are document specific.
    m_styleScope = makeUnique<Style::Scope>(*this);
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(&m_styleScope->document() == &newDocument);

    if (customElementRegistry() && !customElementRegistry()->isScoped()) {
        setCustomElementRegistry(newDocument.effectiveGlobalCustomElementRegistry());
        if (!customElementRegistry())
            setUsesNullCustomElementRegistry();
    }
}

StyleSheetList& ShadowRoot::styleSheets()
{
    if (!m_styleSheetList)
        lazyInitialize(m_styleSheetList, StyleSheetList::create(*this));
    return *m_styleSheetList;
}

ExceptionOr<void> ShadowRoot::replaceChildrenWithMarkup(const String& markup, OptionSet<ParserContentPolicy> parserContentPolicy, RefPtr<ParserSanitizerConfiguration>&& sanitizer)
{
    auto policy = OptionSet<ParserContentPolicy> { ParserContentPolicy::AllowScriptingContent } | parserContentPolicy;

    if (markup.isEmpty()) {
        ChildListMutationScope mutation(*this);
        removeChildren();
        return { };
    }

    auto fragment = createFragmentForInnerOuterHTML(*protect(host()), markup, policy, protect(customElementRegistry()), usesNullCustomElementRegistry() ? Element::CustomElementRegistryKind::Null : Element::CustomElementRegistryKind::Window, WTF::move(sanitizer));
    if (fragment.hasException())
        return fragment.releaseException();
    bool usedFastPath = fragment.returnValue()->hasWasParsedWithFastPath();
    auto result = replaceChildrenWithFragment(*this, fragment.releaseReturnValue());
    if (!result.hasException() && usedFastPath)
        protect(document())->updateCachedSetInnerHTML(markup, *this, *protect(host()));
    return result;
}

ExceptionOr<void> ShadowRoot::setHTMLUnsafe(Variant<Ref<TrustedHTML>, String>&& html, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), WTF::move(options), "ShadowRoot setHTMLUnsafe"_s, markup);
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();

    OptionSet<ParserContentPolicy> policy { ParserContentPolicy::AllowDeclarativeShadowRoots, ParserContentPolicy::AlwaysParseAsHTML };
    if (resolvedOptions.runScripts)
        policy.add(ParserContentPolicy::DoNotMarkAlreadyStarted);
    return replaceChildrenWithMarkup(markup, policy, WTF::move(resolvedOptions.sanitizer));
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-shadowroot-appendhtml
ExceptionOr<Ref<WritableStream>> ShadowRoot::streamHTML(JSDOMGlobalObject& globalObject, SetHTMLOptions&& options)
{
    Ref target = *this;
    auto stream = createHTMLStream(globalObject, target, WTF::move(options));
    if (!stream.hasException())
        target->replaceAll(nullptr);
    return stream;
}

ExceptionOr<Ref<WritableStream>> ShadowRoot::streamHTMLUnsafe(JSDOMGlobalObject& globalObject, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto compliant = trustedTypeCompliantParserOptions(protect(document().contextDocument()), WTF::move(options), true, "ShadowRoot streamHTMLUnsafe"_s);
    if (compliant.hasException())
        return compliant.releaseException();
    Ref target = *this;
    auto stream = createHTMLStream(globalObject, target, compliant.releaseReturnValue());
    if (!stream.hasException())
        target->replaceAll(nullptr);
    return stream;
}

ExceptionOr<Ref<WritableStream>> ShadowRoot::streamAppendHTML(JSDOMGlobalObject& globalObject, SetHTMLOptions&& options)
{
    return createHTMLStream(globalObject, *this, WTF::move(options));
}

ExceptionOr<Ref<WritableStream>> ShadowRoot::streamAppendHTMLUnsafe(JSDOMGlobalObject& globalObject, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto compliant = trustedTypeCompliantParserOptions(protect(document().contextDocument()), WTF::move(options), true, "ShadowRoot streamAppendHTMLUnsafe"_s);
    if (compliant.hasException())
        return compliant.releaseException();
    return createHTMLStream(globalObject, *this, compliant.releaseReturnValue());
}

ExceptionOr<Ref<WritableStream>> ShadowRoot::streamPrependHTML(JSDOMGlobalObject& globalObject, SetHTMLOptions&& options)
{
    Ref target = *this;
    return createHTMLStream(globalObject, target, WTF::move(options), protect(target->firstChild()).get());
}

ExceptionOr<Ref<WritableStream>> ShadowRoot::streamPrependHTMLUnsafe(JSDOMGlobalObject& globalObject, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto compliant = trustedTypeCompliantParserOptions(protect(document().contextDocument()), WTF::move(options), true, "ShadowRoot streamPrependHTMLUnsafe"_s);
    if (compliant.hasException())
        return compliant.releaseException();
    Ref target = *this;
    return createHTMLStream(globalObject, target, compliant.releaseReturnValue(), protect(target->firstChild()).get());
}

ExceptionOr<void> ShadowRoot::appendHTML(String&& html, SetHTMLOptions&& options)
{
    return filterAndPreInsertHTML(*this, nullptr, html, WTF::move(options));
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-shadowroot-prependhtml
ExceptionOr<void> ShadowRoot::prependHTML(String&& html, SetHTMLOptions&& options)
{
    return filterAndPreInsertHTML(*this, protect(firstChild()).get(), html, WTF::move(options));
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-shadowroot-appendhtmlunsafe
ExceptionOr<void> ShadowRoot::appendHTMLUnsafe(Variant<Ref<TrustedHTML>, String>&& html, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), WTF::move(options), "ShadowRoot appendHTMLUnsafe"_s, markup);
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();
    return filterAndPreInsertHTMLUnsafe(*this, nullptr, markup, WTF::move(resolvedOptions.sanitizer), resolvedOptions.runScripts);
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-shadowroot-prependhtmlunsafe
ExceptionOr<void> ShadowRoot::prependHTMLUnsafe(Variant<Ref<TrustedHTML>, String>&& html, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), WTF::move(options), "ShadowRoot prependHTMLUnsafe"_s, markup);
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();
    return filterAndPreInsertHTMLUnsafe(*this, protect(firstChild()).get(), markup, WTF::move(resolvedOptions.sanitizer), resolvedOptions.runScripts);
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-shadowroot-sethtml
ExceptionOr<void> ShadowRoot::setHTML(String&& html, SetHTMLOptions&& options)
{
    auto sanitizerOrException = Sanitizer::parserConfigurationFromOptions(WTF::move(options.sanitizer), true);
    if (sanitizerOrException.hasException())
        return sanitizerOrException.releaseException();

    return replaceChildrenWithMarkup(html, { ParserContentPolicy::AllowDeclarativeShadowRoots, ParserContentPolicy::AlwaysParseAsHTML }, sanitizerOrException.releaseReturnValue());
}

String ShadowRoot::getHTML(GetHTMLOptions&& options) const
{
    return serializeFragment(*this, SerializedNodes::SubtreesOfChildren, nullptr, ResolveURLs::NoExcludingURLsForPrivacy, SerializationSyntax::HTML, options.serializableShadowRoots ? SerializeShadowRoots::Serializable : SerializeShadowRoots::Explicit, WTF::move(options.shadowRoots));
}

String ShadowRoot::innerHTML() const
{
    return serializeFragment(*this, SerializedNodes::SubtreesOfChildren, nullptr, ResolveURLs::NoExcludingURLsForPrivacy);
}

ExceptionOr<void> ShadowRoot::setInnerHTML(Variant<Ref<TrustedHTML>, String>&& html)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), SetHTMLUnsafeOptions { }, "ShadowRoot innerHTML"_s, markup, false, !document().isXMLDocument());
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();

    OptionSet<ParserContentPolicy> policy;
    if (resolvedOptions.runScripts)
        policy.add(ParserContentPolicy::DoNotMarkAlreadyStarted);
    return replaceChildrenWithMarkup(markup, policy, WTF::move(resolvedOptions.sanitizer));
}

Ref<Node> ShadowRoot::cloneNodeInternal(Document& document, CloningOperation type, CustomElementRegistry*) const
{
    RELEASE_ASSERT(m_mode != ShadowRootMode::UserAgent);
    ASSERT(m_isClonable);
    switch (type) {
    case CloningOperation::SelfWithTemplateContent: {
        RefPtr registry = customElementRegistry();
        if (registry && !registry->isScoped())
            registry = document.effectiveGlobalCustomElementRegistry();
        return create(document, m_mode, m_slotAssignmentMode,
            m_delegatesFocus ? ShadowRootDelegatesFocus::Yes : ShadowRootDelegatesFocus::No,
            Clonable::Yes,
            m_serializable ? ShadowRootSerializable::Yes : ShadowRootSerializable::No,
            m_availableToElementInternals ? ShadowRootAvailableToElementInternals::Yes : ShadowRootAvailableToElementInternals::No,
            WTF::move(registry),
            m_keepsCustomElementRegistryNull ? ShadowRootKeepsCustomElementRegistryNull::Yes : ShadowRootKeepsCustomElementRegistryNull::No);
    }
    case CloningOperation::SelfWithShadowTree:
    case CloningOperation::Everything:
        break;
    }

    RELEASE_ASSERT_NOT_REACHED(); // ShadowRoot is never cloned directly on its own.
}

SerializedNode ShadowRoot::serializeNode(CloningOperation type) const
{
    RELEASE_ASSERT(m_mode != ShadowRootMode::UserAgent);
    ASSERT(m_isClonable);
    switch (type) {
    case CloningOperation::SelfWithTemplateContent: {
        bool hasScopedRegistry = customElementRegistry() && customElementRegistry()->isScoped();
        return { SerializedNode::ShadowRoot { { },
            m_mode == ShadowRootMode::Open,
            m_slotAssignmentMode,
            m_delegatesFocus ? ShadowRootDelegatesFocus::Yes : ShadowRootDelegatesFocus::No,
            m_serializable ? ShadowRootSerializable::Yes : ShadowRootSerializable::No,
            m_availableToElementInternals ? ShadowRootAvailableToElementInternals::Yes : ShadowRootAvailableToElementInternals::No,
            usesNullCustomElementRegistry() || hasScopedRegistry,
            m_keepsCustomElementRegistryNull || hasScopedRegistry ? ShadowRootKeepsCustomElementRegistryNull::Yes : ShadowRootKeepsCustomElementRegistryNull::No
        } };
    }
    case CloningOperation::SelfWithShadowTree:
    case CloningOperation::Everything:
        break;
    }

    RELEASE_ASSERT_NOT_REACHED(); // ShadowRoot is never serialized directly on its own.
}

void ShadowRoot::removeAllEventListeners()
{
    DocumentFragment::removeAllEventListeners();
    for (RefPtr node = firstChild(); node; node = NodeTraversal::next(*node))
        node->removeAllEventListeners();
}

void ShadowRoot::renameSlotElement(HTMLSlotElement& slot, const AtomString& oldName, const AtomString& newName)
{
    ASSERT(m_slotAssignment);
    return m_slotAssignment->renameSlotElement(slot, oldName, newName, *this);
}

void ShadowRoot::addSlotElementByName(const AtomString& name, HTMLSlotElement& slot)
{
    ASSERT(&slot.rootNode() == this);
    if (!m_slotAssignment) {
        if (m_slotAssignmentMode == SlotAssignmentMode::Named)
            lazyInitialize(m_slotAssignment, makeUnique<NamedSlotAssignment>());
        else
            lazyInitialize(m_slotAssignment, makeUnique<ManualSlotAssignment>());
    }

    return m_slotAssignment->addSlotElementByName(name, slot, *this);
}

void ShadowRoot::removeSlotElementByName(const AtomString& name, HTMLSlotElement& slot, ContainerNode& oldParentOfRemovedTree)
{
    ASSERT(m_slotAssignment);
    return m_slotAssignment->removeSlotElementByName(name, slot, &oldParentOfRemovedTree, *this);
}

void ShadowRoot::slotManualAssignmentDidChange(HTMLSlotElement& slot, Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>>& previous, Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>>& current)
{
    ASSERT(m_slotAssignment);
    m_slotAssignment->slotManualAssignmentDidChange(slot, previous, current, *this);
}

void ShadowRoot::didRemoveManuallyAssignedNode(HTMLSlotElement& slot, const Node& node)
{
    ASSERT(m_slotAssignment);
    m_slotAssignment->didRemoveManuallyAssignedNode(slot, node, *this);
}

void ShadowRoot::slotFallbackDidChange(HTMLSlotElement& slot)
{
    ASSERT(&slot.rootNode() == this);
    return m_slotAssignment->slotFallbackDidChange(slot, *this);
}

const Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>>* ShadowRoot::assignedNodesForSlot(const HTMLSlotElement& slot)
{
    return m_slotAssignment ? m_slotAssignment->assignedNodesForSlot(slot, *this) : nullptr;
}

static std::optional<std::pair<AtomString, AtomString>> parsePartMapping(StringView mappingString)
{
    const auto end = mappingString.length();

    auto skipWhitespace = [&](auto position) {
        while (position < end && isASCIIWhitespace(mappingString[position]))
            ++position;
        return position;
    };

    auto collectValue = [&](auto position) {
        while (position < end && (!isASCIIWhitespace(mappingString[position]) && mappingString[position] != ':'))
            ++position;
        return position;
    };

    size_t begin = 0;
    begin = skipWhitespace(begin);

    auto firstPartEnd = collectValue(begin);
    if (firstPartEnd == begin)
        return { };

    auto firstPart = mappingString.substring(begin, firstPartEnd - begin).toAtomString();

    begin = skipWhitespace(firstPartEnd);
    if (begin == end)
        return std::make_pair(firstPart, firstPart);

    if (mappingString[begin] != ':')
        return { };

    begin = skipWhitespace(begin + 1);

    auto secondPartEnd = collectValue(begin);
    if (secondPartEnd == begin)
        return { };

    auto secondPart = mappingString.substring(begin, secondPartEnd - begin).toAtomString();

    begin = skipWhitespace(secondPartEnd);
    if (begin != end)
        return { };

    return std::make_pair(firstPart, secondPart);
}

static ShadowRoot::PartMappings parsePartMappingsList(StringView mappingsListString)
{
    ShadowRoot::PartMappings mappings;

    const auto end = mappingsListString.length();

    size_t begin = 0;
    while (begin < end) {
        size_t mappingEnd = begin;
        while (mappingEnd < end && mappingsListString[mappingEnd] != ',')
            ++mappingEnd;

        auto result = parsePartMapping(mappingsListString.substring(begin, mappingEnd - begin));
        if (result)
            mappings.add(result->first, Vector<AtomString, 1>()).iterator->value.append(result->second);

        if (mappingEnd == end)
            break;

        begin = mappingEnd + 1;
    }

    return mappings;
}

const ShadowRoot::PartMappings& ShadowRoot::partMappings() const
{
    if (!m_partMappings) {
        auto exportpartsValue = host()->attributeWithoutSynchronization(HTMLNames::exportpartsAttr);
        m_partMappings = parsePartMappingsList(exportpartsValue);
    }

    return *m_partMappings;
}

void ShadowRoot::invalidatePartMappings()
{
    m_partMappings = { };
}

Vector<Ref<ShadowRoot>> assignedShadowRootsIfSlotted(const Node& node)
{
    Vector<Ref<ShadowRoot>> result;
    for (CheckedPtr slot = node.assignedSlot(); slot; slot = slot->assignedSlot()) {
        ASSERT(slot->containingShadowRoot());
        result.append(protect(*slot->containingShadowRoot()));
    }
    return result;
}

Vector<Ref<WebAnimation>> ShadowRoot::getAnimations()
{
    return protect(document())->matchingAnimations([&](Element& target) {
        return target.containingShadowRoot() == this;
    });
}

void ShadowRoot::setReferenceTarget(const AtomString& referenceTarget)
{
    if (!document().settings().shadowRootReferenceTargetEnabled())
        return;

    if (m_referenceTarget == referenceTarget)
        return;

    m_referenceTarget = referenceTarget;

    if (CheckedPtr cache = document().existingAXObjectCache())
        cache->handleReferenceTargetChanged();
}

} // namespace WebCore
