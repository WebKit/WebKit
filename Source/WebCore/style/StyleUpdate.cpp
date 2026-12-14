/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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
#include "StyleUpdate.h"

#include "ComposedTreeAncestorIterator.h"
#include "ContainerNodeInlines.h"
#include "Document.h"
#include "Element.h"
#include "NodeRenderStyle.h"
#include "RenderElement.h"
#include "SlotAssignment.h"
#include "Text.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore::Style {

WTF_MAKE_TZONE_ALLOCATED_IMPL(Update);

Update::Update(Document& document)
    : m_document(document)
{
}

Update::~Update() = default;

const ElementUpdate* Update::elementUpdate(const Element& element) const
{
    auto it = m_elements.find(&element);
    if (it == m_elements.end())
        return nullptr;
    return &it->value;
}

ElementUpdate* Update::elementUpdate(const Element& element)
{
    auto it = m_elements.find(&element);
    if (it == m_elements.end())
        return nullptr;
    return &it->value;
}

const TextUpdate* Update::textUpdate(const Text& text) const
{
    auto it = m_texts.find(&text);
    if (it == m_texts.end())
        return nullptr;
    return &it->value;
}

const Style::ComputedStyle* Update::elementStyle(const Element& element) const
{
    if (auto* update = elementUpdate(element))
        return update->style.get();
    return element.renderOrDisplayContentsStyle();
}

Style::ComputedStyle* Update::elementStyle(const Element& element)
{
    if (auto* update = elementUpdate(element))
        return update->style.get();
    return const_cast<Style::ComputedStyle*>(element.renderOrDisplayContentsStyle());
}

void Update::addElement(Element& element, Element* parent, ElementUpdate&& elementUpdate)
{
    ASSERT(composedTreeAncestors(element).first() == parent);
    ASSERT(!m_elements.contains(&element));

    m_roots.remove(element);
    addPossibleRoot(parent);

    if (elementUpdate.mayNeedRebuildRoot)
        addPossibleRebuildRoot(element, parent);

    m_elements.add(element, WTF::move(elementUpdate));
}

void Update::addText(Text& text, Element* parent, TextUpdate&& textUpdate)
{
    ASSERT(composedTreeAncestors(text).first() == parent);

    addPossibleRoot(parent);

    auto result = m_texts.add(text, WTF::move(textUpdate));

    if (!result.isNewEntry) {
        auto& entry = result.iterator->value;
        auto startOffset = std::min(entry.offset, textUpdate.offset);
        auto endOffset = std::max(entry.offset + entry.length, textUpdate.offset + textUpdate.length);
        entry.offset = startOffset;
        entry.length = endOffset - startOffset;
        
        ASSERT(!entry.inheritedDisplayContentsStyle || !textUpdate.inheritedDisplayContentsStyle);
        if (!entry.inheritedDisplayContentsStyle)
            entry.inheritedDisplayContentsStyle = WTF::move(textUpdate.inheritedDisplayContentsStyle);
    }
}

void Update::addText(Text& text, TextUpdate&& textUpdate)
{
    addText(text, protect(composedTreeAncestors(text).first()), WTF::move(textUpdate));
}

void Update::addRendererStateUpdate(Element& element)
{
    RefPtr parent = composedTreeAncestors(element).first();
    m_roots.remove(element);
    addPossibleRoot(parent.get());
    element.setNeedsRendererStateUpdate(true);
}

void Update::addNonRenderedElementRequiringStyle(Element& element)
{
    ASSERT(m_elements.contains(&element));
    m_nonRenderedElementsRequiringStyle.append(element);
}

void Update::addRenderViewStateUpdate()
{
    // Adding the document as a root is enough to make the render tree update run.
    // RenderTreeUpdater transfers the document-level state to RenderView in every update.
    addPossibleRoot(nullptr);
}

void Update::addInitialContainingBlockUpdate(std::unique_ptr<Style::ComputedStyle> style)
{
    m_initialContainingBlockUpdate = WTF::move(style);
}

void Update::addPossibleRoot(Element* element)
{
    if (!element) {
        m_roots.add(m_document);
        return;
    }
    if (element->needsRendererStateUpdate() || m_elements.contains(element))
        return;
    m_roots.add(*element);
}

void Update::addPossibleRebuildRoot(Element& element, Element* parent)
{
    if (parent && m_rebuildRoots.contains(*parent))
        return;

    m_rebuildRoots.add(element);
}

}
