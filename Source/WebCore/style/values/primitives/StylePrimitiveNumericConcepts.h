/*
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/CSSPrimitiveNumericConcepts.h>

namespace WebCore::Style {

// Forward declaration of PrimitiveNumeric to needed to create a hard constraint for the Numeric concept below.
template<CSS::Numeric> struct PrimitiveNumeric;

// Concept for use in generic contexts to filter on all numeric Style types.
template<typename T> concept Numeric = std::derived_from<T, PrimitiveNumeric<typename T::CSS>>;

// For use with Brigand, which cannot take a concept.
template<typename T> struct IsNumeric : std::bool_constant<Numeric<T>> { };

// Concept for use in generic contexts to filter on non-composite numeric Style types.
template<typename T> concept NonCompositeNumeric = Numeric<T> && CSS::NonCompositeNumeric<typename T::CSS>;

// Concept for use in generic contexts to filter on dimension-percentage numeric Style types.
template<typename T> concept DimensionPercentageNumeric = Numeric<T> && VariantLike<T> && CSS::DimensionPercentageNumeric<typename T::CSS>;

// Concepts for use in generic contexts to filter on numeric Style types by the values their range allows.
template<typename T> concept AllowsZero = Numeric<T> && (T::range.min <= 0) && (T::range.max >= 0);
template<typename T> concept AllowsPositive = Numeric<T> && (T::range.max > 0);
template<typename T> concept AllowsPositiveOrZero = Numeric<T> && (T::range.max >= 0);
template<typename T> concept AllowsNegative = Numeric<T> && (T::range.min < 0);
template<typename T> concept AllowsNegativeOrZero = Numeric<T> && (T::range.min <= 0);

// Concept for use in generic contexts to check that two non-composite numeric Style types have the same category.
template<typename T, typename U> concept HasSameCategory = NonCompositeNumeric<T> && NonCompositeNumeric<U> && (T::category == U::category);

// Forward declaration of UnevaluatedCalculation to needed to create a hard constraint for the Calc concept below.
template<CSS::Numeric> struct UnevaluatedCalculation;

// Concept for use in generic contexts to filter on UnevaluatedCalc Style types.
template<typename T> concept Calc = std::same_as<T, UnevaluatedCalculation<typename T::CSS>>;

} // namespace WebCore::Style
