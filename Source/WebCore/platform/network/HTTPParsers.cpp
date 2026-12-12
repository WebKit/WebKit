/*
 * Copyright (C) 2006 Alexey Proskuryakov (ap@webkit.org)
 * Copyright (C) 2006-2017 Apple Inc. All rights reserved.
 * Copyright (C) 2009 Torch Mobile Inc. http://www.torchmobile.com/
 * Copyright (C) 2009 Google Inc. All rights reserved.
 * Copyright (C) 2011 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "HTTPParsers.h"

#include "CommonAtomStrings.h"
#include "HTTPHeaderField.h"
#include "HTTPHeaderMap.h"
#include "HTTPHeaderNames.h"
#include "MIMEType.h"
#include "RFC7230.h"
#include "ResourceResponse.h"
#include "SecurityOrigin.h"
#include <wtf/CheckedArithmetic.h>
#include <wtf/DateMath.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/OptionSet.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/ParsingUtilities.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

// True if characters which satisfy the predicate are present, incrementing
// "pos" to the next character which does not satisfy the predicate.
// Note: might return pos == str.length().
static inline bool skipWhile(const String& str, unsigned& pos, NOESCAPE const Function<bool(const char16_t)>& predicate)
{
    const unsigned start = pos;
    const unsigned len = str.length();
    while (pos < len && predicate(str[pos]))
        ++pos;
    return pos != start;
}

// true if there is more to parse, after incrementing pos past whitespace.
// Note: Might return pos == str.length()
static inline bool skipWhiteSpace(const String& str, unsigned& pos)
{
    skipWhile(str, pos, isTabOrSpace<char16_t>);
    return pos < str.length();
}

// Returns true if the function can match the whole token (case insensitive)
// incrementing pos on match, otherwise leaving pos unchanged.
// Note: Might return pos == str.length()
NODELETE static inline bool skipToken(const String& str, unsigned& pos, ASCIILiteral token)
{
    if (token.length() > str.length())
        return false;

    unsigned current = pos;
    for (auto character : token.span8()) {
        if (toASCIILower(str[current]) != character)
            return false;
        ++current;
    }

    pos = current;
    return true;
}

// True if the expected equals sign is seen and there is more to follow.
static inline bool skipEquals(const String& str, unsigned &pos)
{
    return skipWhiteSpace(str, pos) && str[pos++] == '=' && skipWhiteSpace(str, pos);
}

// True if a value present, incrementing pos to next space or semicolon, if any.
// Note: might return pos == str.length().
NODELETE static inline bool skipValue(const String& str, unsigned& pos)
{
    unsigned start = pos;
    unsigned len = str.length();
    while (pos < len) {
        if (isTabOrSpace(str[pos]) || str[pos] == ';')
            break;
        ++pos;
    }
    return pos != start;
}

// See RFC 7230, Section 3.1.2.
bool isValidReasonPhrase(const String& value)
{
    for (unsigned i = 0; i < value.length(); ++i) {
        char16_t c = value[i];
        if (c == 0x7F || !isLatin1(c) || (c < 0x20 && c != '\t'))
            return false;
    }
    return true;
}

// See https://fetch.spec.whatwg.org/#concept-header
bool isValidHTTPHeaderValue(const String& value)
{
    char16_t c = value[0];
    if (isTabOrSpace(c))
        return false;
    c = value[value.length() - 1];
    if (isTabOrSpace(c))
        return false;
    for (unsigned i = 0; i < value.length(); ++i) {
        c = value[i];
        if (c == 0x00 || c == 0x0A || c == 0x0D)
            return false;
    }
    return true;
}

// See RFC 7231, Section 5.3.2.
bool isValidAcceptHeaderValue(const String& value)
{
    for (unsigned i = 0; i < value.length(); ++i) {
        char16_t c = value[i];

        // First check for alphanumeric for performance reasons then allowlist four delimiter characters.
        if (isASCIIAlphanumeric(c) || c == ',' || c == '/' || c == ';' || c == '=')
            continue;

        ASSERT(isLatin1(c));
        if (c == 0x7F || (c < 0x20 && c != '\t'))
            return false;

        if (RFC7230::isDelimiter(c))
            return false;
    }

    return true;
}

NODELETE static bool containsCORSUnsafeRequestHeaderBytes(const String& value)
{
    for (unsigned i = 0; i < value.length(); ++i) {
        char16_t c = value[i];
        // https://fetch.spec.whatwg.org/#cors-unsafe-request-header-byte
        if ((c < 0x20 && c != '\t') || (c == '"' || c == '(' || c == ')' || c == ':' || c == '<' || c == '>' || c == '?'
            || c == '@' || c == '[' || c == '\\' || c == ']' || c == 0x7B || c == '{' || c == '}' || c == 0x7F))
            return true;
    }

    return false;
}

// See RFC 7231, Section 5.3.5 and 3.1.3.2.
// https://fetch.spec.whatwg.org/#cors-safelisted-request-header
bool isValidLanguageHeaderValue(const String& value)
{
    for (unsigned i = 0; i < value.length(); ++i) {
        char16_t c = value[i];
        if (isASCIIAlphanumeric(c) || c == ' ' || c == '*' || c == ',' || c == '-' || c == '.' || c == ';' || c == '=')
            continue;
        return false;
    }
    return true;
}

// See RFC 7230, Section 3.2.6.
bool isValidHTTPToken(StringView value)
{
    if (value.isEmpty())
        return false;
    for (char16_t c : value.codeUnits()) {
        if (!RFC7230::isTokenCharacter(c))
            return false;
    }
    return true;
}

bool isValidHTTPToken(const String& value)
{
    return isValidHTTPToken(StringView(value));
}

#if USE(GLIB)
// True if the character at the given position satisifies a predicate, incrementing "pos" by one.
// Note: Might return pos == str.length()
static inline bool skipCharacter(const String& value, unsigned& pos, NOESCAPE const Function<bool(const char16_t)>& predicate)
{
    if (pos < value.length() && predicate(value[pos])) {
        ++pos;
        return true;
    }
    return false;
}

// True if the "expected" character is at the given position, incrementing "pos" by one.
// Note: Might return pos == str.length()
static inline bool skipCharacter(const String& value, unsigned& pos, const char16_t expected)
{
    return skipCharacter(value, pos, [expected](const char16_t c) {
        return c == expected;
    });
}

// True if a quoted pair is present, incrementing "pos" to the position after the quoted pair.
// Note: Might return pos == str.length()
// See RFC 7230, Section 3.2.6.
static constexpr auto QuotedPairStartCharacter = '\\';
static bool skipQuotedPair(const String& value, unsigned& pos)
{
    // quoted-pair = "\" ( HTAB / SP / VCHAR / obs-text )
    return skipCharacter(value, pos, QuotedPairStartCharacter)
        && skipCharacter(value, pos, RFC7230::isQuotedPairSecondOctet);
}

// True if a comment is present, incrementing "pos" to the position after the comment.
// Note: Might return pos == str.length()
// See RFC 7230, Section 3.2.6.
static constexpr auto CommentStartCharacter = '(';
static constexpr auto CommentEndCharacter = ')';
static bool skipComment(const String& value, unsigned& pos)
{
    // comment = "(" *( ctext / quoted-pair / comment ) ")"
    // ctext   = HTAB / SP / %x21-27 / %x2A-5B / %x5D-7E / obs-text
    if (!skipCharacter(value, pos, CommentStartCharacter))
        return false;

    const unsigned end = value.length();
    while (pos < end && value[pos] != CommentEndCharacter) {
        switch (value[pos]) {
        case CommentStartCharacter:
            if (!skipComment(value, pos))
                return false;
            break;
        case QuotedPairStartCharacter:
            if (!skipQuotedPair(value, pos))
                return false;
            break;
        default:
            if (!skipWhile(value, pos, RFC7230::isCommentText))
                return false;
        }
    }
    return skipCharacter(value, pos, CommentEndCharacter);
}

// True if an HTTP header token is present, incrementing "pos" to the position after it.
// Note: Might return pos == str.length()
// See RFC 7230, Section 3.2.6.
static bool skipHTTPToken(const String& value, unsigned& pos)
{
    return skipWhile(value, pos, RFC7230::isTokenCharacter);
}

// True if a product specifier (as in an User-Agent header) is present, incrementing "pos" to the position after it.
// Note: Might return pos == str.length()
// See RFC 7231, Section 5.5.3.
static bool skipUserAgentProduct(const String& value, unsigned& pos)
{
    // product         = token ["/" product-version]
    // product-version = token
    if (!skipHTTPToken(value, pos))
        return false;
    if (skipCharacter(value, pos, '/'))
        return skipHTTPToken(value, pos);
    return true;
}

// See RFC 7231, Section 5.5.3
bool isValidUserAgentHeaderValue(const String& value)
{
    // User-Agent = product *( RWS ( product / comment ) )
    unsigned pos = 0;
    if (!skipUserAgentProduct(value, pos))
        return false;

    while (pos < value.length()) {
        if (!skipWhiteSpace(value, pos))
            return false;
        if (value[pos] == CommentStartCharacter) {
            if (!skipComment(value, pos))
                return false;
        } else {
            if (!skipUserAgentProduct(value, pos))
                return false;
        }
    }

    return pos == value.length();
}
#endif

static constexpr size_t maxInputSampleSize = 128;
template<typename CharType>
static String trimInputSample(std::span<const CharType> input)
{
    if (input.size() <= maxInputSampleSize)
        return input;
    return makeString(input.first(maxInputSampleSize), horizontalEllipsis);
}

static String trimInputSample(std::span<const uint8_t> input)
{
    return trimInputSample(byteCast<Latin1Character>(input));
}

std::optional<WallTime> parseHTTPDate(const String& value)
{
    // FIXME: parseDate() requires Latin1, but we're passing it UTF-8.
    double dateInMillisecondsSinceEpoch = parseDate(byteCast<Latin1Character>(makeUTF8CString(value).span()));
    if (!std::isfinite(dateInMillisecondsSinceEpoch))
        return std::nullopt;
    // This assumes system_clock epoch equals Unix epoch which is true for all implementations but unspecified.
    // FIXME: The parsing function should be switched to WallTime too.
    return WallTime::fromRawSeconds(dateInMillisecondsSinceEpoch / 1000.0);
}

// FIXME: This function doesn't comply with RFC 6266.
// For example, this function doesn't handle the interaction between " and ;
// that arises from quoted-string, nor does this function properly unquote
// attribute values. Further this function appears to process parameter names
// in a case-sensitive manner. (There are likely other bugs as well.)
StringView filenameFromHTTPContentDisposition(StringView value LIFETIME_BOUND)
{
    for (auto keyValuePair : value.split(';')) {
        size_t valueStartPos = keyValuePair.find('=');
        if (valueStartPos == notFound)
            continue;

        auto key = keyValuePair.left(valueStartPos).trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);

        if (key.isEmpty() || key != "filename"_s)
            continue;

        auto value = keyValuePair.substring(valueStartPos + 1).trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);

        // Remove quotes if there are any
        if (value.length() > 1 && value[0] == '\"')
            value = value.substring(1, value.length() - 2);

        return value;
    }

    return { };
}

String extractMIMETypeFromMediaType(const String& mediaType)
{
    unsigned position = 0;
    unsigned length = mediaType.length();

    for (; position < length; ++position) {
        char16_t c = mediaType[position];
        if (!isTabOrSpace(c))
            break;
    }

    if (position == length)
        return mediaType;

    unsigned typeStart = position;

    unsigned typeEnd = position;
    for (; position < length; ++position) {
        char16_t c = mediaType[position];

        // While RFC 2616 does not allow it, other browsers allow multiple values in the HTTP media
        // type header field, Content-Type. In such cases, the media type string passed here may contain
        // the multiple values separated by commas. For now, this code ignores text after the first comma,
        // which prevents it from simply failing to parse such types altogether. Later for better
        // compatibility we could consider using the first or last valid MIME type instead.
        // See https://bugs.webkit.org/show_bug.cgi?id=25352 for more discussion.
        if (c == ',')
            break;

        if (isTabOrSpace(c) || c == ';')
            break;

        typeEnd = position + 1;
    }

    return mediaType.substring(typeStart, typeEnd - typeStart).convertToASCIILowercase();
}

StringView extractCharsetFromMediaType(StringView mediaType LIFETIME_BOUND)
{
    unsigned charsetPos = 0, charsetLen = 0;
    size_t pos = 0;
    unsigned length = mediaType.length();

    while (pos < length) {
        pos = mediaType.findIgnoringASCIICase("charset"_s, pos);
        if (pos == notFound || pos == 0) {
            charsetLen = 0;
            break;
        }

        // is what we found a beginning of a word?
        if (mediaType[pos - 1] > ' ' && mediaType[pos - 1] != ';') {
            pos += 7;
            continue;
        }

        pos += 7;

        // skip whitespace
        while (pos < length && mediaType[pos] <= ' ')
            ++pos;

        if (pos >= length)
            break;

        if (mediaType[pos++] != '=') // this "charset" substring wasn't a parameter name, but there may be others
            continue;

        while (pos < length && (mediaType[pos] <= ' ' || mediaType[pos] == '"' || mediaType[pos] == '\''))
            ++pos;

        // we don't handle spaces within quoted parameter values, because charset names cannot have any
        unsigned endpos = pos;
        while (endpos < length && mediaType[endpos] > ' ' && mediaType[endpos] != '"' && mediaType[endpos] != '\'' && mediaType[endpos] != ';')
            ++endpos;

        charsetPos = pos;
        charsetLen = endpos - pos;
        break;
    }
    return mediaType.substring(charsetPos, charsetLen);
}

// https://fetch.spec.whatwg.org/#collect-an-http-quoted-string without extract-value.
static void skipHTTPQuotedString(StringView input, unsigned& position)
{
    ASSERT(input[position] == '"');
    ++position;
    while (position < input.length()) {
        auto character = input[position++];
        if (character == '"')
            return;
        if (character == '\\' && position < input.length())
            ++position;
    }
}

// https://fetch.spec.whatwg.org/#header-value-get-decode-and-split
static Vector<StringView> getDecodeAndSplitHeaderValue(StringView input LIFETIME_BOUND)
{
    Vector<StringView> values;
    unsigned length = input.length();
    unsigned position = 0;
    unsigned valueStart = 0;
    while (true) {
        while (position < length && input[position] != '"' && input[position] != ',')
            ++position;
        if (position < length && input[position] == '"') {
            skipHTTPQuotedString(input, position);
            if (position < length)
                continue;
        }
        values.append(input.substring(valueStart, position - valueStart).trim(isTabOrSpace<char16_t>));
        if (position >= length)
            return values;
        ASSERT(input[position] == ',');
        valueStart = ++position;
    }
}

// https://fetch.spec.whatwg.org/#concept-header-extract-mime-type
std::optional<MIMEType> extractMIMEType(const HTTPHeaderMap& headers)
{
    auto contentType = headers.get(HTTPHeaderName::ContentType);
    if (contentType.isNull())
        return std::nullopt;

    String charset;
    String essence;
    std::optional<MIMEType> mimeType;
    for (auto value : getDecodeAndSplitHeaderValue(contentType)) {
        auto temporaryMIMEType = MIMEType::parse(value);
        if (!temporaryMIMEType || temporaryMIMEType->essence() == "*/*"_s)
            continue;
        mimeType = WTF::move(temporaryMIMEType);
        if (mimeType->essence() != essence) {
            charset = mimeType->charset();
            essence = mimeType->essence();
        } else if (mimeType->charset().isNull() && !charset.isNull())
            mimeType->setCharset(String { charset });
    }
    return mimeType;
}

