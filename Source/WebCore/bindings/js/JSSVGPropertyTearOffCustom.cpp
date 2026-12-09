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

#include "JSSVGAngle.h"
#include "JSSVGAnimatedAngle.h"
#include "JSSVGAnimatedBoolean.h"
#include "JSSVGAnimatedEnumeration.h"
#include "JSSVGAnimatedInteger.h"
#include "JSSVGAnimatedLength.h"
#include "JSSVGAnimatedLengthList.h"
#include "JSSVGAnimatedNumber.h"
#include "JSSVGAnimatedNumberList.h"
#include "JSSVGAnimatedPreserveAspectRatio.h"
#include "JSSVGAnimatedRect.h"
#include "JSSVGAnimatedString.h"
#include "JSSVGAnimatedTransformList.h"
#include "JSSVGLength.h"
#include "JSSVGLengthList.h"
#include "JSSVGMatrix.h"
#include "JSSVGNumber.h"
#include "JSSVGNumberList.h"
#include "JSSVGPoint.h"
#include "JSSVGPointList.h"
#include "JSSVGPreserveAspectRatio.h"
#include "JSSVGRect.h"
#include "JSSVGStringList.h"
#include "JSSVGTransform.h"
#include "JSSVGTransformList.h"
#include "SVGElement.h"
#include "WebCoreOpaqueRootInlines.h"

namespace WebCore {

// The JSCustomMarkFunction of the SVG property tear-offs: SVGAnimated* properties, the lists and their items.
//
// The wrapper of a tear-off keeps the tear-off's context element alive. The element detaches its properties when it
// is destroyed, and a detached property behaves differently (a list inserts it instead of a clone of it; changing it
// no longer changes the attribute). The element is destroyed at a GC-dependent time after it became unreachable, so
// script that still holds a tear-off must keep the element. The custom mark is an output constraint: it sees an item
// that moves to a list of another element.
template<typename Visitor, typename Property>
static ALWAYS_INLINE void visitContextElementOfSVGProperty(Visitor& visitor, const Property& property)
{
    // Cannot ref on the GC thread.
    SUPPRESS_UNCOUNTED_ARG SUPPRESS_UNCHECKED_ARG visitGCNode(visitor, property.contextElementConcurrently());
}

#define DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSClassName) \
    template<typename Visitor> \
    void JSClassName::visitAdditionalChildrenInGCThread(Visitor& visitor) \
    { \
        visitContextElementOfSVGProperty(visitor, wrapped()); \
    } \
    DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(JSClassName)

DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedAngle);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedBoolean);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedEnumeration);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedInteger);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedLength);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedLengthList);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedNumber);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedNumberList);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedPreserveAspectRatio);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedRect);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedString);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAnimatedTransformList);

DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGLengthList);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGNumberList);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGPointList);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGStringList);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGTransformList);

DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGAngle);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGLength);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGMatrix);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGNumber);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGPoint);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGPreserveAspectRatio);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGRect);
DEFINE_SVG_PROPERTY_TEAR_OFF_CUSTOM_MARK(JSSVGTransform);

} // namespace WebCore
