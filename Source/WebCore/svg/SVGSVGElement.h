/*
 * Copyright (C) 2004, 2005, 2006 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2007, 2010 Rob Buis <buis@kde.org>
 * Copyright (C) 2015-2026 Apple Inc. All rights reserved.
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

#include "FloatPoint.h"
#include "SVGFitToViewBox.h"
#include "SVGGraphicsElement.h"
#include "SVGZoomAndPan.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

struct DOMMatrix2DInit;
struct NaturalDimensions;
class RenderElement;
class SMILTimeContainer;
class SVGAngle;
class SVGFragmentIdentifier;
class SVGFragmentIdentifierCandidates;
class SVGLength;
class SVGMatrix;
class SVGNumber;
class SVGRect;
class SVGTransform;
class SVGViewElement;
class SVGViewSpec;

enum class AllowsSpatialMediaFragments : bool { No, Yes };

class SVGSVGElement final : public SVGGraphicsElement, public SVGFitToViewBox, public SVGZoomAndPan {
    WTF_MAKE_TZONE_ALLOCATED(SVGSVGElement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SVGSVGElement);
public: // DOM
    float currentScale() const;
    void setCurrentScale(float);

    SVGPoint& currentTranslate() LIFETIME_BOUND { return m_currentTranslate; }
    FloatPoint currentTranslateValue() const { return m_currentTranslate->value(); }

    bool useCurrentView() const { return m_useCurrentView; }
    SVGViewSpec& currentView();

    Ref<NodeList> getIntersectionList(SVGRect&, SVGElement* referenceElement);
    Ref<NodeList> getEnclosureList(SVGRect&, SVGElement* referenceElement);
    static bool checkIntersection(Ref<SVGElement>&&, SVGRect&);
    static bool checkEnclosure(Ref<SVGElement>&&, SVGRect&);

    void deselectAll();

    NODELETE static Ref<SVGNumber> createSVGNumber();
    static Ref<SVGLength> createSVGLength();
    NODELETE static Ref<SVGAngle> createSVGAngle();
    NODELETE static Ref<SVGPoint> createSVGPoint();
    NODELETE static Ref<SVGMatrix> createSVGMatrix();
    NODELETE static Ref<SVGRect> createSVGRect();
    static Ref<SVGTransform> createSVGTransform();
    static Ref<SVGTransform> createSVGTransformFromMatrix(DOMMatrix2DInit&&);

    RefPtr<Element> getElementById(const AtomString&);

    void pauseAnimations();
    void unpauseAnimations();
    bool resumePausedAnimationsIfNeeded(const IntRect&);
    NODELETE bool animationsPaused() const;
    float getCurrentTime() const;
    void setCurrentTime(float);
    
    unsigned suspendRedraw(unsigned) { return 1; }
    void unsuspendRedraw(unsigned) { }
    void unsuspendRedrawAll() { }
    void forceRedraw() { }

public:
    static Ref<SVGSVGElement> create(const QualifiedName&, Document&);
    static Ref<SVGSVGElement> create(Document&);
    bool setViewForFragment(StringView fragmentIdentifier);
    void resetViewToDefault();

    void setIgnoresPreserveAspectRatioForSVGImage(bool ignores) { m_ignoresPreserveAspectRatioForSVGImage = ignores; }

    using PropertyRegistry = SVGPropertyOwnerRegistry<SVGSVGElement, SVGGraphicsElement, SVGFitToViewBox>;
    using SVGGraphicsElement::ref;
    using SVGGraphicsElement::deref;

    SMILTimeContainer& timeContainer() LIFETIME_BOUND { return m_timeContainer.get(); }
    const SMILTimeContainer& timeContainer() const LIFETIME_BOUND { return m_timeContainer.get(); }

    void setCurrentTranslate(const FloatPoint&); // Used to pan.
    void updateCurrentTranslate();

    bool hasIntrinsicWidth() const;
    bool hasIntrinsicHeight() const;
    float intrinsicWidth() const;
    float intrinsicHeight() const;

    bool hasIntrinsicDimensions() const;

    // https://drafts.csswg.org/css-images-3/#natural-dimensions
    NaturalDimensions naturalDimensions() const;
    NaturalDimensions naturalDimensionsForFragment(const SVGFragmentIdentifierCandidates&, AllowsSpatialMediaFragments);
    NaturalDimensions naturalDimensionsInCurrentView() const;

    FloatSize currentViewportSizeExcludingZoom() const;
    void invalidateCachedViewportSizes() const
    {
        m_cachedViewportSizeExcludingZoom = std::nullopt;
        m_cachedViewportSizeForLengthResolution = std::nullopt;
    }

    FloatSize viewportSizeForLengthResolution() const;

    FloatRect currentViewBoxRect() const;
    bool hasSynthesizedViewBoxForSVGImage() const;

    NODELETE bool viewBoxDisablesPainting() const;

    AffineTransform viewBoxToViewTransform(float viewWidth, float viewHeight) const;
    bool hasTransformRelatedAttributes() const final;
    bool mapsTransformAttributeToStyle() const final;

    const SVGLengthValue& x() const LIFETIME_BOUND { return m_x->currentValue(); }
    const SVGLengthValue& y() const LIFETIME_BOUND { return m_y->currentValue(); }
    const SVGLengthValue& width() const LIFETIME_BOUND { return m_width->currentValue(); }
    const SVGLengthValue& height() const LIFETIME_BOUND { return m_height->currentValue(); }

    SVGAnimatedLength& xAnimated() LIFETIME_BOUND { return m_x; }
    SVGAnimatedLength& yAnimated() LIFETIME_BOUND { return m_y; }
    SVGAnimatedLength& widthAnimated() LIFETIME_BOUND { return m_width; }
    SVGAnimatedLength& heightAnimated() LIFETIME_BOUND { return m_height; }

    void inheritViewAttributes(const SVGViewElement&);
    void invalidateCurrentView(RenderElement&);

private:
    SVGSVGElement(const QualifiedName&, Document&);
    virtual ~SVGSVGElement();

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) override;
    void svgAttributeChanged(const QualifiedName&) override;
    bool selfHasRelativeLengths() const override;
    bool isValid() const override;
    bool supportsFocus() const final;

    bool rendererIsNeeded(const Style::ComputedStyle&) override;
    RenderPtr<RenderElement> createElementRenderer(UniqueRef<Style::ComputedStyle>&&, const RenderTreePosition&) override;
    bool isReplaced(const Style::ComputedStyle* = nullptr) const final;
    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) override;
    void removingSteps(RemovalType, ContainerNode&) override;
    void prepareForDocumentSuspension() override;
    void resumeFromDocumentSuspension() override;
    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) override;

    AffineTransform localCoordinateSpaceTransform(CTMScope) const override;
    RefPtr<LocalFrame> frameForCurrentScale() const;
    Ref<NodeList> collectIntersectionOrEnclosureList(SVGRect&, SVGElement*, bool (*checkFunction)(SVGElement&, SVGRect&));

    FloatSize computeCurrentViewportSizeExcludingZoom() const;
    FloatRect synthesizedViewBoxForSVGImage(float viewWidth, float viewHeight) const;
    NaturalDimensions naturalDimensions(const FloatRect& viewBox) const;

    struct SelectedView {
        RefPtr<SVGViewElement> viewElement; // Null if the fragment doesn't name a <view>.
    };
    // Fills in the view that the fragment selects, or returns std::nullopt if it selects none.
    std::optional<SelectedView> resolveViewForFragment(const SVGFragmentIdentifier&, AllowsSpatialMediaFragments, SVGViewSpec&) const;
    std::optional<FloatRect> viewBoxForFragment(const SVGFragmentIdentifier&, AllowsSpatialMediaFragments);
    RefPtr<SVGViewElement> findViewAnchor(StringView fragmentIdentifier) const;
    SVGSVGElement* findRootAnchor(StringView) const;
    void setCurrentViewElement(SVGViewElement&);
    void copyViewAttributesTo(SVGViewSpec&) const;
    void copyViewAttributesTo(SVGViewSpec&, const SVGViewElement&) const;

    const Ref<SMILTimeContainer> m_timeContainer;
    const RefPtr<SVGViewSpec> m_viewSpec;
    RefPtr<SVGViewElement> m_currentViewElement;
    String m_currentViewFragmentIdentifier;

    const Ref<SVGPoint> m_currentTranslate { SVGPoint::create() };

    mutable std::optional<FloatSize> m_cachedViewportSizeExcludingZoom;
    mutable std::optional<FloatSize> m_cachedViewportSizeForLengthResolution;

    float m_currentScale { 1 };
    bool m_useCurrentView { false };
    bool m_ignoresPreserveAspectRatioForSVGImage { false };

    const Ref<SVGAnimatedLength> m_x { SVGAnimatedLength::create(this, SVGLengthMode::Width) };
    const Ref<SVGAnimatedLength> m_y { SVGAnimatedLength::create(this, SVGLengthMode::Height) };
    const Ref<SVGAnimatedLength> m_width { SVGAnimatedLength::create(this, SVGLengthMode::Width, "100%"_s) };
    const Ref<SVGAnimatedLength> m_height { SVGAnimatedLength::create(this, SVGLengthMode::Height, "100%"_s) };
};

} // namespace WebCore