XSSProtectionDisposition parseXSSProtectionHeader(const String& header, String& failureReason, unsigned& failurePosition, String& reportURL)
{
    static NeverDestroyed<String> failureReasonInvalidToggle(MAKE_STATIC_STRING_IMPL("expected 0 or 1"));
    static NeverDestroyed<String> failureReasonInvalidSeparator(MAKE_STATIC_STRING_IMPL("expected semicolon"));
    static NeverDestroyed<String> failureReasonInvalidEquals(MAKE_STATIC_STRING_IMPL("expected equals sign"));
    static NeverDestroyed<String> failureReasonInvalidMode(MAKE_STATIC_STRING_IMPL("invalid mode directive"));
    static NeverDestroyed<String> failureReasonInvalidReport(MAKE_STATIC_STRING_IMPL("invalid report directive"));
    static NeverDestroyed<String> failureReasonDuplicateMode(MAKE_STATIC_STRING_IMPL("duplicate mode directive"));
    static NeverDestroyed<String> failureReasonDuplicateReport(MAKE_STATIC_STRING_IMPL("duplicate report directive"));
    static NeverDestroyed<String> failureReasonInvalidDirective(MAKE_STATIC_STRING_IMPL("unrecognized directive"));

    unsigned pos = 0;

    if (!skipWhiteSpace(header, pos))
        return XSSProtectionDisposition::Enabled;

    if (header[pos] == '0')
        return XSSProtectionDisposition::Disabled;

    if (header[pos++] != '1') {
        failureReason = failureReasonInvalidToggle;
        return XSSProtectionDisposition::Invalid;
    }

    XSSProtectionDisposition result = XSSProtectionDisposition::Enabled;
    bool modeDirectiveSeen = false;
    bool reportDirectiveSeen = false;

    while (1) {
        // At end of previous directive: consume whitespace, semicolon, and whitespace.
        if (!skipWhiteSpace(header, pos))
            return result;

        if (header[pos++] != ';') {
            failureReason = failureReasonInvalidSeparator;
            failurePosition = pos;
            return XSSProtectionDisposition::Invalid;
        }

        if (!skipWhiteSpace(header, pos))
            return result;

        // At start of next directive.
        if (skipToken(header, pos, "mode"_s)) {
            if (modeDirectiveSeen) {
                failureReason = failureReasonDuplicateMode;
                failurePosition = pos;
                return XSSProtectionDisposition::Invalid;
            }
            modeDirectiveSeen = true;
            if (!skipEquals(header, pos)) {
                failureReason = failureReasonInvalidEquals;
                failurePosition = pos;
                return XSSProtectionDisposition::Invalid;
            }
            if (!skipToken(header, pos, "block"_s)) {
                failureReason = failureReasonInvalidMode;
                failurePosition = pos;
                return XSSProtectionDisposition::Invalid;
            }
            result = XSSProtectionDisposition::BlockEnabled;
        } else if (skipToken(header, pos, "report"_s)) {
            if (reportDirectiveSeen) {
                failureReason = failureReasonDuplicateReport;
                failurePosition = pos;
                return XSSProtectionDisposition::Invalid;
            }
            reportDirectiveSeen = true;
            if (!skipEquals(header, pos)) {
                failureReason = failureReasonInvalidEquals;
                failurePosition = pos;
                return XSSProtectionDisposition::Invalid;
            }
            size_t startPos = pos;
            if (!skipValue(header, pos)) {
                failureReason = failureReasonInvalidReport;
                failurePosition = pos;
                return XSSProtectionDisposition::Invalid;
            }
            reportURL = header.substring(startPos, pos - startPos);
            failurePosition = startPos; // If later semantic check deems unacceptable.
        } else {
            failureReason = failureReasonInvalidDirective;
            failurePosition = pos;
            return XSSProtectionDisposition::Invalid;
        }
    }
}

