/*
 * Copyright (C) 2000 Lars Knoll (knoll@kde.org)
 *           (C) 2000 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2022 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include <WebCore/TabSize.h>
#include <WebCore/TextFlags.h>
#include <WebCore/TextSpacing.h>
#include <WebCore/WritingMode.h>
#include <optional>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/StringView.h>

namespace WebCore {

class FloatPoint;
class FloatRect;
class FontCascade;
class GraphicsContext;
class GlyphBuffer;
class Font;

struct GlyphData;

class TextRun final {
    WTF_MAKE_TZONE_ALLOCATED(TextRun);
    friend void add(Hasher&, const TextRun&);
public:
    struct Spacing {
        float xPos { 0 }; // Relative to the left start of the line, not of the containing block. Only used for the width of tabs.
        std::optional<TabSize> tabSize { }; // Tabs are drawn as spaces when unset.
        float horizontalGlyphStretch { 1 };
        float expansion { 0 };
        ExpansionBehavior expansionBehavior { };
        TextSpacing::SpacingState textSpacingState { };
        bool isDisabled { false }; // Ignores letter-spacing, word-spacing and expansion.

        bool operator==(const Spacing&) const = default;
    };

    struct Parameters {
        TextDirection direction { TextDirection::LTR };
        bool directionalOverride { false }; // Set by an override character or property.
        bool characterScanForCodePath { true };
        Spacing spacing { };
    };

    explicit TextRun(const String& text)
        : TextRun(text, Parameters { })
    {
    }

    explicit TextRun(StringView text)
        : TextRun(text, Parameters { })
    {
    }

    TextRun(const String& text, const Parameters& parameters)
        : m_text(text)
        , m_spacing(parameters.spacing)
        , m_direction(parameters.direction)
        , m_directionalOverride(parameters.directionalOverride)
        , m_characterScanForCodePath(parameters.characterScanForCodePath)
    {
        ASSERT(!m_text.isNull());
    }

    TextRun(StringView text, const Parameters& parameters)
        : TextRun(text.toStringWithoutCopying(), parameters)
    {
    }

    explicit TextRun(WTF::HashTableDeletedValueType)
        : m_text(WTF::HashTableDeletedValue)
    {
    }

    explicit TextRun(WTF::HashTableEmptyValueType)
    {
    }

    TextRun(const TextRun&) = default;
    TextRun& operator=(const TextRun&) = default;
    bool operator==(const TextRun&) const = default;

    bool isHashTableEmptyValue() const { return m_text.isNull(); }
    bool isHashTableDeletedValue() const { return m_text.isHashTableDeletedValue(); }

    // Splits the run at its bidi level boundaries and returns the pieces in visual (left to right) order, each in its resolved direction.
    Vector<TextRun> visuallyOrderedSubruns() const;
    // An override forces every character into the run's direction, and Latin-1 text has no right-to-left
    // characters (nor the bidi control characters), so neither case has anything to reorder.
    bool mayNeedVisualReordering() const { return !directionalOverride() && !(is8Bit() && ltr()); }

    TextRun subRun(unsigned startOffset, unsigned length) const
    {
        ASSERT_WITH_SECURITY_IMPLICATION((startOffset + length) <= m_text.length());

        auto result { *this };

        if (is8Bit())
            result.setText(subspan8(startOffset).first(length));
        else
            result.setText(subspan16(startOffset).first(length));
        return result;
    }

    char16_t operator[](unsigned i) const { RELEASE_ASSERT(i < m_text.length()); return m_text[i]; }
    std::span<const Latin1Character> span8() const LIFETIME_BOUND { ASSERT(is8Bit()); return m_text.span8(); }
    std::span<const char16_t> span16() const LIFETIME_BOUND { ASSERT_WITH_SECURITY_IMPLICATION(!is8Bit()); return m_text.span16(); }
    std::span<const Latin1Character> subspan8(unsigned i) const LIFETIME_BOUND { return span8().subspan(i); }
    std::span<const char16_t> subspan16(unsigned i) const LIFETIME_BOUND { return span16().subspan(i); }

    bool is8Bit() const { return m_text.is8Bit(); }
    unsigned length() const { return m_text.length(); }

    void setText(StringView text) { ASSERT(!text.isNull()); m_text = text.toStringWithoutCopying(); }

    const Spacing& spacing() const LIFETIME_BOUND { return m_spacing; }
    Spacing& spacing() LIFETIME_BOUND { return m_spacing; }

    TextDirection direction() const { return m_direction; }
    bool rtl() const { return m_direction == TextDirection::RTL; }
    bool ltr() const { return m_direction == TextDirection::LTR; }
    bool directionalOverride() const { return m_directionalOverride; }
    bool characterScanForCodePath() const { return m_characterScanForCodePath; }

    void setDirection(TextDirection direction) { m_direction = direction; }
    void setDirectionalOverride(bool override) { m_directionalOverride = override; }
    void setCharacterScanForCodePath(bool scan) { m_characterScanForCodePath = scan; }
    StringView text() const LIFETIME_BOUND { return m_text; }

    TextRun clone() const;

    const String& textAsString() const LIFETIME_BOUND { return m_text; }

private:
    String m_text;
    Spacing m_spacing;
    TextDirection m_direction { TextDirection::LTR };
    bool m_directionalOverride { false };
    bool m_characterScanForCodePath { true };
};

inline TextRun TextRun::clone() const
{
    TextRun clone = *this;
    // m_text may not own its characters, so copy them (rdar://125823370).
    if (clone.m_text.is8Bit())
        clone.m_text = clone.m_text.span8();
    else
        clone.m_text = clone.m_text.span16();
    return clone;
}

TextStream& operator<<(TextStream&, const TextRun&);

} // namespace WebCore
