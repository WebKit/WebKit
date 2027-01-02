/*
 * Copyright (C) 2025-2026 Samuel Weinig <sam@webkit.org>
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

#include "config.h"
#include "StylePrimitiveData.h"

#include "StyleCalcSizeValue+Evaluation.h"
#include "StyleCalcSizeValue.h"
#include "StyleCalculationValue.h"
#include "StyleUnevaluatedCalcSize.h"
#include "StyleUnevaluatedCalculation.h"
#include "StyleValueHandleMap.h"
#include <cmath>

namespace WebCore::Style {

unsigned PrimitiveDataBase::createHandle(UnevaluatedCalculationBase&& value)
{
    return ValueHandleMap<Calculation::Value>::singleton().insert(adoptRef(value.leakRef()));
}

unsigned PrimitiveDataBase::createHandle(const UnevaluatedCalculationBase& value)
{
    return ValueHandleMap<Calculation::Value>::singleton().insert(value.calculation());
}

unsigned PrimitiveDataBase::createHandle(UnevaluatedCalcSize&& value)
{
    return ValueHandleMap<CalcSizeValue>::singleton().insert(adoptRef(value.leakRef()));
}

unsigned PrimitiveDataBase::createHandle(const UnevaluatedCalcSize& value)
{
    return ValueHandleMap<CalcSizeValue>::singleton().insert(protect(value.calcSize()));
}

Calculation::Value& PrimitiveDataBase::calculationValueForHandle(unsigned handle) const
{
    ASSERT_WITH_SECURITY_IMPLICATION(m_kind == PrimitiveDataKind::Calculation);
    return ValueHandleMap<Calculation::Value>::singleton().get(handle);
}

CalcSizeValue& PrimitiveDataBase::calcSizeValueForHandle(unsigned handle) const
{
    ASSERT_WITH_SECURITY_IMPLICATION(m_kind == PrimitiveDataKind::CalcSize);
    return ValueHandleMap<CalcSizeValue>::singleton().get(handle);
}

void PrimitiveDataBase::refHandle(unsigned handle) const
{
    ASSERT(usesHandle());
    if (m_kind == PrimitiveDataKind::CalcSize) {
        ValueHandleMap<CalcSizeValue>::singleton().ref(handle);
        return;
    }
    ValueHandleMap<Calculation::Value>::singleton().ref(handle);
}

void PrimitiveDataBase::derefHandle(unsigned handle) const
{
    ASSERT(usesHandle());
    if (m_kind == PrimitiveDataKind::CalcSize) {
        ValueHandleMap<CalcSizeValue>::singleton().deref(handle);
        return;
    }
    ValueHandleMap<Calculation::Value>::singleton().deref(handle);
}

double PrimitiveDataBase::nonNanCalculatedValue(unsigned handle, CSS::Range range, double maxValue, const ZoomFactor& usedZoom) const
{
    double result = protect(calculationValueForHandle(handle))->evaluate(range, maxValue, usedZoom);
    if (std::isnan(result))
        return 0;
    return result;
}

double PrimitiveDataBase::nonNanCalcSizeValue(unsigned handle, CSS::Range range, double maxValue, const ZoomFactor& usedZoom) const
{
    return evaluateCalcSize(protect(calcSizeValueForHandle(handle)), range, maxValue, usedZoom);
}

bool PrimitiveDataBase::areHandlesEqual(unsigned a, unsigned b) const
{
    if (m_kind == PrimitiveDataKind::CalcSize)
        return calcSizeValueForHandle(a) == calcSizeValueForHandle(b);
    return calculationValueForHandle(a) == calculationValueForHandle(b);
}

} // namespace WebCore::Style