ContentTypeOptionsDisposition parseContentTypeOptionsHeader(StringView header)
{
    StringView leftToken = header.left(header.find(','));
    if (equalLettersIgnoringASCIICase(leftToken.trim(isASCIIWhitespaceWithoutFF<char16_t>), "nosniff"_s))
        return ContentTypeOptionsDisposition::Nosniff;
    return ContentTypeOptionsDisposition::None;
}

// For example: "HTTP/1.1 200 OK" => "OK".
// Note that HTTP/2 does not include a reason phrase, so we return the empty atom.
AtomString extractReasonPhraseFromHTTPStatusLine(const String& statusLine)
{
    StringView view = statusLine;
    size_t spacePos = view.find(' ');

    // Remove status code from the status line.
    spacePos = view.find(' ', spacePos + 1);
    if (spacePos == notFound)
        return emptyAtom();

    return view.substring(spacePos + 1).toAtomString();
}

XFrameOptionsDisposition parseXFrameOptionsHeader(StringView header)
{
    XFrameOptionsDisposition result = XFrameOptionsDisposition::None;

    if (header.isEmpty())
        return result;

    for (auto currentHeader : header.splitAllowingEmptyEntries(',')) {
        currentHeader = currentHeader.trim(isTabOrSpace<char16_t>);
        XFrameOptionsDisposition currentValue = XFrameOptionsDisposition::None;
        if (equalLettersIgnoringASCIICase(currentHeader, "deny"_s))
            currentValue = XFrameOptionsDisposition::Deny;
        else if (equalLettersIgnoringASCIICase(currentHeader, "sameorigin"_s))
            currentValue = XFrameOptionsDisposition::SameOrigin;
        else if (equalLettersIgnoringASCIICase(currentHeader, "allowall"_s))
            currentValue = XFrameOptionsDisposition::AllowAll;
        else
            currentValue = XFrameOptionsDisposition::Invalid;

        if (result == XFrameOptionsDisposition::None)
            result = currentValue;
        else if (result != currentValue)
            return XFrameOptionsDisposition::Conflict;
    }
    return result;
}

