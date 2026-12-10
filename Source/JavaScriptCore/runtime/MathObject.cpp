/*
 *  Copyright (C) 1999-2000 Harri Porten (porten@kde.org)
 *  Copyright (C) 2007-2025 Apple Inc. All rights reserved.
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
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 */

#include "config.h"
#include "MathObject.h"

#include "BuiltinNames.h"
#include "IteratorOperations.h"
#include "JSCInlines.h"
#include "MathCommon.h"
#include <numbers>
#include <wtf/Assertions.h>
#include <wtf/MathExtras.h>
#include <wtf/PreciseSum.h>

namespace JSC {

STATIC_ASSERT_IS_TRIVIALLY_DESTRUCTIBLE(MathObject);

static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncACos);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncACosh);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncASin);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncASinh);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncATan);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncATanh);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncATan2);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncCbrt);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncCeil);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncClz32);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncCos);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncCosh);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncExp);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncExpm1);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncFround);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncHypot);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncLog);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncLog1p);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncLog10);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncLog2);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncMax);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncPow);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncRandom);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncRound);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncSign);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncSin);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncSinh);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncSqrt);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncTan);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncTanh);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncTrunc);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncIMul);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncF16Round);
static JSC_DECLARE_HOST_FUNCTION(mathProtoFuncSumPrecise);

} // namespace JSC

/* Source for MathObject.lut.h
@begin mathTable
  abs          mathProtoFuncAbs          DontEnum|Function 1 AbsIntrinsic
  acos         mathProtoFuncACos         DontEnum|Function 1 ACosIntrinsic
  asin         mathProtoFuncASin         DontEnum|Function 1 ASinIntrinsic
  atan         mathProtoFuncATan         DontEnum|Function 1 ATanIntrinsic
  acosh        mathProtoFuncACosh        DontEnum|Function 1 ACoshIntrinsic
  asinh        mathProtoFuncASinh        DontEnum|Function 1 ASinhIntrinsic
  atanh        mathProtoFuncATanh        DontEnum|Function 1 ATanhIntrinsic
  atan2        mathProtoFuncATan2        DontEnum|Function 2 
  cbrt         mathProtoFuncCbrt         DontEnum|Function 1 CbrtIntrinsic
  ceil         mathProtoFuncCeil         DontEnum|Function 1 CeilIntrinsic
  clz32        mathProtoFuncClz32        DontEnum|Function 1 Clz32Intrinsic
  cos          mathProtoFuncCos          DontEnum|Function 1 CosIntrinsic
  cosh         mathProtoFuncCosh         DontEnum|Function 1 CoshIntrinsic
  exp          mathProtoFuncExp          DontEnum|Function 1 ExpIntrinsic
  expm1        mathProtoFuncExpm1        DontEnum|Function 1 Expm1Intrinsic
  floor        mathProtoFuncFloor        DontEnum|Function 1 FloorIntrinsic
  fround       mathProtoFuncFround       DontEnum|Function 1 FRoundIntrinsic
  hypot        mathProtoFuncHypot        DontEnum|Function 2 
  log          mathProtoFuncLog          DontEnum|Function 1 LogIntrinsic
  log10        mathProtoFuncLog10        DontEnum|Function 1 Log10Intrinsic
  log1p        mathProtoFuncLog1p        DontEnum|Function 1 Log1pIntrinsic
  log2         mathProtoFuncLog2         DontEnum|Function 1 Log2Intrinsic
  max          mathProtoFuncMax          DontEnum|Function 2 MaxIntrinsic
  min          mathProtoFuncMin          DontEnum|Function 2 MinIntrinsic
  pow          mathProtoFuncPow          DontEnum|Function 2 PowIntrinsic
  random       mathProtoFuncRandom       DontEnum|Function 0 RandomIntrinsic
  round        mathProtoFuncRound        DontEnum|Function 1 RoundIntrinsic
  sign         mathProtoFuncSign         DontEnum|Function 1 SignIntrinsic
  sin          mathProtoFuncSin          DontEnum|Function 1 SinIntrinsic
  sinh         mathProtoFuncSinh         DontEnum|Function 1 SinhIntrinsic
  sqrt         mathProtoFuncSqrt         DontEnum|Function 1 SqrtIntrinsic
  tan          mathProtoFuncTan          DontEnum|Function 1 TanIntrinsic
  tanh         mathProtoFuncTanh         DontEnum|Function 1 TanhIntrinsic
  trunc        mathProtoFuncTrunc        DontEnum|Function 1 TruncIntrinsic
  imul         mathProtoFuncIMul         DontEnum|Function 2 IMulIntrinsic
  f16round     mathProtoFuncF16Round     DontEnum|Function 1 F16RoundIntrinsic
  sumPrecise   mathProtoFuncSumPrecise   DontEnum|Function 1 
@end
*/

#include "MathObject.lut.h"

