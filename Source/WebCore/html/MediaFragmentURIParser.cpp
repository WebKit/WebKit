/*
 * Copyright (C) 2011-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2023 Google Inc. All rights reserved. 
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
#include "MediaFragmentURIParser.h"

#if ENABLE(VIDEO)

#include "HTMLElement.h"
#include "MediaPlayer.h"
#include "ProcessingInstruction.h"
#include "SegmentedString.h"
#include "Text.h"
#include <pal/text/TextEncoding.h>
#include <wtf/text/CString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringToIntegerConversion.h>

namespace WebCore {

constexpr unsigned nptIdentifierLength = 4; // "npt:"

static RefPtr<StringImpl> collectDigits(std::span<const Latin1Character> input, unsigned& position)
{
    StringBuilder digits;

    // http://www.ietf.org/rfc/rfc2326.txt
    // DIGIT ; any positive number
    while (position < input.size() && isASCIIDigit(input[position]))
        digits.append(input[position++]);
    return digits.toString();
}

NODELETE static StringView collectFraction(std::span<const Latin1Character> input, unsigned& position)
{
    // http://www.ietf.org/rfc/rfc2326.txt
    // [ "." *DIGIT ]
    if (input[position] != '.')
        return { };

    unsigned start = position++;
    while (position < input.size() && isASCIIDigit(input[position]))
        ++position;
    return input.subspan(start, position - start);
}

MediaFragmentURIParser::MediaFragmentURIParser(const URL& url)
    : m_url(url)
    , m_timeFormat(None)
    , m_startTime(MediaTime::invalidTime())
    , m_endTime(MediaTime::invalidTime())
{
}

MediaTime MediaFragmentURIParser::startTime()
{
    if (!m_url.isValid())
        return MediaTime::invalidTime();
    if (m_timeFormat == None)
        parseTimeFragment();
    return m_startTime;
}

MediaTime MediaFragmentURIParser::endTime()
{
    if (!m_url.isValid())
        return MediaTime::invalidTime();
    if (m_timeFormat == None)
        parseTimeFragment();
    return m_endTime;
}

Vector<RefPtr<StringImpl>> MediaFragmentURIParser::trackIdentifiers()
{
    if (!m_url.isValid())
        return { };
    if (m_timeFormat == None)
        parseTimeFragment();
    return m_trackIdentifiers;
}

void MediaFragmentURIParser::parseFragments()
{
    auto fragmentString = m_url.fragmentIdentifier();
    if (fragmentString.isEmpty())
        return;

    unsigned offset = 0;
    unsigned end = fragmentString.length();
    while (offset < end) {
        // http://www.w3.org/2008/WebVideo/Fragments/WD-media-fragments-spec/#processing-name-value-components
        // 1. Parse the octet string according to the namevalues syntax, yielding a list of 
        //    name-value pairs, where name and value are both octet string. In accordance 
        //    with RFC 3986, the name and value components must be parsed and separated before
        //    percent-encoded octets are decoded.
        size_t parameterStart = offset;
        size_t parameterEnd = fragmentString.find('&', offset);
        if (parameterEnd == notFound)
            parameterEnd = end;

        size_t equalOffset = fragmentString.find('=', offset);
        if (equalOffset == notFound || equalOffset > parameterEnd) {
            offset = parameterEnd + 1;
            continue;
        }

        // 2. For each name-value pair:
        //  a. Decode percent-encoded octets in name and value as defined by RFC 3986. If either
        //     name or value are not valid percent-encoded strings, then remove the name-value pair
        //     from the list.
        RefPtr<StringImpl> name = PAL::decodeURLEscapeSequences(fragmentString.substring(parameterStart, equalOffset - parameterStart));
        RefPtr<StringImpl> value;
        if (equalOffset != parameterEnd)
            value = PAL::decodeURLEscapeSequences(fragmentString.substring(equalOffset + 1, parameterEnd - equalOffset - 1));
        
        //  b. Convert name and value to Unicode strings by interpreting them as UTF-8. If either
        //     name or value are not valid UTF-8 strings, then remove the name-value pair from the list.
        bool validUTF8 = false;
        if (!isEmpty(name) && !isEmpty(value)) {
            name = StringImpl::create((makeUTF8CString(name, ConversionMode::Strict)).span());
            validUTF8 = !isEmpty(name);

            if (validUTF8) {
                value = StringImpl::create((makeUTF8CString(value, ConversionMode::Strict)).span());
                validUTF8 = !isEmpty(value);
            }
        }
        
        if (validUTF8)
            m_fragments.append(std::make_pair(name, value));

        offset = parameterEnd + 1;
    }
}

void MediaFragmentURIParser::parseTimeFragment()
{
    ASSERT(m_timeFormat == None);

    if (m_fragments.isEmpty())
        parseFragments();

    m_timeFormat = Invalid;

    for (auto& fragment : m_fragments) {
        ASSERT(is8Bit(fragment.first));
        ASSERT(is8Bit(fragment.second));

        // http://www.w3.org/2008/WebVideo/Fragments/WD-media-fragments-spec/#naming-track
        // Track selection is denoted by the name track. Multiple track dimensions are allowed,
        // so every occurrence is kept (unlike the "last occurrence wins" rule that applies to
        // the temporal dimension below).
        if (equal(fragment.first, "track"_s)) {
            m_trackIdentifiers.append(fragment.second);
            continue;
        }

        // http://www.w3.org/2008/WebVideo/Fragments/WD-media-fragments-spec/#naming-time
        // Temporal clipping is denoted by the name t, and specified as an interval with a begin
        // time and an end time
        if (!equal(fragment.first, "t"_s))
            continue;

        // http://www.w3.org/2008/WebVideo/Fragments/WD-media-fragments-spec/#npt-time
        // Temporal clipping can be specified either as Normal Play Time (npt) RFC 2326, as SMPTE timecodes,
        // SMPTE, or as real-world clock time (clock) RFC 2326. Begin and end times are always specified
        // in the same format. The format is specified by name, followed by a colon (:), with npt: being
        // the default.
        
        MediaTime start = MediaTime::invalidTime();
        MediaTime end = MediaTime::invalidTime();
        if (parseNPTFragment(span8(fragment.second), start, end)) {
            m_startTime = start;
            m_endTime = end;
            m_timeFormat = NormalPlayTime;

            // Although we have a valid fragment, don't return yet because when a fragment dimensions
            // occurs multiple times, only the last occurrence of that dimension is used:
            // http://www.w3.org/2008/WebVideo/Fragments/WD-media-fragments-spec/#error-uri-general
            // Multiple occurrences of the same dimension: only the last valid occurrence of a dimension
            // (e.g., t=10 in #t=2&t=10) is interpreted, all previous occurrences (valid or invalid) 
            // SHOULD be ignored by the UA. 
        }
    }
    m_fragments.clear();
}

bool MediaFragmentURIParser::parseNPTFragment(std::span<const Latin1Character> timeString, MediaTime& startTime, MediaTime& endTime)
{
    unsigned offset = 0;
    if (timeString.size() >= nptIdentifierLength && timeString[0] == 'n' && timeString[1] == 'p' && timeString[2] == 't' && timeString[3] == ':')
        offset += nptIdentifierLength;

    if (offset == timeString.size())
        return false;
    
    // http://www.w3.org/2008/WebVideo/Fragments/WD-media-fragments-spec/#naming-time
    // If a single number only is given, this corresponds to the begin time except if it is preceded
    // by a comma that would in this case indicate the end time.
    if (timeString[offset] == ',')
        startTime = MediaTime::zeroTime();
    else {
        if (!parseNPTTime(timeString, offset, startTime))
            return false;
    }

    if (offset == timeString.size())
        return true;

    if (timeString[offset] != ',')
        return false;
    if (++offset == timeString.size())
        return false;

    if (!parseNPTTime(timeString, offset, endTime))
        return false;

    if (offset != timeString.size())
        return false;
    
    if (startTime >= endTime)
        return false;

    return true;
}

bool MediaFragmentURIParser::parseNPTTime(std::span<const Latin1Character> timeString, unsigned& offset, MediaTime& time)
{
    enum Mode { minutes, hours };
    Mode mode = minutes;

    if (offset >= timeString.size() || !isASCIIDigit(timeString[offset]))
        return false;

    // http://www.w3.org/2008/WebVideo/Fragments/WD-media-fragments-spec/#npttimedef
    // Normal Play Time can either be specified as seconds, with an optional
    // fractional part to indicate milliseconds, or as colon-separated hours,
    // minutes and seconds (again with an optional fraction). Minutes and
    // seconds must be specified as exactly two digits, hours and fractional
    // seconds can be any number of digits. The hours, minutes and seconds
    // specification for NPT is a convenience only, it does not signal frame
    // accuracy. The specification of the "npt:" identifier is optional since
    // NPT is the default time scheme. This specification builds on the RTSP
    // specification of NPT RFC 2326.
    //
    // ; defined in RFC 2326
    // npt-sec       = 1*DIGIT [ "." *DIGIT ]                     ; definitions taken
    // npt-hhmmss    = npt-hh ":" npt-mm ":" npt-ss [ "." *DIGIT] ; from RFC 2326
    // npt-mmss      = npt-mm ":" npt-ss [ "." *DIGIT] 
    // npt-hh        =   1*DIGIT     ; any positive number
    // npt-mm        =   2DIGIT      ; 0-59
    // npt-ss        =   2DIGIT      ; 0-59

    RefPtr<StringImpl> digits1 = collectDigits(timeString, offset);
    auto parsedValue1 = parseInteger<int>(digits1);
    if (!parsedValue1)
        return false;
    int value1 = *parsedValue1;
    if (offset >= timeString.size() || timeString[offset] == ',') {
        time = MediaTime::createWithDouble(value1);
        return true;
    }

    MediaTime fraction;
    if (timeString[offset] == '.') {
        auto digits = collectFraction(timeString, offset);
        bool isValid;
        fraction = MediaTime::createWithDouble(digits.toDouble(isValid));
        time = MediaTime::createWithDouble(value1) + fraction;
        return true;
    }

    // Collect the next sequence of 0-9 after ':'
    if (offset >= timeString.size() || timeString[offset++] != ':')
        return false;
    if (offset >= timeString.size() || !isASCIIDigit(timeString[(offset)]))
        return false;
    RefPtr<StringImpl> digits2 = collectDigits(timeString, offset);
    if (length(digits2) != 2)
        return false;
    int value2 = parseInteger<int>(digits2).value();

    // Detect whether this timestamp includes hours.
    if (offset < timeString.size() && timeString[offset] == ':')
        mode = hours;
    if (mode == minutes) {
        if (length(digits1) != 2)
            return false;
        if (value1 > 59 || value2 > 59)
            return false;
    }

    int value3;
    if (mode == hours || (offset < timeString.size() && timeString[offset] == ':')) {
        if (offset >= timeString.size() || timeString[offset++] != ':')
            return false;
        if (offset >= timeString.size() || !isASCIIDigit(timeString[offset]))
            return false;
        RefPtr<StringImpl> digits3 = collectDigits(timeString, offset);
        if (length(digits3) != 2)
            return false;
        value3 = parseInteger<int>(digits3).value();
        if (value2 > 59 || value3 > 59)
            return false;
    } else {
        value3 = value2;
        value2 = value1;
        value1 = 0;
    }

    if (offset < timeString.size() && timeString[offset] == '.') {
        bool isValid;
        fraction = MediaTime::createWithDouble(collectFraction(timeString, offset).toDouble(isValid));
    }
    
    time = MediaTime::createWithDouble(value1 * 3600.0 + value2 * 60.0 + value3) + fraction;
    return true;
}

}
#endif