OptionSet<ClearSiteDataValue> parseClearSiteDataHeader(const ResourceResponse& response)
{
    OptionSet<ClearSiteDataValue> result;

    auto headerValue = response.httpHeaderField(HTTPHeaderName::ClearSiteData);
    if (headerValue.isEmpty())
        return result;

    if (!WebCore::shouldTreatAsPotentiallyTrustworthy(response.url()))
        return result;

    for (auto value : StringView(headerValue).split(',')) {
        auto trimmedValue = value.trim(isASCIIWhitespaceWithoutFF<char16_t>);
        if (trimmedValue == "\"cache\""_s)
            result.add(ClearSiteDataValue::Cache);
        else if (trimmedValue == "\"cookies\""_s)
            result.add(ClearSiteDataValue::Cookies);
        else if (trimmedValue == "\"executionContexts\""_s)
            result.add(ClearSiteDataValue::ExecutionContexts);
        else if (trimmedValue == "\"storage\""_s)
            result.add(ClearSiteDataValue::Storage);
        else if (trimmedValue == "\"prefetchCache\""_s)
            result.add(ClearSiteDataValue::PrefetchCache);
        else if (trimmedValue == "\"*\""_s)
            result.add({ ClearSiteDataValue::Cache, ClearSiteDataValue::Cookies, ClearSiteDataValue::ExecutionContexts, ClearSiteDataValue::Storage, ClearSiteDataValue::PrefetchCache });
    }
    return result;
}

