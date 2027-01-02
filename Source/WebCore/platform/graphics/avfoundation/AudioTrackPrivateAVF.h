/*
 * Copyright (C) 2013-2017 Apple Inc. All rights reserved.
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

#if ENABLE(VIDEO)

#include "AudioTrackPrivate.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

class AudioTrackPrivateAVF : public AudioTrackPrivate {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(AudioTrackPrivateAVF);
    WTF_MAKE_NONCOPYABLE(AudioTrackPrivateAVF)
public:
    Kind kind() const override { return m_kind; }
    TrackID id() const override { return m_id; }
    RefPtr<StringImpl> label() const override { return m_label; }
    RefPtr<StringImpl> language() const override { return m_language; }
    int trackIndex() const override { return m_index; }

protected:
    void setKind(Kind kind) { m_kind = kind; }
    void setId(TrackID newId) { m_id = newId; }
    void setLabel(RefPtr<StringImpl>&& label) { m_label = WTF::move(label); }
    void setLanguage(RefPtr<StringImpl>&& language) { m_language = WTF::move(language); }
    void setTrackIndex(int index) { m_index = index; }

    Kind m_kind { Kind::None };
    TrackID m_id;
    RefPtr<StringImpl> m_label;
    RefPtr<StringImpl> m_language;
    int m_index { 0 };

    AudioTrackPrivateAVF() = default;
};

}

#endif // ENABLE(VIDEO)
