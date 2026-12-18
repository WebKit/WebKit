/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2017-2020 Apple Inc. All rights reserved.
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

#if ENABLE(VIDEO)

#include "TextTrackCueList.h"
#include <algorithm>
#include <ranges>
#include <wtf/Borrow.h>

// Checking sorting is too slow for general use; turn it on explicitly when working on this class.
#undef CHECK_SORTING

#ifdef CHECK_SORTING
#define ASSERT_SORTED(range) ASSERT(std::ranges::is_sorted(range, cueSortsBefore))
#else
#define ASSERT_SORTED(range) ((void)0)
#endif

namespace WebCore {

NODELETE static inline bool cueSortsBefore(const Ref<TextTrackCue>& a, const Ref<TextTrackCue>& b)
{
    if (a->startMediaTime() < b->startMediaTime())
        return true;

    return a->startMediaTime() == b->startMediaTime() && a->endMediaTime() > b->endMediaTime();
}

Ref<TextTrackCueList> TextTrackCueList::create()
{
    return adoptRef(*new TextTrackCueList);
}

void TextTrackCueList::didMoveToNewDocument(Document& newDocument)
{
    for (Ref cue : m_vector)
        cue->didMoveToNewDocument(newDocument);
}

unsigned TextTrackCueList::cueIndex(const TextTrackCue& cue) const
{
    ASSERT(m_vector.contains(&cue));
    return m_vector.find(&cue);
}

TextTrackCue* TextTrackCueList::item(unsigned index) const
{
    if (index >= m_vector.size())
        return nullptr;
    return m_vector[index].ptr();
}

TextTrackCue* TextTrackCueList::getCueById(const String& id) const
{
    for (auto& cue : m_vector) {
        if (cue->id() == id)
            return cue.ptr();
    }
    return nullptr;
}

TextTrackCueList& TextTrackCueList::activeCues()
{
    if (!m_activeCues)
        lazyInitialize(m_activeCues, create());

    Vector<Ref<TextTrackCue>> activeCuesVector;
    for (auto& cue : borrow(m_vector)) {
        if (cue->isActive())
            activeCuesVector.append(cue.copyRef());
    }
    ASSERT_SORTED(activeCuesVector);
    m_activeCues->m_vector = WTF::move(activeCuesVector);

    // FIXME: This list of active cues is not updated as cues are added, removed, become active, and become inactive.
    // Instead it is only updated each time this function is called again. That is not consistent with other dynamic DOM lists.
    return *m_activeCues;
}

void TextTrackCueList::add(Ref<TextTrackCue>&& cue)
{
    ASSERT(!m_vector.contains(cue.ptr()));

    unsigned insertionPosition = std::ranges::upper_bound(m_vector, cue, cueSortsBefore) - m_vector.begin();
    ASSERT_SORTED(m_vector);
    m_vector.insert(insertionPosition, WTF::move(cue));
    ASSERT_SORTED(m_vector);
}

void TextTrackCueList::remove(TextTrackCue& cue)
{
    ASSERT_SORTED(m_vector);
    m_vector.removeAt(cueIndex(cue));
    ASSERT_SORTED(m_vector);
}

void TextTrackCueList::clear()
{
    m_vector.clear();
    if (m_activeCues)
        m_activeCues->m_vector.clear();
}

void TextTrackCueList::updateCueIndex(const TextTrackCue& cue)
{
    auto cueIndex = this->cueIndex(cue);
    std::optional<size_t> newIndex;
    {
        Borrow vector { m_vector };
        auto vectorSpan = vector->span();
        auto valuesUntilCue = vectorSpan.first(cueIndex);
        auto& movedCue = vectorSpan[cueIndex];
        auto valuesAfterCue = vectorSpan.subspan(cueIndex + 1);
        ASSERT_SORTED(valuesUntilCue);
        ASSERT_SORTED(valuesAfterCue);

        if (auto earlier = std::ranges::upper_bound(valuesUntilCue, movedCue, cueSortsBefore); earlier != valuesUntilCue.end())
            newIndex = earlier - valuesUntilCue.begin();
        else if (auto later = std::ranges::upper_bound(valuesAfterCue, movedCue, cueSortsBefore); later != valuesAfterCue.begin())
            newIndex = cueIndex + (later - valuesAfterCue.begin());
    }

    if (newIndex)
        m_vector.moveTo(cueIndex, *newIndex);

    ASSERT_SORTED(m_vector);
}

} // namespace WebCore

#endif
