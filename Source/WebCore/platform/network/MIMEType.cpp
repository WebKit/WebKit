 /*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2012 Intel Corporation. All rights reserved.
 * Copyright (C) 2017-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "MIMEType.h"

#include "HTTPParsers.h"
#include <wtf/HashSet.h>
#include <wtf/text/CString.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

NODELETE static void skipSpaces(StringView input, unsigned& startIndex)
{
    while (startIndex < input.length() && isASCIIWhitespaceWithoutFF(input[startIndex]))
        ++startIndex;
}

NODELETE static bool isQuotedStringTokenCharacter(char16_t c)
{
    return (c >= ' ' && c <= '~') || (c >= 0x80 && c <= 0xFF) || c == '\t';
}

using CharacterMeetsCondition = bool (*)(char16_t);

static StringView parseToken(StringView input, unsigned& startIndex, CharacterMeetsCondition characterMeetsCondition, bool skipTrailingWhitespace = false)
{
    unsigned inputLength = input.length();
    unsigned tokenStart = startIndex;
    unsigned& tokenEnd = startIndex;

    if (tokenEnd >= inputLength)
        return StringView();

    while (tokenEnd < inputLength && characterMeetsCondition(input[tokenEnd]))
        ++tokenEnd;

    if (tokenEnd == tokenStart)
        return StringView();
    if (skipTrailingWhitespace) {
        while (isASCIIWhitespaceWithoutFF(input[tokenEnd - 1]))
            --tokenEnd;
    }
    return input.substring(tokenStart, tokenEnd - tokenStart);
}

NODELETE static bool isNotQuoteOrBackslash(char16_t ch)
{
    return ch != '"' && ch != '\\';
}

static RefPtr<StringImpl> collectHTTPQuotedString(StringView input, unsigned& startIndex)
{
    ASSERT(input[startIndex] == '"');
    unsigned inputLength = input.length();
    unsigned& position = startIndex;
    position++;
    StringBuilder builder;
    while (true) {
        unsigned positionStart = position;
        parseToken(input, position, isNotQuoteOrBackslash);
        builder.append(input.substring(positionStart, position - positionStart));
        if (position >= inputLength)
            break;
        char16_t quoteOrBackslash = input[position++];
        if (quoteOrBackslash == '\\') {
            if (position >= inputLength) {
                builder.append(quoteOrBackslash);
                break;
            }
            builder.append(input[position++]);
        } else {
            ASSERT(quoteOrBackslash == '"');
            break;
        }

    }
    return builder.toString();
}

NODELETE static bool isNotForwardSlash(char16_t ch)
{
    return ch != '/';
}

NODELETE static bool isNotSemicolon(char16_t ch)
{
    return ch != ';';
}

NODELETE static bool isNotSemicolonOrEqualSign(char16_t ch)
{
    return ch != ';' && ch != '=';
}

static constexpr size_t maximumParametersForLinearSearch = 8;

bool MIMEType::parseInput(StringView input)
{
    HashSet<RefPtr<StringImpl>> parameterNames;
    unsigned index = 0;
    unsigned inputLength = input.length();
    skipSpaces(input, index);
    if (index >= inputLength)  {
        LOG_ERROR("Invalid MIME type string '%s'", makeUTF8CString(input));
        return false;
    }

    unsigned essenceStart = index;
    auto typeRange = parseToken(input, index, isNotForwardSlash);
    if (typeRange.isNull() || !isValidHTTPToken(typeRange)) {
        LOG_ERROR("Invalid MIME type, invalid type value.");
        return false;
    }

    if (index >= inputLength || input[index++] != '/') {
        LOG_ERROR("Invalid MIME type, missing '/'.");
        return false;
    }

    auto subTypeRange = parseToken(input, index, isNotSemicolon, true);
    if (subTypeRange.isNull() || !isValidHTTPToken(subTypeRange)) {
        LOG_ERROR("Invalid MIME type, invalid subtype value.");
        return false;
    }

    // There should not be any quoted strings until we reach the parameters.
    size_t semiColonIndex = input.find(';', essenceStart);
    if (semiColonIndex == notFound) {
        setEssence(input.substring(essenceStart, inputLength - essenceStart));
        return true;
    }

    setEssence(input.substring(essenceStart, semiColonIndex - essenceStart));
    size_t parameterCapacity = 0;
    for (auto character : input.substring(semiColonIndex).codeUnits()) {
        if (character == ';' && ++parameterCapacity == maximumParametersForLinearSearch)
            break;
    }
    index = semiColonIndex + 1;
    while (true) {
        skipSpaces(input, index);
        auto keyRange = parseToken(input, index, isNotSemicolonOrEqualSign);
        if (index >= inputLength)
            break;
        if (input[index] != '=' && input[index] != ';') {
            LOG_ERROR("Invalid MIME type, malformed parameter.");
            return false;
        }
        if (input[index++] == ';')
            continue;

        // Should we tolerate spaces here?
        RefPtr<StringImpl> parameterValue;
        StringView valueRange;
        if (index < inputLength && input[index] == '"') {
            parameterValue = collectHTTPQuotedString(input, index);
            parseToken(input, index, isNotSemicolon);
        } else
            valueRange = parseToken(input, index, isNotSemicolon, true);

        if (!parameterValue) {
            if (valueRange.isEmpty())
                continue;
            parameterValue = valueRange.toString();
        }

        if (!keyRange.isNull())
            setParameter(keyRange, WTF::move(parameterValue), parameterCapacity, parameterNames);

        if (index >= inputLength)
            return true;
    }

    return true;
}

std::optional<MIMEType> MIMEType::parse(StringView input)
{
    MIMEType mimeType;
    if (!mimeType.parseInput(input.trim(isASCIIWhitespaceWithoutFF<char16_t>)))
        return std::nullopt;
    mimeType.m_parameters.shrinkToFit();
    return { WTF::move(mimeType) };
}

MIMEType::MIMEType(RefPtr<StringImpl>&& essence, Parameters&& parameters)
    : m_essence(WTF::move(essence))
    , m_parameters(WTF::move(parameters))
{
}

RefPtr<StringImpl> MIMEType::charset() const
{
    return parameter("charset"_s);
}

void MIMEType::setCharset(RefPtr<StringImpl>&& charset)
{
    for (auto& [key, value] : m_parameters) {
        if (equal(key, "charset"_s)) {
            value = WTF::move(charset);
            return;
        }
    }
    m_parameters.append({ "charset"_si, WTF::move(charset) });
}

Vector<RefPtr<StringImpl>> MIMEType::codecs() const
{
    Vector<RefPtr<StringImpl>> result;
    auto codecsParameter = parameter("codecs"_s);
    for (auto codec : StringView { codecsParameter }.split(','))
        result.append(codec.trim(isASCIIWhitespace<char16_t>).toString());
    return result;
}

RefPtr<StringImpl> MIMEType::parameter(StringView name) const
{
    for (auto& [key, value] : m_parameters) {
        if (equal(key, name))
            return value;
    }
    return { };
}

void MIMEType::setEssence(StringView essence)
{
    m_essence = essence.trim(isASCIIWhitespaceWithoutFF<char16_t>).convertToASCIILowercase();
}

NODELETE static bool containsNonQuoteStringTokenCharacters(StringImpl* input)
{
    for (unsigned index = 0; index < length(input); ++index) {
        if (!isQuotedStringTokenCharacter(codeUnitAt(input, index)))
            return true;
    }
    return false;
}

void MIMEType::setParameter(StringView name, RefPtr<StringImpl>&& value, size_t parameterCapacity, HashSet<RefPtr<StringImpl>>& parameterNames)
{
    if (!isValidHTTPToken(name) || containsNonQuoteStringTokenCharacters(value.get()))
        return;
    auto lowercaseName = name.convertToASCIILowercase();
    // Past a few parameters, look for duplicates with a hash set rather than linearly.
    if (m_parameters.size() < maximumParametersForLinearSearch) {
        if (std::ranges::any_of(m_parameters, [&](auto& existing) { return equal(existing.key, lowercaseName); }))
            return;
    } else {
        if (parameterNames.isEmpty()) {
            for (auto& existing : m_parameters)
                parameterNames.add(existing.key);
        }
        if (!parameterNames.add(lowercaseName).isNewEntry)
            return;
    }
    if (m_parameters.isEmpty())
        m_parameters.reserveInitialCapacity(parameterCapacity);
    m_parameters.append({ WTF::move(lowercaseName), WTF::move(value) });
}

RefPtr<StringImpl> MIMEType::serialize() const
{
    StringBuilder builder;
    builder.append(m_essence);
    for (auto& [name, value] : m_parameters) {
        builder.append(';');
        builder.append(name);
        builder.append('=');
        if (isEmpty(value) || !isValidHTTPToken(value.get())) {
            builder.append('"');
            for (unsigned index = 0; index < length(value); ++index) {
                auto ch = codeUnitAt(value, index);
                if (ch == '\\' || ch =='"')
                    builder.append('\\');
                builder.append(ch);
            }
            builder.append('"');
        } else
            builder.append(value);
    }
    return builder.toString();
}

MIMEType MIMEType::isolatedCopy() const &
{
    Parameters parameters;
    parameters.reserveInitialCapacity(m_parameters.size());
    for (auto& [name, value] : m_parameters)
        parameters.append({ WTF::isolatedCopy(name), WTF::isolatedCopy(value) });
    return { WTF::isolatedCopy(m_essence), WTF::move(parameters) };
}

MIMEType MIMEType::isolatedCopy() &&
{
    for (auto& [name, value] : m_parameters) {
        name = WTF::isolatedCopy(WTF::move(name));
        value = WTF::isolatedCopy(WTF::move(value));
    }
    return { WTF::isolatedCopy(WTF::move(m_essence)), WTF::move(m_parameters) };
}

} // namespace WebCore
