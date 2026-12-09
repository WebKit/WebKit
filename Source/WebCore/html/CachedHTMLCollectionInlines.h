/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/CachedHTMLCollection.h>
#include <WebCore/CollectionIndexCacheInlines.h>
#include <WebCore/CollectionTraversalInlines.h>
#include <WebCore/HTMLCollectionInlines.h>
#include <WebCore/TreeScopeInlines.h>

namespace WebCore {

template <typename HTMLCollectionClass>
CachedHTMLCollection<HTMLCollectionClass>::~CachedHTMLCollection()
{
    // Runs at sweep, when the owner node may be dead: do not reach the document through it.
    if (m_indexCache.hasValidCache())
        releaseNodeListInvalidationCountAfterSweep(m_documentOfValidCache, invalidationType());
}

template <typename HTMLCollectionClass>
unsigned CachedHTMLCollection<HTMLCollectionClass>::length() const
{
    // CRTP: HTMLCollectionClass always derives from CachedHTMLCollection<HTMLCollectionClass>.
    return m_indexCache.nodeCount(uncheckedDowncast<HTMLCollectionClass>(*this));
}

template <typename HTMLCollectionClass>
Element* CachedHTMLCollection<HTMLCollectionClass>::item(unsigned offset) const
{
    // CRTP: HTMLCollectionClass always derives from CachedHTMLCollection<HTMLCollectionClass>.
    return m_indexCache.nodeAt(uncheckedDowncast<HTMLCollectionClass>(*this), offset);
}

template <typename HTMLCollectionClass>
size_t CachedHTMLCollection<HTMLCollectionClass>::memoryCost() const
{
    // memoryCost() may be invoked concurrently from a GC thread, and we need to be careful about what data we access here and how.
    // Accessing m_indexCache.memoryCost() is safe because because it doesn't involve any pointer chasing.
    // HTMLCollection::memoryCost() ensures its own thread safety.
    return m_indexCache.memoryCost() + HTMLCollection::memoryCost();
}

template <typename HTMLCollectionClass>
void CachedHTMLCollection<HTMLCollectionClass>::invalidateCacheForDocument(Document& document)
{
    HTMLCollection::invalidateCacheForDocument(document);
    if (m_indexCache.hasValidCache()) {
        document.unregisterCollection(*this);
        m_indexCache.invalidate();
    }
}

static inline bool nameShouldBeVisibleInDocumentAll(HTMLElement& element)
{
    // https://html.spec.whatwg.org/multipage/infrastructure.html#all-named-elements
    return element.hasTagName(HTMLNames::aTag)
        || element.hasTagName(HTMLNames::buttonTag)
        || element.hasTagName(HTMLNames::embedTag)
        || element.hasTagName(HTMLNames::formTag)
        || element.hasTagName(HTMLNames::frameTag)
        || element.hasTagName(HTMLNames::framesetTag)
        || element.hasTagName(HTMLNames::iframeTag)
        || element.hasTagName(HTMLNames::imgTag)
        || element.hasTagName(HTMLNames::inputTag)
        || element.hasTagName(HTMLNames::mapTag)
        || element.hasTagName(HTMLNames::metaTag)
        || element.hasTagName(HTMLNames::objectTag)
        || element.hasTagName(HTMLNames::selectTag)
        || element.hasTagName(HTMLNames::textareaTag);
}

static inline bool nameShouldBeVisibleInDocumentAll(Element& element)
{
    auto* htmlElement = dynamicDowncast<HTMLElement>(element);
    return htmlElement && nameShouldBeVisibleInDocumentAll(*htmlElement);
}

template <typename HTMLCollectionClass>
Element* CachedHTMLCollection<HTMLCollectionClass>::namedItem(const AtomString& name) const
{
    // http://msdn.microsoft.com/workshop/author/dhtml/reference/methods/nameditem.asp
    // This method first searches for an object with a matching id
    // attribute. If a match is not found, the method then searches for an
    // object with a matching name attribute, but only on those elements
    // that are allowed a name attribute.

    if (name.isEmpty())
        return nullptr;

    Ref root = rootNode();
    if (traversalType != CollectionTraversalType::CustomForwardOnly && root->isInTreeScope()) {
        WeakPtr<Element, WeakPtrImplWithEventTargetData> candidate;

        Ref treeScope = root->treeScope();
        if (treeScope->hasElementWithId(name)) {
            if (!treeScope->containsMultipleElementsWithId(name))
                candidate = treeScope->getElementById(name);
        } else if (treeScope->hasElementWithName(name)) {
            if (!treeScope->containsMultipleElementsWithName(name)) {
                if ((candidate = treeScope->getElementByName(name))) {
                    if (!is<HTMLElement>(*candidate))
                        candidate = nullptr;
                    else if (type() == CollectionType::DocAll && !nameShouldBeVisibleInDocumentAll(*candidate))
                        candidate = nullptr;
                }
            }
        } else
            return nullptr;

        // CRTP: HTMLCollectionClass always derives from CachedHTMLCollection<HTMLCollectionClass>. No pin (GC DOM): the
        // candidate is in the tree scope's tree, and elementMatches() runs no script.
        if (candidate && uncheckedDowncast<HTMLCollectionClass>(*this).elementMatches(*candidate)) {
            if (traversalType == CollectionTraversalType::ChildrenOnly ? candidate->parentNode() == root.ptr() : candidate->isDescendantOf(root))
                return candidate.get();
        }
    }

    return namedItemSlow(name);
}

template <typename HTMLCollectionClass>
auto CachedHTMLCollection<HTMLCollectionClass>::collectionBegin() const -> Iterator
{
    // CRTP: HTMLCollectionClass always derives from CachedHTMLCollection<HTMLCollectionClass>. No pin (GC DOM): the root
    // is the collection's traced owner or the root of the owner's tree scope.
    return Traversal::begin(uncheckedDowncast<HTMLCollectionClass>(*this), rootNode());
}

template <typename HTMLCollectionClass>
auto CachedHTMLCollection<HTMLCollectionClass>::collectionLast() const -> Iterator
{
    // CRTP: HTMLCollectionClass always derives from CachedHTMLCollection<HTMLCollectionClass>. No pin, as in collectionBegin().
    return Traversal::last(uncheckedDowncast<HTMLCollectionClass>(*this), rootNode());
}

template <typename HTMLCollectionClass>
void CachedHTMLCollection<HTMLCollectionClass>::collectionTraverseForward(Iterator& current, unsigned count, unsigned& traversedCount) const
{
    // CRTP: HTMLCollectionClass always derives from CachedHTMLCollection<HTMLCollectionClass>.
    Traversal::traverseForward(uncheckedDowncast<HTMLCollectionClass>(*this), current, count, traversedCount);
}

template <typename HTMLCollectionClass>
void CachedHTMLCollection<HTMLCollectionClass>::collectionTraverseBackward(Iterator& current, unsigned count) const
{
    // CRTP: HTMLCollectionClass always derives from CachedHTMLCollection<HTMLCollectionClass>.
    Traversal::traverseBackward(uncheckedDowncast<HTMLCollectionClass>(*this), current, count);
}

template <typename HTMLCollectionClass>
bool CachedHTMLCollection<HTMLCollectionClass>::collectionCanTraverseBackward() const
{
    return traversalType != CollectionTraversalType::CustomForwardOnly;
}

}
