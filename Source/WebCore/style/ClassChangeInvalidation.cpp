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
#include "ClassChangeInvalidation.h"

#include "ElementChildIteratorInlines.h"
#include "ElementRareData.h"
#include "SpaceSplitString.h"
#include "StyleInvalidationFunctions.h"
#include <wtf/BitVector.h>

namespace WebCore::Style {

enum class ClassChangeType : bool { Add, Remove };

struct ClassChange {
    AtomString className;
    ClassChangeType type;
};

constexpr size_t classChangeVectorInlineCapacity = 4;
using ClassChangeVector = Vector<ClassChange, classChangeVectorInlineCapacity>;

static ClassChangeVector collectClasses(const SpaceSplitString& classes, ClassChangeType changeType)
{
    return WTF::map<classChangeVectorInlineCapacity>(classes, [changeType](auto& className) {
        return ClassChange { className, changeType };
    });
}

static ClassChangeVector computeClassChanges(const SpaceSplitString& oldClasses, const SpaceSplitString& newClasses)
{
    unsigned oldSize = oldClasses.size();

    if (!oldSize)
        return collectClasses(newClasses, ClassChangeType::Add);
    if (newClasses.isEmpty())
        return collectClasses(oldClasses, ClassChangeType::Remove);

    ClassChangeVector changedClasses;

    BitVector remainingClassBits;
    remainingClassBits.ensureSize(oldSize);
    // Class vectors tend to be very short. This is faster than using a hash table.
    for (auto& newClass : newClasses) {
        bool foundFromBoth = false;
        for (unsigned i = 0; i < oldSize; ++i) {
            if (newClass == oldClasses[i]) {
                remainingClassBits.quickSet(i);
                foundFromBoth = true;
            }
        }
        if (foundFromBoth)
            continue;
        changedClasses.append({ newClass, ClassChangeType::Add });
    }
    for (unsigned i = 0; i < oldSize; ++i) {
        // If the bit is not set the corresponding class has been removed.
        if (remainingClassBits.quickGet(i))
            continue;
        changedClasses.append({ oldClasses[i], ClassChangeType::Remove });
    }

    return changedClasses;
}

static SpaceSplitString unfoldedClasses(const SpaceSplitString& classes)
{
    if (!classes.foldsCase())
        return classes;
    return { classes.keyStringBeforeFolding(), SpaceSplitString::FoldsCase::No };
}

// Class prefix selectors (".foo-*") are invalidated like class selectors for their prefix ("foo-").
static void addClassPrefixChanges(ClassChangeVector& classChanges, const SpaceSplitString& foldedOldClasses, const SpaceSplitString& foldedNewClasses)
{
    auto oldClasses = unfoldedClasses(foldedOldClasses);
    auto newClasses = unfoldedClasses(foldedNewClasses);
    Vector<AtomStringImpl*, classChangeVectorInlineCapacity> checkedPrefixes;

    for (auto& classChange : computeClassChanges(oldClasses, newClasses)) {
        StringView className { classChange.className };
        for (unsigned i = 0; i + 1 < className.length(); ++i) {
            if (className[i] != '-' || className[i + 1] == '-')
                continue;

            // A prefix that isn't an atom can't be the value of any selector.
            auto prefix = className.left(i + 1).toExistingAtomString();
            if (prefix.isNull() || checkedPrefixes.contains(prefix.impl()))
                continue;
            checkedPrefixes.append(prefix.impl());

            bool oldMatches = CSSSelector::hasClassNameMatchingPrefix(oldClasses, prefix);
            bool newMatches = CSSSelector::hasClassNameMatchingPrefix(newClasses, prefix);
            if (oldMatches != newMatches)
                classChanges.append({ WTF::move(prefix), newMatches ? ClassChangeType::Add : ClassChangeType::Remove });
        }
    }
}

void ClassChangeInvalidation::computeInvalidation(const SpaceSplitString& oldClasses, const SpaceSplitString& newClasses)
{
    auto classChanges = computeClassChanges(oldClasses, newClasses);

    bool addedClassPrefixChanges = false;
    auto addClassPrefixChangesIfNeeded = [&](const RuleFeatureSet& features) {
        if (!features.hasClassPrefixRules || addedClassPrefixChanges)
            return;
        addedClassPrefixChanges = true;
        addClassPrefixChanges(classChanges, oldClasses, newClasses);
    };

    bool shouldInvalidateCurrent = false;
    bool mayAffectStyleInShadowTree = false;

    traverseRuleFeatures(m_element, [&] (const RuleFeatureSet& features, bool mayAffectShadowTree) {
        addClassPrefixChangesIfNeeded(features);
        for (auto& classChange : classChanges) {
            if (mayAffectShadowTree && features.classRules.contains(classChange.className))
                mayAffectStyleInShadowTree = true;
            if (features.classesAffectingHost.contains(classChange.className))
                shouldInvalidateCurrent = true;
        }
    });

    if (mayAffectStyleInShadowTree) {
        // FIXME: We should do fine-grained invalidation for shadow tree.
        m_element->invalidateStyleForSubtree();
    }

    if (shouldInvalidateCurrent)
        m_element->invalidateStyle();

    auto collect = [&](auto& ruleSets, std::optional<MatchElement::Relation> onlyRelation = { }) {
        addClassPrefixChangesIfNeeded(ruleSets.features());
        for (auto& classChange : classChanges) {
            if (auto* invalidationRuleSets = ruleSets.classInvalidationRuleSets(classChange.className)) {
                for (auto& invalidationRuleSet : *invalidationRuleSets) {
                    if (onlyRelation && invalidationRuleSet.matchElement.relation != onlyRelation)
                        continue;

                    auto matchChange = classChange.type == ClassChangeType::Add ? Invalidator::MatchChange::Starts : Invalidator::MatchChange::Stops;
                    Invalidator::addToMatchElementRuleSets(m_beforeChangeRuleSets, m_afterChangeRuleSets, invalidationRuleSet, matchChange);
                }
            }
        }
    };

    collect(m_element->styleResolver().ruleSets());

    if (RefPtr shadowRoot = m_element->shadowRoot())
        collect(protect(shadowRoot->styleScope())->resolver().ruleSets(), MatchElement::Relation::Host);
}

void ClassChangeInvalidation::invalidateBeforeChange()
{
    Invalidator::invalidateWithMatchElementRuleSets(m_element, m_beforeChangeRuleSets);
}

void ClassChangeInvalidation::invalidateAfterChange()
{
    Invalidator::invalidateWithMatchElementRuleSets(m_element, m_afterChangeRuleSets);
}

}
