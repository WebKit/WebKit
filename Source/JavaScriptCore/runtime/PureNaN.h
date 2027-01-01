/*
 * Copyright (C) 2014 Apple Inc. All rights reserved.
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

#include <bit>
#include <limits>
#include <wtf/Assertions.h>
#include <wtf/StdLibExtras.h>

namespace JSC {

// NaN (not-a-number) double values are central to how JavaScriptCore encodes JavaScript
// values (JSValues). A NaN is "pure" if boxing it produces a bit pattern recognized as a
// double, and "impure" if boxing it would collide with a non-double tag (cell, immediate,
// or Int32). The JavaScript language does not distinguish between NaN payloads, so
// purifying NaNs at boundaries with purifyNaN() keeps the tagging scheme sound.
//
// Some kind of pure NaN: engineered explicitly so !isImpureNaN(PNaN) and !isImpureNaN(-PNaN)
// hold on every target.
static constexpr uint64_t PNaNAsBits { 0x7ff8000000000000ULL };
static constexpr double PNaN { std::bit_cast<double>(PNaNAsBits) };
static constexpr uint64_t ImpureNaNAsBits { 0xffff000000000000ULL };
static constexpr double ImpureNaN { std::bit_cast<double>(ImpureNaNAsBits) };
static constexpr uint64_t JSValueNumberMask { 0xfffe000000000000ULL };
static constexpr uint64_t JSValueInt32Tag { 1ULL << (std::numeric_limits<uint64_t>::digits - 1) };
static constexpr uint64_t JSValueDoubleMask { JSValueNumberMask & ~JSValueInt32Tag };

inline constexpr bool isImpureNaN(double value)
{
    // Doubles are boxed by bitwise inversion, so raw doubles with bits 62..49 all set
    // (top 16 bits 0x7ffe, 0x7fff, 0xfffe, 0xffff) would invert to non-double tags.
    uint64_t bits = std::bit_cast<uint64_t>(value);
    return (bits & JSValueDoubleMask) == JSValueDoubleMask;
}

static_assert(isImpureNaN(ImpureNaN));
static_assert(isImpureNaN(std::bit_cast<double>(0x7ffe000000000000ULL)));
static_assert(isImpureNaN(std::bit_cast<double>(0x7fff000000000000ULL)));
static_assert(isImpureNaN(std::bit_cast<double>(0xfffe000000000000ULL)));
static_assert(isImpureNaN(std::bit_cast<double>(0xffff000000000000ULL)));
static_assert(!isImpureNaN(std::bit_cast<double>(0x7ffdffffffffffffULL)));
static_assert(!isImpureNaN(std::bit_cast<double>(0xfffdffffffffffffULL)));

static_assert(!isImpureNaN(std::numeric_limits<double>::quiet_NaN()));
static_assert(!isImpureNaN(-std::numeric_limits<double>::quiet_NaN()));
static_assert(!isImpureNaN(PNaN));
static_assert(!isImpureNaN(-PNaN));
static_assert(!isImpureNaN(0.0));
static_assert(!isImpureNaN(-0.0));
static_assert(!isImpureNaN(std::numeric_limits<double>::infinity()));
static_assert(!isImpureNaN(-std::numeric_limits<double>::infinity()));

// If the given value is NaN then return a NaN that is known to be pure.
inline constexpr double purifyNaN(double value)
{
    if (value != value)
        return PNaN;
    return value;
}

} // namespace JSC
