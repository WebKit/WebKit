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

#pragma once

#if ENABLE(VIDEO)

#include "GCAllocation.h"
#include "GCMember.h"
#include "GCObject.h"
#include "TextTrackCue.h"

namespace WebCore {

class Document;

// GC allocated (GC DOM Phase 5, INTERFACE-CHANGES P5-L1T). A track's cue list and its active-cue list. It traces
// its cues (in text track cue order) and its active-cue list; its owner track traces it. A list held by script
// after its track died keeps its cues (which keep the track). Ref<TextTrackCueList> is a pin.
class TextTrackCueList final : public GCObject {
    WEBCORE_MAKE_GC_ALLOCATED(TextTrackCueList);
public:
    using GCRootType = TextTrackCueList;

    static Ref<TextTrackCueList> create();
    ~TextTrackCueList(); // Runs at sweep.

    void didMoveToNewDocument(Document&);

    bool isSupportedPropertyIndex(unsigned index) const { return index < length(); }
    unsigned length() const;
    NODELETE TextTrackCue* item(unsigned index) const;
    NODELETE TextTrackCue* getCueById(const String&) const;

    unsigned cueIndex(const TextTrackCue&) const;

    void add(Ref<TextTrackCue>&&);
    void remove(TextTrackCue&);
    void updateCueIndex(const TextTrackCue&);

    void clear();

    TextTrackCueList& activeCues();

    // GC thread.
    template<typename Visitor> void visitGCMembers(Visitor&) const;

private:
    TextTrackCueList();

    GCMemberVector<TextTrackCue> m_vector; // Traced.
    GCMember<TextTrackCueList> m_activeCues; // Traced.
};

inline unsigned TextTrackCueList::length() const
{
    return m_vector.size();
}

} // namespace WebCore

#endif // ENABLE(VIDEO)
