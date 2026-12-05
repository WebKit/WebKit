/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include <wtf/MathExtras.h>

namespace WebCore {

// Transfer functions for colors that can be gamma encoded.

enum class TransferFunctionMode : uint8_t {
    Clamped,
    Unclamped
};

// With `sign` as the sign of the component `c`, and `threshold` applying to the magnitude of `c`, a gamma encoded component goes to linear as:
//
//     c / slope                                        up to `threshold`
//     sign * ((|c| + offset) / scale) ^ exponent       past it
//
// and a linear component goes to gamma encoded as:
//
//     c * slope                                        up to `linearThreshold`
//     sign * (scale * |c| ^ (1 / exponent) - offset)   past it
template<typename T>
struct ParametricTransferFunction {
    T threshold;
    T linearThreshold;
    T slope;
    T scale;
    T offset;
    T exponent;
};

template<typename T, TransferFunctionMode mode, ParametricTransferFunction<T> parameters>
struct PiecewiseTransferFunction {
    static constexpr ParametricTransferFunction<T> parametric = parameters;

    static T toGammaEncoded(T);
    static T toLinear(T);
};

// https://drafts.csswg.org/css-color-4/#predefined-a98-rgb
template<typename T, TransferFunctionMode mode>
struct A98RGBTransferFunction : PiecewiseTransferFunction<T, mode, ParametricTransferFunction<T> {
    .threshold = 0,
    .linearThreshold = 0,
    .slope = 1,
    .scale = 1,
    .offset = 0,
    .exponent = 563.0 / 256.0,
}> { };

// https://drafts.csswg.org/css-color-4/#predefined-prophoto-rgb
template<typename T, TransferFunctionMode mode>
struct ProPhotoRGBTransferFunction : PiecewiseTransferFunction<T, mode, ParametricTransferFunction<T> {
    .threshold = 16.0 / 512.0,
    .linearThreshold = 1.0 / 512.0,
    .slope = 16,
    .scale = 1,
    .offset = 0,
    .exponent = 1.8,
}> { };

// https://drafts.csswg.org/css-color-4/#predefined-rec2020
template<typename T, TransferFunctionMode mode>
struct Rec2020TransferFunction : PiecewiseTransferFunction<T, mode, ParametricTransferFunction<T> {
    .threshold = 0,
    .linearThreshold = 0,
    .slope = 1,
    .scale = 1,
    .offset = 0,
    .exponent = 2.4,
}> { };

// https://drafts.csswg.org/css-color-4/#predefined-sRGB
template<typename T, TransferFunctionMode mode>
struct SRGBTransferFunction : PiecewiseTransferFunction<T, mode, ParametricTransferFunction<T> {
    .threshold = 0.04045,
    .linearThreshold = 0.0031308,
    .slope = 12.92,
    .scale = 1.055,
    .offset = 0.055,
    .exponent = 2.4,
}> { };

// https://drafts.csswg.org/css-color-hdr-1/#valdef-color-rec2100-pq
template<typename T, TransferFunctionMode mode>
struct Rec2100PQTransferFunction {
    static T toGammaEncoded(T);
    static T toLinear(T);
};

// https://drafts.csswg.org/css-color-hdr-1/#valdef-color-rec2100-hlg
template<typename T, TransferFunctionMode mode>
struct Rec2100HLGTransferFunction {
    static T toGammaEncoded(T);
    static T toLinear(T);
};

template<typename T, TransferFunctionMode mode, ParametricTransferFunction<T> parameters>
T PiecewiseTransferFunction<T, mode, parameters>::toGammaEncoded(T c)
{
    auto magnitude = std::abs(c);
    T result = magnitude <= parameters.linearThreshold ? c * parameters.slope : std::copysign(parameters.scale * std::pow(magnitude, 1 / parameters.exponent) - parameters.offset, c);
    if constexpr (mode == TransferFunctionMode::Clamped)
        return clampTo<T>(result, 0, 1);
    return result;
}

template<typename T, TransferFunctionMode mode, ParametricTransferFunction<T> parameters>
T PiecewiseTransferFunction<T, mode, parameters>::toLinear(T c)
{
    auto magnitude = std::abs(c);
    T result = magnitude <= parameters.threshold ? c / parameters.slope : std::copysign(std::pow((magnitude + parameters.offset) / parameters.scale, parameters.exponent), c);
    if constexpr (mode == TransferFunctionMode::Clamped)
        return clampTo<T>(result, 0, 1);
    return result;
}

struct Rec2100PQConstants {
    static constexpr double n = 2610.0 / 16384.0;
    static constexpr double m = 2523.0 / 32.0;
    static constexpr double c1 = 3424.0 / 4096.0;
    static constexpr double c2 = 2413.0 / 128.0;
    static constexpr double c3 = 2392.0 / 128.0;

    // Ratio of HDR reference white (203 cd/m²) to PQ peak (10,000 cd/m²).
    static constexpr double referenceWhiteToPeak = 203.0 / 10000.0;
};

template<typename T, TransferFunctionMode mode>
T Rec2100PQTransferFunction<T, mode>::toGammaEncoded(T c)
{
    using C = Rec2100PQConstants;

    auto xn = std::pow(std::abs(c) * C::referenceWhiteToPeak, C::n);
    T result = std::copysign(std::pow((C::c1 + C::c2 * xn) / (1 + C::c3 * xn), C::m), c);
    if constexpr (mode == TransferFunctionMode::Clamped)
        return clampTo<T>(result, 0, 1);
    return result;
}

template<typename T, TransferFunctionMode mode>
T Rec2100PQTransferFunction<T, mode>::toLinear(T c)
{
    using C = Rec2100PQConstants;

    auto xm = std::pow(std::abs(c), 1 / C::m);
    auto x = std::pow(std::max(xm - C::c1, 0.0) / (C::c2 - C::c3 * xm), 1 / C::n);
    T result = std::copysign(x / C::referenceWhiteToPeak, c);
    if constexpr (mode == TransferFunctionMode::Clamped)
        return clampTo<T>(result, 0, 1);
    return result;
}

struct Rec2100HLGConstants {
    static constexpr double a = 0.17883277;
    static constexpr double b = 1 - 4 * a;
    static constexpr double c = 0.55991073;

    // Scales scene light so that 18% grey encodes to 0.38 and media white to 0.75.
    static constexpr double scale = 3.7743;
};

template<typename T, TransferFunctionMode mode>
T Rec2100HLGTransferFunction<T, mode>::toGammaEncoded(T c)
{
    using C = Rec2100HLGConstants;

    double e = std::abs(c) / C::scale;
    double encoded = e <= 1.0 / 12.0 ? std::sqrt(3 * e) : C::a * std::log(12 * e - C::b) + C::c;
    T result = std::copysign(encoded, c);
    if constexpr (mode == TransferFunctionMode::Clamped)
        return clampTo<T>(result, 0, 1);
    return result;
}

template<typename T, TransferFunctionMode mode>
T Rec2100HLGTransferFunction<T, mode>::toLinear(T c)
{
    using C = Rec2100HLGConstants;

    double e = std::abs(c);
    double linear = e <= 0.5 ? e * e / 3 : (std::exp((e - C::c) / C::a) + C::b) / 12;
    T result = std::copysign(linear * C::scale, c);
    if constexpr (mode == TransferFunctionMode::Clamped)
        return clampTo<T>(result, 0, 1);
    return result;
}

} // namespace WebCore