namespace JSC {

const ClassInfo MathObject::s_info = { "Math"_s, &Base::s_info, &mathTable, nullptr, CREATE_METHOD_TABLE(MathObject) };


MathObject::MathObject(VM& vm, Structure* structure)
    : JSNonFinalObject(vm, structure)
{
}

void MathObject::finishCreation(VM& vm, JSGlobalObject* globalObject)
{
    Base::finishCreation(vm);
    ASSERT(inherits(info()));

    putDirectWithoutTransition(vm, Identifiers::EAtom(), jsNumber(Math::exp(1.0)), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    putDirectWithoutTransition(vm, Identifiers::LN2Atom(), jsNumber(Math::log(2.0)), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    putDirectWithoutTransition(vm, Identifiers::LN10Atom(), jsNumber(Math::log(10.0)), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    putDirectWithoutTransition(vm, Identifiers::LOG2EAtom(), jsNumber(Math::log2(Math::exp(1.0))), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    putDirectWithoutTransition(vm, Identifiers::LOG10EAtom(), jsNumber(Math::log10(Math::exp(1.0))), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    putDirectWithoutTransition(vm, Identifiers::PIAtom(), jsNumber(std::numbers::pi), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    putDirectWithoutTransition(vm, Identifiers::SQRT1_2Atom(), jsNumber(sqrt(0.5)), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    putDirectWithoutTransition(vm, Identifiers::SQRT2Atom(), jsNumber(sqrt(2.0)), PropertyAttribute::DontDelete | PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    JSC_TO_STRING_TAG_WITHOUT_TRANSITION();

    UNUSED_PARAM(globalObject);
    JSC_REIFY_STATIC_PROPERTIES_EAGERLY();
}

// ------------------------------ Functions --------------------------------

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncAbs, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsNumber(std::abs(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncACos, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::acos(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncASin, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::asin(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncATan, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::atan(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncATan2, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    double arg0 = callFrame->argument(0).toNumber(globalObject);
    RETURN_IF_EXCEPTION(scope, encodedJSValue());
    scope.release();
    double arg1 = callFrame->argument(1).toNumber(globalObject);
    return JSValue::encode(jsDoubleNumber(atan2(arg0, arg1)));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncCeil, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsNumber(ceil(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncClz32, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    uint32_t value = callFrame->argument(0).toUInt32(globalObject);
    RETURN_IF_EXCEPTION(scope, encodedJSValue());
    return JSValue::encode(JSValue(clz(value)));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncCos, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::cos(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncExp, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::exp(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncFloor, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsNumber(floor(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncHypot, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    unsigned argsCount = callFrame->argumentCount();

    if (!argsCount) [[unlikely]]
        return JSValue::encode(jsDoubleNumber(0));
    if (argsCount == 1) [[unlikely]] {
        double arg0 = callFrame->uncheckedArgument(0).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        return JSValue::encode(jsDoubleNumber(std::fabs(arg0)));
    }
    if (argsCount == 2) [[likely]] {
        double arg0 = callFrame->uncheckedArgument(0).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        double arg1 = callFrame->uncheckedArgument(1).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        if (std::isinf(arg0) || std::isinf(arg1))
            return JSValue::encode(jsDoubleNumber(+std::numeric_limits<double>::infinity()));
        return JSValue::encode(jsDoubleNumber(std::hypot(arg0, arg1)));
    }
    if (argsCount == 3) [[likely]] {
        double arg0 = callFrame->uncheckedArgument(0).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        double arg1 = callFrame->uncheckedArgument(1).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        double arg2 = callFrame->uncheckedArgument(2).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        if (std::isinf(arg0) || std::isinf(arg1) || std::isinf(arg2))
            return JSValue::encode(jsDoubleNumber(+std::numeric_limits<double>::infinity()));
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200100
        // For libc++ versions before 20.1 (commit 72825fd, "Fix undue
        // overflowing of std::hypot(x,y,z)"), use hypot2. Unfortunately, that
        // introduces an LSB difference in the result when using libstdc++ on at
        // least x86_64.
        return JSValue::encode(jsDoubleNumber(std::hypotl(std::hypotl(arg0, arg1), arg2)));
#else
        if (std::isnan(arg0) || std::isnan(arg1) || std::isnan(arg2))
            return JSValue::encode(jsNaN());
        return JSValue::encode(jsDoubleNumber(std::hypot(arg0, arg1, arg2)));
#endif
    }

    bool hasInfinity = false;
    bool hasNaN = false;
    double maxAbs = 0;
    double sum = 0;
    for (size_t i = 0; i < argsCount; i++) {
        double argument = callFrame->uncheckedArgument(i).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });

        if (std::isinf(argument)) [[unlikely]] {
            hasInfinity = true;
            continue;
        }
        if (std::isnan(argument)) [[unlikely]] {
            hasNaN = true;
            continue;
        }

        double absArgument = std::fabs(argument);
        if (maxAbs < absArgument) {
            double scaledArgument = maxAbs / absArgument;
            sum = std::fma(sum, scaledArgument * scaledArgument, 1);
            maxAbs = absArgument;
        } else if (maxAbs) {
            double scaledArgument = absArgument / maxAbs;
            sum = std::fma(scaledArgument, scaledArgument, sum);
        }
    }

    if (hasInfinity) [[unlikely]]
        return JSValue::encode(jsDoubleNumber(+std::numeric_limits<double>::infinity()));
    if (hasNaN) [[unlikely]]
        return JSValue::encode(jsNaN());
    // when maxAbs is 0, that means all numbers are 0s. Thus, early return with 0.0.
    if (!maxAbs) [[unlikely]]
        return JSValue::encode(jsDoubleNumber(0.0));

    return JSValue::encode(jsDoubleNumber(std::sqrt(sum) * maxAbs));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncLog, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::log(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncMax, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    unsigned argsCount = callFrame->argumentCount();
    if (!argsCount) [[unlikely]]
        return JSValue::encode(jsNumber(-std::numeric_limits<double>::infinity()));

    double result = callFrame->uncheckedArgument(0).toNumber(globalObject);
    RETURN_IF_EXCEPTION(scope, { });

    for (unsigned i = 1; i < argsCount; ++i) {
        double value = callFrame->uncheckedArgument(i).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        result = Math::jsMaxDouble(result, value);
    }
    return JSValue::encode(jsNumber(result));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncMin, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    unsigned argsCount = callFrame->argumentCount();
    if (!argsCount) [[unlikely]]
        return JSValue::encode(jsNumber(std::numeric_limits<double>::infinity()));

    double result = callFrame->uncheckedArgument(0).toNumber(globalObject);
    RETURN_IF_EXCEPTION(scope, { });

    for (unsigned i = 1; i < argsCount; ++i) {
        double value = callFrame->uncheckedArgument(i).toNumber(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        result = Math::jsMinDouble(result, value);
    }
    return JSValue::encode(jsNumber(result));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncPow, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    // ECMA 15.8.2.1.13

    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    double arg = callFrame->argument(0).toNumber(globalObject);
    RETURN_IF_EXCEPTION(scope, encodedJSValue());
    scope.release();
    double arg2 = callFrame->argument(1).toNumber(globalObject);

    return JSValue::encode(JSValue(operationMathPow(arg, arg2)));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncRandom, (JSGlobalObject* globalObject, CallFrame*))
{
    return JSValue::encode(jsDoubleNumber(globalObject->weakRandomNumber()));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncRound, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsNumber(Math::roundDouble(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncSign, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    double arg = callFrame->argument(0).toNumber(globalObject);
    RETURN_IF_EXCEPTION(scope, { });
    return JSValue::encode(jsNumber(Math::mathSign(arg)));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncSin, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::sin(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncSqrt, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(sqrt(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncTan, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::tan(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncIMul, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    int32_t left = callFrame->argument(0).toInt32(globalObject);
    RETURN_IF_EXCEPTION(scope, encodedJSValue());
    scope.release();
    int32_t right = callFrame->argument(1).toInt32(globalObject);
    return JSValue::encode(jsNumber(left * right));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncACosh, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::acosh(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncASinh, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::asinh(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncATanh, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::atanh(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncCbrt, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::cbrt(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncCosh, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::cosh(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncExpm1, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::expm1(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncFround, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(static_cast<float>(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncLog1p, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::log1p(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncLog10, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::log10(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncLog2, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::log2(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncSinh, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::sinh(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncTanh, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Math::tanh(callFrame->argument(0).toNumber(globalObject))));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncTrunc, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsNumber(callFrame->argument(0).toIntegerPreserveNaN(globalObject)));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncF16Round, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(jsDoubleNumber(Float16 { callFrame->argument(0).toNumber(globalObject) }));
}

JSC_DEFINE_HOST_FUNCTION(mathProtoFuncSumPrecise, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSValue iterable = callFrame->argument(0);
    if (iterable.isUndefinedOrNull())
        return throwVMTypeError(globalObject, scope, "Math.sumPrecise requires first argument not be null or undefined"_s);

    scope.release();

    const std::optional<uint64_t> length = isJSArray(iterable) ?
        std::make_optional(static_cast<uint64_t>(uncheckedDowncast<JSArray>(iterable)->length()))
        : std::nullopt;

    auto calculatePreciseSum = [&](auto& sum) {
        uint64_t count = 0;
        forEachInIterable(globalObject, iterable, [&sum, &count](VM& vm, JSGlobalObject* globalObject, JSValue value) {
            auto scope = DECLARE_THROW_SCOPE(vm);
            if (count >= maxSafeIntegerAsUInt64()) [[unlikely]] {
                throwRangeError(globalObject, scope, "Math.sumPrecise exceeded maximum iterations"_s);
                return;
            }
            if (!value.isNumber()) [[unlikely]] {
                throwTypeError(globalObject, scope, "Math.sumPrecise was passed a non-number"_s);
                return;
            }
            sum.add(value.asNumber());
            ++count;
        });
        return JSValue::encode(jsNumber(sum.compute()));
    };

    if (length && length.value() > WTF::PRECISE_SUM_THRESHOLD) {
        PreciseSum<WTF::Xsum::XsumLarge> sum;
        return calculatePreciseSum(sum);
    }

    PreciseSum sum;
    return calculatePreciseSum(sum);
}

} // namespace JSC
