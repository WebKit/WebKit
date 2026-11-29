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

#pragma once

#include <WebCore/CSSValuePool.h>
#include <WebCore/ContainerNodeInlines.h>
#include <WebCore/Document.h>
#include <WebCore/Editor.h>
#include <WebCore/HTMLNames.h>
#include <WebCore/RenderElement.h>
#include <WebCore/StyleListStyleType.h>
#include <WebCore/StyledElement.h>
#include <WebCore/VisibleSelection.h>
#include <wtf/text/AtomString.h>

// Support for TextListParser.swift: a type C++ reads its results through, and forwarders for C++ that Swift can't call.

namespace WebCore::CxxInteropSupport {

// The attributes that nodeAttributesForSmartList() gives a Smart List's list element. A null value means no attribute.
struct SmartListAttributes {
    AtomString start;
    AtomString style;
    AtomString className;
};

// `Style::createCSSValue` is a function object, and Swift can only reach a renderer's style unsafely. This takes the
// element, which must have a renderer, because Swift 6.3 imports `Element::renderer()` as `Node::renderer()`.
inline Ref<CSSValue> createCSSValue(const StyledElement& element, const Style::ListStyleType& listStyleType)
{
    CheckedPtr renderer = element.renderer();
    CheckedRef style = renderer->style();
    return Style::createCSSValue(CSSValuePool::singleton(), style, listStyleType);
}

// Swift 6.4 calls `ListStyleType`'s defaulted `operator==` without defining it, which doesn't link in release builds,
// where C++ inlines it everywhere.
inline bool listStyleTypesAreEqual(const Style::ListStyleType& a, const Style::ListStyleType& b)
{
    return a == b;
}

// Swift 6.3 can't call `RefPtr<Document>::get()` or `Document`'s members.
inline bool isSmartListsEnabled(const VisibleSelection& selection)
{
    RefPtr document = selection.document();
    return document && protect(document->editor())->isSmartListsEnabled();
}

// Swift 6.4 doesn't import `VisibleSelection::base()`, which returns a reference.
inline Position selectionBase(const VisibleSelection& selection)
{
    return selection.base();
}

// Swift doesn't import `HTMLNames`' `LazyNeverDestroyed` attribute names.
inline QualifiedName startAttr()
{
    return HTMLNames::startAttr;
}

} // namespace WebCore::CxxInteropSupport
