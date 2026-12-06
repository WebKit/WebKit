/*
 * Copyright (C) 2007 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2018-2019 Apple Inc. All rights reserved.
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

#include "CommonAtomStrings.h"
#include "Path.h"
#include "SVGNames.h"
#include "SVGPath.h"
#include "SVGPathByteStream.h"
#include "SVGTextContentElement.h"
#include "SVGURIReference.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

enum SVGTextPathMethodType {
    SVGTextPathMethodUnknown = 0,
    SVGTextPathMethodAlign,
    SVGTextPathMethodStretch
};

enum SVGTextPathSpacingType {
    SVGTextPathSpacingUnknown = 0,
    SVGTextPathSpacingAuto,
    SVGTextPathSpacingExact
};

enum SVGTextPathSideType {
    SVGTextPathSideUnknown = 0,
    SVGTextPathSideLeft,
    SVGTextPathSideRight
};

template<>
struct SVGPropertyTraits<SVGTextPathMethodType> {
    static unsigned highestEnumValue() { return SVGTextPathMethodStretch; }

    static RefPtr<StringImpl> toString(SVGTextPathMethodType type)
    {
        switch (type) {
        case SVGTextPathMethodUnknown:
            return emptyString();
        case SVGTextPathMethodAlign:
            return "align"_si;
        case SVGTextPathMethodStretch:
            return "stretch"_si;
        }
    
        ASSERT_NOT_REACHED();
        return emptyString();
    }

    static SVGTextPathMethodType fromString(SVGElement&, StringImpl* value)
    {
        if (equal(value, "align"_s))
            return SVGTextPathMethodAlign;
        if (equal(value, "stretch"_s))
            return SVGTextPathMethodStretch;
        return SVGTextPathMethodUnknown;
    }
};

template<>
struct SVGPropertyTraits<SVGTextPathSpacingType> {
    static unsigned highestEnumValue() { return SVGTextPathSpacingExact; }

    static RefPtr<StringImpl> toString(SVGTextPathSpacingType type)
    {
        switch (type) {
        case SVGTextPathSpacingUnknown:
            return emptyString();
        case SVGTextPathSpacingAuto:
            return autoAtom();
        case SVGTextPathSpacingExact:
            return "exact"_si;
        }

        ASSERT_NOT_REACHED();
        return emptyString();
    }

    static SVGTextPathSpacingType fromString(SVGElement&, StringImpl* value)
    {
        if (equal(value, autoAtom()))
            return SVGTextPathSpacingAuto;
        if (equal(value, "exact"_s))
            return SVGTextPathSpacingExact;
        return SVGTextPathSpacingUnknown;
    }
};

template<>
struct SVGPropertyTraits<SVGTextPathSideType> {
    static unsigned highestEnumValue() { return SVGTextPathSideRight; }

    static RefPtr<StringImpl> toString(SVGTextPathSideType type)
    {
        switch (type) {
        case SVGTextPathSideUnknown:
            return emptyString();
        case SVGTextPathSideLeft:
            return "left"_si;
        case SVGTextPathSideRight:
            return "right"_si;
        }

        ASSERT_NOT_REACHED();
        return emptyString();
    }

    static SVGTextPathSideType fromString(SVGElement&, StringImpl* value)
    {
        if (equal(value, "left"_s))
            return SVGTextPathSideLeft;
        if (equal(value, "right"_s))
            return SVGTextPathSideRight;
        return SVGTextPathSideUnknown;
    }
};

class SVGTextPathElement final : public SVGTextContentElement, public SVGURIReference {
    WTF_MAKE_TZONE_ALLOCATED(SVGTextPathElement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SVGTextPathElement);
public:
    // Forward declare enumerations in the W3C naming scheme, for IDL generation.
    enum {
        TEXTPATH_METHODTYPE_UNKNOWN = SVGTextPathMethodUnknown,
        TEXTPATH_METHODTYPE_ALIGN = SVGTextPathMethodAlign,
        TEXTPATH_METHODTYPE_STRETCH = SVGTextPathMethodStretch,
        TEXTPATH_SPACINGTYPE_UNKNOWN = SVGTextPathSpacingUnknown,
        TEXTPATH_SPACINGTYPE_AUTO = SVGTextPathSpacingAuto,
        TEXTPATH_SPACINGTYPE_EXACT = SVGTextPathSpacingExact,
        TEXTPATH_SIDETYPE_UNKNOWN = SVGTextPathSideUnknown,
        TEXTPATH_SIDETYPE_LEFT = SVGTextPathSideLeft,
        TEXTPATH_SIDETYPE_RIGHT = SVGTextPathSideRight
    };

    static Ref<SVGTextPathElement> create(const QualifiedName&, Document&);

    const SVGLengthValue& startOffset() const LIFETIME_BOUND { return m_startOffset->currentValue(); }
    SVGTextPathMethodType method() const { return m_method->currentValue<SVGTextPathMethodType>(); }
    SVGTextPathSpacingType spacing() const { return m_spacing->currentValue<SVGTextPathSpacingType>(); }
    SVGTextPathSideType side() const { return m_side->currentValue<SVGTextPathSideType>(); }

    const SVGPathByteStream& byteStreamForPathAttribute() const LIFETIME_BOUND;
    Path pathForPathAttribute() const;

    SVGAnimatedLength& startOffsetAnimated() LIFETIME_BOUND { return m_startOffset; }
    SVGAnimatedEnumeration& methodAnimated() LIFETIME_BOUND { return m_method; }
    SVGAnimatedEnumeration& spacingAnimated() LIFETIME_BOUND { return m_spacing; }
    SVGAnimatedEnumeration& sideAnimated() LIFETIME_BOUND { return m_side; }

    using PropertyRegistry = SVGPropertyOwnerRegistry<SVGTextPathElement, SVGTextContentElement, SVGURIReference>;

private:
    SVGTextPathElement(const QualifiedName&, Document&);
    virtual ~SVGTextPathElement();

    void postConnectionSteps() override;

    void attributeChanged(const QualifiedName&, AtomStringImpl* oldValue, AtomStringImpl* newValue, AttributeModificationReason) override;
    void svgAttributeChanged(const QualifiedName&) override;

    RenderPtr<RenderElement> createElementRenderer(UniqueRef<Style::ComputedStyle>&&, const RenderTreePosition&) override;
    bool childShouldCreateRenderer(const Node&) const override;
    bool rendererIsNeeded(const Style::ComputedStyle&) override;

    void clearResourceReferences();
    void buildPendingResource() override;
    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) override;
    void removingSteps(RemovalType, ContainerNode&) override;

    bool selfHasRelativeLengths() const override;

    const Ref<SVGAnimatedLength> m_startOffset { SVGAnimatedLength::create(this, SVGLengthMode::Other) };
    const Ref<SVGAnimatedEnumeration> m_method { SVGAnimatedEnumeration::create(this, SVGTextPathMethodAlign) };
    const Ref<SVGAnimatedEnumeration> m_spacing { SVGAnimatedEnumeration::create(this, SVGTextPathSpacingExact) };
    const Ref<SVGAnimatedPath> m_pathAttribute { SVGAnimatedPath::create(this) };
    const Ref<SVGAnimatedEnumeration> m_side { SVGAnimatedEnumeration::create(this, SVGTextPathSideLeft) };
};

} // namespace WebCore
