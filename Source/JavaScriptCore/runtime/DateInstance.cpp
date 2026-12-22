/*
 *  Copyright (C) 1999-2000 Harri Porten (porten@kde.org)
 *  Copyright (C) 2004-2023 Apple Inc. All rights reserved.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
 *  USA
 *
 */

#include "config.h"
#include "DateInstance.h"

#include "JSCInlines.h"
#include "JSDateMath.h"
#include <wtf/text/IntegerToStringConversion.h>
#include <wtf/text/MakeString.h>

namespace JSC {

const ClassInfo DateInstance::s_info = { "Date"_s, &Base::s_info, nullptr, nullptr, CREATE_METHOD_TABLE(DateInstance) };

DateInstance::DateInstance(VM& vm, Structure* structure)
    : Base(vm, structure)
{
}

void DateInstance::finishCreation(VM& vm, double time)
{
    Base::finishCreation(vm);
    ASSERT(inherits(info()));
    m_internalNumber = timeClip(time);
}

// An instance that has never decomposed anything still holds the time value it was built with, so
// some other Date may well have decomposed the same value already. Once it has been walked forward
// its values are its own and the shared memo can only miss.
static DateCache::UseSharedCache useSharedCacheFor(PlainGregorianDateTime cached)
{
    return cached.hasNeverBeenComputed() ? DateCache::UseSharedCache::Yes : DateCache::UseSharedCache::No;
}

PlainGregorianDateTime DateInstance::calculateGregorianDateTime(DateCache& cache) const
{
    double milli = internalNumber();
    if (std::isnan(milli))
        return { };

    m_cachedGregorianDateTime = cache.msToGregorianDateTime(milli, TimeType::LocalTime, useSharedCacheFor(m_cachedGregorianDateTime));
    cache.noteCachedLocalGregorianDateTime();
    return m_cachedGregorianDateTime;
}

PlainGregorianDateTime DateInstance::calculateGregorianDateTimeUTC(DateCache& cache) const
{
    double milli = internalNumber();
    if (std::isnan(milli))
        return { };

    m_cachedGregorianDateTimeUTC = cache.msToGregorianDateTime(milli, TimeType::UTCTime, useSharedCacheFor(m_cachedGregorianDateTimeUTC));
    return m_cachedGregorianDateTimeUTC;
}

String DateInstance::toISOString(DateCache& cache) const
{
    if (!std::isfinite(m_internalNumber))
        return { };

    auto gregorianDateTime = gregorianDateTimeUTC(cache);
    if (!gregorianDateTime)
        return "Invalid Date"_s;

    // https://tc39.es/ecma262/#sec-date-time-string-format

    // If the year is outside the bounds of 0 and 9999 inclusive we want to use the extended year format (ES 15.9.1.15.1).
    int ms = static_cast<int>(fmod(m_internalNumber, msPerSecond));
    if (ms < 0)
        ms += msPerSecond;

    int year = gregorianDateTime.year();
    int month = gregorianDateTime.month() + 1;
    int day = gregorianDateTime.monthDay();
    int hour = gregorianDateTime.hour();
    int minute = gregorianDateTime.minute();
    int second = gregorianDateTime.second();

    if (year < 0 || year > 9999) [[unlikely]]
        return makeString(year < 0 ? '-' : '+', pad('0', 6, std::abs(year)), '-', pad('0', 2, month), '-', pad('0', 2, day), 'T', pad('0', 2, hour), ':', pad('0', 2, minute), ':', pad('0', 2, second), '.', pad('0', 3, ms), 'Z');

    // Directly build a string in the form of "YYYY-MM-DDTHH:mm:ss.sssZ".
    constexpr size_t length = 24;
    std::span<Latin1Character> buffer;
    auto impl = StringImpl::createUninitialized(length, buffer);
    auto result = buffer.first<length>();
    WTF::writeFourDecimalDigits(result.subspan<0, 4>(), year);
    result[4] = '-';
    WTF::writeDecimalDigitPair(result.subspan<5, 2>(), month);
    result[7] = '-';
    WTF::writeDecimalDigitPair(result.subspan<8, 2>(), day);
    result[10] = 'T';
    WTF::writeDecimalDigitPair(result.subspan<11, 2>(), hour);
    result[13] = ':';
    WTF::writeDecimalDigitPair(result.subspan<14, 2>(), minute);
    result[16] = ':';
    WTF::writeDecimalDigitPair(result.subspan<17, 2>(), second);
    result[19] = '.';
    result[20] = '0' + ms / 100;
    WTF::writeDecimalDigitPair(result.subspan<21, 2>(), ms % 100);
    result[23] = 'Z';
    return String { WTF::move(impl) };
}

} // namespace JSC
