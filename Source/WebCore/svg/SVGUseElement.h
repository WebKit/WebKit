/*
 * Copyright (C) 2004, 2005, 2006, 2007, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2015-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2015 Google Inc. All rights reserved.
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

#include "CachedResourceHandle.h"
#include "CachedSVGDocumentClient.h"
#include "SVGGraphicsElement.h"
#include "SVGURIReference.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class CachedSVGDocument;

class SVGUseElement final : public SVGGraphicsElement, public SVGURIReference, private CachedSVGDocumentClient {
    WEBCORE_MAKE_NODE_ALLOCATED(SVGUseElement);
public:
    // Weak pointer factories besides EventTarget's, cleared when a GC finds the node dead (phase3-spec §7.4).
    using GCWeakPtrBases = GCWeakPtrBaseList<CachedResourceClient>;
    friend struct GCWeakPtrBaseAccess; // CachedSVGDocumentClient is a private base.
    static SVGUseElement& create(const QualifiedName&, Document&);
    virtual ~SVGUseElement();

    // CachedResourceClient.
    void ref() const final { SVGGraphicsElement::ref(); }
    void deref() const final { SVGGraphicsElement::deref(); }

    void invalidateShadowTree();
    void updateUserAgentShadowTree() final;

    RefPtr<SVGElement> clipChild() const;
    RenderElement* rendererClipChild() const;

    RefPtr<SVGGraphicsElement> visibleTargetGraphicsElement() const;

    const SVGLengthValue& x() const LIFETIME_BOUND { return m_x->currentValue(); }
    const SVGLengthValue& y() const LIFETIME_BOUND { return m_y->currentValue(); }
    const SVGLengthValue& width() const LIFETIME_BOUND { return m_width->currentValue(); }
    const SVGLengthValue& height() const LIFETIME_BOUND { return m_height->currentValue(); }

    SVGAnimatedLength& xAnimated() LIFETIME_BOUND { return m_x; }
    SVGAnimatedLength& yAnimated() LIFETIME_BOUND { return m_y; }
    SVGAnimatedLength& widthAnimated() LIFETIME_BOUND { return m_width; }
    SVGAnimatedLength& heightAnimated() LIFETIME_BOUND { return m_height; }

    using PropertyRegistry = SVGPropertyOwnerRegistry<SVGUseElement, SVGGraphicsElement, SVGURIReference>;

private:
    SVGUseElement(const QualifiedName&, Document&);

    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) override;
    void postConnectionSteps() final;
    void removingSteps(RemovalType, ContainerNode&) override;
    void buildPendingResource() override;

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) override;
    void svgAttributeChanged(const QualifiedName&) override;

    RenderPtr<RenderElement> createElementRenderer(UniqueRef<Style::ComputedStyle>&&, const RenderTreePosition&) override;
    Path toClipPath() override;
    bool selfHasRelativeLengths() const override;
    void notifyFinished(CachedResource&, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess) final;

    NODELETE Document* externalDocument() const;
    void updateExternalDocument();

    FloatRect getBBox(StyleUpdateStrategy = StyleUpdateStrategy::Allow) final;

    RefPtr<SVGElement> findTarget(AtomString* targetID = nullptr) const;

    void cloneTarget(ContainerNode&, SVGElement& target) const;
    NODELETE RefPtr<SVGElement> targetClone() const;

    void expandUseElementsInShadowTree() const;
    void expandSymbolElementsInShadowTree() const;
    void transferEventListenersToShadowTree() const;
    void transferSizeAttributesToTargetClone(SVGElement&) const;

    void clearShadowTree();
    void invalidateDependentShadowTrees();

    bool haveLoadedRequiredResources() override { return SVGURIReference::haveLoadedRequiredResources(); }
    void setHaveFiredLoadEvent(bool haveFiredLoadEvent) override { m_haveFiredLoadEvent = haveFiredLoadEvent; }
    bool haveFiredLoadEvent() const override { return m_haveFiredLoadEvent; }
    void setErrorOccurred(bool errorOccurred) override { m_errorOccurred = errorOccurred; }
    bool errorOccurred() const override { return m_errorOccurred; }

    bool isValid() const override { return SVGTests::isValid(); }

    const Ref<SVGAnimatedLength> m_x { SVGAnimatedLength::create(this, SVGLengthMode::Width) };
    const Ref<SVGAnimatedLength> m_y { SVGAnimatedLength::create(this, SVGLengthMode::Height) };
    const Ref<SVGAnimatedLength> m_width { SVGAnimatedLength::create(this, SVGLengthMode::Width) };
    const Ref<SVGAnimatedLength> m_height { SVGAnimatedLength::create(this, SVGLengthMode::Height) };

    bool m_haveFiredLoadEvent { false };
    bool m_errorOccurred { false };
    bool m_shadowTreeNeedsUpdate { true };
    CachedResourceHandle<CachedSVGDocument> m_externalDocument;
};

}