// Implements <https://fetch.spec.whatwg.org/#simple-range-header-value>.
std::optional<HTTPRange> parseRange(StringView range, RangeAllowWhitespace allowWhitespace)
{
    static constexpr auto bytesPrefix = "bytes"_s;
    if (!range.startsWith(bytesPrefix))
        return std::nullopt;

    return readCharactersForParsing(range.substring(bytesPrefix.length()), [allowWhitespace](auto buffer) -> std::optional<HTTPRange> {
        // Only 0x20 and 0x09 matter as newlines are already gone by the time we parse a header value.
        auto skipOptionalWhitespace = [&] {
            if (allowWhitespace == RangeAllowWhitespace::Yes)
                WTF::skipWhile<isTabOrSpace>(buffer);
        };
        auto collectDigits = [&] {
            auto digits = buffer.span();
            WTF::skipWhile<isASCIIDigit>(buffer);
            return digits.first(digits.size() - buffer.lengthRemaining());
        };

        skipOptionalWhitespace();
        if (!skipExactly(buffer, '='))
            return std::nullopt;
        skipOptionalWhitespace();
        auto startDigits = collectDigits();
        skipOptionalWhitespace();
        if (!skipExactly(buffer, '-'))
            return std::nullopt;
        skipOptionalWhitespace();
        auto endDigits = collectDigits();
        if (!buffer.atEnd())
            return std::nullopt;
        if (startDigits.empty() && endDigits.empty())
            return std::nullopt;

        std::optional<uint64_t> start;
        if (!startDigits.empty()) {
            start = parseInteger<uint64_t>(startDigits);
            if (!start)
                return std::nullopt;
        }
        std::optional<uint64_t> end;
        if (!endDigits.empty()) {
            end = parseInteger<uint64_t>(endDigits);
            if (!end)
                return std::nullopt;
        }
        if (start && end && *start > *end)
            return std::nullopt;

        return HTTPRange { start, end };
    });
}

