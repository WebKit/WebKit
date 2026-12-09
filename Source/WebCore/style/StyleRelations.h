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

#pragma once

#include "BoxSides.h"
#include <wtf/EnumSet.h>
#include <wtf/Forward.h>
#include <wtf/OptionSet.h>

namespace WebCore {

class Element;

namespace Style {

class ComputedStyle;

struct Relation {
    enum Type {
        AffectedByEmpty,
        AffectedByPreviousSibling,
        DescendantsAffectedByPreviousSibling,
        // For AffectsNextSibling 'value' tells how many element siblings to mark starting with 'element'.
        AffectsNextSibling,
        ChildrenAffectedByForwardPositionalRules,
        DescendantsAffectedByForwardPositionalRules,
        ChildrenAffectedByBackwardPositionalRules,
        DescendantsAffectedByBackwardPositionalRules,
        ChildrenAffectedByFirstChildRules,
        ChildrenAffectedByLastChildRules,
        NthChildIndex,
        AffectedByHasWithBackwardSiblingRelationship,
        AffectedByHasWithForwardSiblingRelationship,
        AffectedByHasWithAdjacentSiblingRelationship,
    };
    // Raw because the CSS selector JIT stores into this field directly (see SelectorCompiler.cpp).
    SUPPRESS_UNCHECKED_MEMBER SUPPRESS_UNCOUNTED_MEMBER const Element* element;
    Type type;
    unsigned value;

    Relation(const Element& element, Type type, unsigned value = 1)
        : element(&element)
        , type(type)
        , value(value)
    { }
};

using Relations = Vector<Relation, 8>;

// Facts about how an element's style was built. They accumulate on the element until a full
// resolution clears them (Element::clearStyleResolutionFlags()).
enum class ElementResolutionFlag : uint8_t {
    UsesViewportUnits = 1 << 0,
    HasExplicitlyInheritedProperties = 1 << 1,
    DisallowsFastPathInheritance = 1 << 2,
};

void commitRelations(std::unique_ptr<Relations>);
void commitElementResolutionFlags(const Element&, const ComputedStyle&, OptionSet<ElementResolutionFlag>);

// How anchor() and anchor-size() resolved while building a style. The computed values keep only the resulting lengths.
struct AnchorFunctionResolution {
    bool usesAnchorFunctions { false };
    // Axes in which anchor() resolved against an anchor in the default anchor's scroll container.
    EnumSet<BoxAxis> scrollCompensatedAxes { };

    void add(const AnchorFunctionResolution& other)
    {
        usesAnchorFunctions |= other.usesAnchorFunctions;
        scrollCompensatedAxes.add(other.scrollCompensatedAxes);
    }
};

}
}
