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
#include "StyleRelations.h"

#include "DocumentInlines.h"
#include "Element.h"
#include "NodeDocument.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore::Style {

std::unique_ptr<CommittedRelations> makeCommittedRelations(const Relations& relations)
{
    if (relations.isEmpty())
        return nullptr;
    auto committedRelations = makeUnique<CommittedRelations>();
    committedRelations->reserveInitialCapacity(relations.size());
    for (auto& relation : relations)
        committedRelations->append(CommittedRelation { *relation.node, relation.type, relation.value });
    return committedRelations;
}

void commitRelations(std::unique_ptr<CommittedRelations> relations)
{
    if (!relations)
        return;
    for (auto& relation : *relations) {
        auto& node = const_cast<ContainerNode&>(*relation.node);
        switch (relation.type) {
        case Relation::AffectedByEmpty:
            downcast<Element>(node).setStyleAffectedByEmpty();
            break;
        case Relation::AffectedByPreviousSibling:
            downcast<Element>(node).setStyleIsAffectedByPreviousSibling();
            break;
        case Relation::DescendantsAffectedByPreviousSibling:
            downcast<Element>(node).setDescendantsAffectedByPreviousSibling();
            break;
        case Relation::AffectsNextSibling: {
            auto* sibling = &downcast<Element>(node);
            for (unsigned i = 0; i < relation.value && sibling; ++i, sibling = sibling->nextElementSibling())
                sibling->setAffectsNextSiblingElementStyle();
            break;
        }
        case Relation::ChildrenAffectedByForwardPositionalRules:
            node.setChildrenAffectedByForwardPositionalRules();
            break;
        case Relation::DescendantsAffectedByForwardPositionalRules:
            node.setDescendantsAffectedByForwardPositionalRules();
            break;
        case Relation::ChildrenAffectedByBackwardPositionalRules:
            node.setChildrenAffectedByBackwardPositionalRules();
            break;
        case Relation::DescendantsAffectedByBackwardPositionalRules:
            node.setDescendantsAffectedByBackwardPositionalRules();
            break;
        case Relation::ChildrenAffectedByFirstChildRules:
            node.setChildrenAffectedByFirstChildRules();
            break;
        case Relation::ChildrenAffectedByLastChildRules:
            node.setChildrenAffectedByLastChildRules();
            break;
        case Relation::AffectedByHasWithBackwardSiblingRelationship:
            node.setAffectedByHasWithBackwardSiblingRelationship();
            break;
        case Relation::AffectedByHasWithForwardSiblingRelationship:
            node.setAffectedByHasWithForwardSiblingRelationship();
            break;
        case Relation::AffectedByHasWithAdjacentSiblingRelationship:
            node.setAffectedByHasWithAdjacentSiblingRelationship();
            break;
        case Relation::NthChildIndex:
            downcast<Element>(node).setChildIndex(relation.value);
            break;
        }
    }
}

void commitElementResolutionFlags(const Element& element, const ComputedStyle& style, OptionSet<ElementResolutionFlag> flags)
{
    if (style.pseudoElementType())
        flags = flags & ElementResolutionFlag::UsesViewportUnits;

    if (flags.contains(ElementResolutionFlag::UsesViewportUnits)) {
        element.setStyleUsesViewportUnits();
        element.document().setHasStyleWithViewportUnits();
    }
    if (flags.contains(ElementResolutionFlag::HasExplicitlyInheritedProperties))
        element.setStyleHasExplicitlyInheritedProperties();
    if (flags.contains(ElementResolutionFlag::DisallowsFastPathInheritance))
        element.setStyleDisallowsFastPathInheritance();
}

}
