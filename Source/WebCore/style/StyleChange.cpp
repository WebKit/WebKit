/*
 * Copyright (C) 2013, 2016 Apple Inc. All rights reserved.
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
#include "StyleChange.h"

#include "RenderStyleConstants.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/text/AtomString.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore::Style {

bool columnPropertiesCreateMultiColumnFlow(const Style::ComputedStyle& style)
{
    if (!style.specifiesColumns())
        return false;

    // column-axis with opposite writing direction initiates MultiColumnFlow.
    if (!style.hasInlineColumnAxis())
        return true;

    // Non-auto column-width always initiates MultiColumnFlow.
    if (!style.columnWidth().isAuto())
        return true;

    // Non-auto column-count always initiates MultiColumnFlow (except in iBooks, see bug 314330).
#if PLATFORM(COCOA)
    return !style.columnCount().isAuto() && (!WTF::CocoaApplication::isAppleBooks() || style.columnCount().tryValue().value() > 1);
#else
    return !style.columnCount().isAuto();
#endif
}

OptionSet<Change> determineChanges(const Style::ComputedStyle& s1, const Style::ComputedStyle& s2)
{
    OptionSet<Change> result;

    if (!s1.nonInheritedEqual(s2))
        result.add(Change::NonInherited);
    if (!s1.nonFastPathInheritedEqual(s2))
        result.add(Change::Inherited);
    if (!s1.fastPathInheritedEqual(s2))
        result.add(Change::FastPathInherited);

    if (!s1.descendantAffectingNonInheritedPropertiesEqual(s2))
        result.add(Change::Inherited);

    // We just detach if a renderer acquires or loses a column-span, since spanning elements
    // typically won't contain much content.
    auto columnSpanNeedsNewRenderer = [&] {
        if (!s1.columnSpanEqual(s2))
            return true;
        if (s1.columnSpan() != ColumnSpan::All)
            return false;
        // Spanning in ignored for floating and out-of-flow boxes.
        return (s1.floating() != Float::None) != (s2.floating() != Float::None)
            || s1.hasOutOfFlowPosition() != s2.hasOutOfFlowPosition();
    };

    // A block container that gains or loses its multi-column flow is rebuilt, so its content, column spanners
    // included, is built inside the flow instead of being moved into or out of it.
    auto multiColumnFlowNeedsNewRenderer = [&] {
        auto createsMultiColumnFlow = [](auto& style) {
            return style.overflowY() == Overflow::PagedX || style.overflowY() == Overflow::PagedY || columnPropertiesCreateMultiColumnFlow(style);
        };
        return createsMultiColumnFlow(s1) != createsMultiColumnFlow(s2);
    };

    auto needsRendererUpdate = [&] {
        if (s1.display() != s2.display())
            return true;
        if (s1.usedAppearance() != s2.usedAppearance())
            return s1.usedAppearance() == StyleAppearance::Base || s2.usedAppearance() == StyleAppearance::Base;
        if (s1.hasPseudoStyle(PseudoElementType::FirstLetter) != s2.hasPseudoStyle(PseudoElementType::FirstLetter))
            return true;
        if (columnSpanNeedsNewRenderer())
            return true;
        if (multiColumnFlowNeedsNewRenderer())
            return true;
        if (s1.content() != s2.content())
            return true;
        return false;
    };

    if (needsRendererUpdate())
        result.add(Change::Renderer);

    // Query container changes affect descendant style.
    if (!s1.containerTypeAndNamesEqual(s2))
        result.add(Change::Container);

    return result;
}

TextStream& operator<<(TextStream& ts, Change change)
{
    switch (change) {
    case Change::NonInherited: ts << "NonInherited"_s; break;
    case Change::FastPathInherited: ts << "FastPathInherited"_s; break;
    case Change::Inherited: ts << "Inherited"_s; break;
    case Change::Container: ts << "Container"_s; break;
    case Change::Renderer: ts << "Renderer"_s; break;
    }
    return ts;
}

TextStream& operator<<(TextStream& ts, OptionSet<Change> changes)
{
    auto separator = ""_s;
    for (auto change : changes)
        ts << std::exchange(separator, ", "_s) << change;
    return ts;
}

} // namespace WebCore::Style
