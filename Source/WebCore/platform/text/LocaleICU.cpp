/*
 * Copyright (C) 2011-2013 Google Inc. All rights reserved.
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
#include "LocaleICU.h"

#include "LocaleToScriptMapping.h"
#include "LocalizedStrings.h"
#include <limits>
#include <unicode/udatpg.h>
#include <unicode/uloc.h>
#include <unicode/uscript.h>
#include <wtf/DateMath.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringBuffer.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/icu/UnicodeExtras.h>
#include <wtf/unicode/icu/ICUHelpers.h>

#if USE(HARFBUZZ)
#include <hb-icu.h>
#include <hb.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(LocaleICU);

using namespace icu;

std::unique_ptr<Locale> Locale::create(const AtomString& locale)
{
    return makeUnique<LocaleICU>(makeUTF8CString(locale.string()));
}

LocaleICU::LocaleICU(UTF8CString&& locale)
    : m_locale(WTF::move(locale))
{
}

LocaleICU::~LocaleICU()
{
#if !UCONFIG_NO_FORMATTING
    unum_close(m_numberFormat);
#endif
    udat_close(m_shortDateFormat);
    udat_close(m_mediumTimeFormat);
    udat_close(m_shortTimeFormat);
}

Locale::WritingDirection LocaleICU::defaultWritingDirection() const
{
#if USE(HARFBUZZ)
    UScriptCode icuScript = localeToScriptCode(String::fromUTF8(m_locale.span()));
    hb_script_t script = hb_icu_script_to_script(icuScript);

    switch (hb_script_get_horizontal_direction(script)) {
    case HB_DIRECTION_LTR:
        return WritingDirection::LeftToRight;
    case HB_DIRECTION_RTL:
        return WritingDirection::RightToLeft;
    default:
        return WritingDirection::Default;
    }
#else
    return WritingDirection::Default;
#endif
}

#if !UCONFIG_NO_FORMATTING
RefPtr<StringImpl> LocaleICU::decimalSymbol(UNumberFormatSymbol symbol)
{
    UErrorCode status = U_ZERO_ERROR;
    int32_t bufferLength = unum_getSymbol(m_numberFormat, symbol, 0, 0, &status);
    ASSERT(U_SUCCESS(status) || needsToGrowToProduceBuffer(status));
    if (U_FAILURE(status) && !needsToGrowToProduceBuffer(status))
        return nullptr;
    StringBuffer<char16_t> buffer(bufferLength);
    status = U_ZERO_ERROR;
    unum_getSymbol(m_numberFormat, symbol, buffer.characters(), bufferLength, &status);
    if (U_FAILURE(status))
        return nullptr;
    return StringImpl::adopt(WTF::move(buffer));
}

RefPtr<StringImpl> LocaleICU::decimalTextAttribute(UNumberFormatTextAttribute tag)
{
    UErrorCode status = U_ZERO_ERROR;
    int32_t bufferLength = unum_getTextAttribute(m_numberFormat, tag, 0, 0, &status);
    ASSERT(U_SUCCESS(status) || needsToGrowToProduceBuffer(status));
    if (U_FAILURE(status) && !needsToGrowToProduceBuffer(status))
        return nullptr;
    StringBuffer<char16_t> buffer(bufferLength);
    status = U_ZERO_ERROR;
    unum_getTextAttribute(m_numberFormat, tag, buffer.characters(), bufferLength, &status);
    ASSERT(U_SUCCESS(status));
    if (U_FAILURE(status))
        return nullptr;
    return StringImpl::adopt(WTF::move(buffer));
}
#endif

void LocaleICU::initializeLocaleData()
{
#if !UCONFIG_NO_FORMATTING
    if (m_didCreateDecimalFormat)
        return;
    m_didCreateDecimalFormat = true;
    UErrorCode status = U_ZERO_ERROR;
    m_numberFormat = unumOpen(UNUM_DECIMAL, 0, 0, m_locale, 0, &status);
    if (!U_SUCCESS(status))
        return;

    Vector<RefPtr<StringImpl>, DecimalSymbolsSize> symbols;
    symbols.append(decimalSymbol(UNUM_ZERO_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_ONE_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_TWO_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_THREE_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_FOUR_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_FIVE_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_SIX_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_SEVEN_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_EIGHT_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_NINE_DIGIT_SYMBOL));
    symbols.append(decimalSymbol(UNUM_DECIMAL_SEPARATOR_SYMBOL));
    symbols.append(decimalSymbol(UNUM_GROUPING_SEPARATOR_SYMBOL));
    ASSERT(symbols.size() == DecimalSymbolsSize);
    setLocaleData(symbols, decimalTextAttribute(UNUM_POSITIVE_PREFIX), decimalTextAttribute(UNUM_POSITIVE_SUFFIX), decimalTextAttribute(UNUM_NEGATIVE_PREFIX), decimalTextAttribute(UNUM_NEGATIVE_SUFFIX));
#endif
}

bool LocaleICU::initializeShortDateFormat()
{
    if (m_didCreateShortDateFormat)
        return m_shortDateFormat;
    m_shortDateFormat = openDateFormat(UDAT_NONE, UDAT_SHORT);
    m_didCreateShortDateFormat = true;
    return m_shortDateFormat;
}

UDateFormat* LocaleICU::openDateFormat(UDateFormatStyle timeStyle, UDateFormatStyle dateStyle) const
{
    constexpr std::array<char16_t, 3> gmtTimezone { 'G', 'M', 'T' };
    UErrorCode status = U_ZERO_ERROR;
    return udatOpen(timeStyle, dateStyle, m_locale, gmtTimezone.data(), gmtTimezone.size(), 0, -1, &status);
}

static RefPtr<StringImpl> getDateFormatPattern(const UDateFormat* dateFormat)
{
    if (!dateFormat)
        return StringImpl::emptySingleton();

    UErrorCode status = U_ZERO_ERROR;
    int32_t length = udat_toPattern(dateFormat, true, 0, 0, &status);
    if (!needsToGrowToProduceBuffer(status) || !length)
        return StringImpl::emptySingleton();
    StringBuffer<char16_t> buffer(length);
    status = U_ZERO_ERROR;
    udat_toPattern(dateFormat, true, buffer.characters(), length, &status);
    if (U_FAILURE(status))
        return StringImpl::emptySingleton();
    return StringImpl::adopt(WTF::move(buffer));
}

std::unique_ptr<Vector<RefPtr<StringImpl>>> LocaleICU::createLabelVector(const UDateFormat* dateFormat, UDateFormatSymbolType type, int32_t startIndex, int32_t size)
{
    if (!dateFormat)
        return makeUnique<Vector<RefPtr<StringImpl>>>();
    if (udat_countSymbols(dateFormat, type) != startIndex + size)
        return makeUnique<Vector<RefPtr<StringImpl>>>();

    auto labels = makeUnique<Vector<RefPtr<StringImpl>>>();
    labels->reserveInitialCapacity(size);
    for (int32_t i = 0; i < size; ++i) {
        UErrorCode status = U_ZERO_ERROR;
        int32_t length = udat_getSymbols(dateFormat, type, startIndex + i, 0, 0, &status);
        if (!needsToGrowToProduceBuffer(status))
            return makeUnique<Vector<RefPtr<StringImpl>>>();
        StringBuffer<char16_t> buffer(length);
        status = U_ZERO_ERROR;
        udat_getSymbols(dateFormat, type, startIndex + i, buffer.characters(), length, &status);
        if (U_FAILURE(status))
            return makeUnique<Vector<RefPtr<StringImpl>>>();
        labels->append(StringImpl::adopt(WTF::move(buffer)));
    }
    return labels;
}

static std::unique_ptr<Vector<RefPtr<StringImpl>>> createFallbackMonthLabels()
{
    return makeUnique<Vector<RefPtr<StringImpl>>>(WTF::map(WTF::monthFullName, [](ASCIILiteral name) -> RefPtr<StringImpl> {
        return StringImpl::create(name);
    }));
}

const Vector<RefPtr<StringImpl>>& LocaleICU::monthLabels()
{
    if (m_monthLabels)
        return *m_monthLabels;
    if (initializeShortDateFormat()) {
        lazyInitialize(m_monthLabels, createLabelVector(m_shortDateFormat, UDAT_MONTHS, UCAL_JANUARY, 12));
        if (m_monthLabels)
            return *m_monthLabels;
    }
    lazyInitialize(m_monthLabels, createFallbackMonthLabels());
    return *m_monthLabels;
}

static std::unique_ptr<Vector<RefPtr<StringImpl>>> createFallbackAMPMLabels()
{
    return makeUnique<Vector<RefPtr<StringImpl>>>(Vector<RefPtr<StringImpl>>::from("AM"_si, "PM"_si));
}

void LocaleICU::initializeDateTimeFormat()
{
    if (m_didCreateTimeFormat)
        return;

    // We assume ICU medium time pattern and short time pattern are compatible
    // with LDML, because ICU specific pattern character "V" doesn't appear
    // in both medium and short time pattern.
    m_mediumTimeFormat = openDateFormat(UDAT_MEDIUM, UDAT_NONE);
    m_timeFormatWithSeconds = getDateFormatPattern(m_mediumTimeFormat);

    m_shortTimeFormat = openDateFormat(UDAT_SHORT, UDAT_NONE);
    m_timeFormatWithoutSeconds = getDateFormatPattern(m_shortTimeFormat);

    UDateFormat* dateTimeFormatWithSeconds = openDateFormat(UDAT_MEDIUM, UDAT_SHORT);
    m_dateTimeFormatWithSeconds = getDateFormatPattern(dateTimeFormatWithSeconds);
    udat_close(dateTimeFormatWithSeconds);

    UDateFormat* dateTimeFormatWithoutSeconds = openDateFormat(UDAT_SHORT, UDAT_SHORT);
    m_dateTimeFormatWithoutSeconds = getDateFormatPattern(dateTimeFormatWithoutSeconds);
    udat_close(dateTimeFormatWithoutSeconds);

    auto timeAMPMLabels = createLabelVector(m_mediumTimeFormat, UDAT_AM_PMS, UCAL_AM, 2);
    if (!timeAMPMLabels)
        timeAMPMLabels = createFallbackAMPMLabels();
    m_timeAMPMLabels = *timeAMPMLabels;

    m_didCreateTimeFormat = true;
}

RefPtr<StringImpl> LocaleICU::dateFormat()
{
    if (m_dateFormat)
        return m_dateFormat;
    if (!initializeShortDateFormat())
        return "yyyy-MM-dd"_si;
    m_dateFormat = getDateFormatPattern(m_shortDateFormat);
    return m_dateFormat;
}

static RefPtr<StringImpl> getFormatForSkeleton(const UTF8CString& locale, std::span<const char16_t> skeleton)
{
    RefPtr<StringImpl> format = "yyyy-MM"_si;
    UErrorCode status = U_ZERO_ERROR;
    UDateTimePatternGenerator* patternGenerator = udatpgOpen(locale, &status);
    if (!patternGenerator)
        return format;
    status = U_ZERO_ERROR;
    int32_t length = udatpg_getBestPattern(patternGenerator, skeleton.data(), skeleton.size(), 0, 0, &status);
    if (needsToGrowToProduceBuffer(status) && length) {
        StringBuffer<char16_t> buffer(length);
        status = U_ZERO_ERROR;
        udatpg_getBestPattern(patternGenerator, skeleton.data(), skeleton.size(), buffer.characters(), length, &status);
        if (U_SUCCESS(status))
            format = StringImpl::adopt(WTF::move(buffer));
    }
    udatpg_close(patternGenerator);
    return format;
}

RefPtr<StringImpl> LocaleICU::monthFormat()
{
    if (!m_monthFormat) {
        // Gets a format for "MMMM" because Windows API always provides formats for
        // "MMMM" in some locales.
        static constexpr std::array<char16_t, 8> skeleton { 'y', 'y', 'y', 'y', 'M', 'M', 'M', 'M' };
        m_monthFormat = getFormatForSkeleton(m_locale, skeleton);
    }
    return m_monthFormat;
}

RefPtr<StringImpl> LocaleICU::shortMonthFormat()
{
    if (!m_shortMonthFormat) {
        static constexpr std::array<char16_t, 7> skeleton { 'y', 'y', 'y', 'y', 'M', 'M', 'M' };
        m_shortMonthFormat = getFormatForSkeleton(m_locale, skeleton);
    }
    return m_shortMonthFormat;
}

RefPtr<StringImpl> LocaleICU::timeFormat()
{
    initializeDateTimeFormat();
    return m_timeFormatWithSeconds;
}

RefPtr<StringImpl> LocaleICU::shortTimeFormat()
{
    initializeDateTimeFormat();
    return m_timeFormatWithoutSeconds;
}

RefPtr<StringImpl> LocaleICU::dateTimeFormatWithSeconds()
{
    initializeDateTimeFormat();
    return m_dateTimeFormatWithSeconds;
}

RefPtr<StringImpl> LocaleICU::dateTimeFormatWithoutSeconds()
{
    initializeDateTimeFormat();
    return m_dateTimeFormatWithoutSeconds;
}

const Vector<RefPtr<StringImpl>>& LocaleICU::shortMonthLabels()
{
    if (!m_shortMonthLabels.isEmpty())
        return m_shortMonthLabels;
    if (initializeShortDateFormat()) {
        if (auto labels = createLabelVector(m_shortDateFormat, UDAT_SHORT_MONTHS, UCAL_JANUARY, 12)) {
            m_shortMonthLabels = *labels;
            return m_shortMonthLabels;
        }
    }
    m_shortMonthLabels.reserveCapacity(std::size(WTF::monthName));
    for (unsigned i = 0; i < std::size(WTF::monthName); ++i)
        m_shortMonthLabels.append(WTF::monthName[i]);
    return m_shortMonthLabels;
}

const Vector<RefPtr<StringImpl>>& LocaleICU::standAloneMonthLabels()
{
    if (!m_standAloneMonthLabels.isEmpty())
        return m_standAloneMonthLabels;
    if (initializeShortDateFormat()) {
        if (auto labels = createLabelVector(m_shortDateFormat, UDAT_STANDALONE_MONTHS, UCAL_JANUARY, 12)) {
            m_standAloneMonthLabels = *labels;
            return m_standAloneMonthLabels;
        }
    }
    m_standAloneMonthLabels = monthLabels();
    return m_standAloneMonthLabels;
}

const Vector<RefPtr<StringImpl>>& LocaleICU::shortStandAloneMonthLabels()
{
    if (!m_shortStandAloneMonthLabels.isEmpty())
        return m_shortStandAloneMonthLabels;
    if (initializeShortDateFormat()) {
        if (auto labels = createLabelVector(m_shortDateFormat, UDAT_STANDALONE_SHORT_MONTHS, UCAL_JANUARY, 12)) {
            m_shortStandAloneMonthLabels = *labels;
            return m_shortStandAloneMonthLabels;
        }
    }
    m_shortStandAloneMonthLabels = shortMonthLabels();
    return m_shortStandAloneMonthLabels;
}

const Vector<RefPtr<StringImpl>>& LocaleICU::timeAMPMLabels()
{
    initializeDateTimeFormat();
    return m_timeAMPMLabels;
}

} // namespace WebCore

