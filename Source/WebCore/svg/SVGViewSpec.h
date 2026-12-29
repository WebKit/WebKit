/*
 * Copyright (C) 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2018-2026 Apple Inc. All rights reserved.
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

#include "ExceptionOr.h"
#include "SVGFitToViewBox.h"
#include "SVGFragmentIdentifier.h"
#include "SVGZoomAndPan.h"
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class SVGElement;
class SVGTransformList;
class WeakPtrImplWithEventTargetData;

class SVGViewSpec final : public RefCounted<SVGViewSpec>, public SVGFitToViewBox, public SVGZoomAndPan {
    WTF_MAKE_TZONE_ALLOCATED(SVGViewSpec);
public:
    static Ref<SVGViewSpec> create(SVGElement& contextElement)
    {
        return adoptRef(*new SVGViewSpec(contextElement));
    }

    void apply(const SVGFragmentIdentifier::ViewSpecification&);
    void reset();
    void resetContextElement() { m_contextElement = nullptr; }

    String transformString() const { return m_transform->valueAsString(); }
    const Ref<SVGTransformList>& transform() LIFETIME_BOUND { return m_transform; }

    using SVGZoomAndPan::setZoomAndPan;
    ExceptionOr<void> setZoomAndPan(unsigned short) { return Exception { ExceptionCode::NoModificationAllowedError }; }

    SVGElement* contextElementConcurrently() const { return m_contextElement; }

    using PropertyRegistry = SVGPropertyOwnerRegistryBase<SVGViewSpec, SVGFitToViewBox>;

private:
    explicit SVGViewSpec(SVGElement&);

    WeakPtr<SVGElement, WeakPtrImplWithEventTargetData> m_contextElement;
    const Ref<SVGTransformList> m_transform;
};

} // namespace WebCore
