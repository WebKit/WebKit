/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/InstructionStream.h>
#include <wtf/MathExtras.h>
#include <wtf/PrintStream.h>
#include <wtf/Vector.h>

namespace JSC {

class CodeBlock;

// Tier-up counters charge a loop iteration by the number of bytecodes it is expected to execute. The
// estimate assumes each side of a conditional jump is taken half of the time and every switch target
// is equally likely, so a loop around a large switch costs about one case, not the sum of its cases.
// Work in an inner loop is charged by that loop itself.
class BytecodeExecutionCostEstimate {
public:
    struct Loop {
        JSInstructionStream::Offset header;
        float iterationCost;
    };

    // Expected number of bytecodes executed per iteration of the loop whose op_loop_hint is at this offset.
    double loopIterationCost(JSInstructionStream::Offset) const;

    std::span<const Loop> loops() const LIFETIME_BOUND { return m_loops.span(); }

    static BytecodeExecutionCostEstimate compute(CodeBlock*);

    void dump(PrintStream&) const;

private:
    template<typename Block>
    static BytecodeExecutionCostEstimate computeImpl(Block*, const JSInstructionStream&);

    Vector<Loop> m_loops;
};

// max(1, (value / reference) ^ exponent). Values at or below the reference stay at 1.
inline double tierUpCostScale(double value, double reference, double exponent)
{
    if (!(value > 0) || !(reference > 0) || !(exponent > 0))
        return 1;
    double ratio = value / reference;
    if (!(ratio > 1))
        return 1;
    if (exponent == 1)
        return ratio;
    if (exponent == 0.5)
        return std::sqrt(ratio);
    return std::pow(ratio, exponent);
}

inline int32_t tierUpLoopIncrement(double iterationCost, double reference, double exponent, int32_t maximum)
{
    return clampTo<int32_t>(std::round(tierUpCostScale(iterationCost, reference, exponent)), 1, std::max<int32_t>(1, maximum));
}

} // namespace JSC
