/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

#include <WebCore/TextShaper.h>
#include <span>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class Font;
class FontCascade;
class TextRun;

class ClusterFontRuns {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    struct FontRun {
        RefPtr<const Font> font;
        bool isSmallCaps { false };
        unsigned start { 0 };
        unsigned end { 0 };
        Vector<PrecomposedCluster> precomposedClusters;
    };

    ClusterFontRuns(const FontCascade&, const TextRun& run LIFETIME_BOUND);
    ~ClusterFontRuns();

    std::span<const FontRun> runs() const LIFETIME_BOUND { return m_runs.span(); }
    std::span<const char16_t> characters(const FontRun&) const LIFETIME_BOUND;

private:
    Vector<FontRun, 1> m_runs;
    String m_convertedTo16Bit;
    std::span<const char16_t> m_characters;
    Vector<char16_t, 256> m_smallCapsCharacters;
};

} // namespace WebCore
