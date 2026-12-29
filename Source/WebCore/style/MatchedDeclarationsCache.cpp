/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004-2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2006, 2007 Nicholas Shanks (webkit@nickshanks.com)
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 * Copyright (C) 2007, 2008 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (c) 2011, Code Aurora Forum. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
 * Copyright (C) 2012, 2013 Google Inc. All rights reserved.
 * Copyright (C) 2014 Igalia S.L.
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

#include "config.h"
#include "MatchedDeclarationsCache.h"

#include "CSSFontSelector.h"
#include "DocumentInlines.h"
#include "FontCascade.h"
#include "HTMLSelectElement.h"
#include "NodeDocument.h"
#include "PseudoElementIdentifier.h"
#include "StyleBuilderState.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StyleLengthResolution.h"
#include "StyleResolver.h"
#include "StyleScope.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringHash.h>

namespace WebCore::Style {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MatchedDeclarationsCache);

MatchedDeclarationsCache::MatchedDeclarationsCache(const Resolver& owner)
    : m_owner(owner)
    , m_sweepTimer(*this, &MatchedDeclarationsCache::sweep)
{
}

MatchedDeclarationsCache::~MatchedDeclarationsCache() = default;

void MatchedDeclarationsCache::ref() const
{
    m_owner->ref();
}

void MatchedDeclarationsCache::deref() const
{
    m_owner->deref();
}

bool MatchedDeclarationsCache::isCacheable(const Element& element, const Style::ComputedStyle& style, const Style::ComputedStyle& parentStyle)
{
    // FIXME: Writing mode and direction properties modify state when applying to document element by calling
    // Document::setWritingMode/DirectionSetOnDocumentElement. We can't skip the applying by caching.
    if (&element == element.document().documentElement())
        return false;
    // FIXME: Without the following early return we hit the final assert in
    // Element::resolvePseudoElementStyle(). Making matchedPseudoElements
    // PseudoElementIdentifier-aware might be a possible solution.
    if (!style.pseudoElementNameArgument().isNull())
        return false;
    auto pseudoElementType = style.pseudoElementType();
    // Highlight pseudo-element styles inherit from the parent element's highlight pseudo-element
    // style, which is not part of the cache key.
    if (pseudoElementType && isHighlightPseudoElement(*pseudoElementType))
        return false;
    // -internal-auto-base() depends on the element when a select's attributes rule out base appearance.
    if (auto* select = dynamicDowncast<HTMLSelectElement>(element); select && !select->canHaveBaseAppearance())
        return false;
    if (style.zoom() != Style::ComputedStyle::initialZoom())
        return false;
    if (style.writingMode().computedWritingMode() != Style::ComputedStyle::initialWritingMode()
        || style.writingMode().computedTextDirection() != Style::ComputedStyle::initialDirection())
        return false;
    if (style.usesAnchorFunctions())
        return false;

    // Getting computed style after a font environment change but before full style resolution may involve styles with non-current fonts.
    // Avoid caching them.
    SUPPRESS_UNCOUNTED_ARG Ref fontSelector = element.document().fontSelector();
    if (!style.fontCascade().isCurrent(fontSelector.get()))
        return false;
    if (!parentStyle.fontCascade().isCurrent(fontSelector.get()))
        return false;

    if (element.hasRandomCachingKeyMap())
        return false;

    // AccentColor CSS keyword keyword in the child resolves differently depending on the accent color of the parent.
    if (!parentStyle.accentColor().isAuto())
        return false;

    // FIXME: counter-style: we might need to resolve cache like for fontSelector here (rdar://103018993).

    return true;
}

bool MatchedDeclarationsCache::isCacheable(const BuilderState& builderState)
{
    if (builderState.usesAttrFunction())
        return false;
    if (builderState.dependsOnContainer())
        return false;
    if (builderState.usesTreeCountingFunctions())
        return false;
    return true;
}

bool MatchedDeclarationsCache::Entry::isUsableAfterHighPriorityProperties(const Style::ComputedStyle& style) const
{
    if (style.usedZoom() != renderStyle->usedZoom())
        return false;

    // Logical properties copied from the entry were mapped using its writing mode.
    if (style.writingMode() != renderStyle->writingMode())
        return false;

#if ENABLE(DARK_MODE_CSS)
    if (style.colorScheme() != renderStyle->colorScheme())
        return false;
#endif

    return Style::equalForLengthResolution(style, protect(*renderStyle));
}

unsigned MatchedDeclarationsCache::computeHash(const MatchResult& matchResult, const Style::CustomPropertyData& inheritedCustomProperties)
{
    if (matchResult.isCompletelyNonCacheable)
        return 0;

    if (matchResult.userAgentDeclarations.isEmpty() && matchResult.userDeclarations.isEmpty() && matchResult.quirkDeclarations.isEmpty()) {
        bool allNonCacheable = std::ranges::all_of(matchResult.authorDeclarations, [](auto& matchedProperties) {
            return matchedProperties.isCacheable != IsCacheable::Yes;
        });
        // No point of caching if we are not applying any properties.
        if (allNonCacheable)
            return 0;
    }
    return AlreadyHashed::avoidDeletedValue(WTF::computeHash(matchResult, &inheritedCustomProperties));
}