template<typename CharacterType>
NODELETE static inline bool isValidHeaderNameCharacter(CharacterType character)
{
    // https://tools.ietf.org/html/rfc7230#section-3.2
    // A header name should only contain one or more of
    // alphanumeric or ! # $ % & ' * + - . ^ _ ` | ~
    if (isASCIIAlphanumeric(character))
        return true;
    switch (character) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

size_t parseHTTPHeader(std::span<const uint8_t> data, String& failureReason, StringView& nameStr, String& valueStr, bool strict)
{
    auto p = data;

    Vector<uint8_t> name;
    Vector<uint8_t> value;

    bool foundFirstNameChar = false;
    std::span<const uint8_t> namePtr;
    size_t nameSize = 0;

    nameStr = StringView();
    valueStr = String();

    for (; !p.empty(); skip(p, 1)) {
        switch (p[0]) {
        case '\r':
            if (name.isEmpty()) {
                if (p.size() > 1 && p[1] == '\n')
                    return (reinterpret_cast<std::uintptr_t>(p.data()) + 2) - reinterpret_cast<std::uintptr_t>(data.data());
                failureReason = makeString("CR doesn't follow LF in header name at "_s, trimInputSample(p));
                return 0;
            }
            failureReason = makeString("Unexpected CR in header name at "_s, trimInputSample(name.span()));
            return 0;
        case '\n':
            failureReason = makeString("Unexpected LF in header name at "_s, trimInputSample(name.span()));
            return 0;
        case ':':
            break;
        default:
            if (!isValidHeaderNameCharacter(p[0])) {
                if (name.size() < 1)
                    failureReason = "Unexpected start character in header name"_s;
                else
                    failureReason = makeString("Unexpected character in header name at "_s, trimInputSample(name.span()));
                return 0;
            }
            name.append(p[0]);
            if (!foundFirstNameChar) {
                namePtr = p;
                foundFirstNameChar = true;
            }
            continue;
        }
        if (skipExactly(p, ':'))
            break;
    }

    nameSize = name.size();
    nameStr = byteCast<Latin1Character>(namePtr.first(nameSize));

    WTF::skipWhile(p, ' ');

    for (; !p.empty(); skip(p, 1)) {
        switch (p[0]) {
        case '\r':
            break;
        case '\n':
            if (strict) {
                failureReason = makeString("Unexpected LF in header value at "_s, trimInputSample(value.span()));
                return 0;
            }
            break;
        default:
            value.append(p[0]);
        }
        if (p[0] == '\r' || (!strict && p[0] == '\n')) {
            skip(p, 1);
            break;
        }
    }
    if (p.empty() || (strict && p[0] != '\n')) {
        failureReason = makeString("CR doesn't follow LF after header value at "_s, trimInputSample(p));
        return 0;
    }
    valueStr = String::fromUTF8(value.span());
    if (valueStr.isNull()) {
        failureReason = "Invalid UTF-8 sequence in header value"_s;
        return 0;
    }
    return p.data() - data.data();
}

size_t parseHTTPRequestBody(std::span<const uint8_t> data, Vector<uint8_t>& body)
{
    body.clear();
    body.append(data);

    return data.size();
}

std::optional<uint64_t> parseContentLength(StringView contentLengthValue)
{
    // Based on https://www.rfc-editor.org/rfc/rfc9110#field.content-length, we allow ',' values if they are all the same.
    std::optional<uint64_t> value;
    for (auto token : contentLengthValue.split(',')) {
        if (auto expectedContentLength = parseInteger<uint64_t>(token)) {
            if (value && *value != *expectedContentLength)
                return { };
            value = expectedContentLength;
        } else if (value)
            return { };
    }
    return value;
}

// Implements <https://fetch.spec.whatwg.org/#forbidden-header-name>.
bool isForbiddenHeaderName(const String& name)
{
    HTTPHeaderName headerName;
    if (findHTTPHeaderName(name, headerName)) {
        switch (headerName) {
        case HTTPHeaderName::AcceptCharset:
        case HTTPHeaderName::AcceptEncoding:
        case HTTPHeaderName::AccessControlRequestHeaders:
        case HTTPHeaderName::AccessControlRequestMethod:
        case HTTPHeaderName::AvailableDictionary:
        case HTTPHeaderName::Connection:
        case HTTPHeaderName::ContentLength:
        case HTTPHeaderName::Cookie:
        case HTTPHeaderName::Cookie2:
        case HTTPHeaderName::Date:
        case HTTPHeaderName::DictionaryID:
        case HTTPHeaderName::DNT:
        case HTTPHeaderName::Expect:
        case HTTPHeaderName::Host:
        case HTTPHeaderName::KeepAlive:
        case HTTPHeaderName::Origin:
        case HTTPHeaderName::Referer:
        case HTTPHeaderName::SetCookie:
        case HTTPHeaderName::TE:
        case HTTPHeaderName::Trailer:
        case HTTPHeaderName::TransferEncoding:
        case HTTPHeaderName::Upgrade:
        case HTTPHeaderName::Via:
            return true;
        default:
            break;
        }
    }
    return startsWithLettersIgnoringASCIICase(name, "sec-"_s) || startsWithLettersIgnoringASCIICase(name, "proxy-"_s);
}

static bool isForbiddenMethodOverrideHeader(const String& name, StringView value)
{
    if (!equalLettersIgnoringASCIICase(name, "x-http-method-override"_s) && !equalLettersIgnoringASCIICase(name, "x-http-method"_s) && !equalLettersIgnoringASCIICase(name, "x-method-override"_s))
        return false;

    for (auto methodValue : StringView(value).split(',')) {
        auto method = methodValue.trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
        if (isForbiddenMethod(method))
            return true;
    }

    return false;
}

bool isForbiddenHeader(const String& name, StringView value)
{
    return isForbiddenHeaderName(name) || isForbiddenMethodOverrideHeader(name, value);
}

// Implements <https://fetch.spec.whatwg.org/#no-cors-safelisted-request-header-name>.
bool isNoCORSSafelistedRequestHeaderName(const String& name)
{
    HTTPHeaderName headerName;
    if (findHTTPHeaderName(name, headerName)) {
        switch (headerName) {
        case HTTPHeaderName::Accept:
        case HTTPHeaderName::AcceptLanguage:
        case HTTPHeaderName::ContentLanguage:
        case HTTPHeaderName::ContentType:
            return true;
        default:
            break;
        }
    }
    return false;
}

// Implements <https://fetch.spec.whatwg.org/#privileged-no-cors-request-header-name>.
bool isPriviledgedNoCORSRequestHeaderName(const String& name)
{
    return equalLettersIgnoringASCIICase(name, "range"_s);
}

// Implements <https://fetch.spec.whatwg.org/#forbidden-response-header-name>.
bool isForbiddenResponseHeaderName(const String& name)
{
    return equalLettersIgnoringASCIICase(name, "set-cookie"_s) || equalLettersIgnoringASCIICase(name, "set-cookie2"_s);
}

// Implements <https://fetch.spec.whatwg.org/#forbidden-method>.
bool isForbiddenMethod(StringView name)
{
    return equalLettersIgnoringASCIICase(name, "connect"_s) || equalLettersIgnoringASCIICase(name, "trace"_s) || equalLettersIgnoringASCIICase(name, "track"_s);
}

bool isSimpleHeader(const String& name, const String& value)
{
    HTTPHeaderName headerName;
    if (!findHTTPHeaderName(name, headerName))
        return false;
    return isCrossOriginSafeRequestHeader(headerName, value);
}

bool isCrossOriginSafeHeader(HTTPHeaderName name, const HTTPHeaderSet& accessControlExposeHeaderSet)
{
    switch (name) {
    case HTTPHeaderName::CacheControl:
    case HTTPHeaderName::ContentLanguage:
    case HTTPHeaderName::ContentLength:
    case HTTPHeaderName::ContentType:
    case HTTPHeaderName::Expires:
    case HTTPHeaderName::LastModified:
    case HTTPHeaderName::Pragma:
    case HTTPHeaderName::Accept:
        return true;
    case HTTPHeaderName::SetCookie:
    case HTTPHeaderName::SetCookie2:
        return false;
    default:
        break;
    }
    return accessControlExposeHeaderSet.contains<HashTranslatorASCIILiteralCaseInsensitive>(httpHeaderNameString(name));
}

bool isCrossOriginSafeHeader(const String& name, const HTTPHeaderSet& accessControlExposeHeaderSet)
{
#if ASSERT_ENABLED
    HTTPHeaderName headerName;
    ASSERT(!findHTTPHeaderName(name, headerName));
#endif
    return accessControlExposeHeaderSet.contains(name);
}

// Implements https://fetch.spec.whatwg.org/#cors-safelisted-request-header
bool isCrossOriginSafeRequestHeader(HTTPHeaderName name, const String& value)
{
    if (value.length() > 128)
        return false;

    switch (name) {
    case HTTPHeaderName::Accept:
        if (!isValidAcceptHeaderValue(value))
            return false;
        break;
    case HTTPHeaderName::AcceptLanguage:
    case HTTPHeaderName::ContentLanguage:
        if (!isValidLanguageHeaderValue(value))
            return false;
        break;
    case HTTPHeaderName::ContentType: {
        // Preflight is required for MIME types that can not be sent via form submission.
        if (containsCORSUnsafeRequestHeaderBytes(value))
            return false;
        auto mimeType = MIMEType::parse(value);
        if (!mimeType)
            return false;
        String essence = mimeType->essence();
        if (!(essence == "application/x-www-form-urlencoded"_s || essence == "multipart/form-data"_s || essence == "text/plain"_s))
            return false;
        break;
    }
    case HTTPHeaderName::Range: {
        auto range = parseRange(value, RangeAllowWhitespace::No);
        if (!range || !range->start)
            return false;
        break;
    }
    default:
        return false;
    }
    return true;
}

// Implements <https://fetch.spec.whatwg.org/#concept-method-normalize>.
String normalizeHTTPMethod(const String& method)
{
    constexpr std::array methods { "DELETE"_s, "GET"_s, "HEAD"_s, "OPTIONS"_s, "POST"_s, "PUT"_s };
    for (auto value : methods) {
        if (equalIgnoringASCIICase(method, value)) {
            // Don't bother allocating a new string if it's already all uppercase.
            if (method == value)
                break;
            return value;
        }
    }
    return method;
}

// Defined by https://tools.ietf.org/html/rfc7231#section-4.2.1
bool isSafeMethod(const String& method)
{
    constexpr std::array safeMethods { "GET"_s, "HEAD"_s, "OPTIONS"_s, "TRACE"_s };
    for (auto value : safeMethods) {
        if (equalIgnoringASCIICase(method, value))
            return true;
    }
    return false;
}

CrossOriginResourcePolicy parseCrossOriginResourcePolicyHeader(StringView header)
{
    auto trimmedHeader = header.trim(isASCIIWhitespaceWithoutFF<char16_t>);

    if (trimmedHeader.isEmpty())
        return CrossOriginResourcePolicy::None;

    if (trimmedHeader == "same-origin"_s)
        return CrossOriginResourcePolicy::SameOrigin;

    if (trimmedHeader == "same-site"_s)
        return CrossOriginResourcePolicy::SameSite;

    if (trimmedHeader == "cross-origin"_s)
        return CrossOriginResourcePolicy::CrossOrigin;

    return CrossOriginResourcePolicy::Invalid;
}

// Request headers that can be appended to, and the delimiter placed between values.
std::optional<ASCIILiteral> requestHeaderAppendDelimiter(const String& header)
{
    static constexpr std::pair<ASCIILiteral, ASCIILiteral> appendableHeaders[] {
        { "accept"_s, ", "_s },
        { "accept-encoding"_s, ", "_s },
        { "accept-language"_s, ", "_s },
        { "access-control-request-headers"_s, ", "_s },
        { "cache-control"_s, ", "_s },
        { "connection"_s, ", "_s },
        { "content-language"_s, ", "_s },
        { "cookie"_s, "; "_s },
        { "forwarded"_s, ", "_s },
        { "if-match"_s, ", "_s },
        { "if-none-match"_s, ", "_s },
        { "keep-alive"_s, ", "_s },
        { "range"_s, ", "_s },
        { "te"_s, ", "_s },
        { "trailer"_s, ""_s },
        { "transfer-encoding"_s, ", "_s },
        { "upgrade"_s, ", "_s },
        { "user-agent"_s, " "_s },
        { "via"_s, ", "_s },
        { "want-digest"_s, ", "_s },
        { "x-forwarded-for"_s, ", "_s }
    };

    for (auto& [name, delimiter] : appendableHeaders) {
        if (equalIgnoringASCIICase(header, name))
            return delimiter;
    }

    return std::nullopt;
}

bool isRequestHeaderUnsafeToModify(const String& header, StringView value)
{
    static constexpr ASCIILiteral unsafeHeaders[] {
        "available-dictionary"_s,
        "content-length"_s,
        "cookie2"_s,
        "host"_s,
        "keep-alive"_s,
        "set-cookie"_s,
        "te"_s,
        "trailer"_s,
        "transfer-encoding"_s,
        "upgrade"_s
    };

    if (startsWithLettersIgnoringASCIICase(header, "proxy-"_s))
        return true;

    for (auto name : unsafeHeaders) {
        if (equalIgnoringASCIICase(header, name))
            return true;
    }

    // Shared dictionary encodings and wildcards can't be negotiated by an extension.
    if (equalLettersIgnoringASCIICase(header, "accept-encoding"_s)) {
        for (auto encodingValue : value.split(',')) {
            auto encoding = encodingValue.left(encodingValue.find(';')).trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
            if (equalLettersIgnoringASCIICase(encoding, "dcb"_s) || equalLettersIgnoringASCIICase(encoding, "dcz"_s) || encoding == "*"_s)
                return true;
        }
    }

    // Only the connection options that the network stack itself uses are allowed.
    if (equalLettersIgnoringASCIICase(header, "connection"_s)) {
        for (auto tokenValue : value.split(',')) {
            auto token = tokenValue.trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
            if (token.isEmpty())
                continue;

            if (!equalLettersIgnoringASCIICase(token, "close"_s) && !equalLettersIgnoringASCIICase(token, "keep-alive"_s))
                return true;
        }
    }

    return isForbiddenMethodOverrideHeader(header, value);
}

}
