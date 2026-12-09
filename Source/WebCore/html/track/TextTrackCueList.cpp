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

#include "JSTextTrackCueList.h"
#include <algorithm>

// Checking sorting is too slow for general use; turn it on explicitly when working on this class.
#undef CHECK_SORTING

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(TextTrackCueList);

static_assert(GCMemberTraits<TextTrackCue>::kind == GCMemberKind::GC, "TextTrackCueList::visitGCMembers() must trace its cues");

NODELETE static inline bool cueSortsBefore(const TextTrackCue& a, const TextTrackCue& b)
{
    if (a.startMediaTime() < b.startMediaTime())
        return true;

    return a.startMediaTime() == b.startMediaTime() && a.endMediaTime() > b.endMediaTime();
}

// The first index in [begin, end) whose cue sorts after `cue` (std::upper_bound).
static size_t upperBound(const GCMemberVector<TextTrackCue>& cues, size_t begin, size_t end, const TextTrackCue& cue)
{
    while (begin < end) {
        size_t middle = begin + (end - begin) / 2;
        if (cueSortsBefore(cue, cues[middle]))
            end = middle;
        else
            begin = middle + 1;
    }
    return begin;
}

#ifdef CHECK_SORTING
static bool isSorted(const GCMemberVector<TextTrackCue>& cues)
{
    for (size_t i = 1; i < cues.size(); ++i) {
        if (cueSortsBefore(cues[i], cues[i - 1]))
            return false;
    }
    return true;
}
#define ASSERT_SORTED(cues) ASSERT(isSorted(cues))
#else
#define ASSERT_SORTED(cues) ((void)0)
#endif

TextTrackCueList::TextTrackCueList()
{
    didConstructGCRoot(this);
}

TextTrackCueList::~TextTrackCueList() = default;

Ref<TextTrackCueList> TextTrackCueList::create()
{
    return adoptRef(*new TextTrackCueList);
}

template<typename Visitor>
void TextTrackCueList::visitGCMembers(Visitor& visitor) const
{
    m_vector.visit(visitor, *this);
    m_activeCues.visit(visitor, *this);
}

template void TextTrackCueList::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void TextTrackCueList::visitGCMembers(JSC::SlotVisitor&) const;

void TextTrackCueList::didMoveToNewDocument(Document& newDocument)
{
    for (Ref cue : m_vector.toRefVector())
        cue->didMoveToNewDocument(newDocument);
}

unsigned TextTrackCueList::cueIndex(const TextTrackCue& cue) const
{
    ASSERT(m_vector.contains(cue));
    return m_vector.find(cue);
}

TextTrackCue* TextTrackCueList::item(unsigned index) const
{
    if (index >= m_vector.size())
        return nullptr;
    return m_vector.at(index);
}

TextTrackCue* TextTrackCueList::getCueById(const String& id) const
{
    for (auto& cue : m_vector) {
        if (cue.id() == id)
            return &cue;
    }
    return nullptr;
}

TextTrackCueList& TextTrackCueList::activeCues()
{
    if (!m_activeCues)
        m_activeCues.set(*this, create());
    Vector<Ref<TextTrackCue>> activeCuesVector;
    for (auto& cue : m_vector) {
        if (cue.isActive())
            activeCuesVector.append(cue);
    }
    m_activeCues->m_vector.set(*m_activeCues, WTF::move(activeCuesVector));
    ASSERT_SORTED(m_activeCues->m_vector);

    // FIXME: This list of active cues is not updated as cues are added, removed, become active, and become inactive.
    // Instead it is only updated each time this function is called again. That is not consistent with other dynamic DOM lists.
    return *m_activeCues;
}

void TextTrackCueList::add(Ref<TextTrackCue>&& cue)
{
    ASSERT(!m_vector.contains(cue));
    ASSERT_SORTED(m_vector);
    m_vector.insert(*this, upperBound(m_vector, 0, m_vector.size(), cue), cue);
    ASSERT_SORTED(m_vector);
}

void TextTrackCueList::remove(TextTrackCue& cue)
{
    ASSERT_SORTED(m_vector);
    m_vector.removeAt(*this, cueIndex(cue));
    ASSERT_SORTED(m_vector);
}

void TextTrackCueList::clear()
{
    m_vector.clear(*this);
    if (m_activeCues)
        m_activeCues->m_vector.clear(*m_activeCues);
}

void TextTrackCueList::updateCueIndex(const TextTrackCue& cue)
{
    auto cueIndex = this->cueIndex(cue);
    // The cues before and after the moved one are still sorted.
    if (auto earlier = upperBound(m_vector, 0, cueIndex, cue); earlier != cueIndex)
        m_vector.moveTo(*this, cueIndex, earlier);
    else if (auto later = upperBound(m_vector, cueIndex + 1, m_vector.size(), cue); later != cueIndex + 1)
        m_vector.moveTo(*this, cueIndex, later - 1);

    ASSERT_SORTED(m_vector);
}

} // namespace WebCore

#endif