std::optional<MatchedDeclarationsCache::Result> MatchedDeclarationsCache::find(unsigned hash, const MatchResult& matchResult, const Style::CustomPropertyData& inheritedCustomProperties, const Style::ComputedStyle& parentStyle)
{
    if (!hash)
        return std::nullopt;

    auto it = m_entries.find(hash);
    if (it == m_entries.end())
        return std::nullopt;

    const Entry* partiallyMatchingEntry = nullptr;
    for (auto& entry : it->value) {
        SUPPRESS_UNCOUNTED_ARG if (!matchResult.cacheablePropertiesEqual(*entry.matchResult))
            continue;

        if (&entry.parentRenderStyle->inheritedCustomProperties() != &inheritedCustomProperties)
            continue;

        if (entry.parentRenderStyle->inBaseAppearanceSubtree() != parentStyle.inBaseAppearanceSubtree())
            continue;

        if (parentStyle.inheritedEqual(protect(*entry.parentRenderStyle)))
            return std::make_optional(Result { .entry = entry, .inheritedEqual = true });
        partiallyMatchingEntry = &entry;
    }
    if (partiallyMatchingEntry)
        return std::make_optional(Result { .entry = *partiallyMatchingEntry, .inheritedEqual = false });
    return std::nullopt;
}

void MatchedDeclarationsCache::add(const Style::ComputedStyle& style, const Style::ComputedStyle& parentStyle, unsigned hash, const MatchResult& matchResult, OptionSet<ElementResolutionFlag> elementResolutionFlags)
{
    constexpr unsigned additionsBetweenSweeps = 100;
    if (++m_additionsSinceLastSweep >= additionsBetweenSweeps && !m_sweepTimer.isActive()) {
        constexpr auto sweepDelay = 1_min;
        m_sweepTimer.startOneShot(sweepDelay);
    }

    ASSERT(hash);
    // Note that we don't cache the original ComputedStyle instance. It may be further modified.
    // The ComputedStyle in the cache is really just a holder for the substructures and never used as-is.
    constexpr unsigned maxEntriesPerHash = 4;
    auto addResult = m_entries.ensure(hash, [&] {
        Vector<Entry> newBucket;
        newBucket.reserveCapacity(maxEntriesPerHash);
        return newBucket;
    });
    if (addResult.iterator->value.size() < maxEntriesPerHash)
        addResult.iterator->value.append(Entry { &matchResult, Style::ComputedStyle::clonePtr(style), Style::ComputedStyle::clonePtr(parentStyle), elementResolutionFlags });

    // Protect against unlimited growth.
#if PLATFORM(WPE)
    constexpr size_t maximumSize = 1024;
#else
    constexpr size_t maximumSize = 16 * 1024;
#endif
    if (m_entries.size() > maximumSize)
        m_entries.remove(m_entries.random());
}

void MatchedDeclarationsCache::remove(unsigned hash)
{
    m_entries.remove(hash);
}

void MatchedDeclarationsCache::invalidate()
{
    m_entries.clear();
}

template<typename Callback>
void MatchedDeclarationsCache::removeAllMatching(NOESCAPE const Callback& matches)
{
    m_entries.removeIf([&](auto& keyValue) {
        keyValue.value.removeAllMatching(matches);
        return keyValue.value.isEmpty();
    });
}

void MatchedDeclarationsCache::clearEntriesAffectedByViewportUnits()
{
    Ref protectedThis { *this };

    removeAllMatching([&] (const Entry& entry) -> bool {
        return entry.elementResolutionFlags.contains(ElementResolutionFlag::UsesViewportUnits);
    });
}

void MatchedDeclarationsCache::sweep()
{
    Ref protectedThis { *this };

    // Look for cache entries containing a style declaration with a single ref and remove them.
    // This may happen when an element attribute mutation causes it to generate a new inlineStyle()
    // or presentationalHintStyle(), potentially leaving this cache with the last ref on the old one.
    auto hasOneRef = [](auto& declarations) {
        for (auto& matchedProperties : declarations) {
            if (matchedProperties.properties->hasOneRef())
                return true;
        }
        return false;
    };

    removeAllMatching([&] (const Entry& entry) -> bool {
        auto& matchResult = entry.matchResult;
        return hasOneRef(matchResult->userAgentDeclarations) || hasOneRef(matchResult->userDeclarations) || hasOneRef(matchResult->authorDeclarations) || hasOneRef(matchResult->quirkDeclarations);
    });

    m_additionsSinceLastSweep = 0;
}

}
