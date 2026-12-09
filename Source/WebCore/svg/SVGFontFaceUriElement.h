/*
 * Copyright (C) 2007 Eric Seidel <eric@webkit.org>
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

#pragma once

#include "CachedFontClient.h"
#include "CachedResourceHandle.h"
#include "SVGElement.h"

namespace WebCore {

class CSSFontFaceSrcResourceValue;

class SVGFontFaceUriElement final : public SVGElement, public CachedFontClient {
    WEBCORE_MAKE_NODE_ALLOCATED(SVGFontFaceUriElement);
public:
    // Weak pointer factories besides EventTarget's, cleared when a GC finds the node dead (phase3-spec §7.4).
    using GCWeakPtrBases = GCWeakPtrBaseList<CachedResourceClient>;
    static SVGFontFaceUriElement& create(const QualifiedName&, Document&);

    virtual ~SVGFontFaceUriElement();

    // CachedResourceClient.
    void ref() const final { SVGElement::ref(); }
    void deref() const final { SVGElement::deref(); }

    Ref<CSSFontFaceSrcResourceValue> createSrcValue() const;

private:
    SVGFontFaceUriElement(const QualifiedName&, Document&);

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) final;
    void childrenChanged(const ChildChange&) final;
    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) final;
    bool rendererIsNeeded(const Style::ComputedStyle&) final { return false; }

    void loadFont();

    CachedResourceHandle<CachedFont> m_cachedFont;
};

} // namespace WebCore
