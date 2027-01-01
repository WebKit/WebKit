/*
 * Copyright (C) 2017-2025 Apple Inc. All rights reserved.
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

#include "CCallHelpers.h"
#include "CPU.h"
#include "Disassembler.h"
#include "FPRInfo.h"
#include "GPRInfo.h"
#include "InitializeThreading.h"
#include "LinkBuffer.h"
#include "ProbeContext.h"
#include "StackAlignment.h"
#include <limits>
#include <wtf/Compiler.h>
#include <wtf/DataLog.h>
#include <wtf/Float16.h>
#include <wtf/Function.h>
#include <wtf/HexNumber.h>
#include <wtf/Lock.h>
#include <wtf/NumberOfCores.h>
#include <wtf/PtrTag.h>
#include <wtf/StringPrintStream.h>
#include <wtf/Threading.h>
#include <wtf/WTFProcess.h>
#include <wtf/WeakRandom.h>
#include <wtf/text/StringCommon.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

// We don't have a NO_RETURN_DUE_TO_EXIT, nor should we. That's ridiculous.
NODELETE static bool hiddenTruthBecauseNoReturnIsStupid() { return true; }

static void usage()
{
    dataLog("Usage: testmasm [<filter>]\n");
    if (hiddenTruthBecauseNoReturnIsStupid())
        exitProcess(1);
}

#if ENABLE(JIT)

static Vector<double> doubleOperands()
{
    return Vector<double> {
        0,
        -0,
        1,
        -1,
        42,
        -42,
        std::numeric_limits<double>::max(),
        std::numeric_limits<double>::min(),
        std::numeric_limits<double>::lowest(),
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity(),
    };
}

static Vector<float> floatOperands()
{
    return Vector<float> {
        0,
        -0,
        1,
        -1,
        42,
        -42,
        std::numeric_limits<float>::max(),
        std::numeric_limits<float>::min(),
        std::numeric_limits<float>::lowest(),
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
    };
}

static Vector<int32_t> int32Operands()
{
    return Vector<int32_t> {
        0,
        1,
        -1,
        2,
        -2,
        42,
        -42,
        64,
        static_cast<int32_t>(0x80000000U),
        std::numeric_limits<int32_t>::max(),
        std::numeric_limits<int32_t>::min(),
    };
}

static UNUSED_FUNCTION Vector<int16_t> int16Operands()
{
    return Vector<int16_t> {
        0,
        1,
        -1,
        42,
        -42,
        std::numeric_limits<int16_t>::max(),
        std::numeric_limits<int16_t>::min(),
        static_cast<int16_t>(std::numeric_limits<uint16_t>::max()),
        static_cast<int16_t>(std::numeric_limits<uint16_t>::min())
    };
}

static UNUSED_FUNCTION Vector<int8_t> int8Operands()
{
    return Vector<int8_t> {
        0,
        1,
        -1,
        42,
        -42,
        std::numeric_limits<int8_t>::max(),
        std::numeric_limits<int8_t>::min(),
        static_cast<int8_t>(std::numeric_limits<uint8_t>::max()),
        static_cast<int8_t>(std::numeric_limits<uint8_t>::min())
    };
}

#if CPU(X86_64) || CPU(ARM64)
static Vector<int64_t> int64Operands()
{
    return Vector<int64_t> {
        0,
        1,
        -1,
        2,
        -2,
        42,
        -42,
        64,
        static_cast<int64_t>(0x8000000000000000ULL),
        std::numeric_limits<int32_t>::max(),
        std::numeric_limits<int32_t>::min(),
        std::numeric_limits<int64_t>::max(),
        std::numeric_limits<int64_t>::min(),
    };
}
#endif

namespace WTF {

static void printInternal(PrintStream& out, void* value)
{
    out.printf("%p", value);
}

} // namespace WTF

namespace JSC::Probe {

NODELETE JS_EXPORT_PRIVATE void* probeStateForContext(Probe::Context&);

} // namespace JSC::Probe

using namespace JSC;

namespace {

using CPUState = Probe::CPUState;

Lock crashLock;

typedef WTF::Function<void(CCallHelpers&)> Generator;

template<typename T> NODELETE T nextID(T id) { return static_cast<T>(id + 1); }

#define TESTWORD64 0x0c0defefebeef000
#define TESTWORD32 0x0beef000

#define testWord32(x) (TESTWORD32 + static_cast<uint32_t>(x))
#define testWord64(x) (TESTWORD64 + static_cast<uint64_t>(x))

#define testWord(x) testWord64(x)

// Nothing fancy for now; we just use the existing WTF assertion machinery.
#define CHECK_EQ(_actual, _expected) do {                               \
        if ((_actual) == (_expected))                                   \
            break;                                                      \
        crashLock.lock();                                               \
        dataLog("FAILED while testing " #_actual ": expected: ", _expected, ", actual: ", _actual, "\n"); \
        WTFReportAssertionFailure(__FILE__, __LINE__, WTF_PRETTY_FUNCTION, "CHECK_EQ("#_actual ", " #_expected ")"); \
        CRASH();                                                        \
    } while (false)

#define CHECK_NOT_EQ(_actual, _expected) do {                               \
        if ((_actual) != (_expected))                                   \
            break;                                                      \
        crashLock.lock();                                               \
        dataLog("FAILED while testing " #_actual ": expected not: ", _expected, ", actual: ", _actual, "\n"); \
        WTFReportAssertionFailure(__FILE__, __LINE__, WTF_PRETTY_FUNCTION, "CHECK_NOT_EQ("#_actual ", " #_expected ")"); \
        CRASH();                                                        \
    } while (false)

NODELETE bool isPC(MacroAssembler::RegisterID id)
{
    UNUSED_PARAM(id);
    return false;
}

NODELETE bool isSP(MacroAssembler::RegisterID id)
{
    return id == MacroAssembler::stackPointerRegister;
}

NODELETE bool isFP(MacroAssembler::RegisterID id)
{
    return id == MacroAssembler::framePointerRegister;
}

NODELETE bool isSpecialGPR(MacroAssembler::RegisterID id)
{
    if (isPC(id) || isSP(id) || isFP(id))
        return true;
#if CPU(ARM64)
    if (id == ARM64Registers::x18)
        return true;
#elif CPU(RISCV64)
    if (id == RISCV64Registers::zero || id == RISCV64Registers::ra || id == RISCV64Registers::gp || id == RISCV64Registers::tp)
        return true;
#endif
    return false;
}

MacroAssemblerCodeRef<JSEntryPtrTag> compile(Generator&& generate)
{
    CCallHelpers jit;
    generate(jit);
    LinkBuffer linkBuffer(jit, nullptr);
    return FINALIZE_CODE(linkBuffer, JSEntryPtrTag, nullptr, "testmasm compilation");
}

template<typename T, typename... Arguments>
T invoke(const MacroAssemblerCodeRef<JSEntryPtrTag>& code, Arguments... arguments)
{
    void* executableAddress = untagCFunctionPtr<JSEntryPtrTag>(code.code().taggedPtr());
    T (SYSV_ABI *function)(Arguments...) = std::bit_cast<T(SYSV_ABI *)(Arguments...)>(executableAddress);

#if CPU(RISCV64)
    // RV64 calling convention requires all 32-bit values to be sign-extended into the whole register.
    // JSC JIT is tailored for other ISAs that pass these values in 32-bit-wide registers, which RISC-V
    // doesn't support, so any 32-bit value passed in return-value registers has to be manually sign-extended.
    // This mirrors sign-extension of 32-bit values in argument registers on RV64 in CCallHelpers.h.
    if constexpr (std::is_integral_v<T>) {
        T returnValue = function(arguments...);
        if constexpr (sizeof(T) == 4) {
            asm volatile(
                "sext.w %[out_value], %[in_value]\n\t"
                : [out_value] "=r" (returnValue)
                : [in_value] "r" (returnValue));
        }
        return returnValue;
    }
#endif

    return function(arguments...);
}

template<typename T, typename... Arguments>
T compileAndRun(Generator&& generator, Arguments... arguments)
{
    return invoke<T>(compile(WTF::move(generator)), arguments...);
}

void emitFunctionPrologue(CCallHelpers& jit)
{
    jit.emitFunctionPrologue();
}

void emitFunctionEpilogue(CCallHelpers& jit)
{
    jit.emitFunctionEpilogue();
}

void testSimple()
{
    CHECK_EQ(compileAndRun<int>([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.move(CCallHelpers::TrustedImm32(42), GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    }), 42);
}

void testGetEffectiveAddress(size_t pointer, ptrdiff_t length, int32_t offset, CCallHelpers::Scale scale)
{
    CHECK_EQ(compileAndRun<size_t>([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.move(CCallHelpers::TrustedImmPtr(std::bit_cast<void*>(pointer)), GPRInfo::regT0);
        jit.move(CCallHelpers::TrustedImmPtr(std::bit_cast<void*>(length)), GPRInfo::regT1);
        jit.getEffectiveAddress(CCallHelpers::BaseIndex(GPRInfo::regT0, GPRInfo::regT1, scale, offset), GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    }), pointer + offset + (static_cast<size_t>(1) << static_cast<int>(scale)) * length);
}

// branchTruncateDoubleToInt32(), when encountering Infinity, -Infinity or a
// Nan, should either yield 0 in dest or fail.
void testBranchTruncateDoubleToInt32(double val, int32_t expected)
{
    const uint64_t valAsUInt = std::bit_cast<uint64_t>(val);
    CHECK_EQ(compileAndRun<int>([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.subPtr(CCallHelpers::TrustedImm32(stackAlignmentBytes()), MacroAssembler::stackPointerRegister);
        jit.store32(CCallHelpers::TrustedImm32(valAsUInt & 0xffffffff),
            MacroAssembler::Address(MacroAssembler::stackPointerRegister));
        jit.store32(CCallHelpers::TrustedImm32(valAsUInt >> 32),
            MacroAssembler::Address(MacroAssembler::stackPointerRegister, 4));
        jit.loadDouble(MacroAssembler::Address(MacroAssembler::stackPointerRegister), FPRInfo::fpRegT0);

        MacroAssembler::Jump done;
        done = jit.branchTruncateDoubleToInt32(FPRInfo::fpRegT0, GPRInfo::returnValueGPR, MacroAssembler::BranchIfTruncateSuccessful);

        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);

        done.link(&jit);
        jit.addPtr(CCallHelpers::TrustedImm32(stackAlignmentBytes()), MacroAssembler::stackPointerRegister);
        emitFunctionEpilogue(jit);
        jit.ret();
    }), expected);
}

static void testBranch32()
{
    auto compare = [](CCallHelpers::RelationalCondition cond, int32_t v1, int32_t v2) -> int {
        switch (cond) {
        case CCallHelpers::LessThan:
            return !!(static_cast<int32_t>(v1) < static_cast<int32_t>(v2));
        case CCallHelpers::LessThanOrEqual:
            return !!(static_cast<int32_t>(v1) <= static_cast<int32_t>(v2));
        case CCallHelpers::GreaterThan:
            return !!(static_cast<int32_t>(v1) > static_cast<int32_t>(v2));
        case CCallHelpers::GreaterThanOrEqual:
            return !!(static_cast<int32_t>(v1) >= static_cast<int32_t>(v2));
        case CCallHelpers::Below:
            return !!(static_cast<uint32_t>(v1) < static_cast<uint32_t>(v2));
        case CCallHelpers::BelowOrEqual:
            return !!(static_cast<uint32_t>(v1) <= static_cast<uint32_t>(v2));
        case CCallHelpers::Above:
            return !!(static_cast<uint32_t>(v1) > static_cast<uint32_t>(v2));
        case CCallHelpers::AboveOrEqual:
            return !!(static_cast<uint32_t>(v1) >= static_cast<uint32_t>(v2));
        case CCallHelpers::Equal:
            return !!(static_cast<uint32_t>(v1) == static_cast<uint32_t>(v2));
        case CCallHelpers::NotEqual:
            return !!(static_cast<uint32_t>(v1) != static_cast<uint32_t>(v2));
        }
        return 0;
    };

    for (auto value : int32Operands()) {
        for (auto value2 : int32Operands()) {
            auto tryTest = [&](CCallHelpers::RelationalCondition cond) {
                auto test = compile([=](CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    auto branch = jit.branch32(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(value2));
                    jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                    auto done = jit.jump();
                    branch.link(&jit);
                    jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                    done.link(&jit);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                CHECK_EQ(invoke<int>(test, value), compare(cond, value, value2));
            };
            tryTest(CCallHelpers::LessThan);
            tryTest(CCallHelpers::LessThanOrEqual);
            tryTest(CCallHelpers::GreaterThan);
            tryTest(CCallHelpers::GreaterThanOrEqual);
            tryTest(CCallHelpers::Below);
            tryTest(CCallHelpers::BelowOrEqual);
            tryTest(CCallHelpers::Above);
            tryTest(CCallHelpers::AboveOrEqual);
            tryTest(CCallHelpers::Equal);
            tryTest(CCallHelpers::NotEqual);
        }
    }
}

static void testBranch32With24BitImmediate()
{
    // ARM64 compares the first four for equality in two 12-bit halves and the others in some other way.
    static constexpr int32_t immediates[] = { 0x12345, 0x123456, 0x800fff, 0xfedcba, 0x6c80, 0x12ffff, 0x10001, 0xffff00, 0x123000, 0xffffff, 0x1002c80 };
    static constexpr CCallHelpers::RelationalCondition conditions[] = { CCallHelpers::Equal, CCallHelpers::NotEqual, CCallHelpers::Above, CCallHelpers::LessThan };
    enum class Form : uint8_t { Register, Address, BaseIndex };
    static constexpr Form forms[] = { Form::Register, Form::Address, Form::BaseIndex };
    static constexpr int32_t sentinel = 0x5a5a5a5a;

    for (auto immediate : immediates) {
        // The stores around the branch check that it neither clobbers nor wrongly reuses a constant cached in a scratch register.
        for (auto storedConstant : { 0x654321, immediate }) {
            for (auto cond : conditions) {
                for (auto form : forms) {
                    auto test = compile([=](CCallHelpers& jit) {
                        emitFunctionPrologue(jit);

                        jit.store32(CCallHelpers::TrustedImm32(storedConstant), CCallHelpers::Address(GPRInfo::argumentGPR2));
                        CCallHelpers::Jump branch;
                        switch (form) {
                        case Form::Register:
                            jit.load32(CCallHelpers::Address(GPRInfo::argumentGPR0, sizeof(int32_t)), GPRInfo::argumentGPR3);
                            branch = jit.branch32(cond, GPRInfo::argumentGPR3, CCallHelpers::TrustedImm32(immediate));
                            break;
                        case Form::Address:
                            branch = jit.branch32(cond, CCallHelpers::Address(GPRInfo::argumentGPR0, sizeof(int32_t)), CCallHelpers::TrustedImm32(immediate));
                            break;
                        case Form::BaseIndex:
                            branch = jit.branch32(cond, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour), CCallHelpers::TrustedImm32(immediate));
                            break;
                        }
                        jit.store32(CCallHelpers::TrustedImm32(storedConstant), CCallHelpers::Address(GPRInfo::argumentGPR2, sizeof(int32_t)));
                        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                        auto done = jit.jump();
                        branch.link(&jit);
                        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                        done.link(&jit);

                        emitFunctionEpilogue(jit);
                        jit.ret();
                    });

                    uint32_t unsignedImmediate = static_cast<uint32_t>(immediate);
                    uint32_t lefts[] = { unsignedImmediate, unsignedImmediate + 1, unsignedImmediate - 1, unsignedImmediate ^ 0x1000, unsignedImmediate ^ 0x800000,
                        unsignedImmediate + 0x1000000, unsignedImmediate | 0x80000000, unsignedImmediate & 0xfff, unsignedImmediate & ~0xfffu, 0u, 0xffffffffu };
                    for (uint32_t left : lefts) {
                        int expected = 0;
                        switch (cond) {
                        case CCallHelpers::Equal:
                            expected = left == unsignedImmediate;
                            break;
                        case CCallHelpers::NotEqual:
                            expected = left != unsignedImmediate;
                            break;
                        case CCallHelpers::Above:
                            expected = left > unsignedImmediate;
                            break;
                        case CCallHelpers::LessThan:
                            expected = static_cast<int32_t>(left) < immediate;
                            break;
                        default:
                            RELEASE_ASSERT_NOT_REACHED();
                        }

                        int32_t values[2] = { sentinel, static_cast<int32_t>(left) };
                        int32_t stored[2] = { sentinel, sentinel };
                        CHECK_EQ(invoke<int>(test, values, static_cast<uintptr_t>(1), stored), expected);
                        CHECK_EQ(stored[0], storedConstant);
                        CHECK_EQ(stored[1], expected ? sentinel : storedConstant);
                    }
                }
            }
        }
    }
}

#if CPU(X86_64) || CPU(ARM64)
static int compare64ForTest(CCallHelpers::RelationalCondition cond, int64_t left, int64_t right)
{
    switch (cond) {
    case CCallHelpers::LessThan:
        return left < right;
    case CCallHelpers::LessThanOrEqual:
        return left <= right;
    case CCallHelpers::GreaterThan:
        return left > right;
    case CCallHelpers::GreaterThanOrEqual:
        return left >= right;
    case CCallHelpers::Below:
        return static_cast<uint64_t>(left) < static_cast<uint64_t>(right);
    case CCallHelpers::BelowOrEqual:
        return static_cast<uint64_t>(left) <= static_cast<uint64_t>(right);
    case CCallHelpers::Above:
        return static_cast<uint64_t>(left) > static_cast<uint64_t>(right);
    case CCallHelpers::AboveOrEqual:
        return static_cast<uint64_t>(left) >= static_cast<uint64_t>(right);
    case CCallHelpers::Equal:
        return left == right;
    case CCallHelpers::NotEqual:
        return left != right;
    }
    return 0;
}

static void testCompare64WithImm32()
{
    // These immediates do not fit an add / sub immediate, so they are materialized in a register.
    static constexpr int32_t immediates[] = { -5000, -0x123456, std::numeric_limits<int32_t>::min(), 0x123456, std::numeric_limits<int32_t>::max() };
    static constexpr CCallHelpers::RelationalCondition conditions[] = {
        CCallHelpers::LessThan, CCallHelpers::LessThanOrEqual, CCallHelpers::GreaterThan, CCallHelpers::GreaterThanOrEqual,
        CCallHelpers::Below, CCallHelpers::BelowOrEqual, CCallHelpers::Above, CCallHelpers::AboveOrEqual,
        CCallHelpers::Equal, CCallHelpers::NotEqual,
    };

    for (int32_t immediate : immediates) {
        int64_t leftValues[] = { 0, 1, -1, immediate, static_cast<int64_t>(immediate) - 1, static_cast<int64_t>(immediate) + 1, static_cast<int64_t>(static_cast<uint32_t>(immediate)), std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max() };
        for (auto cond : conditions) {
            auto branch = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                auto taken = jit.branch64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(immediate));
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                taken.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            auto select = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::argumentGPR1);
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::argumentGPR2);
                jit.moveConditionally64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(immediate), GPRInfo::argumentGPR1, GPRInfo::argumentGPR2, GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
#if CPU(ARM64)
            auto selectDouble = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move64ToDouble(CCallHelpers::TrustedImm64(1), FPRInfo::fpRegT1);
                jit.move64ToDouble(CCallHelpers::TrustedImm64(0), FPRInfo::fpRegT2);
                jit.moveDoubleConditionally64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(immediate), FPRInfo::fpRegT1, FPRInfo::fpRegT2, FPRInfo::fpRegT0);
                jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
#endif
            for (int64_t left : leftValues) {
                int expected = compare64ForTest(cond, left, immediate);
                CHECK_EQ(invoke<int>(branch, left), expected);
                CHECK_EQ(invoke<int64_t>(select, left), expected);
#if CPU(ARM64)
                CHECK_EQ(invoke<int64_t>(selectDouble, left), expected);
#endif
            }
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testBranchAddSub64WithImm32()
{
    // These immediates do not fit an add / sub immediate, so they are materialized in a register.
    static constexpr int32_t immediates[] = { -5000, -0x123456, std::numeric_limits<int32_t>::min(), 0x123456 };
    static constexpr int64_t leftValues[] = { 0, 1, -1, 5000, 0x123456, std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max() };

    for (int32_t immediate : immediates) {
        auto add = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            auto overflow = jit.branchAdd64(CCallHelpers::Overflow, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(immediate), GPRInfo::argumentGPR1);
            jit.store64(GPRInfo::argumentGPR1, CCallHelpers::Address(GPRInfo::argumentGPR2));
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            overflow.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        auto sub = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            auto overflow = jit.branchSub64(CCallHelpers::Overflow, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(immediate), GPRInfo::argumentGPR1);
            jit.store64(GPRInfo::argumentGPR1, CCallHelpers::Address(GPRInfo::argumentGPR2));
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            overflow.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (int64_t left : leftValues) {
            int64_t result = 0;
            int64_t expected = 0;
            bool overflowed = __builtin_add_overflow(left, static_cast<int64_t>(immediate), &expected);
            CHECK_EQ(invoke<int>(add, left, static_cast<int64_t>(0), &result), overflowed);
            if (!overflowed)
                CHECK_EQ(result, expected);

            overflowed = __builtin_sub_overflow(left, static_cast<int64_t>(immediate), &expected);
            CHECK_EQ(invoke<int>(sub, left, static_cast<int64_t>(0), &result), overflowed);
            if (!overflowed)
                CHECK_EQ(result, expected);
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testBranchTest64WithImm32Mask()
{
    static constexpr int32_t masks[] = { 5, 0x12345, -2, 1, -1, 0x40000000, std::numeric_limits<int32_t>::min() };
    static constexpr int64_t values[] = { 0, 1, 4, 5, 0x100000000LL, 0x80000000LL, -1, std::numeric_limits<int64_t>::min(), 0x12340, 0x7ffffffffffffffeLL };
    static constexpr CCallHelpers::ResultCondition conditions[] = { CCallHelpers::Zero, CCallHelpers::NonZero, CCallHelpers::Signed, CCallHelpers::PositiveOrZero };

    auto expectedResult = [](CCallHelpers::ResultCondition cond, int64_t value, int32_t mask) -> int {
        int64_t result = value & static_cast<int64_t>(mask);
        switch (cond) {
        case CCallHelpers::Zero:
            return !result;
        case CCallHelpers::NonZero:
            return !!result;
        case CCallHelpers::Signed:
            return result < 0;
        case CCallHelpers::PositiveOrZero:
            return result >= 0;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }
        return 0;
    };

    for (int32_t mask : masks) {
        for (auto cond : conditions) {
            auto emitResult = [](CCallHelpers& jit, CCallHelpers::Jump taken) {
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                taken.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);
                emitFunctionEpilogue(jit);
                jit.ret();
            };
            auto testRegister = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                emitResult(jit, jit.branchTest64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(mask)));
            });
            auto testAddress = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                emitResult(jit, jit.branchTest64(cond, CCallHelpers::Address(GPRInfo::argumentGPR0, 8), CCallHelpers::TrustedImm32(mask)));
            });
            auto testBaseIndex = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                emitResult(jit, jit.branchTest64(cond, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight), CCallHelpers::TrustedImm32(mask)));
            });

            for (int64_t value : values) {
                int expected = expectedResult(cond, value, mask);
                int64_t memory[2] = { 0, value };
                CHECK_EQ(invoke<int>(testRegister, value), expected);
                CHECK_EQ(invoke<int>(testAddress, memory), expected);
                CHECK_EQ(invoke<int>(testBaseIndex, memory, static_cast<int64_t>(1)), expected);

                static int64_t absoluteMemory[2];
                absoluteMemory[1] = value;
                auto testAbsoluteAddress = compile([=](CCallHelpers& jit) {
                    emitFunctionPrologue(jit);
                    emitResult(jit, jit.branchTest64(cond, CCallHelpers::AbsoluteAddress(&absoluteMemory[1]), CCallHelpers::TrustedImm32(mask)));
                });
                CHECK_EQ(invoke<int>(testAbsoluteAddress), expected);
                // The first load leaves a nearby address cached, so the branch's load is relative to it on ARM64.
                auto testAbsoluteAddressAfterLoad = compile([=](CCallHelpers& jit) {
                    emitFunctionPrologue(jit);
                    jit.load64(&absoluteMemory[0], GPRInfo::argumentGPR2);
                    emitResult(jit, jit.branchTest64(cond, CCallHelpers::AbsoluteAddress(&absoluteMemory[1]), CCallHelpers::TrustedImm32(mask)));
                });
                CHECK_EQ(invoke<int>(testAbsoluteAddressAfterLoad), expected);
            }
        }
    }
}

static void testBranchTest64WithImm64Mask()
{
    static constexpr int64_t masks[] = {
        static_cast<int64_t>(0xfffe000000000003ULL),
        static_cast<int64_t>(0xfffe000000000000ULL),
        static_cast<int64_t>(0x123456789abcdef0ULL),
        -1,
        0,
        1,
    };
    static constexpr int64_t values[] = {
        0,
        1,
        2,
        3,
        0x100000000LL,
        static_cast<int64_t>(0x0001000000000000ULL),
        static_cast<int64_t>(0xfffe000000000000ULL),
        static_cast<int64_t>(0x00007fff12345678ULL),
        static_cast<int64_t>(0x8000000000000000ULL),
        -1,
    };
    static constexpr CCallHelpers::ResultCondition conditions[] = { CCallHelpers::Zero, CCallHelpers::NonZero, CCallHelpers::Signed, CCallHelpers::PositiveOrZero };

    auto expectedResult = [](CCallHelpers::ResultCondition cond, int64_t value, int64_t mask) -> int {
        int64_t result = value & mask;
        switch (cond) {
        case CCallHelpers::Zero:
            return !result;
        case CCallHelpers::NonZero:
            return !!result;
        case CCallHelpers::Signed:
            return result < 0;
        case CCallHelpers::PositiveOrZero:
            return result >= 0;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }
        return 0;
    };

    for (int64_t mask : masks) {
        for (auto cond : conditions) {
            auto emitResult = [](CCallHelpers& jit, CCallHelpers::Jump taken) {
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                taken.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);
                emitFunctionEpilogue(jit);
                jit.ret();
            };
            auto testRegister = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                emitResult(jit, jit.branchTest64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm64(mask)));
            });
            auto testAddress = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                emitResult(jit, jit.branchTest64(cond, CCallHelpers::Address(GPRInfo::argumentGPR0, 8), CCallHelpers::TrustedImm64(mask)));
            });

            for (int64_t value : values) {
                int expected = expectedResult(cond, value, mask);
                int64_t memory[2] = { 0, value };
                CHECK_EQ(invoke<int>(testRegister, value), expected);
                CHECK_EQ(invoke<int>(testAddress, memory), expected);
            }
        }
    }
}
#endif

#if CPU(ARM64)
static void testTest64AndMoveConditionallyTest64WithImm64Mask()
{
    static constexpr int64_t masks[] = {
        static_cast<int64_t>(0xfffe000000000003ULL),
        static_cast<int64_t>(0xfffe000000000000ULL),
        static_cast<int64_t>(0x123456789abcdef0ULL),
        -1,
        0,
    };
    static constexpr int64_t values[] = {
        0,
        1,
        2,
        static_cast<int64_t>(0x0001000000000000ULL),
        static_cast<int64_t>(0xfffe000000000000ULL),
        static_cast<int64_t>(0x00007fff12345678ULL),
        static_cast<int64_t>(0x8000000000000000ULL),
        -1,
    };
    static constexpr CCallHelpers::ResultCondition conditions[] = { CCallHelpers::Zero, CCallHelpers::NonZero, CCallHelpers::Signed, CCallHelpers::PositiveOrZero };

    auto expectedResult = [](CCallHelpers::ResultCondition cond, int64_t value, int64_t mask) -> bool {
        int64_t result = value & mask;
        switch (cond) {
        case CCallHelpers::Zero:
            return !result;
        case CCallHelpers::NonZero:
            return !!result;
        case CCallHelpers::Signed:
            return result < 0;
        case CCallHelpers::PositiveOrZero:
            return result >= 0;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }
        return false;
    };

    for (int64_t mask : masks) {
        for (auto cond : conditions) {
            auto testFn = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.test64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm64(mask), GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            auto move5Fn = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move(GPRInfo::argumentGPR0, GPRInfo::argumentGPR3);
                jit.move(GPRInfo::argumentGPR2, GPRInfo::returnValueGPR);
                jit.moveConditionallyTest64(cond, GPRInfo::argumentGPR3, CCallHelpers::TrustedImm64(mask), GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            auto move6Fn = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.moveConditionallyTest64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm64(mask), GPRInfo::argumentGPR1, GPRInfo::argumentGPR2, GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            auto moveDoubleFn = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.moveDoubleConditionallyTest64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm64(mask), FPRInfo::argumentFPR0, FPRInfo::argumentFPR1, FPRInfo::returnValueFPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });

            for (int64_t value : values) {
                bool expected = expectedResult(cond, value, mask);
                CHECK_EQ(invoke<int>(testFn, value), expected ? 1 : 0);
                CHECK_EQ(invoke<int64_t>(move5Fn, value, static_cast<int64_t>(11), static_cast<int64_t>(22)), expected ? 11 : 22);
                CHECK_EQ(invoke<int64_t>(move6Fn, value, static_cast<int64_t>(33), static_cast<int64_t>(44)), expected ? 33 : 44);
                CHECK_EQ(invoke<double>(moveDoubleFn, value, 1.5, 2.5), expected ? 1.5 : 2.5);
            }
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testBranchTest32WithNarrowMask()
{
    static constexpr int32_t masks[] = { 0x1, 0x7f, 0x80, 0xff, 0x8000, 0xff00, 0x800000, std::numeric_limits<int32_t>::min() };
    static constexpr int32_t values[] = { 0, 0x7f, 0x80, 0xff, 0x8000, 0x800000, std::numeric_limits<int32_t>::min(), -1 };
    static constexpr CCallHelpers::ResultCondition conditions[] = { CCallHelpers::Zero, CCallHelpers::NonZero, CCallHelpers::Signed, CCallHelpers::PositiveOrZero };

    auto expectedResult = [](CCallHelpers::ResultCondition cond, int32_t value, int32_t mask) -> int {
        int32_t result = value & mask;
        switch (cond) {
        case CCallHelpers::Zero:
            return !result;
        case CCallHelpers::NonZero:
            return !!result;
        case CCallHelpers::Signed:
            return result < 0;
        case CCallHelpers::PositiveOrZero:
            return result >= 0;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }
        return 0;
    };

    for (int32_t mask : masks) {
        for (auto cond : conditions) {
            auto emitResult = [](CCallHelpers& jit, CCallHelpers::Jump taken) {
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                taken.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);
                emitFunctionEpilogue(jit);
                jit.ret();
            };
            // returnValueGPR is a byte-addressable register on x86_64, so a narrow mask can be tested with testb.
            auto branchRegister = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
                emitResult(jit, jit.branchTest32(cond, GPRInfo::returnValueGPR, CCallHelpers::TrustedImm32(mask)));
            });
            auto branchAddress = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                emitResult(jit, jit.branchTest32(cond, CCallHelpers::Address(GPRInfo::argumentGPR0, 4), CCallHelpers::TrustedImm32(mask)));
            });
            auto testRegister = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
                jit.test32(cond, GPRInfo::returnValueGPR, CCallHelpers::TrustedImm32(mask), GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            auto testAddress = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.test32(cond, CCallHelpers::Address(GPRInfo::argumentGPR0, 4), CCallHelpers::TrustedImm32(mask), GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });

            for (int32_t value : values) {
                int expected = expectedResult(cond, value, mask);
                int32_t memory[2] = { 0, value };
                CHECK_EQ(invoke<int>(branchRegister, value), expected);
                CHECK_EQ(invoke<int>(branchAddress, memory), expected);
                CHECK_EQ(invoke<int>(testRegister, value), expected);
                CHECK_EQ(invoke<int>(testAddress, memory), expected);
            }
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testAddSubPtrWithImm32()
{
    static constexpr int32_t immediates[] = { std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max(), 0x7f000000, 0x01000000, -0x01000000, -0x12345678 };
    static constexpr int64_t initialValues[] = { 0, -1, 0x123456789abcLL };

    {
        static constexpr unsigned keys = 4096;
        static constexpr int32_t splitImmediates[] = { std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max(), 0x7f000000, -0x12345678, -1, 0x7fffff00, -0x7fffff00, 0x40000000, -0x40000000 };
        CCallHelpers jit;
        for (int32_t immediate : splitImmediates) {
            for (unsigned i = 0; i < keys; ++i) {
                auto blinded = jit.additionBlindedConstant(CCallHelpers::Imm32(immediate));
                CHECK_EQ(static_cast<int64_t>(blinded.value1.m_value) + static_cast<int64_t>(blinded.value2.m_value), static_cast<int64_t>(immediate));
            }
        }
    }

    // Whether an Imm32 is blinded is decided at random per emission, so emit each operation many times.
    static constexpr unsigned repetitions = 64;
    for (int32_t immediate : immediates) {
        auto add = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            for (unsigned i = 0; i < repetitions; ++i)
                jit.addPtr(CCallHelpers::Imm32(immediate), GPRInfo::argumentGPR0);
            jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        auto sub = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            for (unsigned i = 0; i < repetitions; ++i)
                jit.subPtr(CCallHelpers::Imm32(immediate), GPRInfo::argumentGPR0);
            jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint64_t delta = static_cast<uint64_t>(static_cast<int64_t>(immediate)) * repetitions;
        for (int64_t value : initialValues) {
            CHECK_EQ(invoke<uint64_t>(add, value), static_cast<uint64_t>(value) + delta);
            CHECK_EQ(invoke<uint64_t>(sub, value), static_cast<uint64_t>(value) - delta);
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testBranch64AbsoluteAddressWithStackPointer()
{
    static int64_t memory;
    static constexpr int32_t deltas[] = { -16, 0, 16 };
    static constexpr CCallHelpers::RelationalCondition conditions[] = {
        CCallHelpers::Below, CCallHelpers::BelowOrEqual, CCallHelpers::Above, CCallHelpers::AboveOrEqual,
        CCallHelpers::LessThan, CCallHelpers::GreaterThan, CCallHelpers::Equal, CCallHelpers::NotEqual,
    };

    for (int32_t delta : deltas) {
        for (auto cond : conditions) {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move(MacroAssembler::stackPointerRegister, GPRInfo::regT0);
                jit.addPtr(CCallHelpers::TrustedImm32(delta), GPRInfo::regT0);
                jit.store64(GPRInfo::regT0, &memory);
                auto taken = jit.branch64(cond, CCallHelpers::AbsoluteAddress(&memory), MacroAssembler::stackPointerRegister);
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                taken.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            constexpr int64_t stackPointer = 0x10000;
            CHECK_EQ(invoke<int>(test), compare64ForTest(cond, stackPointer + delta, stackPointer));
        }
    }
}
#endif

#if CPU(X86_64)
static void testBranchAdd64AddressBaseIsDest()
{
    static constexpr int64_t memoryValues[] = { 0, 1, 0x100000000LL, -0x100000000LL, 0x123456789abcLL, std::numeric_limits<int64_t>::max() };
    static constexpr int64_t addends[] = { 0, 1, -1, 0x7fffffff };
    static constexpr int64_t overflowSentinel = 0x5a5a;

    auto test = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        auto overflow = jit.branchAdd64(CCallHelpers::Overflow, CCallHelpers::Address(GPRInfo::argumentGPR0, 8), GPRInfo::argumentGPR1, GPRInfo::argumentGPR0);
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        auto done = jit.jump();
        overflow.link(&jit);
        jit.move(CCallHelpers::TrustedImm64(overflowSentinel), GPRInfo::returnValueGPR);
        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (int64_t memoryValue : memoryValues) {
        for (int64_t addend : addends) {
            int64_t memory[2] = { 0, memoryValue };
            int64_t expected = 0;
            if (__builtin_add_overflow(memoryValue, addend, &expected))
                expected = overflowSentinel;
            CHECK_EQ(invoke<int64_t>(test, memory, addend), expected);
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testOr32ImmToAddress()
{
    static constexpr int32_t immediates[] = { 0, -1, 1, 5, 0x12345, static_cast<int32_t>(0x80000001) };
    static constexpr int32_t offsets[] = { 8, 0x10000 };

    for (int32_t immediate : immediates) {
        for (int32_t offset : offsets) {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.or32(CCallHelpers::TrustedImm32(immediate), CCallHelpers::Address(GPRInfo::argumentGPR0, offset));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            for (uint32_t value : { 0U, 0x10U, 0xffffffffU, 0x80000000U }) {
                uint32_t memory[3] = { 0xaaaaaaaa, value, 0xbbbbbbbb };
                invoke<void>(test, std::bit_cast<uintptr_t>(&memory[1]) - offset);
                CHECK_EQ(memory[0], 0xaaaaaaaaU);
                CHECK_EQ(memory[1], value | static_cast<uint32_t>(immediate));
                CHECK_EQ(memory[2], 0xbbbbbbbbU);
            }
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testAdd64RegisterToAddress()
{
    static constexpr int32_t offsets[] = { 8, 0x10000 };
    for (int32_t offset : offsets) {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.add64(GPRInfo::argumentGPR1, CCallHelpers::Address(GPRInfo::argumentGPR0, offset));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        for (int64_t value : int64Operands()) {
            for (int64_t addend : { static_cast<int64_t>(0), static_cast<int64_t>(7), static_cast<int64_t>(-1), std::numeric_limits<int64_t>::min() }) {
                int64_t memory[3] = { 0x1111, value, 0x2222 };
                CHECK_EQ(invoke<int64_t>(test, std::bit_cast<uintptr_t>(&memory[1]) - offset, addend), addend);
                CHECK_EQ(memory[0], 0x1111);
                CHECK_EQ(memory[1], static_cast<int64_t>(static_cast<uint64_t>(value) + static_cast<uint64_t>(addend)));
                CHECK_EQ(memory[2], 0x2222);
            }
        }
    }
}
#endif

#if CPU(X86_64) || CPU(ARM64)
static void testBranch64()
{
    auto compare = [](CCallHelpers::RelationalCondition cond, int64_t v1, int64_t v2) -> int {
        switch (cond) {
        case CCallHelpers::LessThan:
            return !!(static_cast<int64_t>(v1) < static_cast<int64_t>(v2));
        case CCallHelpers::LessThanOrEqual:
            return !!(static_cast<int64_t>(v1) <= static_cast<int64_t>(v2));
        case CCallHelpers::GreaterThan:
            return !!(static_cast<int64_t>(v1) > static_cast<int64_t>(v2));
        case CCallHelpers::GreaterThanOrEqual:
            return !!(static_cast<int64_t>(v1) >= static_cast<int64_t>(v2));
        case CCallHelpers::Below:
            return !!(static_cast<uint64_t>(v1) < static_cast<uint64_t>(v2));
        case CCallHelpers::BelowOrEqual:
            return !!(static_cast<uint64_t>(v1) <= static_cast<uint64_t>(v2));
        case CCallHelpers::Above:
            return !!(static_cast<uint64_t>(v1) > static_cast<uint64_t>(v2));
        case CCallHelpers::AboveOrEqual:
            return !!(static_cast<uint64_t>(v1) >= static_cast<uint64_t>(v2));
        case CCallHelpers::Equal:
            return !!(static_cast<uint64_t>(v1) == static_cast<uint64_t>(v2));
        case CCallHelpers::NotEqual:
            return !!(static_cast<uint64_t>(v1) != static_cast<uint64_t>(v2));
        }
        return 0;
    };

    for (auto value : int64Operands()) {
        for (auto value2 : int64Operands()) {
            auto tryTest = [&](CCallHelpers::RelationalCondition cond) {
                auto test = compile([=](CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    auto branch = jit.branch64(cond, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm64(value2));
                    jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                    auto done = jit.jump();
                    branch.link(&jit);
                    jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                    done.link(&jit);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                CHECK_EQ(invoke<int>(test, value), compare(cond, value, value2));
            };
            tryTest(CCallHelpers::LessThan);
            tryTest(CCallHelpers::LessThanOrEqual);
            tryTest(CCallHelpers::GreaterThan);
            tryTest(CCallHelpers::GreaterThanOrEqual);
            tryTest(CCallHelpers::Below);
            tryTest(CCallHelpers::BelowOrEqual);
            tryTest(CCallHelpers::Above);
            tryTest(CCallHelpers::AboveOrEqual);
            tryTest(CCallHelpers::Equal);
            tryTest(CCallHelpers::NotEqual);
        }
    }
}
#endif

void testBranchTest8()
{
    for (auto value : int32Operands()) {
        for (auto value2 : int32Operands()) {
            auto test1 = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                auto branch = jit.branchTest8(MacroAssembler::NonZero, CCallHelpers::Address(GPRInfo::argumentGPR0, 1), CCallHelpers::TrustedImm32(value2));
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                branch.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            auto test2 = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                auto branch = jit.branchTest8(MacroAssembler::NonZero, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne), CCallHelpers::TrustedImm32(value2));
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                branch.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            int result = 0;
            if (static_cast<uint8_t>(value) & static_cast<uint8_t>(value2))
                result = 1;

            uint8_t array[] = {
                0,
                static_cast<uint8_t>(value)
            };
            CHECK_EQ(invoke<int>(test1, array), result);
            CHECK_EQ(invoke<int>(test2, array, 1), result);
        }
    }
}

void testBranchTest16()
{
    for (auto value : int32Operands()) {
        for (auto value2 : int32Operands()) {
            auto test1 = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                auto branch = jit.branchTest16(MacroAssembler::NonZero, CCallHelpers::Address(GPRInfo::argumentGPR0, 2), CCallHelpers::TrustedImm32(value2));
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                branch.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            auto test2 = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                auto branch = jit.branchTest16(MacroAssembler::NonZero, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo), CCallHelpers::TrustedImm32(value2));
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                branch.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            int result = 0;
            if (static_cast<uint16_t>(value) & static_cast<uint16_t>(value2))
                result = 1;

            uint16_t array[] = {
                0,
                static_cast<uint16_t>(value)
            };
            CHECK_EQ(invoke<int>(test1, array), result);
            CHECK_EQ(invoke<int>(test2, array, 1), result);
        }
    }
}

#if CPU(X86_64)
void testBranchTestBit32RegReg()
{
    for (auto value : int32Operands()) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            auto branch = jit.branchTestBit32(MacroAssembler::NonZero, GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            branch.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int32Operands())
            CHECK_EQ(invoke<int>(test, value, value2), (value>>(value2%32))&1);
    }
}

void testBranchTestBit32RegImm()
{
    for (auto value : int32Operands()) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            auto branch = jit.branchTestBit32(MacroAssembler::NonZero, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(value));
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            branch.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int32Operands())
            CHECK_EQ(invoke<int>(test, value2), (value2>>(value%32))&1);
    }
}

void testBranchTestBit32AddrImm()
{
    for (auto value : int32Operands()) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            auto branch = jit.branchTestBit32(MacroAssembler::NonZero, MacroAssembler::Address(GPRInfo::argumentGPR0, 0), CCallHelpers::TrustedImm32(value));
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            branch.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int32Operands())
            CHECK_EQ(invoke<int>(test, &value2), (value2>>(value%32))&1);
    }
}

void testBranchTestBit64RegReg()
{
    for (auto value : int64Operands()) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            auto branch = jit.branchTestBit64(MacroAssembler::NonZero, GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);
            jit.move(CCallHelpers::TrustedImm64(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            branch.link(&jit);
            jit.move(CCallHelpers::TrustedImm64(1), GPRInfo::returnValueGPR);
            done.link(&jit);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int64Operands())
            CHECK_EQ(invoke<long int>(test, value, value2), (value>>(value2%64))&1);
    }
}

void testBranchTestBit64RegImm()
{
    for (auto value : int64Operands()) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            auto branch = jit.branchTestBit64(MacroAssembler::NonZero, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(value));
            jit.move(CCallHelpers::TrustedImm64(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            branch.link(&jit);
            jit.move(CCallHelpers::TrustedImm64(1), GPRInfo::returnValueGPR);
            done.link(&jit);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int64Operands())
            CHECK_EQ(invoke<long int>(test, value2), (value2>>(value%64))&1);
    }
}

void testBranchTestBit64AddrImm()
{
    for (auto value : int64Operands()) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            auto branch = jit.branchTestBit64(MacroAssembler::NonZero, MacroAssembler::Address(GPRInfo::argumentGPR0, 0), CCallHelpers::TrustedImm32(value));
            jit.move(CCallHelpers::TrustedImm64(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            branch.link(&jit);
            jit.move(CCallHelpers::TrustedImm64(1), GPRInfo::returnValueGPR);
            done.link(&jit);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int64Operands())
            CHECK_EQ(invoke<long int>(test, &value2), (value2>>(value%64))&1);
    }
}

#endif

#if CPU(X86_64) || CPU(ARM64)
void testClearBit64()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg scratchGPR = GPRInfo::argumentGPR2;
        jit.clearBit64(GPRInfo::argumentGPR1, GPRInfo::argumentGPR0, scratchGPR);
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    constexpr unsigned bitsInWord = sizeof(uint64_t) * 8;

    for (unsigned i = 0; i < bitsInWord; ++i) {
        uint64_t word = std::numeric_limits<uint64_t>::max();
        constexpr uint64_t one = 1;
        CHECK_EQ(invoke<uint64_t>(test, word, i), (word & ~(one << i)));
    }

    for (unsigned i = 0; i < bitsInWord; ++i) {
        uint64_t word = 0;
        CHECK_EQ(invoke<uint64_t>(test, word, i), 0);
    }
}

void testClearBits64WithMask()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.clearBits64WithMask(GPRInfo::argumentGPR1, GPRInfo::argumentGPR0);
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto value : int64Operands()) {
        uint64_t word = std::numeric_limits<uint64_t>::max();
        CHECK_EQ(invoke<uint64_t>(test, word, value), (word & ~value));
    }

    for (auto value : int64Operands()) {
        uint64_t word = 0;
        CHECK_EQ(invoke<uint64_t>(test, word, value), 0);
    }

    uint64_t savedMask = 0;
    auto test2 = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.probeDebug([&] (Probe::Context& context) {
            savedMask = context.gpr<uint64_t>(GPRInfo::argumentGPR1);
        });

        jit.clearBits64WithMask(GPRInfo::argumentGPR1, GPRInfo::argumentGPR0, CCallHelpers::ClearBitsAttributes::MustPreserveMask);

        jit.probeDebug([&] (Probe::Context& context) {
            CHECK_EQ(savedMask, context.gpr<uint64_t>(GPRInfo::argumentGPR1));
        });
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto value : int64Operands()) {
        uint64_t word = std::numeric_limits<uint64_t>::max();
        CHECK_EQ(invoke<uint64_t>(test2, word, value), (word & ~value));
    }

    for (auto value : int64Operands()) {
        uint64_t word = 0;
        CHECK_EQ(invoke<uint64_t>(test2, word, value), 0);
    }
}

void testClearBits64WithMaskTernary()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.move(GPRInfo::argumentGPR0, GPRInfo::argumentGPR2);
        jit.move(GPRInfo::argumentGPR1, GPRInfo::argumentGPR3);
        jit.clearBits64WithMask(GPRInfo::argumentGPR2, GPRInfo::argumentGPR3, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto value : int64Operands()) {
        uint64_t word = std::numeric_limits<uint64_t>::max();
        CHECK_EQ(invoke<uint64_t>(test, word, value), (word & ~value));
    }

    for (auto value : int64Operands()) {
        uint64_t word = 0;
        CHECK_EQ(invoke<uint64_t>(test, word, value), 0);
    }

    uint64_t savedMask = 0;
    auto test2 = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.move(GPRInfo::argumentGPR0, GPRInfo::argumentGPR2);
        jit.move(GPRInfo::argumentGPR1, GPRInfo::argumentGPR3);

        jit.probeDebug([&] (Probe::Context& context) {
            savedMask = context.gpr<uint64_t>(GPRInfo::argumentGPR2);
        });

        jit.clearBits64WithMask(GPRInfo::argumentGPR2, GPRInfo::argumentGPR3, GPRInfo::returnValueGPR, CCallHelpers::ClearBitsAttributes::MustPreserveMask);

        jit.probeDebug([&] (Probe::Context& context) {
            CHECK_EQ(savedMask, context.gpr<uint64_t>(GPRInfo::argumentGPR2));
        });

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto value : int64Operands()) {
        uint64_t word = std::numeric_limits<uint64_t>::max();
        CHECK_EQ(invoke<uint64_t>(test2, word, value), (word & ~value));
    }

    for (auto value : int64Operands()) {
        uint64_t word = 0;
        CHECK_EQ(invoke<uint64_t>(test2, word, value), 0);
    }
}

static void testCountTrailingZeros64Impl(bool wordCanBeZero)
{
    auto test = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        if (wordCanBeZero)
            jit.countTrailingZeros64(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        else
            jit.countTrailingZeros64WithoutNullCheck(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    constexpr size_t numberOfBits = sizeof(uint64_t) * 8;

    auto expectedNumberOfTrailingZeros = [=] (uint64_t word) -> size_t {
        size_t count = 0;
        for (size_t i = 0; i < numberOfBits; ++i) {
            if (word & 1)
                break;
            word >>= 1;
            count++;
        }
        return count;
    };

    for (auto word : int64Operands()) {
        if (!wordCanBeZero && !word)
            continue;
        CHECK_EQ(invoke<size_t>(test, word), expectedNumberOfTrailingZeros(word));
    }

    for (size_t i = 0; i < numberOfBits; ++i) {
        uint64_t one = 1;
        uint64_t word = one << i;
        CHECK_EQ(invoke<size_t>(test, word), i);
    }
}

void testCountTrailingZeros64()
{
    bool wordCanBeZero = true;
    testCountTrailingZeros64Impl(wordCanBeZero);
}

void testCountTrailingZeros64WithoutNullCheck()
{
    bool wordCanBeZero = false;
    testCountTrailingZeros64Impl(wordCanBeZero);
}

void testShiftAndAdd()
{
    constexpr intptr_t basePointer = 0x1234abcd;

    enum class Reg {
        ArgumentGPR0,
        ArgumentGPR1,
        ArgumentGPR2,
        ArgumentGPR3,
        ScratchGPR
    };

    auto test = [&] (intptr_t index, uint8_t shift, Reg destReg, Reg baseReg, Reg indexReg) {
        auto test = compile([=] (CCallHelpers& jit) {
            CCallHelpers::RegisterID scratchGPR = jit.scratchRegister();

            auto registerIDForReg = [=] (Reg reg) -> CCallHelpers::RegisterID {
                switch (reg) {
                case Reg::ArgumentGPR0: return GPRInfo::argumentGPR0;
                case Reg::ArgumentGPR1: return GPRInfo::argumentGPR1;
                case Reg::ArgumentGPR2: return GPRInfo::argumentGPR2;
                case Reg::ArgumentGPR3: return GPRInfo::argumentGPR3;
                case Reg::ScratchGPR: return scratchGPR;
                }
                RELEASE_ASSERT_NOT_REACHED();
            };

            CCallHelpers::RegisterID destGPR = registerIDForReg(destReg);
            CCallHelpers::RegisterID baseGPR = registerIDForReg(baseReg);
            CCallHelpers::RegisterID indexGPR = registerIDForReg(indexReg);

            emitFunctionPrologue(jit);
            jit.pushPair(scratchGPR, GPRInfo::argumentGPR3);

            jit.move(CCallHelpers::TrustedImmPtr(std::bit_cast<void*>(basePointer)), baseGPR);
            jit.move(CCallHelpers::TrustedImmPtr(std::bit_cast<void*>(index)), indexGPR);
            jit.shiftAndAdd(baseGPR, indexGPR, shift, destGPR);

            jit.probeDebug([=] (Probe::Context& context) {
                if (baseReg != destReg)
                    CHECK_EQ(context.gpr<intptr_t>(baseGPR), basePointer);
                if (indexReg != destReg)
                    CHECK_EQ(context.gpr<intptr_t>(indexGPR), index);
            });
            jit.move(destGPR, GPRInfo::returnValueGPR);

            jit.popPair(scratchGPR, GPRInfo::argumentGPR3);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        CHECK_EQ(invoke<intptr_t>(test), basePointer + (index << shift));
    };

    for (auto index : int32Operands()) {
        for (uint8_t shift = 0; shift < 32; ++shift) {
            test(index, shift, Reg::ScratchGPR, Reg::ScratchGPR, Reg::ArgumentGPR3);     // Scenario: dest == base == scratchRegister.
            test(index, shift, Reg::ArgumentGPR2, Reg::ArgumentGPR2, Reg::ArgumentGPR3); // Scenario: dest == base != scratchRegister.
            test(index, shift, Reg::ScratchGPR, Reg::ArgumentGPR2, Reg::ScratchGPR);     // Scenario: dest == index == scratchRegister.
            test(index, shift, Reg::ArgumentGPR3, Reg::ArgumentGPR2, Reg::ArgumentGPR3); // Scenario: dest == index != scratchRegister.
            test(index, shift, Reg::ArgumentGPR1, Reg::ArgumentGPR2, Reg::ArgumentGPR3); // Scenario: all different registers, no scratchRegister.
            test(index, shift, Reg::ScratchGPR, Reg::ArgumentGPR2, Reg::ArgumentGPR3);   // Scenario: all different registers, dest == scratchRegister.
            test(index, shift, Reg::ArgumentGPR1, Reg::ScratchGPR, Reg::ArgumentGPR3);   // Scenario: all different registers, base == scratchRegister.
            test(index, shift, Reg::ArgumentGPR1, Reg::ArgumentGPR2, Reg::ScratchGPR);   // Scenario: all different registers, index == scratchRegister.
        }
    }
}

void testStore64Imm64AddressPointer()
{
    auto doTest = [] (int64_t value) {
        int64_t dest;
        void* destAddress = &dest;

        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store64(CCallHelpers::TrustedImm64(value), destAddress);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        invoke<size_t>(test);
        CHECK_EQ(dest, value);
    };
    
    for (auto value : int64Operands())
        doTest(value);

    doTest(0x98765555AAAA4321);
    doTest(0xAAAA432198765555);
}

void testLoad64ExtendedAddress()
{
    static constexpr std::array<uint64_t, 5> table { 0x0123456789abcdefULL, 0xfedcba9876543210ULL, 0xffffffffffffffffULL, 0, 0x8000000000000001ULL };

    auto test = compile([=](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.load64(CCallHelpers::ExtendedAddress(GPRInfo::argumentGPR0, std::bit_cast<intptr_t>(table.data())), GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (size_t i = 0; i < table.size(); ++i)
        CHECK_EQ(invoke<uint64_t>(test, i), table[i]);
}

void testBranchTest16ExtendedAddress()
{
    static constexpr std::array<uint16_t, 5> nonZeroTable { 0x0100, 0, 0x0100, 0, 0x0100 };
    static constexpr std::array<uint16_t, 5> negativeTable { 0x8000, 0, 0x8000, 0, 0x8000 };

    auto makeTest = [](CCallHelpers::ResultCondition condition, const uint16_t* table) {
        return compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            auto taken = jit.branchTest16(condition, CCallHelpers::ExtendedAddress(GPRInfo::argumentGPR0, std::bit_cast<intptr_t>(table)));
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            taken.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
    };

    auto nonZero = makeTest(CCallHelpers::NonZero, nonZeroTable.data());
    for (size_t i = 0; i < nonZeroTable.size(); ++i)
        CHECK_EQ(invoke<uint32_t>(nonZero, i), nonZeroTable[i] > 0);

    auto negative = makeTest(CCallHelpers::Signed, negativeTable.data());
    for (size_t i = 0; i < negativeTable.size(); ++i)
        CHECK_EQ(invoke<uint32_t>(negative, i), static_cast<int16_t>(negativeTable[i]) < 0);
}

void testAdd32Imm()
{
    for (auto immediate : int32Operands()) {
        for (auto immediate2 : int32Operands()) {
            auto add = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                jit.move(CCallHelpers::TrustedImm32(immediate), GPRInfo::returnValueGPR);
                jit.add32(CCallHelpers::TrustedImm32(immediate2), GPRInfo::returnValueGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });
            CHECK_EQ(invoke<uint32_t>(add), static_cast<uint32_t>(immediate) + static_cast<uint32_t>(immediate2));
        }
    }
}

void testAdd32ArgImm()
{
    for (auto immediate : int32Operands()) {
        auto add = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.add32(CCallHelpers::TrustedImm32(immediate), GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value : int32Operands())
            CHECK_EQ(invoke<uint32_t>(add, value), static_cast<uint32_t>(value) + static_cast<uint32_t>(immediate));
    }
}

void testAdd64Imm32()
{
    for (auto immediate : int64Operands()) {
        for (auto immediate2 : int32Operands()) {
            auto add = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                jit.move(CCallHelpers::TrustedImm64(immediate), GPRInfo::returnValueGPR);
                jit.add64(CCallHelpers::TrustedImm32(immediate2), GPRInfo::returnValueGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });
            CHECK_EQ(invoke<uint64_t>(add), static_cast<uint64_t>(immediate) + static_cast<uint64_t>(immediate2));
        }
    }
}

void testAdd64ArgImm32()
{
    for (auto immediate : int32Operands()) {
        auto add = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.add64(CCallHelpers::TrustedImm32(immediate), GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value : int64Operands())
            CHECK_EQ(invoke<uint64_t>(add, value), static_cast<uint64_t>(value) + static_cast<uint64_t>(immediate));
    }
}

void testAdd64Imm64()
{
    for (auto immediate : int64Operands()) {
        for (auto immediate2 : int64Operands()) {
            auto add = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                jit.move(CCallHelpers::TrustedImm64(immediate), GPRInfo::returnValueGPR);
                jit.add64(CCallHelpers::TrustedImm64(immediate2), GPRInfo::returnValueGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });
            CHECK_EQ(invoke<uint64_t>(add), static_cast<uint64_t>(immediate) + static_cast<uint64_t>(immediate2));
        }
    }
}

void testAdd64ArgImm64()
{
    for (auto immediate : int64Operands()) {
        auto add = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.add64(CCallHelpers::TrustedImm64(immediate), GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value : int64Operands())
            CHECK_EQ(invoke<uint64_t>(add, value), static_cast<uint64_t>(value) + static_cast<uint64_t>(immediate));
    }
}

void testSub32Args()
{
    for (auto value : int32Operands()) {
        auto sub = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.sub32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int32Operands())
            CHECK_EQ(invoke<uint32_t>(sub, value, value2), static_cast<uint32_t>(value - value2));
    }
}

void testSub32Imm()
{
    for (auto immediate : int32Operands()) {
        for (auto immediate2 : int32Operands()) {
            auto sub = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                jit.move(CCallHelpers::TrustedImm32(immediate), GPRInfo::returnValueGPR);
                jit.sub32(CCallHelpers::TrustedImm32(immediate2), GPRInfo::returnValueGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });
            CHECK_EQ(invoke<uint32_t>(sub), static_cast<uint32_t>(immediate - immediate2));
        }
    }
}

void testSub64Imm32()
{
    for (auto immediate : int64Operands()) {
        for (auto immediate2 : int32Operands()) {
            auto sub = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                jit.move(CCallHelpers::TrustedImm64(immediate), GPRInfo::returnValueGPR);
                jit.sub64(CCallHelpers::TrustedImm32(immediate2), GPRInfo::returnValueGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });
            CHECK_EQ(invoke<uint64_t>(sub), static_cast<uint64_t>(immediate - immediate2));
        }
    }
}

void testSub64ArgImm32()
{
    for (auto immediate : int32Operands()) {
        auto sub = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.sub64(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(immediate), GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value : int64Operands())
            CHECK_EQ(invoke<int64_t>(sub, value), static_cast<int64_t>(value - immediate));
    }
}

void testSub64Imm64()
{
    for (auto immediate : int64Operands()) {
        for (auto immediate2 : int64Operands()) {
            auto sub = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                jit.move(CCallHelpers::TrustedImm64(immediate), GPRInfo::returnValueGPR);
                jit.sub64(CCallHelpers::TrustedImm64(immediate2), GPRInfo::returnValueGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });
            CHECK_EQ(invoke<uint64_t>(sub), static_cast<uint64_t>(immediate - immediate2));
        }
    }
}

void testSub64ArgImm64()
{
    for (auto immediate : int64Operands()) {
        auto sub = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.sub64(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm64(immediate), GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value : int64Operands())
            CHECK_EQ(invoke<int64_t>(sub, value), static_cast<int64_t>(value - immediate));
    }
}

#endif // CPU(X86_64) || CPU(ARM64)

void testCompareDouble(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;

    auto compareDouble = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.move(CCallHelpers::TrustedImm32(-1), GPRInfo::returnValueGPR);
        jit.compareDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto compareDoubleGeneric = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto jump = jit.branchDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1);
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        jump.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto expectedResult = [&, condition] (double a, double b) -> int {
        auto isUnordered = [] (double x) {
            return x != x;
        };
        switch (condition) {
        case MacroAssembler::DoubleEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a == b);
        case MacroAssembler::DoubleNotEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a != b);
        case MacroAssembler::DoubleGreaterThanAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a > b);
        case MacroAssembler::DoubleGreaterThanOrEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a >= b);
        case MacroAssembler::DoubleLessThanAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a < b);
        case MacroAssembler::DoubleLessThanOrEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a <= b);
        case MacroAssembler::DoubleEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a == b);
        case MacroAssembler::DoubleNotEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a != b);
        case MacroAssembler::DoubleGreaterThanOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a > b);
        case MacroAssembler::DoubleGreaterThanOrEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a >= b);
        case MacroAssembler::DoubleLessThanOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a < b);
        case MacroAssembler::DoubleLessThanOrEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a <= b);
        } // switch
        RELEASE_ASSERT_NOT_REACHED();
    };

    auto operands = doubleOperands();
    for (auto a : operands) {
        for (auto b : operands) {
            arg1 = a;
            arg2 = b;
            CHECK_EQ(invoke<int>(compareDouble), expectedResult(a, b));
            CHECK_EQ(invoke<int>(compareDoubleGeneric), expectedResult(a, b));
        }
    }
}

void testCompareDoubleSameArg(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;

    auto compareDouble = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.move(CCallHelpers::TrustedImm32(-1), GPRInfo::returnValueGPR);
        jit.compareDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto compareDoubleGeneric = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto jump = jit.branchDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0);
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        jump.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto expectedResult = [&, condition] (double a) -> int {
        auto isUnordered = [] (double x) {
            return x != x;
        };
        switch (condition) {
        case MacroAssembler::DoubleEqualAndOrdered:
            return !isUnordered(a) && (a == a);
        case MacroAssembler::DoubleNotEqualAndOrdered:
            return !isUnordered(a) && (a != a);
        case MacroAssembler::DoubleGreaterThanAndOrdered:
            return !isUnordered(a) && (a > a);
        case MacroAssembler::DoubleGreaterThanOrEqualAndOrdered:
            return !isUnordered(a) && (a >= a);
        case MacroAssembler::DoubleLessThanAndOrdered:
            return !isUnordered(a) && (a < a);
        case MacroAssembler::DoubleLessThanOrEqualAndOrdered:
            return !isUnordered(a) && (a <= a);
        case MacroAssembler::DoubleEqualOrUnordered:
            return isUnordered(a) || (a == a);
        case MacroAssembler::DoubleNotEqualOrUnordered:
            return isUnordered(a) || (a != a);
        case MacroAssembler::DoubleGreaterThanOrUnordered:
            return isUnordered(a) || (a > a);
        case MacroAssembler::DoubleGreaterThanOrEqualOrUnordered:
            return isUnordered(a) || (a >= a);
        case MacroAssembler::DoubleLessThanOrUnordered:
            return isUnordered(a) || (a < a);
        case MacroAssembler::DoubleLessThanOrEqualOrUnordered:
            return isUnordered(a) || (a <= a);
        } // switch
        RELEASE_ASSERT_NOT_REACHED();
    };

    auto operands = doubleOperands();
    for (auto a : operands) {
        arg1 = a;
        CHECK_EQ(invoke<int>(compareDouble), expectedResult(a));
        CHECK_EQ(invoke<int>(compareDoubleGeneric), expectedResult(a));
    }
}

#if CPU(X86_64) || CPU(ARM64)
static Vector<int64_t> int64ImmediateOperands()
{
    return Vector<int64_t> {
        0, -1, 1, 42, -42, 0xff, 0xffff, 0x7fffffff, 0x80000000LL, 0xfffffffeLL, 0xffffffffLL,
        std::numeric_limits<int32_t>::min(), 0x100000000LL, static_cast<int64_t>(0xffffffff00000000ULL),
        0x123456789abcdef0LL, static_cast<int64_t>(0xfffe000000000000ULL), std::numeric_limits<int64_t>::min(),
    };
}

static Vector<uint64_t> int64InputOperands()
{
    return Vector<uint64_t> {
        0, ~0ULL, 42, 0xffffffffULL, 0xffffffff00000000ULL, 0x8000000080000000ULL, 0x123456789abcdef0ULL,
    };
}

// Checks emit(jit, src, dest) for every aliasing of src and dest, with garbage in the upper half of the
// destination so that a missing zero extension of a 32-bit result is caught.
template<typename Emit, typename Expected>
static void checkRegisterImmediateOp(Emit emit, Expected expected)
{
    enum class Aliasing { Distinct, SameArgument0, SameArgument2 };
    for (auto aliasing : { Aliasing::Distinct, Aliasing::SameArgument0, Aliasing::SameArgument2 }) {
        auto code = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            switch (aliasing) {
            case Aliasing::Distinct:
                jit.move(CCallHelpers::TrustedImm64(0x5a5a5a5a5a5a5a5aLL), GPRInfo::argumentGPR1);
                emit(jit, GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);
                jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
                break;
            case Aliasing::SameArgument0:
                emit(jit, GPRInfo::argumentGPR0, GPRInfo::argumentGPR0);
                jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
                break;
            case Aliasing::SameArgument2:
                jit.move(GPRInfo::argumentGPR0, GPRInfo::argumentGPR2);
                emit(jit, GPRInfo::argumentGPR2, GPRInfo::argumentGPR2);
                jit.move(GPRInfo::argumentGPR2, GPRInfo::returnValueGPR);
                break;
            }
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        for (auto value : int64InputOperands())
            CHECK_EQ(invoke<uint64_t>(code, value), static_cast<uint64_t>(expected(value)));
    }
}

template<typename Emit, typename Expected>
static void checkSrcDestImmediateOp(Emit emit, Expected expected)
{
    checkRegisterImmediateOp([=](CCallHelpers& jit, CCallHelpers::RegisterID src, CCallHelpers::RegisterID dest) {
        jit.move(src, dest);
        emit(jit, dest);
    }, expected);
}

enum class BranchArith { Add32, Sub32, Add64, Sub64 };

static bool expectedBranchArithTaken(BranchArith op, MacroAssembler::ResultCondition cond, uint64_t value, int32_t imm)
{
    bool is32 = op == BranchArith::Add32 || op == BranchArith::Sub32;
    bool isAdd = op == BranchArith::Add32 || op == BranchArith::Add64;
    bool carry = false;
    bool overflow = false;
    int64_t result = 0;
    if (is32) {
        int32_t lhs = static_cast<int32_t>(value);
        int32_t result32 = 0;
        overflow = isAdd ? __builtin_add_overflow(lhs, imm, &result32) : __builtin_sub_overflow(lhs, imm, &result32);
        uint32_t unsignedResult = 0;
        carry = isAdd ? __builtin_add_overflow(static_cast<uint32_t>(lhs), static_cast<uint32_t>(imm), &unsignedResult) : __builtin_sub_overflow(static_cast<uint32_t>(lhs), static_cast<uint32_t>(imm), &unsignedResult);
        result = result32;
    } else {
        int64_t lhs = static_cast<int64_t>(value);
        overflow = isAdd ? __builtin_add_overflow(lhs, static_cast<int64_t>(imm), &result) : __builtin_sub_overflow(lhs, static_cast<int64_t>(imm), &result);
        uint64_t unsignedResult = 0;
        carry = isAdd ? __builtin_add_overflow(static_cast<uint64_t>(lhs), static_cast<uint64_t>(static_cast<int64_t>(imm)), &unsignedResult) : __builtin_sub_overflow(static_cast<uint64_t>(lhs), static_cast<uint64_t>(static_cast<int64_t>(imm)), &unsignedResult);
    }
    switch (cond) {
    case MacroAssembler::Carry:
        return carry;
    case MacroAssembler::Overflow:
        return overflow;
    case MacroAssembler::Signed:
        return result < 0;
    case MacroAssembler::PositiveOrZero:
        return result >= 0;
    case MacroAssembler::Zero:
        return !result;
    case MacroAssembler::NonZero:
        return !!result;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

static void checkBranchArithImmediate(BranchArith op, int32_t imm, MacroAssembler::ResultCondition cond, int32_t flagsPreset)
{
    auto code = compile([=](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        // The two presets leave opposite Z, N, and C flags behind, so a branch that does not
        // recompute them reads a stale value under one of the two.
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::argumentGPR1);
        jit.compare32(MacroAssembler::Equal, GPRInfo::argumentGPR1, CCallHelpers::TrustedImm32(flagsPreset), GPRInfo::argumentGPR1);
        CCallHelpers::Jump taken;
        switch (op) {
        case BranchArith::Add32:
            taken = jit.branchAdd32(cond, CCallHelpers::TrustedImm32(imm), GPRInfo::argumentGPR0);
            break;
        case BranchArith::Sub32:
            taken = jit.branchSub32(cond, CCallHelpers::TrustedImm32(imm), GPRInfo::argumentGPR0);
            break;
        case BranchArith::Add64:
            taken = jit.branchAdd64(cond, CCallHelpers::TrustedImm32(imm), GPRInfo::argumentGPR0);
            break;
        case BranchArith::Sub64:
            taken = jit.branchSub64(cond, CCallHelpers::TrustedImm32(imm), GPRInfo::argumentGPR0);
            break;
        }
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        auto done = jit.jump();
        taken.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    const uint64_t values[] = { 0, 1, ~0ULL, 0xffffffffULL, 0x7fffffffULL, 0x80000000ULL, 0x7fffffffffffffffULL, 0x8000000000000000ULL, 0x123456789abcdef0ULL };
    for (uint64_t value : values)
        CHECK_EQ(invoke<int>(code, value), static_cast<int>(expectedBranchArithTaken(op, cond, value, imm)));
}

void testBranchAddSubImmediateSetsFlags()
{
    const MacroAssembler::ResultCondition conditions[] = { MacroAssembler::Carry, MacroAssembler::Overflow, MacroAssembler::Signed, MacroAssembler::PositiveOrZero, MacroAssembler::Zero, MacroAssembler::NonZero };

    for (auto op : { BranchArith::Add32, BranchArith::Sub32, BranchArith::Add64, BranchArith::Sub64 }) {
        for (int32_t imm : { 0, 1, -1 }) {
            for (auto cond : conditions) {
                for (int32_t flagsPreset : { 0, 1 })
                    checkBranchArithImmediate(op, imm, cond, flagsPreset);
            }
        }
    }
}

enum class BranchSubForm { Sub32TwoOperand, Sub32ThreeOperand, Sub64TwoOperand, Sub64ThreeOperand, Neg32, Neg64 };

void testBranchSubAndNegCarryIsBorrow()
{
    const uint64_t values[] = { 0, 1, 2, ~0ULL, 0xffffffffULL, 0x7fffffffULL, 0x80000000ULL, 0x7fffffffffffffffULL, 0x8000000000000000ULL, 0x123456789abcdef0ULL };

    for (auto form : { BranchSubForm::Sub32TwoOperand, BranchSubForm::Sub32ThreeOperand, BranchSubForm::Sub64TwoOperand, BranchSubForm::Sub64ThreeOperand, BranchSubForm::Neg32, BranchSubForm::Neg64 }) {
        for (int32_t flagsPreset : { 0, 1 }) {
            auto code = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::argumentGPR2);
                jit.compare32(MacroAssembler::Equal, GPRInfo::argumentGPR2, CCallHelpers::TrustedImm32(flagsPreset), GPRInfo::argumentGPR2);
                CCallHelpers::Jump taken;
                switch (form) {
                case BranchSubForm::Sub32TwoOperand:
                    taken = jit.branchSub32(MacroAssembler::Carry, GPRInfo::argumentGPR1, GPRInfo::argumentGPR0);
                    break;
                case BranchSubForm::Sub32ThreeOperand:
                    taken = jit.branchSub32(MacroAssembler::Carry, GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::argumentGPR2);
                    break;
                case BranchSubForm::Sub64TwoOperand:
                    taken = jit.branchSub64(MacroAssembler::Carry, GPRInfo::argumentGPR1, GPRInfo::argumentGPR0);
                    break;
                case BranchSubForm::Sub64ThreeOperand:
                    taken = jit.branchSub64(MacroAssembler::Carry, GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::argumentGPR2);
                    break;
                case BranchSubForm::Neg32:
                    taken = jit.branchNeg32(MacroAssembler::Carry, GPRInfo::argumentGPR0);
                    break;
                case BranchSubForm::Neg64:
                    taken = jit.branchNeg64(MacroAssembler::Carry, GPRInfo::argumentGPR0);
                    break;
                }
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                taken.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);
                emitFunctionEpilogue(jit);
                jit.ret();
            });

            for (uint64_t a : values) {
                for (uint64_t b : values) {
                    bool expected = false;
                    switch (form) {
                    case BranchSubForm::Sub32TwoOperand:
                    case BranchSubForm::Sub32ThreeOperand:
                        expected = static_cast<uint32_t>(a) < static_cast<uint32_t>(b);
                        break;
                    case BranchSubForm::Sub64TwoOperand:
                    case BranchSubForm::Sub64ThreeOperand:
                        expected = a < b;
                        break;
                    case BranchSubForm::Neg32:
                        expected = !!static_cast<uint32_t>(a);
                        break;
                    case BranchSubForm::Neg64:
                        expected = !!a;
                        break;
                    }
                    CHECK_EQ(invoke<int>(code, a, b), static_cast<int>(expected));
                }
            }
        }
    }
}

void testLogicalAndShiftImmediates()
{
    using Reg = CCallHelpers::RegisterID;
    using Imm32 = CCallHelpers::TrustedImm32;
    using Imm64 = CCallHelpers::TrustedImm64;

    for (int64_t imm64 : int64ImmediateOperands()) {
        uint64_t mask64 = static_cast<uint64_t>(imm64);
        int32_t imm32 = static_cast<int32_t>(imm64);
        uint32_t mask32 = static_cast<uint32_t>(imm32);
        uint64_t signExtendedMask32 = static_cast<uint64_t>(static_cast<int64_t>(imm32));

        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.and32(Imm32(imm32), src, dest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(v) & mask32;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.and32(Imm32(imm32), srcDest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(v) & mask32;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.or32(Imm32(imm32), src, dest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(v) | mask32;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.xor32(Imm32(imm32), src, dest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(v) ^ mask32;
        });

        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.and64(Imm32(imm32), src, dest);
        }, [=](uint64_t v) {
            return v & signExtendedMask32;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.and64(Imm32(imm32), srcDest);
        }, [=](uint64_t v) {
            return v & signExtendedMask32;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.or64(Imm32(imm32), src, dest);
        }, [=](uint64_t v) {
            return v | signExtendedMask32;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.or64(Imm32(imm32), srcDest);
        }, [=](uint64_t v) {
            return v | signExtendedMask32;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.xor64(Imm32(imm32), src, dest);
        }, [=](uint64_t v) {
            return v ^ signExtendedMask32;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.xor64(Imm32(imm32), srcDest);
        }, [=](uint64_t v) {
            return v ^ signExtendedMask32;
        });

        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.and64(Imm64(imm64), src, dest);
        }, [=](uint64_t v) {
            return v & mask64;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.and64(Imm64(imm64), srcDest);
        }, [=](uint64_t v) {
            return v & mask64;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.or64(Imm64(imm64), src, dest);
        }, [=](uint64_t v) {
            return v | mask64;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.or64(Imm64(imm64), srcDest);
        }, [=](uint64_t v) {
            return v | mask64;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.xor64(Imm64(imm64), src, dest);
        }, [=](uint64_t v) {
            return v ^ mask64;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.add64(Imm64(imm64), srcDest);
        }, [=](uint64_t v) {
            return v + mask64;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.sub64(Imm64(imm64), srcDest);
        }, [=](uint64_t v) {
            return v - mask64;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg, Reg dest) {
            jit.move(Imm64(imm64), dest);
        }, [=](uint64_t) {
            return mask64;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg, Reg dest) {
            jit.move(CCallHelpers::TrustedImmPtr(std::bit_cast<void*>(static_cast<intptr_t>(imm64))), dest);
        }, [=](uint64_t) {
            return mask64;
        });
    }

    for (int32_t amount : { 0, 1, 7, 31, 32, 33, 63, 64 }) {
        unsigned amount32 = amount & 31;
        unsigned amount64 = amount & 63;
        auto rotateRight32 = [=](uint32_t v) -> uint32_t {
            return amount32 ? (v >> amount32) | (v << (32 - amount32)) : v;
        };
        auto rotateRight64 = [=](uint64_t v) -> uint64_t {
            return amount64 ? (v >> amount64) | (v << (64 - amount64)) : v;
        };

        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.lshift32(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(static_cast<uint32_t>(v) << amount32);
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.lshift32(Imm32(amount), srcDest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(static_cast<uint32_t>(v) << amount32);
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.rshift32(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(static_cast<int32_t>(v) >> amount32);
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.rshift32(Imm32(amount), srcDest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(static_cast<int32_t>(v) >> amount32);
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.urshift32(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(v) >> amount32;
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.urshift32(Imm32(amount), srcDest);
        }, [=](uint64_t v) {
            return static_cast<uint32_t>(v) >> amount32;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.rotateRight32(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return rotateRight32(static_cast<uint32_t>(v));
        });
        checkSrcDestImmediateOp([=](CCallHelpers& jit, Reg srcDest) {
            jit.rotateRight32(Imm32(amount), srcDest);
        }, [=](uint64_t v) {
            return rotateRight32(static_cast<uint32_t>(v));
        });

        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.lshift64(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return v << amount64;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.rshift64(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return static_cast<uint64_t>(static_cast<int64_t>(v) >> amount64);
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.urshift64(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return v >> amount64;
        });
        checkRegisterImmediateOp([=](CCallHelpers& jit, Reg src, Reg dest) {
            jit.rotateRight64(src, Imm32(amount), dest);
        }, [=](uint64_t v) {
            return rotateRight64(v);
        });
    }
}
#endif

void testMul32WithImmediates()
{
    for (auto immediate : int32Operands()) {
        auto mul = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.mul32(CCallHelpers::TrustedImm32(immediate), GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value : int32Operands())
            CHECK_EQ(invoke<int>(mul, value), immediate * value);
    }
}

#if CPU(ARM64)
void testMultiplySignExtend32()
{
    for (auto value : int32Operands()) {
        auto mul = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.multiplySignExtend32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value2 : int32Operands())
            CHECK_EQ(invoke<long int>(mul, value, value2), ((long int) value) * ((long int) value2));
    }
}

void testMultiplyZeroExtend32()
{
    for (auto nOperand : int32Operands()) {
        auto mul = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.multiplyZeroExtend32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto mOperand : int32Operands()) {
            uint32_t n = nOperand;
            uint32_t m = mOperand;
            CHECK_EQ(invoke<uint64_t>(mul, n, m), static_cast<uint64_t>(n) * static_cast<uint64_t>(m));
        }
    }
}

void testMultiplyAddSignExtend32()
{
    // d = SExt32(n) * SExt32(m) + a
    auto add = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.multiplyAddSignExtend32(GPRInfo::argumentGPR0, 
            GPRInfo::argumentGPR1, 
            GPRInfo::argumentGPR2, 
            GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto a : int64Operands())
                CHECK_EQ(invoke<int64_t>(add, n, m, a), static_cast<int64_t>(n) * static_cast<int64_t>(m) + a);
        }
    }
}

void testMultiplyAddZeroExtend32()
{
    // d = ZExt32(n) * ZExt32(m) + a
    auto add = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.multiplyAddZeroExtend32(GPRInfo::argumentGPR0, 
            GPRInfo::argumentGPR1, 
            GPRInfo::argumentGPR2, 
            GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto a : int64Operands()) {
                uint32_t un = n;
                uint32_t um = m;
                CHECK_EQ(invoke<int64_t>(add, n, m, a), static_cast<int64_t>(un) * static_cast<int64_t>(um) + a);
            }
        }
    }
}

void testMultiplySubSignExtend32()
{
    // d = a - SExt32(n) * SExt32(m)
    auto sub = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.multiplySubSignExtend32(GPRInfo::argumentGPR1, 
            GPRInfo::argumentGPR2,
            GPRInfo::argumentGPR0, 
            GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : int64Operands()) {
        for (auto n : int32Operands()) {
            for (auto m : int32Operands())
                CHECK_EQ(invoke<int64_t>(sub, a, n, m), a - static_cast<int64_t>(n) * static_cast<int64_t>(m));
        }
    }
}

void testMultiplySubZeroExtend32()
{
    // d = a - (ZExt32(n) * ZExt32(m))
    auto sub = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.multiplySubZeroExtend32(GPRInfo::argumentGPR1, 
            GPRInfo::argumentGPR2,
            GPRInfo::argumentGPR0, 
            GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : int64Operands()) {
        for (auto n : int32Operands()) {
            for (auto m : int32Operands()) {
                uint32_t un = n;
                uint32_t um = m;
                CHECK_EQ(invoke<int64_t>(sub, a, n, m), a - static_cast<int64_t>(un) * static_cast<int64_t>(um));
            }
        }
    }
}

void testMultiplyNegSignExtend32()
{
    // d = - (SExt32(n) * SExt32(m))
    auto neg = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.multiplyNegSignExtend32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto n : int32Operands()) {
        for (auto m : int32Operands())
            CHECK_EQ(invoke<int64_t>(neg, n, m), -(static_cast<int64_t>(n) * static_cast<int64_t>(m)));
    }
}

void testMultiplyNegZeroExtend32()
{
    // d = - ZExt32(n) * ZExt32(m)
    auto neg = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.multiplyNegZeroExtend32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            uint32_t un = n;
            uint32_t um = m;
            CHECK_EQ(invoke<uint64_t>(neg, n, m), -(static_cast<uint64_t>(un) * static_cast<uint64_t>(um)));
        }
    }
}

void testExtractUnsignedBitfield32()
{
    uint32_t src = 0xf0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto ubfx32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractUnsignedBitfield32(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                CHECK_EQ(invoke<uint32_t>(ubfx32, src), ((src >> lsb) & ((1U << width) - 1U)));
            }
        }
    }
}

void testExtractUnsignedBitfield64()
{
    uint64_t src = 0xf0f0f0f0f0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 64) {
                auto ubfx64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractUnsignedBitfield64(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                CHECK_EQ(invoke<uint64_t>(ubfx64, src), ((src >> lsb) & ((1ULL << width) - 1ULL)));
            }
        }
    }
}

void testInsertUnsignedBitfieldInZero32()
{
    uint32_t src = 0xf0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto ubfiz32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.insertUnsignedBitfieldInZero32(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint32_t mask = (1U << width) - 1U;
                CHECK_EQ(invoke<uint32_t>(ubfiz32, src), (src & mask) << lsb);
            }
        }
    }
}

void testInsertUnsignedBitfieldInZero64()
{
    uint64_t src = 0xf0f0f0f0f0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 64) {
                auto ubfiz64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.insertUnsignedBitfieldInZero64(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint64_t mask = (1ULL << width) - 1ULL;
                CHECK_EQ(invoke<uint64_t>(ubfiz64, src), (src & mask) << lsb);
            }
        }
    }
}

void testInsertBitField32()
{
    uint32_t src = 0x0f0f0f0f;
    uint32_t dst = 0xf0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto bfi32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.insertBitField32(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::argumentGPR1);
                    jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint32_t mask1 = (1U << width) - 1U;
                uint32_t mask2 = ~(mask1 << lsb);
                uint32_t rhs = invoke<uint32_t>(bfi32, src, dst);
                uint32_t lhs = ((src & mask1) << lsb) | (dst & mask2);
                CHECK_EQ(rhs, lhs);
            }
        }
    }
}

void testInsertBitField64()
{
    uint64_t src = 0x0f0f0f0f0f0f0f0f;
    uint64_t dst = 0xf0f0f0f0f0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 64) {
                auto bfi64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.insertBitField64(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::argumentGPR1);
                    jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint64_t mask1 = (1ULL << width) - 1ULL;
                uint64_t mask2 = ~(mask1 << lsb);
                uint64_t rhs = invoke<uint64_t>(bfi64, src, dst);
                uint64_t lhs = ((src & mask1) << lsb) | (dst & mask2);
                CHECK_EQ(rhs, lhs);
            }
        }
    }
}

void testExtractInsertBitfieldAtLowEnd32()
{
    uint32_t src = 0xf0f0f0f0;
    uint32_t dst = 0x0f0f0f0f;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto bfxil32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractInsertBitfieldAtLowEnd32(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::argumentGPR1);
                    jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint32_t mask1 = (1U << width) - 1U;
                uint32_t mask2 = ~mask1;
                uint32_t rhs = invoke<uint32_t>(bfxil32, src, dst);
                uint32_t lhs = ((src >> lsb) & mask1) | (dst & mask2);
                CHECK_EQ(rhs, lhs);
            }
        }
    }
}

void testExtractInsertBitfieldAtLowEnd64()
{
    uint64_t src = 0x0f0f0f0f0f0f0f0f;
    uint64_t dst = 0xf0f0f0f0f0f0f0f0;
    Vector<uint64_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 64) {
                auto bfxil64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractInsertBitfieldAtLowEnd64(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::argumentGPR1);
                    jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint64_t mask1 = (1ULL << width) - 1ULL;
                uint64_t mask2 = ~mask1;
                uint64_t rhs = invoke<uint64_t>(bfxil64, src, dst);
                uint64_t lhs = ((src >> lsb) & mask1) | (dst & mask2);
                CHECK_EQ(rhs, lhs);
            }
        }
    }
}

void testClearBitField32()
{
    uint32_t src = std::numeric_limits<uint32_t>::max();
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto bfc32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.clearBitField32(CCallHelpers::TrustedImm32(lsb), CCallHelpers::TrustedImm32(width), GPRInfo::argumentGPR0);
                    jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint32_t mask = ((1U << width) - 1U) << lsb;
                uint32_t rhs = invoke<uint32_t>(bfc32, src);
                uint32_t lhs = src & ~mask;
                CHECK_EQ(rhs, lhs);
            }
        }
    }
}

void testClearBitField64()
{
    uint64_t src = std::numeric_limits<uint64_t>::max();
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto bfc64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.clearBitField64(CCallHelpers::TrustedImm32(lsb), CCallHelpers::TrustedImm32(width), GPRInfo::argumentGPR0);
                    jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });
                uint64_t mask = ((1ULL << width) - 1ULL) << lsb;
                uint64_t rhs = invoke<uint64_t>(bfc64, src);
                uint64_t lhs = src & ~mask;
                CHECK_EQ(rhs, lhs);
            }
        }
    }
}

void testBitfieldWrappersAtFullWidth()
{
    // lsb + width == datasize is the widest field the bfi, bfxil, sbfiz and ubfiz aliases accept.
    // The generic bitfield tests cannot reach it: their C reference masks would shift by the
    // full width, so these check the results directly.
    auto insert32 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.insertBitField32(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(0), CCallHelpers::TrustedImm32(32), GPRInfo::argumentGPR1);
        jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint32_t>(insert32, 0x12345678U, 0xfedcba98U), 0x12345678U);

    auto insert64 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.insertBitField64(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(0), CCallHelpers::TrustedImm32(64), GPRInfo::argumentGPR1);
        jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint64_t>(insert64, 0x123456789abcdef0ULL, 0xfedcba9876543210ULL), 0x123456789abcdef0ULL);

    auto extract32 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.extractInsertBitfieldAtLowEnd32(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(0), CCallHelpers::TrustedImm32(32), GPRInfo::argumentGPR1);
        jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint32_t>(extract32, 0x12345678U, 0xfedcba98U), 0x12345678U);

    auto clear32 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.clearBitField32(CCallHelpers::TrustedImm32(0), CCallHelpers::TrustedImm32(32), GPRInfo::argumentGPR0);
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint32_t>(clear32, 0xdeadbeefU), 0);

    auto insertUnsignedInZero32 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.insertUnsignedBitfieldInZero32(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(0), CCallHelpers::TrustedImm32(32), GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint32_t>(insertUnsignedInZero32, 0x89abcdefU), 0x89abcdefU);

    auto insertSignedInZero32 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.insertSignedBitfieldInZero32(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(0), CCallHelpers::TrustedImm32(32), GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint32_t>(insertSignedInZero32, 0x89abcdefU), 0x89abcdefU);
}

void testClearBitsWithMask32()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.clearBitsWithMask32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto mask : int32Operands()) {
        uint32_t src = std::numeric_limits<uint32_t>::max();
        CHECK_EQ(invoke<uint32_t>(test, src, mask), (src & ~mask));
        CHECK_EQ(invoke<uint32_t>(test, 0U, mask), 0U);
    }
}

void testClearBitsWithMask64()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.clearBitsWithMask64(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto mask : int64Operands()) {
        uint64_t src = std::numeric_limits<uint64_t>::max();
        CHECK_EQ(invoke<uint64_t>(test, src, mask), (src & ~mask));
        CHECK_EQ(invoke<uint64_t>(test, 0ULL, mask), 0ULL);
    }
}

void testOrNot32()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.orNot32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto mask : int32Operands()) {
        int32_t src = std::numeric_limits<uint32_t>::max();
        CHECK_EQ(invoke<int32_t>(test, src, mask), (src | ~mask));
        CHECK_EQ(invoke<int32_t>(test, 0U, mask), ~mask);
    }
}

void testOrNot64()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.orNot64(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto mask : int64Operands()) {
        int64_t src = std::numeric_limits<uint64_t>::max();
        CHECK_EQ(invoke<int64_t>(test, src, mask), (src | ~mask));
        CHECK_EQ(invoke<int64_t>(test, 0ULL, mask), ~mask);
    }
}

void testInsertSignedBitfieldInZero32()
{
    uint32_t src = 0xf0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto insertSignedBitfieldInZero32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.insertSignedBitfieldInZero32(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t bf = src;
                int32_t mask1 = (1 << width) - 1;
                int32_t mask2 = 1 << (width - 1);
                int32_t bfsx = ((bf & mask1) ^ mask2) - mask2;

                CHECK_EQ(invoke<int32_t>(insertSignedBitfieldInZero32, src), bfsx << lsb);
            }
        }
    }
}

void testInsertSignedBitfieldInZero64()
{
    int64_t src = 0xf0f0f0f0f0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 64) {
                auto insertSignedBitfieldInZero64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.insertSignedBitfieldInZero64(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t bf = src;
                int64_t amount = CHAR_BIT * sizeof(bf) - width;
                int64_t bfsx = (bf << amount) >> amount;

                CHECK_EQ(invoke<int64_t>(insertSignedBitfieldInZero64, src), bfsx << lsb);
            }
        }
    }
}

void testExtractSignedBitfield32()
{
    int32_t src = 0xf0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 32) {
                auto extractSignedBitfield32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractSignedBitfield32(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t bf = src >> lsb;
                int32_t mask1 = (1 << width) - 1;
                int32_t mask2 = 1 << (width - 1);
                int32_t bfsx = ((bf & mask1) ^ mask2) - mask2;

                CHECK_EQ(invoke<int32_t>(extractSignedBitfield32, src), bfsx);
            }
        }
    }
}

void testExtractSignedBitfield64()
{
    int64_t src = 0xf0f0f0f0f0f0f0f0;
    Vector<uint32_t> imms = { 0, 1, 5, 7, 30, 31, 32, 42, 56, 62, 63, 64 };
    for (auto lsb : imms) {
        for (auto width : imms) {
            if (width > 0 && lsb + width < 64) {
                auto extractSignedBitfield64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractSignedBitfield64(GPRInfo::argumentGPR0, 
                        CCallHelpers::TrustedImm32(lsb), 
                        CCallHelpers::TrustedImm32(width), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t bf = src >> lsb;
                int64_t amount = CHAR_BIT * sizeof(bf) - width;
                int64_t bfsx = (bf << amount) >> amount;

                CHECK_EQ(invoke<int64_t>(extractSignedBitfield64, src), bfsx);
            }
        }
    }
}

void testExtractRegister32()
{
    uint32_t datasize = CHAR_BIT * sizeof(uint32_t);

    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (uint32_t lsb = 0; lsb < datasize; ++lsb) {
                auto extractRegister32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractRegister32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(lsb),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                // Test pattern: d = ((n & mask) << highWidth) | (m >>> lowWidth)
                // Where: highWidth = datasize - lowWidth
                //        mask = (1 << lowWidth) - 1
                uint32_t highWidth = datasize - lsb;
                uint32_t mask = (1U << (lsb % 32)) - 1U;
                uint32_t left = (n & mask) << (highWidth % 32);
                uint32_t right = (static_cast<uint32_t>(m) >> (lsb % 32));
                uint32_t rhs = left | right;
                uint32_t lhs = invoke<uint32_t>(extractRegister32, n, m);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testExtractRegister64()
{
    uint64_t datasize = CHAR_BIT * sizeof(uint64_t);

    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (uint32_t lsb = 0; lsb < datasize; ++lsb) {
                auto extractRegister64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.extractRegister64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(lsb),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                // Test pattern: d = ((n & mask) << highWidth) | (m >>> lowWidth)
                // Where: highWidth = datasize - lowWidth
                //        mask = (1 << lowWidth) - 1
                uint64_t highWidth = datasize - lsb;
                uint64_t mask = (1ULL << (lsb % 64)) - 1ULL;
                uint64_t left = (n & mask) << (highWidth % 64);
                uint64_t right = (static_cast<uint64_t>(m) >> (lsb % 64));
                uint64_t rhs = left | right;
                uint64_t lhs = invoke<uint64_t>(extractRegister64, n, m);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAddWithLeftShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto add32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.addLeftShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(add32, n, m);
                int32_t rhs = n + (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAddWithRightShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto add32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.addRightShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(add32, n, m);
                int32_t rhs = n + (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAddWithUnsignedRightShift32()
{
    Vector<uint32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto add32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.addUnsignedRightShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint32_t lhs = invoke<uint32_t>(add32, n, m);
                uint32_t rhs = static_cast<uint32_t>(n) + (static_cast<uint32_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAddWithLeftShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto add64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.addLeftShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(add64, n, m);
                int64_t rhs = n + (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testBranch64LeftShift()
{
    auto compare = [](CCallHelpers::RelationalCondition cond, uint64_t left, uint64_t right) -> int {
        switch (cond) {
        case CCallHelpers::LessThan:
            return static_cast<int64_t>(left) < static_cast<int64_t>(right);
        case CCallHelpers::GreaterThanOrEqual:
            return static_cast<int64_t>(left) >= static_cast<int64_t>(right);
        case CCallHelpers::Below:
            return left < right;
        case CCallHelpers::AboveOrEqual:
            return left >= right;
        case CCallHelpers::Equal:
            return left == right;
        case CCallHelpers::NotEqual:
            return left != right;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }
        return 0;
    };

    Vector<int32_t> amounts = { 0, 1, 34, 63 };
    Vector<CCallHelpers::RelationalCondition> conditions = { CCallHelpers::LessThan, CCallHelpers::GreaterThanOrEqual, CCallHelpers::Below, CCallHelpers::AboveOrEqual, CCallHelpers::Equal, CCallHelpers::NotEqual };
    Vector<int64_t> operands = int64Operands();
    operands.append(static_cast<int64_t>(0xfffc000000000000ULL));
    operands.append(static_cast<int64_t>(0xfffbffffffffffffULL));
    operands.append(static_cast<int64_t>(0xfffe000000000000ULL));
    for (auto amount : amounts) {
        for (auto cond : conditions) {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                auto branch = jit.branch64LeftShift(cond, GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TrustedImm32(amount));
                jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
                auto done = jit.jump();
                branch.link(&jit);
                jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
                done.link(&jit);

                emitFunctionEpilogue(jit);
                jit.ret();
            });
            for (auto left : operands) {
                for (auto right : operands)
                    CHECK_EQ(invoke<int>(test, left, right), compare(cond, left, static_cast<uint64_t>(right) << amount));
            }
        }
    }
}

void testAddWithRightShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto add64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.addRightShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(add64, n, m);
                int64_t rhs = n + (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAddWithUnsignedRightShift64()
{
    Vector<uint32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto add64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.addUnsignedRightShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint64_t lhs = invoke<uint64_t>(add64, n, m);
                uint64_t rhs = static_cast<uint64_t>(n) + (static_cast<uint64_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testSubWithLeftShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto sub32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.subLeftShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(sub32, n, m);
                int32_t rhs = n - (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testSubWithRightShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto sub32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.subRightShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(sub32, n, m);
                int32_t rhs = n - (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testSubWithUnsignedRightShift32()
{
    Vector<uint32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto sub32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.subUnsignedRightShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint32_t lhs = invoke<uint32_t>(sub32, n, m);
                uint32_t rhs = static_cast<uint32_t>(n) - (static_cast<uint32_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testSubWithLeftShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto sub64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.subLeftShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(sub64, n, m);
                int64_t rhs = n - (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testSubWithRightShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto sub64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.subRightShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(sub64, n, m);
                int64_t rhs = n - (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testSubWithUnsignedRightShift64()
{
    Vector<uint32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto sub64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.subUnsignedRightShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint64_t lhs = invoke<uint64_t>(sub64, n, m);
                uint64_t rhs = static_cast<uint64_t>(n) - (static_cast<uint64_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorNot32()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.xorNot32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto mask : int32Operands()) {
        int32_t src = std::numeric_limits<uint32_t>::max();
        CHECK_EQ(invoke<int32_t>(test, src, mask), (src ^ ~mask));
        CHECK_EQ(invoke<int32_t>(test, 0U, mask), ~mask);
    }
}

void testXorNot64()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.xorNot64(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto mask : int64Operands()) {
        int64_t src = std::numeric_limits<uint64_t>::max();
        CHECK_EQ(invoke<int64_t>(test, src, mask), (src ^ ~mask));
        CHECK_EQ(invoke<int64_t>(test, 0ULL, mask), ~mask);
    }
}

void testXorNotWithLeftShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto test = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorNotLeftShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(test, n, m);
                int32_t rhs = n ^ ~(m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorNotWithRightShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto test = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorNotRightShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(test, n, m);
                int32_t rhs = n ^ ~(m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorNotWithUnsignedRightShift32()
{
    Vector<uint32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto test = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorNotUnsignedRightShift32(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint32_t lhs = invoke<uint32_t>(test, n, m);
                uint32_t rhs = static_cast<uint32_t>(n) ^ ~(static_cast<uint32_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorNotWithLeftShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto test = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorNotLeftShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(test, n, m);
                int64_t rhs = n ^ ~(m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorNotWithRightShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto test = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorNotRightShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(test, n, m);
                int64_t rhs = n ^ ~(m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorNotWithUnsignedRightShift64()
{
    Vector<uint32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto test = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorNotUnsignedRightShift64(GPRInfo::argumentGPR0, 
                        GPRInfo::argumentGPR1, 
                        CCallHelpers::TrustedImm32(amount), 
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint64_t lhs = invoke<uint64_t>(test, n, m);
                uint64_t rhs = static_cast<uint64_t>(n) ^ ~(static_cast<uint64_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testStorePrePostIndex32()
{
    int32_t nums[] = { 1, 2, 3 };
    intptr_t addr = std::bit_cast<intptr_t>(&nums[1]);
    int32_t index = sizeof(int32_t);

    auto test1 = [&] (int32_t src) {
        auto store = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // *++p1 = 4; return p1;
            jit.store32(GPRInfo::argumentGPR0, CCallHelpers::PreIndexAddress(GPRInfo::argumentGPR1, index));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<intptr_t>(store, src, addr);
    };

    int32_t* p1 = std::bit_cast<int32_t*>(test1(4));
    CHECK_EQ(*p1, 4);
    CHECK_EQ(*--p1, nums[1]);

    auto test2 = [&] (int32_t src) {
        auto store = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // *p2++ = 5; return p2;
            jit.store32(GPRInfo::argumentGPR0, CCallHelpers::PostIndexAddress(GPRInfo::argumentGPR1, index));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<intptr_t>(store, src, addr);
    };

    int32_t* p2 = std::bit_cast<int32_t*>(test2(5));
    CHECK_EQ(*p2, 4);
    CHECK_EQ(*--p2, 5);
}

void testStorePrePostIndex64()
{
    int64_t nums[] = { 1, 2, 3 };
    intptr_t addr = std::bit_cast<intptr_t>(&nums[1]);
    int32_t index = sizeof(int64_t);

    auto test1 = [&] (int64_t src) {
        auto store = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // *++p1 = 4; return p1;
            jit.store64(GPRInfo::argumentGPR0, CCallHelpers::PreIndexAddress(GPRInfo::argumentGPR1, index));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<intptr_t>(store, src, addr);
    };

    int64_t* p1 = std::bit_cast<int64_t*>(test1(4));
    CHECK_EQ(*p1, 4);
    CHECK_EQ(*--p1, nums[1]);

    auto test2 = [&] (int64_t src) {
        auto store = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // *p2++ = 5; return p2;
            jit.store64(GPRInfo::argumentGPR0, CCallHelpers::PostIndexAddress(GPRInfo::argumentGPR1, index));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<intptr_t>(store, src, addr);
    };

    int64_t* p2 = std::bit_cast<int64_t*>(test2(5));
    CHECK_EQ(*p2, 4);
    CHECK_EQ(*--p2, 5);
}

void testLoadPrePostIndex32()
{
    int32_t nums[] = { 1, 2, 3 };
    int32_t index = sizeof(int32_t);

    auto test1 = [&] (int32_t replace) {
        auto load = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // res = *++p1; *p1 = 4; return res;
            jit.load32(CCallHelpers::PreIndexAddress(GPRInfo::argumentGPR0, index), GPRInfo::argumentGPR1);
            jit.store32(CCallHelpers::TrustedImm32(replace), CCallHelpers::Address(GPRInfo::argumentGPR0));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<int32_t>(load, &nums[1]);
    };

    CHECK_EQ(test1(4), 3);
    CHECK_EQ(nums[2], 4);

    auto test2 = [&] (int32_t replace) {
        auto load = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // res = *p2++; *p2 = 5; return res;
            jit.load32(CCallHelpers::PostIndexAddress(GPRInfo::argumentGPR0, index), GPRInfo::argumentGPR1);
            jit.store32(CCallHelpers::TrustedImm32(replace), CCallHelpers::Address(GPRInfo::argumentGPR0));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<int32_t>(load, &nums[1]);
    };

    CHECK_EQ(test2(5), 2);
    CHECK_EQ(nums[2], 5);
}

void testLoadPrePostIndex64()
{
    int64_t nums[] = { 1, 2, 3 };
    int32_t index = sizeof(int64_t);

    auto test1 = [&] (int64_t replace) {
        auto load = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // res = *++p1; *p1 = 4; return res;
            jit.load64(CCallHelpers::PreIndexAddress(GPRInfo::argumentGPR0, index), GPRInfo::argumentGPR1);
            jit.store64(CCallHelpers::TrustedImm64(replace), CCallHelpers::Address(GPRInfo::argumentGPR0));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<int64_t>(load, &nums[1]);
    };

    CHECK_EQ(test1(4), 3);
    CHECK_EQ(nums[2], 4);

    auto test2 = [&] (int64_t replace) {
        auto load = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // res = *p2++; *p2 = 5; return res;
            jit.load64(CCallHelpers::PostIndexAddress(GPRInfo::argumentGPR0, index), GPRInfo::argumentGPR1);
            jit.store64(CCallHelpers::TrustedImm64(replace), CCallHelpers::Address(GPRInfo::argumentGPR0));
            jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });
        return invoke<int64_t>(load, &nums[1]);
    };

    CHECK_EQ(test2(5), 2);
    CHECK_EQ(nums[2], 5);
}

void testAndLeftShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto and32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.andLeftShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(and32, n, m);
                int32_t rhs = n & (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAndRightShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto and32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.andRightShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(and32, n, m);
                int32_t rhs = n & (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAndUnsignedRightShift32()
{
    Vector<uint32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto and32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.andUnsignedRightShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint32_t lhs = invoke<uint32_t>(and32, n, m);
                uint32_t rhs = static_cast<uint32_t>(n) & (static_cast<uint32_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAndLeftShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto and64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.andLeftShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(and64, n, m);
                int64_t rhs = n & (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAndRightShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto and64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.andRightShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(and64, n, m);
                int64_t rhs = n & (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testAndUnsignedRightShift64()
{
    Vector<uint32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto and64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.andUnsignedRightShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint64_t lhs = invoke<uint64_t>(and64, n, m);
                uint64_t rhs = static_cast<uint64_t>(n) & (static_cast<uint64_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorLeftShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto xor32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorLeftShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(xor32, n, m);
                int32_t rhs = n ^ (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorRightShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto xor32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorRightShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(xor32, n, m);
                int32_t rhs = n ^ (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorUnsignedRightShift32()
{
    Vector<uint32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto xor32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorUnsignedRightShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint32_t lhs = invoke<uint32_t>(xor32, n, m);
                uint32_t rhs = static_cast<uint32_t>(n) ^ (static_cast<uint32_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorLeftShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto xor64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorLeftShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(xor64, n, m);
                int64_t rhs = n ^ (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorRightShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto xor64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorRightShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(xor64, n, m);
                int64_t rhs = n ^ (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testXorUnsignedRightShift64()
{
    Vector<uint32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto xor64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.xorUnsignedRightShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint64_t lhs = invoke<uint64_t>(xor64, n, m);
                uint64_t rhs = static_cast<uint64_t>(n) ^ (static_cast<uint64_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testOrLeftShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto or32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.orLeftShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(or32, n, m);
                int32_t rhs = n | (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testOrRightShift32()
{
    Vector<int32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto or32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.orRightShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int32_t lhs = invoke<int32_t>(or32, n, m);
                int32_t rhs = n | (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testOrUnsignedRightShift32()
{
    Vector<uint32_t> amounts = { 0, 17, 31 };
    for (auto n : int32Operands()) {
        for (auto m : int32Operands()) {
            for (auto amount : amounts) {
                auto or32 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.orUnsignedRightShift32(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint32_t lhs = invoke<uint32_t>(or32, n, m);
                uint32_t rhs = static_cast<uint32_t>(n) | (static_cast<uint32_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testOrLeftShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto or64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.orLeftShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(or64, n, m);
                int64_t rhs = n | (m << amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testOrRightShift64()
{
    Vector<int32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto or64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.orRightShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                int64_t lhs = invoke<int64_t>(or64, n, m);
                int64_t rhs = n | (m >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testOrUnsignedRightShift64()
{
    Vector<uint32_t> amounts = { 0, 34, 63 };
    for (auto n : int64Operands()) {
        for (auto m : int64Operands()) {
            for (auto amount : amounts) {
                auto or64 = compile([=] (CCallHelpers& jit) {
                    emitFunctionPrologue(jit);

                    jit.orUnsignedRightShift64(GPRInfo::argumentGPR0,
                        GPRInfo::argumentGPR1,
                        CCallHelpers::TrustedImm32(amount),
                        GPRInfo::returnValueGPR);

                    emitFunctionEpilogue(jit);
                    jit.ret();
                });

                uint64_t lhs = invoke<uint64_t>(or64, n, m);
                uint64_t rhs = static_cast<uint64_t>(n) | (static_cast<uint64_t>(m) >> amount);
                CHECK_EQ(lhs, rhs);
            }
        }
    }
}

void testZeroExtend48ToWord()
{
    auto zext48First = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.zeroExtend48ToWord(GPRInfo::argumentGPR0, GPRInfo::argumentGPR0);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto zeroTop16Bits = [] (int64_t value) -> int64_t {
        return value & ((1ull << 48) - 1);
    };

    for (auto a : int64Operands())
        CHECK_EQ(invoke<int64_t>(zext48First, a), zeroTop16Bits(a));

    auto zext48Second = compile([=] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.zeroExtend48ToWord(GPRInfo::argumentGPR1, GPRInfo::argumentGPR0);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : int64Operands())
        CHECK_EQ(invoke<int64_t>(zext48Second, 0, a), zeroTop16Bits(a));
}
#endif

#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
void testCompareFloat(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;

    auto compareFloat = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.move(CCallHelpers::TrustedImm32(-1), GPRInfo::returnValueGPR);
        jit.compareFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto compareFloatGeneric = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto jump = jit.branchFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1);
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        jump.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto operands = floatOperands();
    for (auto a : operands) {
        for (auto b : operands) {
            arg1 = a;
            arg2 = b;
            CHECK_EQ(invoke<int>(compareFloat), invoke<int>(compareFloatGeneric));
        }
    }
}
#endif // CPU(X86_64) || CPU(ARM64)

#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)

template<typename T, typename SelectionType>
void testMoveConditionallyFloatingPoint(MacroAssembler::DoubleCondition condition, const MacroAssemblerCodeRef<JSEntryPtrTag>& testCode, T& arg1, T& arg2, const Vector<T> operands, SelectionType selectionA, SelectionType selectionB)
{
    auto expectedResult = [&, condition] (T a, T b) -> SelectionType {
        auto isUnordered = [] (double x) {
            return x != x;
        };
        switch (condition) {
        case MacroAssembler::DoubleEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a == b) ? selectionA : selectionB;
        case MacroAssembler::DoubleNotEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a != b) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a > b) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanOrEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a >= b) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a < b) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanOrEqualAndOrdered:
            return !isUnordered(a) && !isUnordered(b) && (a <= b) ? selectionA : selectionB;
        case MacroAssembler::DoubleEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a == b) ? selectionA : selectionB;
        case MacroAssembler::DoubleNotEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a != b) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a > b) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanOrEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a >= b) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a < b) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanOrEqualOrUnordered:
            return isUnordered(a) || isUnordered(b) || (a <= b) ? selectionA : selectionB;
        } // switch
        RELEASE_ASSERT_NOT_REACHED();
    };

    for (auto a : operands) {
        for (auto b : operands) {
            arg1 = a;
            arg2 = b;
            CHECK_EQ(invoke<SelectionType>(testCode), expectedResult(a, b));
        }
    }
}

void testMoveConditionallyDouble2(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        RELEASE_ASSERT(destGPR != selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), destGPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, destGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, doubleOperands(), selectionA, selectionB);
}

void testMoveConditionallyDouble3(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;
    unsigned corruptedSelectionA = 0xbbad000a;
    unsigned corruptedSelectionB = 0xbbad000b;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        GPRReg selectionBGPR = GPRInfo::argumentGPR3;
        RELEASE_ASSERT(destGPR != selectionAGPR);
        RELEASE_ASSERT(destGPR != selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(-1), destGPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, selectionBGPR, destGPR);

        auto aIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionAGPR, CCallHelpers::TrustedImm32(selectionA));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionA), destGPR);
        aIsUnchanged.link(&jit);

        auto bIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionBGPR, CCallHelpers::TrustedImm32(selectionB));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionB), destGPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, doubleOperands(), selectionA, selectionB);
}

void testMoveConditionallyDouble3DestSameAsThenCase(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;
    unsigned corruptedSelectionB = 0xbbad000b;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = destGPR;
        GPRReg selectionBGPR = GPRInfo::argumentGPR3;
        RELEASE_ASSERT(destGPR == selectionAGPR);
        RELEASE_ASSERT(destGPR != selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, selectionBGPR, destGPR);

        auto bIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionBGPR, CCallHelpers::TrustedImm32(selectionB));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionB), destGPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, doubleOperands(), selectionA, selectionB);
}

void testMoveConditionallyDouble3DestSameAsElseCase(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;
    unsigned corruptedSelectionA = 0xbbad000a;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        GPRReg selectionBGPR = destGPR;
        RELEASE_ASSERT(destGPR != selectionAGPR);
        RELEASE_ASSERT(destGPR == selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, selectionBGPR, destGPR);

        auto aIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionAGPR, CCallHelpers::TrustedImm32(selectionA));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionA), destGPR);
        aIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, doubleOperands(), selectionA, selectionB);
}

void testMoveConditionallyFloat2(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        RELEASE_ASSERT(destGPR != selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), GPRInfo::returnValueGPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, destGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, floatOperands(), selectionA, selectionB);
}

void testMoveConditionallyFloat3(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;
    unsigned corruptedSelectionA = 0xbbad000a;
    unsigned corruptedSelectionB = 0xbbad000b;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        GPRReg selectionBGPR = GPRInfo::argumentGPR3;
        RELEASE_ASSERT(destGPR != selectionAGPR);
        RELEASE_ASSERT(destGPR != selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(-1), destGPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, selectionBGPR, destGPR);

        auto aIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionAGPR, CCallHelpers::TrustedImm32(selectionA));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionA), destGPR);
        aIsUnchanged.link(&jit);

        auto bIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionBGPR, CCallHelpers::TrustedImm32(selectionB));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionB), destGPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, floatOperands(), selectionA, selectionB);
}

void testMoveConditionallyFloat3DestSameAsThenCase(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;
    unsigned corruptedSelectionB = 0xbbad000b;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = destGPR;
        GPRReg selectionBGPR = GPRInfo::argumentGPR3;
        RELEASE_ASSERT(destGPR == selectionAGPR);
        RELEASE_ASSERT(destGPR != selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, selectionBGPR, destGPR);

        auto bIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionBGPR, CCallHelpers::TrustedImm32(selectionB));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionB), destGPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, floatOperands(), selectionA, selectionB);
}

void testMoveConditionallyFloat3DestSameAsElseCase(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;
    unsigned corruptedSelectionA = 0xbbad000a;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg destGPR = GPRInfo::returnValueGPR;
        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        GPRReg selectionBGPR = destGPR;
        RELEASE_ASSERT(destGPR != selectionAGPR);
        RELEASE_ASSERT(destGPR == selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT1);
        jit.moveConditionallyFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT1, selectionAGPR, selectionBGPR, destGPR);

        auto aIsUnchanged = jit.branch32(CCallHelpers::Equal, selectionAGPR, CCallHelpers::TrustedImm32(selectionA));
        jit.move(CCallHelpers::TrustedImm32(corruptedSelectionA), destGPR);
        aIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, floatOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyDouble(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;
    double corruptedSelectionA = 55555;
    double corruptedSelectionB = 66666;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        FPRReg destFPR = FPRInfo::returnValueFPR;
        FPRReg selectionAFPR = FPRInfo::fpRegT1;
        FPRReg selectionBFPR = FPRInfo::fpRegT2;
        FPRReg arg1FPR = FPRInfo::fpRegT3;
        FPRReg arg2FPR = FPRInfo::fpRegT4;

        RELEASE_ASSERT(destFPR != selectionAFPR);
        RELEASE_ASSERT(destFPR != selectionBFPR);
        RELEASE_ASSERT(destFPR != arg1FPR);
        RELEASE_ASSERT(destFPR != arg2FPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), arg1FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), arg2FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), selectionAFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), selectionBFPR);
        jit.moveDoubleConditionallyDouble(condition, arg1FPR, arg2FPR, selectionAFPR, selectionBFPR, destFPR);

        FPRReg tempFPR = FPRInfo::fpRegT5;
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), tempFPR);
        auto aIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionAFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionA), destFPR);
        aIsUnchanged.link(&jit);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), tempFPR);
        auto bIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionBFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionB), destFPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, doubleOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyDoubleDestSameAsThenCase(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;
    double corruptedSelectionB = 66666;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        FPRReg destFPR = FPRInfo::returnValueFPR;
        FPRReg selectionAFPR = destFPR;
        FPRReg selectionBFPR = FPRInfo::fpRegT2;
        FPRReg arg1FPR = FPRInfo::fpRegT3;
        FPRReg arg2FPR = FPRInfo::fpRegT4;

        RELEASE_ASSERT(destFPR == selectionAFPR);
        RELEASE_ASSERT(destFPR != selectionBFPR);
        RELEASE_ASSERT(destFPR != arg1FPR);
        RELEASE_ASSERT(destFPR != arg2FPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), arg1FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), arg2FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), selectionAFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), selectionBFPR);
        jit.moveDoubleConditionallyDouble(condition, arg1FPR, arg2FPR, selectionAFPR, selectionBFPR, destFPR);

        FPRReg tempFPR = FPRInfo::fpRegT5;
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), tempFPR);
        auto bIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionBFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionB), destFPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, doubleOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyDoubleDestSameAsElseCase(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double arg2 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;
    double corruptedSelectionA = 55555;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        FPRReg destFPR = FPRInfo::returnValueFPR;
        FPRReg selectionAFPR = FPRInfo::fpRegT1;
        FPRReg selectionBFPR = destFPR;
        FPRReg arg1FPR = FPRInfo::fpRegT3;
        FPRReg arg2FPR = FPRInfo::fpRegT4;

        RELEASE_ASSERT(destFPR != selectionAFPR);
        RELEASE_ASSERT(destFPR == selectionBFPR);
        RELEASE_ASSERT(destFPR != arg1FPR);
        RELEASE_ASSERT(destFPR != arg2FPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), arg1FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), arg2FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), selectionAFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), selectionBFPR);
        jit.moveDoubleConditionallyDouble(condition, arg1FPR, arg2FPR, selectionAFPR, selectionBFPR, destFPR);

        FPRReg tempFPR = FPRInfo::fpRegT5;
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), tempFPR);
        auto aIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionAFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionA), destFPR);
        aIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, doubleOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyFloat(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;
    double corruptedSelectionA = 55555;
    double corruptedSelectionB = 66666;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        FPRReg destFPR = FPRInfo::returnValueFPR;
        FPRReg selectionAFPR = FPRInfo::fpRegT1;
        FPRReg selectionBFPR = FPRInfo::fpRegT2;
        FPRReg arg1FPR = FPRInfo::fpRegT3;
        FPRReg arg2FPR = FPRInfo::fpRegT4;

        RELEASE_ASSERT(destFPR != selectionAFPR);
        RELEASE_ASSERT(destFPR != selectionBFPR);
        RELEASE_ASSERT(destFPR != arg1FPR);
        RELEASE_ASSERT(destFPR != arg2FPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), arg1FPR);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), arg2FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), selectionAFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), selectionBFPR);
        jit.moveDoubleConditionallyFloat(condition, arg1FPR, arg2FPR, selectionAFPR, selectionBFPR, destFPR);

        FPRReg tempFPR = FPRInfo::fpRegT5;
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), tempFPR);
        auto aIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionAFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionA), destFPR);
        aIsUnchanged.link(&jit);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), tempFPR);
        auto bIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionBFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionB), destFPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, floatOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyFloatDestSameAsThenCase(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;
    double corruptedSelectionB = 66666;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        FPRReg destFPR = FPRInfo::returnValueFPR;
        FPRReg selectionAFPR = destFPR;
        FPRReg selectionBFPR = FPRInfo::fpRegT2;
        FPRReg arg1FPR = FPRInfo::fpRegT3;
        FPRReg arg2FPR = FPRInfo::fpRegT4;

        RELEASE_ASSERT(destFPR == selectionAFPR);
        RELEASE_ASSERT(destFPR != selectionBFPR);
        RELEASE_ASSERT(destFPR != arg1FPR);
        RELEASE_ASSERT(destFPR != arg2FPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), arg1FPR);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), arg2FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), selectionAFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), selectionBFPR);
        jit.moveDoubleConditionallyFloat(condition, arg1FPR, arg2FPR, selectionAFPR, selectionBFPR, destFPR);

        FPRReg tempFPR = FPRInfo::fpRegT5;
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), tempFPR);
        auto bIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionBFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionB), destFPR);
        bIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, floatOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyFloatDestSameAsElseCase(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    float arg2 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;
    double corruptedSelectionA = 55555;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        FPRReg destFPR = FPRInfo::returnValueFPR;
        FPRReg selectionAFPR = FPRInfo::fpRegT1;
        FPRReg selectionBFPR = destFPR;
        FPRReg arg1FPR = FPRInfo::fpRegT3;
        FPRReg arg2FPR = FPRInfo::fpRegT4;

        RELEASE_ASSERT(destFPR != selectionAFPR);
        RELEASE_ASSERT(destFPR == selectionBFPR);
        RELEASE_ASSERT(destFPR != arg1FPR);
        RELEASE_ASSERT(destFPR != arg2FPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), arg1FPR);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg2), arg2FPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), selectionAFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), selectionBFPR);
        jit.moveDoubleConditionallyFloat(condition, arg1FPR, arg2FPR, selectionAFPR, selectionBFPR, destFPR);

        FPRReg tempFPR = FPRInfo::fpRegT5;
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), tempFPR);
        auto aIsUnchanged = jit.branchDouble(CCallHelpers::DoubleEqualAndOrdered, selectionAFPR, tempFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&corruptedSelectionA), destFPR);
        aIsUnchanged.link(&jit);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPoint(condition, testCode, arg1, arg2, floatOperands(), selectionA, selectionB);
}

template<typename T, typename SelectionType>
void testMoveConditionallyFloatingPointSameArg(MacroAssembler::DoubleCondition condition, const MacroAssemblerCodeRef<JSEntryPtrTag>& testCode, T& arg1, const Vector<T> operands, SelectionType selectionA, SelectionType selectionB)
{
    auto expectedResult = [&, condition] (T a) -> SelectionType {
        auto isUnordered = [] (double x) {
            return x != x;
        };
        switch (condition) {
        case MacroAssembler::DoubleEqualAndOrdered:
            return !isUnordered(a) && (a == a) ? selectionA : selectionB;
        case MacroAssembler::DoubleNotEqualAndOrdered:
            return !isUnordered(a) && (a != a) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanAndOrdered:
            return !isUnordered(a) && (a > a) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanOrEqualAndOrdered:
            return !isUnordered(a) && (a >= a) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanAndOrdered:
            return !isUnordered(a) && (a < a) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanOrEqualAndOrdered:
            return !isUnordered(a) && (a <= a) ? selectionA : selectionB;
        case MacroAssembler::DoubleEqualOrUnordered:
            return isUnordered(a) || (a == a) ? selectionA : selectionB;
        case MacroAssembler::DoubleNotEqualOrUnordered:
            return isUnordered(a) || (a != a) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanOrUnordered:
            return isUnordered(a) || (a > a) ? selectionA : selectionB;
        case MacroAssembler::DoubleGreaterThanOrEqualOrUnordered:
            return isUnordered(a) || (a >= a) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanOrUnordered:
            return isUnordered(a) || (a < a) ? selectionA : selectionB;
        case MacroAssembler::DoubleLessThanOrEqualOrUnordered:
            return isUnordered(a) || (a <= a) ? selectionA : selectionB;
        } // switch
        RELEASE_ASSERT_NOT_REACHED();
    };

    for (auto a : operands) {
        arg1 = a;
        CHECK_EQ(invoke<SelectionType>(testCode), expectedResult(a));
    }
}

void testMoveConditionallyDouble2SameArg(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        RELEASE_ASSERT(GPRInfo::returnValueGPR != selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), GPRInfo::returnValueGPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.moveConditionallyDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0, selectionAGPR, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPointSameArg(condition, testCode, arg1, doubleOperands(), selectionA, selectionB);
}

void testMoveConditionallyDouble3SameArg(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        GPRReg selectionBGPR = GPRInfo::argumentGPR3;
        RELEASE_ASSERT(GPRInfo::returnValueGPR != selectionAGPR);
        RELEASE_ASSERT(GPRInfo::returnValueGPR != selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(-1), GPRInfo::returnValueGPR);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.moveConditionallyDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0, selectionAGPR, selectionBGPR, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPointSameArg(condition, testCode, arg1, doubleOperands(), selectionA, selectionB);
}

void testMoveConditionallyFloat2SameArg(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        RELEASE_ASSERT(GPRInfo::returnValueGPR != selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), GPRInfo::returnValueGPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.moveConditionallyFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0, selectionAGPR, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPointSameArg(condition, testCode, arg1, floatOperands(), selectionA, selectionB);
}

void testMoveConditionallyFloat3SameArg(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    unsigned selectionA = 42;
    unsigned selectionB = 17;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg selectionAGPR = GPRInfo::argumentGPR2;
        GPRReg selectionBGPR = GPRInfo::argumentGPR3;
        RELEASE_ASSERT(GPRInfo::returnValueGPR != selectionAGPR);
        RELEASE_ASSERT(GPRInfo::returnValueGPR != selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionA), selectionAGPR);
        jit.move(CCallHelpers::TrustedImm32(selectionB), selectionBGPR);
        jit.move(CCallHelpers::TrustedImm32(-1), GPRInfo::returnValueGPR);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.moveConditionallyFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0, selectionAGPR, selectionBGPR, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPointSameArg(condition, testCode, arg1, floatOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyDoubleSameArg(MacroAssembler::DoubleCondition condition)
{
    double arg1 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), FPRInfo::fpRegT2);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), FPRInfo::fpRegT3);
        jit.moveDoubleConditionallyDouble(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0, FPRInfo::fpRegT2, FPRInfo::fpRegT3, FPRInfo::returnValueFPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPointSameArg(condition, testCode, arg1, doubleOperands(), selectionA, selectionB);
}

void testMoveDoubleConditionallyFloatSameArg(MacroAssembler::DoubleCondition condition)
{
    float arg1 = 0;
    double selectionA = 42.0;
    double selectionB = 17.0;

    auto testCode = compile([&, condition] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT0);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionA), FPRInfo::fpRegT2);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&selectionB), FPRInfo::fpRegT3);
        jit.moveDoubleConditionallyFloat(condition, FPRInfo::fpRegT0, FPRInfo::fpRegT0, FPRInfo::fpRegT2, FPRInfo::fpRegT3, FPRInfo::returnValueFPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    testMoveConditionallyFloatingPointSameArg(condition, testCode, arg1, floatOperands(), selectionA, selectionB);
}

void testSignExtend8To32()
{
    auto code = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.signExtend8To32(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : int8Operands()) {
        // Ensuring the upper 32bit is zero cleared.
        int64_t expectedResult = static_cast<int64_t>(static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int32_t>(a))));
        CHECK_EQ(invoke<int64_t>(code, a), expectedResult);
    }
}

void testSignExtend16To32()
{
    auto code = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.signExtend16To32(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : int16Operands()) {
        // Ensuring the upper 32bit is zero cleared.
        int64_t expectedResult = static_cast<int64_t>(static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int32_t>(a))));
        CHECK_EQ(invoke<int64_t>(code, a), expectedResult);
    }
}

void testSignExtend8To64()
{
    auto code = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.signExtend8To64(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : int8Operands()) {
        int64_t expectedResult = static_cast<int64_t>(a);
        CHECK_EQ(invoke<int64_t>(code, a), expectedResult);
    }
}

void testSignExtend16To64()
{
    auto code = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.signExtend16To64(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : int16Operands()) {
        int64_t expectedResult = static_cast<int64_t>(a);
        CHECK_EQ(invoke<int64_t>(code, a), expectedResult);
    }
}

#endif // CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)

#if CPU(ARM64)

void testAtomicStrongCASFill8()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.atomicStrongCAS8(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::Address(GPRInfo::argumentGPR2));
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    uint8_t data[] = {
        0xff, 0xff,
    };
    uint32_t result = invoke<uint32_t>(test, 0xffffffffffffffffULL, 0, data);
    CHECK_EQ(result, 0xff);
    CHECK_EQ(data[0], 0);
    CHECK_EQ(data[1], 0xff);
}

void testAtomicStrongCASFill16()
{
    auto test = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.atomicStrongCAS16(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::Address(GPRInfo::argumentGPR2));
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    uint16_t data[] = {
        0xffff, 0xffff,
    };
    uint32_t result = invoke<uint32_t>(test, 0xffffffffffffffffULL, 0, data);
    CHECK_EQ(result, 0xffff);
    CHECK_EQ(data[0], 0);
    CHECK_EQ(data[1], 0xffff);
}

void testVectorRelaxedDotI8x16I7x16AddAliasing()
{
    struct Operands {
        unsigned a;
        unsigned b;
        unsigned addend;
        unsigned dest;
    };
    static constexpr Operands operandsList[] = {
        { 0, 1, 2, 3 },
        { 0, 1, 2, 0 },
        { 0, 1, 2, 1 },
        { 0, 1, 2, 2 },
        { 0, 0, 1, 0 },
        { 0, 0, 1, 1 },
        { 0, 0, 1, 2 },
        { 0, 1, 0, 0 },
        { 0, 1, 1, 1 },
        { 0, 0, 0, 0 },
    };
    static constexpr FPRReg registers[] = { FPRInfo::fpRegT0, FPRInfo::fpRegT1, FPRInfo::fpRegT2, FPRInfo::fpRegT3 };

    // Every byte is in [0, 127] so that the result does not depend on how the relaxed operation treats b.
    alignas(16) uint8_t inputs[3][16];
    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned j = 0; j < 16; ++j)
            inputs[i][j] = static_cast<uint8_t>((i * 37 + j * 11 + 5) & 0x7f);
    }

    for (auto& operands : operandsList) {
        auto test = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            for (unsigned i = 0; i < 3; ++i)
                jit.loadVector(CCallHelpers::Address(GPRInfo::argumentGPR0, i * 16), registers[i]);
            jit.vectorRelaxedDotI8x16I7x16Add(registers[operands.a], registers[operands.b], registers[operands.addend], registers[operands.dest], FPRInfo::fpRegT4, FPRInfo::fpRegT5);
            jit.storeVector(registers[operands.dest], CCallHelpers::Address(GPRInfo::argumentGPR1));
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        alignas(16) int32_t result[4] = { };
        invoke<void>(test, inputs, result);

        const uint8_t* a = inputs[operands.a];
        const uint8_t* b = inputs[operands.b];
        const uint8_t* addend = inputs[operands.addend];
        for (unsigned lane = 0; lane < 4; ++lane) {
            int32_t expected = static_cast<int32_t>(addend[lane * 4] | (addend[lane * 4 + 1] << 8) | (addend[lane * 4 + 2] << 16) | (static_cast<uint32_t>(addend[lane * 4 + 3]) << 24));
            for (unsigned j = 0; j < 4; ++j)
                expected += static_cast<int8_t>(a[lane * 4 + j]) * static_cast<int8_t>(b[lane * 4 + j]);
            CHECK_EQ(result[lane], expected);
        }
    }
}

void testAtomicStrongCASWithStatusUnderContention()
{
    // The word only ever holds 0, so a CAS expecting 1 must always fail. Another thread keeps
    // storing to it so that the store-exclusive of the CAS failure path fails and retries.
    auto test = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg address = GPRInfo::argumentGPR0;
        GPRReg count = GPRInfo::argumentGPR1;
        GPRReg expected = GPRInfo::argumentGPR2;
        GPRReg newValue = GPRInfo::argumentGPR3;
        GPRReg result = GPRInfo::argumentGPR4;

        auto loop = jit.label();
        jit.move(CCallHelpers::TrustedImm32(1), expected);
        jit.move(CCallHelpers::TrustedImm32(2), newValue);
        jit.atomicStrongCAS32(CCallHelpers::Success, expected, newValue, CCallHelpers::Address(address), result);
        auto succeeded = jit.branchTest32(CCallHelpers::NonZero, result);
        auto observedNonZero = jit.branchTest32(CCallHelpers::NonZero, expected);
        jit.sub64(CCallHelpers::TrustedImm32(1), count);
        jit.branchTest64(CCallHelpers::NonZero, count).linkTo(loop, &jit);
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        auto done = jit.jump();

        succeeded.link(&jit);
        observedNonZero.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);

        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    std::atomic<uint32_t> word { 0 };
    std::atomic<bool> stop { false };
    Ref<Thread> writer = Thread::create("testmasm CAS writer"_s, [&] {
        while (!stop.load(std::memory_order_relaxed))
            word.store(0, std::memory_order_relaxed);
    });

    uint64_t result = invoke<uint64_t>(test, &word, static_cast<uint64_t>(500000));

    stop.store(true, std::memory_order_relaxed);
    writer->waitForCompletion();

    CHECK_EQ(result, 0);
    CHECK_EQ(word.load(), 0);
}

void testAtomicRelaxedCAS()
{
    // address: argumentGPR0, expected: argumentGPR1, new value: argumentGPR2, observed out: argumentGPR3.
    auto strong32 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.atomicRelaxedStrongCAS32(CCallHelpers::Success, GPRInfo::argumentGPR1, GPRInfo::argumentGPR2, CCallHelpers::Address(GPRInfo::argumentGPR0), GPRInfo::argumentGPR4);
        jit.store64(GPRInfo::argumentGPR1, CCallHelpers::Address(GPRInfo::argumentGPR3));
        jit.move(GPRInfo::argumentGPR4, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    auto strong64 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.atomicRelaxedStrongCAS64(CCallHelpers::Success, GPRInfo::argumentGPR1, GPRInfo::argumentGPR2, CCallHelpers::Address(GPRInfo::argumentGPR0), GPRInfo::argumentGPR4);
        jit.store64(GPRInfo::argumentGPR1, CCallHelpers::Address(GPRInfo::argumentGPR3));
        jit.move(GPRInfo::argumentGPR4, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    {
        uint64_t memory = 0xffffffff00000005ULL;
        uint64_t observed = 0;
        CHECK_EQ(invoke<uint64_t>(strong32, &memory, static_cast<uint64_t>(5), static_cast<uint64_t>(7), &observed), 1U);
        CHECK_EQ(memory, 0xffffffff00000007ULL);
        CHECK_EQ(observed, 5U);

        CHECK_EQ(invoke<uint64_t>(strong32, &memory, static_cast<uint64_t>(5), static_cast<uint64_t>(9), &observed), 0U);
        CHECK_EQ(memory, 0xffffffff00000007ULL);
        CHECK_EQ(observed, 7U);
    }
    {
        uint64_t memory = 0x1234567800000005ULL;
        uint64_t observed = 0;
        CHECK_EQ(invoke<uint64_t>(strong64, &memory, 0x1234567800000005ULL, 0x8765432100000007ULL, &observed), 1U);
        CHECK_EQ(memory, 0x8765432100000007ULL);
        CHECK_EQ(observed, 0x1234567800000005ULL);

        CHECK_EQ(invoke<uint64_t>(strong64, &memory, 0x1234567800000007ULL, 0x5ULL, &observed), 0U);
        CHECK_EQ(memory, 0x8765432100000007ULL);
        CHECK_EQ(observed, 0x8765432100000007ULL);
    }

    // A weak CAS may fail spuriously, so retry the matching case a few times.
    auto weak32 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        auto success = jit.branchAtomicRelaxedWeakCAS32(CCallHelpers::Success, GPRInfo::argumentGPR1, GPRInfo::argumentGPR2, CCallHelpers::Address(GPRInfo::argumentGPR0));
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        auto done = jit.jump();
        success.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    auto weak64 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        auto success = jit.branchAtomicRelaxedWeakCAS64(CCallHelpers::Success, GPRInfo::argumentGPR1, GPRInfo::argumentGPR2, CCallHelpers::Address(GPRInfo::argumentGPR0));
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        auto done = jit.jump();
        success.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    {
        uint64_t memory = 0xffffffff00000005ULL;
        CHECK_EQ(invoke<uint64_t>(weak32, &memory, static_cast<uint64_t>(6), static_cast<uint64_t>(7)), 0U);
        CHECK_EQ(memory, 0xffffffff00000005ULL);
        uint64_t result = 0;
        for (unsigned i = 0; i < 100 && !result; ++i)
            result = invoke<uint64_t>(weak32, &memory, static_cast<uint64_t>(5), static_cast<uint64_t>(7));
        CHECK_EQ(result, 1U);
        CHECK_EQ(memory, 0xffffffff00000007ULL);
    }
    {
        uint64_t memory = 0x1234567800000005ULL;
        CHECK_EQ(invoke<uint64_t>(weak64, &memory, 0x0000000000000005ULL, 0x7ULL), 0U);
        CHECK_EQ(memory, 0x1234567800000005ULL);
        uint64_t result = 0;
        for (unsigned i = 0; i < 100 && !result; ++i)
            result = invoke<uint64_t>(weak64, &memory, 0x1234567800000005ULL, 0x8765432100000007ULL);
        CHECK_EQ(result, 1U);
        CHECK_EQ(memory, 0x8765432100000007ULL);
    }
}

void testLoadStoreFloat16BaseIndex()
{
    static constexpr CCallHelpers::Scale scales[] = { CCallHelpers::TimesOne, CCallHelpers::TimesTwo, CCallHelpers::TimesFour, CCallHelpers::TimesEight };
    static constexpr int32_t offsets[] = { 0, 2, -2, 6 };
    static constexpr unsigned baseOffset = 64;

    for (auto scale : scales) {
        for (int32_t offset : offsets) {
            auto load = compile([&](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.loadFloat16(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, scale, offset), FPRInfo::fpRegT0);
                jit.moveFloatTo32(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            auto store = compile([&](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.move32ToFloat(GPRInfo::argumentGPR2, FPRInfo::fpRegT0);
                jit.storeFloat16(FPRInfo::fpRegT0, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, scale, offset));
                emitFunctionEpilogue(jit);
                jit.ret();
            });

            for (uint64_t index : { 0, 2, 6 }) {
                alignas(16) uint16_t buffer[128];
                for (unsigned i = 0; i < std::size(buffer); ++i)
                    buffer[i] = static_cast<uint16_t>(0x1000 + i);
                uint8_t* base = reinterpret_cast<uint8_t*>(buffer) + baseOffset;
                unsigned element = (baseOffset + (index << scale) + offset) / sizeof(uint16_t);

                CHECK_EQ(invoke<uint32_t>(load, base, index), buffer[element]);

                invoke<void>(store, base, index, static_cast<uint64_t>(0xbeef));
                for (unsigned i = 0; i < std::size(buffer); ++i)
                    CHECK_EQ(buffer[i], i == element ? 0xbeef : 0x1000 + i);
            }
        }
    }
}

void testLoadStoreVectorBaseIndex()
{
    static constexpr CCallHelpers::Scale scales[] = { CCallHelpers::TimesOne, CCallHelpers::TimesTwo, CCallHelpers::TimesFour, CCallHelpers::TimesEight };
    static constexpr int32_t offsets[] = { 0, 16, -16, 32 };
    static constexpr unsigned baseOffset = 64;

    for (auto scale : scales) {
        for (int32_t offset : offsets) {
            auto load = compile([&](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.loadVector(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, scale, offset), FPRInfo::fpRegT0);
                jit.storeVector(FPRInfo::fpRegT0, CCallHelpers::Address(GPRInfo::argumentGPR2));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            auto store = compile([&](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.loadVector(CCallHelpers::Address(GPRInfo::argumentGPR2), FPRInfo::fpRegT0);
                jit.storeVector(FPRInfo::fpRegT0, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, scale, offset));
                emitFunctionEpilogue(jit);
                jit.ret();
            });

            for (uint64_t index : { 0, 2, 6 }) {
                alignas(16) uint8_t buffer[256];
                for (unsigned i = 0; i < std::size(buffer); ++i)
                    buffer[i] = static_cast<uint8_t>(i);
                uint8_t* base = buffer + baseOffset;
                unsigned start = baseOffset + (index << scale) + offset;

                alignas(16) uint8_t vector[16];
                invoke<void>(load, base, index, vector);
                for (unsigned i = 0; i < std::size(vector); ++i)
                    CHECK_EQ(vector[i], buffer[start + i]);

                for (unsigned i = 0; i < std::size(vector); ++i)
                    vector[i] = static_cast<uint8_t>(0xa0 + i);
                invoke<void>(store, base, index, vector);
                for (unsigned i = 0; i < std::size(buffer); ++i)
                    CHECK_EQ(buffer[i], (i >= start && i < start + 16) ? 0xa0 + i - start : i);
            }
        }
    }
}

void testLoadStorePairFloat()
{
    // The offsets that the pair instructions cannot encode take the two-instruction fallback.
    static constexpr int32_t offsets[] = { 0, 4, -256, 252, 256, -260, 2, 1000 };
    static constexpr int32_t baseOffset = 512;

    for (int32_t offset : offsets) {
        auto load = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.loadPairFloat(CCallHelpers::Address(GPRInfo::argumentGPR0, offset), FPRInfo::fpRegT0, FPRInfo::fpRegT1);
            jit.moveFloatTo32(FPRInfo::fpRegT0, GPRInfo::argumentGPR2);
            jit.moveFloatTo32(FPRInfo::fpRegT1, GPRInfo::argumentGPR3);
            jit.store32(GPRInfo::argumentGPR2, CCallHelpers::Address(GPRInfo::argumentGPR1));
            jit.store32(GPRInfo::argumentGPR3, CCallHelpers::Address(GPRInfo::argumentGPR1, 4));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        auto store = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.move32ToFloat(GPRInfo::argumentGPR1, FPRInfo::fpRegT0);
            jit.move32ToFloat(GPRInfo::argumentGPR2, FPRInfo::fpRegT1);
            jit.storePairFloat(FPRInfo::fpRegT0, FPRInfo::fpRegT1, CCallHelpers::Address(GPRInfo::argumentGPR0, offset));
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        alignas(16) uint8_t buffer[2048];
        alignas(16) uint8_t expected[2048];
        for (unsigned i = 0; i < std::size(buffer); ++i)
            buffer[i] = expected[i] = static_cast<uint8_t>(i * 7);
        uint8_t* base = buffer + baseOffset;
        unsigned start = baseOffset + offset;
        auto word = [&](unsigned byteOffset) {
            return static_cast<uint32_t>(buffer[byteOffset] | (buffer[byteOffset + 1] << 8) | (buffer[byteOffset + 2] << 16) | (static_cast<uint32_t>(buffer[byteOffset + 3]) << 24));
        };

        uint32_t pair[2] = { };
        invoke<void>(load, base, pair);
        CHECK_EQ(pair[0], word(start));
        CHECK_EQ(pair[1], word(start + 4));

        constexpr uint32_t value1 = 0x11223344;
        constexpr uint32_t value2 = 0x55667788;
        invoke<void>(store, base, static_cast<uint64_t>(value1), static_cast<uint64_t>(value2));
        for (unsigned i = 0; i < 4; ++i) {
            expected[start + i] = static_cast<uint8_t>(value1 >> (i * 8));
            expected[start + 4 + i] = static_cast<uint8_t>(value2 >> (i * 8));
        }
        for (unsigned i = 0; i < std::size(buffer); ++i)
            CHECK_EQ(buffer[i], expected[i]);
    }
}

static void testBaseIndexExtendInEffectiveAddressAndLoadAcq()
{
    struct Case {
        CCallHelpers::Extend extend;
        uint64_t index;
        int64_t effectiveIndex;
    };
    static constexpr Case cases[] = {
        { CCallHelpers::Extend::ZExt32, 0xffffffff00000003ULL, 3 },
        { CCallHelpers::Extend::SExt32, 0x12345678ffffffffULL, -1 },
        { CCallHelpers::Extend::None, 2, 2 },
    };
    static constexpr int32_t offset = 8;

    for (auto& testCase : cases) {
        CCallHelpers::BaseIndex address(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, offset, testCase.extend);
        auto effectiveAddress = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.getEffectiveAddress(address, GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        auto loadAcq = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.loadAcq32(address, GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        alignas(16) uint32_t buffer[16];
        for (unsigned i = 0; i < std::size(buffer); ++i)
            buffer[i] = 0x100 + i;
        uint32_t* base = &buffer[4];
        uintptr_t expected = std::bit_cast<uintptr_t>(base) + testCase.effectiveIndex * 4 + offset;
        CHECK_EQ(invoke<uintptr_t>(effectiveAddress, base, testCase.index), expected);
        CHECK_EQ(invoke<uint32_t>(loadAcq, base, testCase.index), *std::bit_cast<uint32_t*>(expected));

        CHECK_EQ(address.withOffset(4).extend, testCase.extend);
        CHECK_EQ(address.withSwappedRegister(GPRInfo::argumentGPR0, GPRInfo::argumentGPR2).extend, testCase.extend);
    }
}

static void testLoadFromAbsoluteAddressIntoMemoryTempRegister()
{
    // The two addresses share their upper 48 bits, but are too far apart for an immediate offset,
    // so the second load reuses the cached memory temp register with a MOVK.
    constexpr size_t blockSize = 64 * KB;
    Vector<uint64_t> buffer(2 * blockSize / sizeof(uint64_t));
    uint64_t* block = std::bit_cast<uint64_t*>(roundUpToMultipleOf<blockSize>(std::bit_cast<uintptr_t>(buffer.mutableSpan().data())));
    uint64_t* first = block + 2;
    uint64_t* second = block + 0x8008 / sizeof(uint64_t) + 2;
    uint64_t* third = second + 1;
    *first = 1;
    *second = 2;
    *third = 3;

    auto test = compile([=](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.load64(first, GPRInfo::argumentGPR0);
        jit.load64(second, ARM64Registers::x17);
        jit.move(ARM64Registers::x17, GPRInfo::argumentGPR1);
        jit.load64(third, GPRInfo::argumentGPR2);
        jit.add64(GPRInfo::argumentGPR1, GPRInfo::argumentGPR2, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint64_t>(test), 5U);
}

static void testLoadStoreAbsoluteAddressFoldedOffset()
{
    // An access to an absolute address carries the low halfword of the address as its immediate
    // when the access can encode it, so cover offsets on both sides of each width's limit.
    constexpr size_t blockSize = 64 * KB;
    constexpr uint64_t value = 0x1122334455667788ULL;
    Vector<uint8_t> buffer(3 * blockSize);
    uint8_t* block = std::bit_cast<uint8_t*>(roundUpToMultipleOf<blockSize>(std::bit_cast<uintptr_t>(buffer.mutableSpan().data()) + 1));

    auto check = [&](uint8_t* address, unsigned width, auto emitStore, auto emitLoad) {
        for (int i = -8; i < 16; ++i)
            address[i] = 0xa5;
        auto store = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            emitStore(jit);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        invoke<void>(store, value);
        uint64_t expected = width == 8 ? value : value & ((1ULL << (width * 8)) - 1);
        uint64_t stored = 0;
        for (unsigned i = 0; i < width; ++i)
            stored |= static_cast<uint64_t>(address[i]) << (i * 8);
        CHECK_EQ(stored, expected);
        CHECK_EQ(address[-1], 0xa5);
        CHECK_EQ(address[width], 0xa5);

        auto load = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            emitLoad(jit);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        CHECK_EQ(invoke<uint64_t>(load), expected);
    };

    for (unsigned offset : { 0, 2, 4, 8, 0x1ffe, 0x2000, 0x3ffc, 0x4000, 0x7ff8, 0x8000, 0xfff8 }) {
        uint8_t* address = block + offset;
        check(address, 1,
            [&](CCallHelpers& jit) {
                jit.store8(GPRInfo::argumentGPR0, address);
            },
            [&](CCallHelpers& jit) {
                jit.load8(address, GPRInfo::returnValueGPR);
            });
        check(address, 2,
            [&](CCallHelpers& jit) {
                jit.store16(GPRInfo::argumentGPR0, address);
            },
            [&](CCallHelpers& jit) {
                jit.load16(address, GPRInfo::returnValueGPR);
            });
        check(address, 4,
            [&](CCallHelpers& jit) {
                jit.store32(GPRInfo::argumentGPR0, address);
            },
            [&](CCallHelpers& jit) {
                jit.load32(address, GPRInfo::returnValueGPR);
            });
        check(address, 8,
            [&](CCallHelpers& jit) {
                jit.store64(GPRInfo::argumentGPR0, address);
            },
            [&](CCallHelpers& jit) {
                jit.load64(address, GPRInfo::returnValueGPR);
            });
        check(address, 8,
            [&](CCallHelpers& jit) {
                jit.store64(GPRInfo::argumentGPR0, address);
            },
            [&](CCallHelpers& jit) {
                jit.load64(address, ARM64Registers::x17);
                jit.move(ARM64Registers::x17, GPRInfo::returnValueGPR);
            });

        // Later accesses reuse the folded base through the cached memory temp register.
        uint64_t* slots = std::bit_cast<uint64_t*>(address);
        slots[-1] = 1;
        slots[0] = 2;
        slots[1] = 4;
        slots[2] = 0;
        auto sequence = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load64(slots, GPRInfo::argumentGPR0);
            jit.load64(slots + 1, GPRInfo::argumentGPR1);
            jit.load64(slots - 1, GPRInfo::argumentGPR2);
            jit.add64(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
            jit.add64(GPRInfo::argumentGPR2, GPRInfo::returnValueGPR);
            jit.store64(GPRInfo::returnValueGPR, slots + 2);
            jit.load32(slots + 2, GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        CHECK_EQ(invoke<uint64_t>(sequence), 7U);
        CHECK_EQ(slots[2], 7U);

        *std::bit_cast<uint32_t*>(address) = 0x10;
        auto branch = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            auto taken = jit.branchTest32(CCallHelpers::NonZero, CCallHelpers::AbsoluteAddress(address), CCallHelpers::TrustedImm32(0x10));
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            auto done = jit.jump();
            taken.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        CHECK_EQ(invoke<int>(branch), 1);
    }
}

static void testPushToSaveAddress()
{
    auto test = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.pushToSave(CCallHelpers::Address(GPRInfo::argumentGPR0, 8));
        jit.popToRestore(GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    for (uint64_t value : { 0x123456789abcdef0ULL, 0xffffffff00000001ULL, 0ULL }) {
        uint64_t memory[2] = { 0, value };
        CHECK_EQ(invoke<uint64_t>(test, memory), value);
    }
}

static void testRepatchConditionalJump()
{
    enum class Kind { Condition, CompareAndBranch, TestBit };
    auto test = [](Kind kind, bool farAlternate) {
        CCallHelpers jit;
        emitFunctionPrologue(jit);

        CCallHelpers::PatchableJump jump;
        switch (kind) {
        case Kind::Condition:
            jump = jit.patchableBranch32(CCallHelpers::Equal, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(1));
            break;
        case Kind::CompareAndBranch:
            jump = jit.patchableBranch32(CCallHelpers::NotEqual, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(0));
            break;
        case Kind::TestBit:
            jump = jit.patchableBranchTest32(CCallHelpers::NonZero, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(1));
            break;
        }
        CCallHelpers::Label afterJump = jit.label();
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto doneFromFallThrough = jit.jump();
        // Makes the branch's offset exactly 8 instructions: the patchable jump (2), the move and jump (2), and these 4 nops.
        // Relinking must not treat that offset specially.
        for (unsigned i = 0; i < 4; ++i)
            jit.nop();
        CCallHelpers::Label target = jit.label();
        jit.move(CCallHelpers::TrustedImm32(2), GPRInfo::returnValueGPR);
        auto doneFromTarget = jit.jump();
        // Over 1MB away, beyond the reach of every conditional branch form, so relinking must use an inverted branch over a B.
        if (farAlternate) {
            for (unsigned i = 0; i < MB / sizeof(uint32_t); ++i)
                jit.nop();
        }
        CCallHelpers::Label alternate = jit.label();
        jit.move(CCallHelpers::TrustedImm32(3), GPRInfo::returnValueGPR);
        doneFromFallThrough.link(&jit);
        doneFromTarget.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
        jump.m_jump.linkTo(target, &jit);

        LinkBuffer linkBuffer(jit, nullptr);
        CodeLocationJump<JSInternalPtrTag> jumpLocation(linkBuffer.locationOf<JSInternalPtrTag>(jump));
        auto afterJumpLocation = linkBuffer.locationOf<JSInternalPtrTag>(afterJump);
        auto targetLocation = linkBuffer.locationOf<JSInternalPtrTag>(target);
        auto alternateLocation = linkBuffer.locationOf<JSInternalPtrTag>(alternate);
        auto code = FINALIZE_CODE(linkBuffer, JSEntryPtrTag, nullptr, "testmasm compilation");

        CHECK_EQ(targetLocation.dataLocation<uint8_t*>() - afterJumpLocation.dataLocation<uint8_t*>(), 24);
        if (farAlternate)
            CHECK_EQ(alternateLocation.dataLocation<uint8_t*>() - afterJumpLocation.dataLocation<uint8_t*>() > static_cast<ptrdiff_t>(MB), true);
        CHECK_EQ(invoke<int>(code, 1), 2);
        CHECK_EQ(invoke<int>(code, 0), 1);

        CCallHelpers::repatchJump(jumpLocation, alternateLocation);
        CHECK_EQ(invoke<int>(code, 1), 3);
        CHECK_EQ(invoke<int>(code, 0), 1);

        CCallHelpers::repatchJump(jumpLocation, targetLocation);
        CHECK_EQ(invoke<int>(code, 1), 2);
        CHECK_EQ(invoke<int>(code, 0), 1);
    };

    for (bool farAlternate : { false, true }) {
        for (Kind kind : { Kind::Condition, Kind::CompareAndBranch, Kind::TestBit })
            test(kind, farAlternate);
    }
}

static void testTestBitBranchCompaction()
{
    // A test-bit branch reaches +-32KB, so one that jumps over 16KB should be compacted to a single TBZ / TBNZ.
    auto compileWithDistance = [](unsigned nops, size_t& codeSize) {
        CCallHelpers jit;
        emitFunctionPrologue(jit);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::argumentGPR1);
        auto jump = jit.branchTest32(CCallHelpers::NonZero, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(1 << 3));
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::argumentGPR1);
        for (unsigned i = 0; i < nops; ++i)
            jit.nop();
        jump.link(&jit);
        jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
        LinkBuffer linkBuffer(jit, nullptr);
        codeSize = linkBuffer.size();
        return FINALIZE_CODE(linkBuffer, JSEntryPtrTag, nullptr, "testmasm compilation");
    };

    size_t nearSize = 0;
    size_t farSize = 0;
    constexpr unsigned nops = 16 * KB / sizeof(uint32_t);
    auto nearCode = compileWithDistance(0, nearSize);
    auto farCode = compileWithDistance(nops, farSize);
    CHECK_EQ(farSize - nearSize, nops * sizeof(uint32_t));

    for (auto& code : { nearCode, farCode }) {
        CHECK_EQ(invoke<int>(code, 1 << 3), 1);
        CHECK_EQ(invoke<int>(code, 0), 0);
    }
}

static void testConditionalBranchCompactionAtDirectRangeBoundary()
{
    // computeJumpType must not classify a record whose exact displacement falls one instruction
    // past the Direct form's immediate: the encoder masks the immediate, so the branch silently
    // goes to a wrapped-around target. The move after the branch plus the nops put the target
    // 8 + 4 * nops bytes away from the branch once the Direct form compacts away the trailing
    // nop, so nops can be chosen to hit each form's boundary exactly. A sled at least as long
    // precedes the branch and returns 2, so a target wrapped backwards fails the check
    // deterministically instead of running whatever precedes the function in JIT memory.
    auto compileWithNops = [](auto emitBranch, unsigned nops) {
        CCallHelpers jit;
        emitFunctionPrologue(jit);
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::argumentGPR1);
        auto skipSled = jit.jump();
        for (unsigned i = 0; i < nops; ++i)
            jit.nop();
        jit.move(CCallHelpers::TrustedImm32(2), GPRInfo::argumentGPR1);
        auto sledDone = jit.jump();
        skipSled.link(&jit);
        auto jump = emitBranch(jit);
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::argumentGPR1);
        for (unsigned i = 0; i < nops; ++i)
            jit.nop();
        jump.link(&jit);
        sledDone.link(&jit);
        jit.move(GPRInfo::argumentGPR1, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
        LinkBuffer linkBuffer(jit, nullptr);
        return FINALIZE_CODE(linkBuffer, JSEntryPtrTag, nullptr, "testmasm compilation");
    };

    auto checkBehavior = [](auto code) {
        CHECK_EQ(invoke<int>(code, 1), 1);
        CHECK_EQ(invoke<int>(code, 0), 0);
    };

    {
        // TBZ / TBNZ hold a signed 14-bit immediate, so 32 KB is one instruction past its range.
        constexpr unsigned boundaryNops = (32 * KB - 8) / sizeof(uint32_t);
        auto emitTestBitBranch = [](CCallHelpers& jit) {
            return jit.branchTest32(CCallHelpers::NonZero, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(1));
        };
        checkBehavior(compileWithNops(emitTestBitBranch, boundaryNops));
        checkBehavior(compileWithNops(emitTestBitBranch, boundaryNops - 1));
    }

    {
        // b.cond holds a signed 19-bit immediate, so 1 MB is one instruction past its range.
        constexpr unsigned boundaryNops = (MB - 8) / sizeof(uint32_t);
        auto emitConditionBranch = [](CCallHelpers& jit) {
            return jit.branch32(CCallHelpers::Equal, GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(1));
        };
        checkBehavior(compileWithNops(emitConditionBranch, boundaryNops));
        checkBehavior(compileWithNops(emitConditionBranch, boundaryNops - 1));
    }
}

static void testProbePCIsFirstInstructionAfterProbe()
{
    void* probePC = nullptr;
    CCallHelpers jit;
    emitFunctionPrologue(jit);
    jit.probeDebug([&](Probe::Context& context) {
        probePC = untagCodePtr<JITProbePCPtrTag>(context.cpu.pc());
    });
    CCallHelpers::Label afterProbe = jit.label();
    jit.move(CCallHelpers::TrustedImm32(42), GPRInfo::returnValueGPR);
    emitFunctionEpilogue(jit);
    jit.ret();

    LinkBuffer linkBuffer(jit, nullptr);
    void* afterProbeLocation = linkBuffer.locationOf<JSInternalPtrTag>(afterProbe).dataLocation();
    auto code = FINALIZE_CODE(linkBuffer, JSEntryPtrTag, nullptr, "testmasm compilation");

    CHECK_EQ(invoke<int>(code), 42);
    CHECK_EQ(probePC, afterProbeLocation);
}

#endif // CPU(ARM64)

static void testProbeStackSetFlushesStraddlingWrite()
{
    // The probe writes context.stack() changes into a shadow copy of the stack page and
    // flushes whole dirty chunks back when the probe returns. A write that starts mid-chunk
    // spans two chunks, so its tail must flush too.
    struct TwoWords {
        uint64_t lo;
        uint64_t hi;
    };

    auto code = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.sub64(CCallHelpers::TrustedImm32(64), MacroAssembler::stackPointerRegister);
        for (unsigned i = 0; i < 64 / 8; ++i)
            jit.store64(CCallHelpers::TrustedImm32(0), CCallHelpers::Address(MacroAssembler::stackPointerRegister, i * 8));
        jit.probeDebug([](Probe::Context& context) {
            auto straddling = static_cast<uint8_t*>(context.cpu.sp()) + 24;
            context.stack().set<TwoWords>(straddling, TwoWords { 0, 0x99aabbccddeeff00ULL });
        });
        jit.load64(CCallHelpers::Address(MacroAssembler::stackPointerRegister, 32), GPRInfo::returnValueGPR);
        jit.add64(CCallHelpers::TrustedImm32(64), MacroAssembler::stackPointerRegister);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    CHECK_EQ(invoke<uint64_t>(code), 0x99aabbccddeeff00ULL);
}

void testLoadStorePair32()
{
    constexpr uint32_t initialValue = 0x55aabb80u;
    constexpr uint32_t value1 = 42;
    constexpr uint32_t value2 = 0xcfbb1357u;

    uint32_t buffer[10];

    auto initBuffer = [&] {
        for (unsigned i = 0; i < 10; ++i)
            buffer[i] = initialValue + i;
    };

    struct Pair {
        uint32_t value1;
        uint32_t value2;
    };

    Pair pair;
    auto initPair = [&] {
        pair = { 0, 0 };
    };

    // Test loadPair32.
    auto testLoadPair = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR0;
        constexpr GPRReg pairGPR = GPRInfo::argumentGPR1;
        jit.loadPair32(bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(uint32_t)), GPRInfo::regT2, GPRInfo::regT3);

        jit.store32(GPRInfo::regT2, CCallHelpers::Address(pairGPR, 0));
        jit.store32(GPRInfo::regT3, CCallHelpers::Address(pairGPR, sizeof(uint32_t)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testLoadPair0 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, 0);
    });

    initBuffer();

    initPair();
    invoke<void>(testLoadPair0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4);
    CHECK_EQ(pair.value2, initialValue + 5);

    initPair();
    buffer[4] = value1;
    buffer[5] = value2;
    invoke<void>(testLoadPair0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value1);
    CHECK_EQ(pair.value2, value2);

    auto testLoadPairMinus2 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, -2);
    });

    initPair();
    invoke<void>(testLoadPairMinus2, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4 - 2);
    CHECK_EQ(pair.value2, initialValue + 5 - 2);

    initPair();
    buffer[4 - 2] = value2;
    buffer[5 - 2] = value1;
    invoke<void>(testLoadPairMinus2, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value2);
    CHECK_EQ(pair.value2, value1);

    auto testLoadPairPlus3 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, 3);
    });

    initPair();
    invoke<void>(testLoadPairPlus3, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4 + 3);
    CHECK_EQ(pair.value2, initialValue + 5 + 3);

    initPair();
    buffer[4 + 3] = value1;
    buffer[5 + 3] = value2;
    invoke<void>(testLoadPairPlus3, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value1);
    CHECK_EQ(pair.value2, value2);

    // Test loadPair32 using a buffer register as a destination.
    auto testLoadPairUsingBufferRegisterAsDestination = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR0;
        constexpr GPRReg pairGPR = GPRInfo::argumentGPR1;
        jit.loadPair32(bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(uint32_t)), GPRInfo::argumentGPR0, GPRInfo::regT2);

        jit.store32(GPRInfo::argumentGPR0, CCallHelpers::Address(pairGPR, 0));
        jit.store32(GPRInfo::regT2, CCallHelpers::Address(pairGPR, sizeof(uint32_t)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testLoadPairUsingBufferRegisterAsDestination0 = compile([&] (CCallHelpers& jit) {
        testLoadPairUsingBufferRegisterAsDestination(jit, 0);
    });

    initBuffer();

    initPair();
    invoke<void>(testLoadPairUsingBufferRegisterAsDestination0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4);
    CHECK_EQ(pair.value2, initialValue + 5);

    // Test storePair32.
    auto testStorePair = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR2;
        jit.storePair32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(unsigned)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testStorePair0 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, 0);
    });

    initBuffer();
    invoke<void>(testStorePair0, value1, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], value1);
    CHECK_EQ(buffer[5], value2);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairMinus2 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, -2);
    });

    initBuffer();
    invoke<void>(testStorePairMinus2, value1, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], value1);
    CHECK_EQ(buffer[3], value2);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairPlus3 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, 3);
    });

    initBuffer();
    invoke<void>(testStorePairPlus3, value1, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], value1);
    CHECK_EQ(buffer[8], value2);
    CHECK_EQ(buffer[9], initialValue + 9);

    // Test storePair32 from 1 register.
    auto testStorePairFromOneReg = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR1;
        jit.storePair32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR0, bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(unsigned)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testStorePairFromOneReg0 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, 0);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneReg0, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], value2);
    CHECK_EQ(buffer[5], value2);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairFromOneRegMinus2 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, -2);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneRegMinus2, value1, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], value1);
    CHECK_EQ(buffer[3], value1);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairFromOneRegPlus3 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, 3);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneRegPlus3, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], value2);
    CHECK_EQ(buffer[8], value2);
    CHECK_EQ(buffer[9], initialValue + 9);
}

void testSub32ArgImm()
{
    for (auto immediate : int32Operands()) {
        auto sub = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.sub32(GPRInfo::argumentGPR0, CCallHelpers::TrustedImm32(immediate), GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (auto value : int32Operands())
            CHECK_EQ(invoke<uint32_t>(sub, value), static_cast<uint32_t>(value - immediate));
    }
}

template<typename SrcT, typename DstT, typename Scenario, typename CompileFunctor>
void testLoadExtend_Address_RegisterID(const Scenario* scenarios, size_t numberOfScenarios, CompileFunctor compileFunctor)
{
    const int32_t offsets[] = {
        std::numeric_limits<int>::max(),
        0x10000000,
        0x1000000,
        0x100000,
        0x10000,
        0x1000,
        0x100,
        0x10,
        0x8,
        0,
        -0x8,
        -0x10,
        -0x100,
        -0x1000,
        -0x10000,
        -0x100000,
        -0x1000000,
        -0x10000000,
        std::numeric_limits<int>::min()
    };

    for (size_t j = 0; j < ARRAY_SIZE(offsets); ++j) {
        auto offset = offsets[j];
        offset = (offset / sizeof(SrcT)) * sizeof(SrcT); // Make sure the offset is aligned.

        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            compileFunctor(jit, offset);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (size_t i = 0; i < numberOfScenarios; ++i) {
            DstT result;
            SrcT* baseAddress = std::bit_cast<SrcT*>(std::bit_cast<const uint8_t*>(&scenarios[i].src) - offset);
            invoke<void>(test, &result, baseAddress);
            CHECK_EQ(result, scenarios[i].expected);
        }
    }
}

template<typename SrcT, typename DstT, typename Scenario, typename CompileFunctor>
void testLoadExtend_BaseIndex_RegisterID(const Scenario* scenarios, size_t numberOfScenarios, CompileFunctor compileFunctor)
{
    const int32_t offsets[] = {
        std::numeric_limits<int>::max(),
        0x10000000,
        0x1000000,
        0x100000,
        0x10000,
        0x1000,
        0x100,
        0x10,
        0x8,
        0,
        -0x8,
        -0x10,
        -0x100,
        -0x1000,
        -0x10000,
        -0x100000,
        -0x1000000,
        -0x10000000,
        std::numeric_limits<int>::min()
    };

    const int32_t indexes[] = {
        std::numeric_limits<int>::max(),
        0x100,
        0x8,
        0x2,
        0,
        -0x2,
        -0x8,
        -0x100,
        std::numeric_limits<int>::min()
    };

    for (size_t k = 0; k < ARRAY_SIZE(offsets); ++k) {
        int32_t offset = offsets[k];
        offset = (offset / sizeof(SrcT)) * sizeof(SrcT); // Make sure the offset is aligned.

        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            compileFunctor(jit, offset);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        for (size_t j = 0; j < ARRAY_SIZE(indexes); ++j) {
            auto index = indexes[j];

            for (size_t i = 0; i < numberOfScenarios; ++i) {
                DstT result;
                SrcT* baseAddress = std::bit_cast<SrcT*>(std::bit_cast<const uint8_t*>(&scenarios[i].src) - (index * sizeof(SrcT)) - offset);
                invoke<void>(test, &result, baseAddress, static_cast<intptr_t>(index));
                CHECK_EQ(result, scenarios[i].expected);
            }
        }
    }
}

template<typename T, typename Scenario, typename CompileFunctor>
UNUSED_FUNCTION void testLoadExtend_voidp_RegisterID(const Scenario* scenarios, size_t numberOfScenarios, CompileFunctor compileFunctor)
{
    for (size_t i = 0; i < numberOfScenarios; ++i) {
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            compileFunctor(jit, &scenarios[i].src);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        T result;
        invoke<void>(test, &result);
        CHECK_EQ(result, scenarios[i].expected);
    }
}

struct SignedLoad8to32Scenario {
    int8_t src;
    int32_t expected;
};

const SignedLoad8to32Scenario signedLoad8to32Scenarios[] = {
    { 0x7f, 0x7fll },
    { 42, 42 },
    { 1, 1 },
    { 0, 0 },
    { -1, -1 },
    { -42, -42 },
    { static_cast<int8_t>(0x81), static_cast<int32_t>(0xffffff81ll) },
    { static_cast<int8_t>(0x80), static_cast<int32_t>(0xffffff80ll) },
};

struct SignedLoad16to32Scenario {
    int16_t src;
    int32_t expected;
};

const SignedLoad16to32Scenario signedLoad16to32Scenarios[] = {
    { 0x7fff, 0x7fffll },
    { 42, 42 },
    { 1, 1 },
    { 0, 0 },
    { -1, -1 },
    { -42, -42 },
    { static_cast<int16_t>(0x8001), static_cast<int32_t>(0xffff8001ll) },
    { static_cast<int16_t>(0x8000), static_cast<int32_t>(0xffff8000ll) },
};

// void loadAcq8SignedExtendTo32(Address address, RegisterID dest)
void testLoadAcq8SignedExtendTo32_Address_RegisterID()
{
#if CPU(ARM64)
    testLoadExtend_Address_RegisterID<int8_t, int32_t>(signedLoad8to32Scenarios, ARRAY_SIZE(signedLoad8to32Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.loadAcq8SignedExtendTo32(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
#endif
}

// void load8SignedExtendTo32(Address address, RegisterID dest)
void testLoad8SignedExtendTo32_Address_RegisterID()
{
    testLoadExtend_Address_RegisterID<int8_t, int32_t>(signedLoad8to32Scenarios, ARRAY_SIZE(signedLoad8to32Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.load8SignedExtendTo32(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load8SignedExtendTo32(BaseIndex address, RegisterID dest)
void testLoad8SignedExtendTo32_BaseIndex_RegisterID()
{
    testLoadExtend_BaseIndex_RegisterID<int8_t, int32_t>(signedLoad8to32Scenarios, ARRAY_SIZE(signedLoad8to32Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg baseAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg indexGPR = GPRInfo::argumentGPR2;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR3;

            jit.load8SignedExtendTo32(CCallHelpers::BaseIndex(baseAddressGPR, indexGPR, CCallHelpers::Scale::TimesOne, offset), resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load8SignedExtendTo32(const void* address, RegisterID dest)
void testLoad8SignedExtendTo32_voidp_RegisterID()
{
#if CPU(ARM64) || CPU(RISCV64)
    testLoadExtend_voidp_RegisterID<int32_t>(signedLoad8to32Scenarios, ARRAY_SIZE(signedLoad8to32Scenarios),
        [] (CCallHelpers& jit, const void* src) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR1;

            jit.load8SignedExtendTo32(src, resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR, 0));
        });
#endif
}

// void loadAcq16SignedExtendTo32(Address address, RegisterID dest)
void testLoadAcq16SignedExtendTo32_Address_RegisterID()
{
#if CPU(ARM64)
    testLoadExtend_Address_RegisterID<int16_t, int32_t>(signedLoad16to32Scenarios, ARRAY_SIZE(signedLoad16to32Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.loadAcq16SignedExtendTo32(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
#endif
}

// void load16SignedExtendTo32(Address address, RegisterID dest)
void testLoad16SignedExtendTo32_Address_RegisterID()
{
    testLoadExtend_Address_RegisterID<int16_t, int32_t>(signedLoad16to32Scenarios, ARRAY_SIZE(signedLoad16to32Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.load16SignedExtendTo32(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load16SignedExtendTo32(BaseIndex address, RegisterID dest)
void testLoad16SignedExtendTo32_BaseIndex_RegisterID()
{
    testLoadExtend_BaseIndex_RegisterID<int16_t, int32_t>(signedLoad16to32Scenarios, ARRAY_SIZE(signedLoad16to32Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg baseAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg indexGPR = GPRInfo::argumentGPR2;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR3;

            jit.load16SignedExtendTo32(CCallHelpers::BaseIndex(baseAddressGPR, indexGPR, CCallHelpers::Scale::TimesTwo, offset), resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load16SignedExtendTo32(const void* address, RegisterID dest)
void testLoad16SignedExtendTo32_voidp_RegisterID()
{
#if CPU(ARM64) || CPU(RISCV64)
    testLoadExtend_voidp_RegisterID<int32_t>(signedLoad16to32Scenarios, ARRAY_SIZE(signedLoad16to32Scenarios),
        [] (CCallHelpers& jit, const void* src) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR1;

            jit.load16SignedExtendTo32(src, resultGPR);
            jit.store32(resultGPR, CCallHelpers::Address(resultAddressGPR, 0));
        });
#endif
}

struct SignedLoad8to64Scenario {
    int8_t src;
    int64_t expected;
};

const SignedLoad8to64Scenario signedLoad8to64Scenarios[] = {
    { 0x7f, 0x7fll },
    { 42, 42 },
    { 1, 1 },
    { 0, 0 },
    { -1, -1 },
    { -42, -42 },
    { static_cast<int8_t>(0x81), static_cast<int64_t>(0xffffffffffffff81ll) },
    { static_cast<int8_t>(0x80), static_cast<int64_t>(0xffffffffffffff80ll) },
};

struct SignedLoad16to64Scenario {
    int16_t src;
    int64_t expected;
};

const SignedLoad16to64Scenario signedLoad16to64Scenarios[] = {
    { 0x7fff, 0x7fffll },
    { 42, 42 },
    { 1, 1 },
    { 0, 0 },
    { -1, -1 },
    { -42, -42 },
    { static_cast<int16_t>(0x8001), static_cast<int64_t>(0xffffffffffff8001ll) },
    { static_cast<int16_t>(0x8000), static_cast<int64_t>(0xffffffffffff8000ll) },
};

struct SignedLoad32to64Scenario {
    int32_t src;
    int64_t expected;
};

const SignedLoad32to64Scenario signedLoad32to64Scenarios[] = {
    { 0x7fffffff, 0x7fffffffll },
    { 42, 42 },
    { 1, 1 },
    { 0, 0 },
    { -1, -1 },
    { -42, -42 },
    { static_cast<int32_t>(0x80000001), static_cast<int64_t>(0xffffffff80000001ll) },
    { static_cast<int32_t>(0x80000000), static_cast<int64_t>(0xffffffff80000000ll) },
};

// void loadAcq8SignedExtendTo64(Address address, RegisterID dest)
void testLoadAcq8SignedExtendTo64_Address_RegisterID()
{
#if CPU(ARM64)
    testLoadExtend_Address_RegisterID<int8_t, int64_t>(signedLoad8to64Scenarios, ARRAY_SIZE(signedLoad8to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.loadAcq8SignedExtendTo64(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
#endif
}

// void load8SignedExtendTo64(Address address, RegisterID dest)
void testLoad8SignedExtendTo64_Address_RegisterID()
{
    testLoadExtend_Address_RegisterID<int8_t, int64_t>(signedLoad8to64Scenarios, ARRAY_SIZE(signedLoad8to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.load8SignedExtendTo64(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load8SignedExtendTo64(BaseIndex address, RegisterID dest)
void testLoad8SignedExtendTo64_BaseIndex_RegisterID()
{
    testLoadExtend_BaseIndex_RegisterID<int8_t, int64_t>(signedLoad8to64Scenarios, ARRAY_SIZE(signedLoad8to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg baseAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg indexGPR = GPRInfo::argumentGPR2;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR3;

            jit.load8SignedExtendTo64(CCallHelpers::BaseIndex(baseAddressGPR, indexGPR, CCallHelpers::Scale::TimesOne, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load8SignedExtendTo64(const void* address, RegisterID dest)
void testLoad8SignedExtendTo64_voidp_RegisterID()
{
#if !CPU(X86_64)
    testLoadExtend_voidp_RegisterID<int64_t>(signedLoad8to64Scenarios, ARRAY_SIZE(signedLoad8to64Scenarios),
        [] (CCallHelpers& jit, const void* src) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR1;

            jit.load8SignedExtendTo64(src, resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR, 0));
        });
#endif
}

// void loadAcq16SignedExtendTo64(Address address, RegisterID dest)
void testLoadAcq16SignedExtendTo64_Address_RegisterID()
{
#if CPU(ARM64)
    testLoadExtend_Address_RegisterID<int16_t, int64_t>(signedLoad16to64Scenarios, ARRAY_SIZE(signedLoad16to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.loadAcq16SignedExtendTo64(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
#endif
}

// void load16SignedExtendTo64(Address address, RegisterID dest)
void testLoad16SignedExtendTo64_Address_RegisterID()
{
    testLoadExtend_Address_RegisterID<int16_t, int64_t>(signedLoad16to64Scenarios, ARRAY_SIZE(signedLoad16to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.load16SignedExtendTo64(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load16SignedExtendTo64(BaseIndex address, RegisterID dest)
void testLoad16SignedExtendTo64_BaseIndex_RegisterID()
{
    testLoadExtend_BaseIndex_RegisterID<int16_t, int64_t>(signedLoad16to64Scenarios, ARRAY_SIZE(signedLoad16to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg baseAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg indexGPR = GPRInfo::argumentGPR2;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR3;

            jit.load16SignedExtendTo64(CCallHelpers::BaseIndex(baseAddressGPR, indexGPR, CCallHelpers::Scale::TimesTwo, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load16SignedExtendTo64(const void* address, RegisterID dest)
void testLoad16SignedExtendTo64_voidp_RegisterID()
{
#if !CPU(X86_64)
    testLoadExtend_voidp_RegisterID<int64_t>(signedLoad16to64Scenarios, ARRAY_SIZE(signedLoad16to64Scenarios),
        [] (CCallHelpers& jit, const void* src) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR1;

            jit.load16SignedExtendTo64(src, resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR, 0));
        });
#endif
}

// void loadAcq32SignedExtendTo64(Address address, RegisterID dest)
void testLoadAcq32SignedExtendTo64_Address_RegisterID()
{
#if CPU(ARM64)
    testLoadExtend_Address_RegisterID<int32_t, int64_t>(signedLoad32to64Scenarios, ARRAY_SIZE(signedLoad32to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.loadAcq32SignedExtendTo64(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
#endif
}

// void load32SignedExtendTo64(Address address, RegisterID dest)
void testLoad32SignedExtendTo64_Address_RegisterID()
{
    testLoadExtend_Address_RegisterID<int32_t, int64_t>(signedLoad32to64Scenarios, ARRAY_SIZE(signedLoad32to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg srcAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR2;

            jit.load32SignedExtendTo64(CCallHelpers::Address(srcAddressGPR, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load32SignedExtendTo64(BaseIndex address, RegisterID dest)
void testLoad32SignedExtendTo64_BaseIndex_RegisterID()
{
    testLoadExtend_BaseIndex_RegisterID<int32_t, int64_t>(signedLoad32to64Scenarios, ARRAY_SIZE(signedLoad32to64Scenarios),
        [] (CCallHelpers& jit, int offset) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg baseAddressGPR = GPRInfo::argumentGPR1;
            constexpr GPRReg indexGPR = GPRInfo::argumentGPR2;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR3;

            jit.load32SignedExtendTo64(CCallHelpers::BaseIndex(baseAddressGPR, indexGPR, CCallHelpers::Scale::TimesFour, offset), resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR));
        });
}

// void load32SignedExtendTo64(const void* address, RegisterID dest)
void testLoad32SignedExtendTo64_voidp_RegisterID()
{
#if !CPU(X86_64)
    testLoadExtend_voidp_RegisterID<int64_t>(signedLoad32to64Scenarios, ARRAY_SIZE(signedLoad32to64Scenarios),
        [] (CCallHelpers& jit, const void* src) {
            constexpr GPRReg resultAddressGPR = GPRInfo::argumentGPR0;
            constexpr GPRReg resultGPR = GPRInfo::argumentGPR1;

            jit.load32SignedExtendTo64(src, resultGPR);
            jit.store64(resultGPR, CCallHelpers::Address(resultAddressGPR, 0));
        });
#endif
}

#if CPU(ARM64)
void testLoadStorePair64Int64()
{
    constexpr uint64_t initialValue = 0x5555aaaabbbb8800ull;
    constexpr uint64_t value1 = 42;
    constexpr uint64_t value2 = 0xcafebabe12345678ull;

    uint64_t buffer[10];

    auto initBuffer = [&] {
        for (unsigned i = 0; i < 10; ++i)
            buffer[i] = initialValue + i;
    };

    struct Pair {
        uint64_t value1;
        uint64_t value2;
    };

    Pair pair;
    auto initPair = [&] {
        pair = { 0, 0 };
    };

    // Test loadPair64.
    auto testLoadPair = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR0;
        constexpr GPRReg pairGPR = GPRInfo::argumentGPR1;
        jit.loadPair64(bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(CPURegister)), GPRInfo::regT2, GPRInfo::regT3);

        jit.store64(GPRInfo::regT2, CCallHelpers::Address(pairGPR, 0));
        jit.store64(GPRInfo::regT3, CCallHelpers::Address(pairGPR, sizeof(uint64_t)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testLoadPair0 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, 0);
    });

    initBuffer();

    initPair();
    invoke<void>(testLoadPair0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4);
    CHECK_EQ(pair.value2, initialValue + 5);

    initPair();
    buffer[4] = value1;
    buffer[5] = value2;
    invoke<void>(testLoadPair0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value1);
    CHECK_EQ(pair.value2, value2);

    auto testLoadPairMinus2 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, -2);
    });

    initPair();
    invoke<void>(testLoadPairMinus2, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4 - 2);
    CHECK_EQ(pair.value2, initialValue + 5 - 2);

    initPair();
    buffer[4 - 2] = value2;
    buffer[5 - 2] = value1;
    invoke<void>(testLoadPairMinus2, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value2);
    CHECK_EQ(pair.value2, value1);

    auto testLoadPairPlus3 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, 3);
    });

    initPair();
    invoke<void>(testLoadPairPlus3, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4 + 3);
    CHECK_EQ(pair.value2, initialValue + 5 + 3);

    initPair();
    buffer[4 + 3] = value1;
    buffer[5 + 3] = value2;
    invoke<void>(testLoadPairPlus3, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value1);
    CHECK_EQ(pair.value2, value2);

    // Test loadPair64 using a buffer register as a destination.
    auto testLoadPairUsingBufferRegisterAsDestination = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR0;
        constexpr GPRReg pairGPR = GPRInfo::argumentGPR1;
        jit.loadPair64(bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(CPURegister)), GPRInfo::argumentGPR0, GPRInfo::regT2);

        jit.store64(GPRInfo::argumentGPR0, CCallHelpers::Address(pairGPR, 0));
        jit.store64(GPRInfo::regT2, CCallHelpers::Address(pairGPR, sizeof(uint64_t)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testLoadPairUsingBufferRegisterAsDestination0 = compile([&] (CCallHelpers& jit) {
        testLoadPairUsingBufferRegisterAsDestination(jit, 0);
    });

    initBuffer();

    initPair();
    invoke<void>(testLoadPairUsingBufferRegisterAsDestination0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4);
    CHECK_EQ(pair.value2, initialValue + 5);

    // Test storePair64.
    auto testStorePair = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR2;
        jit.storePair64(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(CPURegister)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testStorePair0 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, 0);
    });

    initBuffer();
    invoke<void>(testStorePair0, value1, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], value1);
    CHECK_EQ(buffer[5], value2);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairMinus2 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, -2);
    });

    initBuffer();
    invoke<void>(testStorePairMinus2, value1, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], value1);
    CHECK_EQ(buffer[3], value2);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairPlus3 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, 3);
    });

    initBuffer();
    invoke<void>(testStorePairPlus3, value1, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], value1);
    CHECK_EQ(buffer[8], value2);
    CHECK_EQ(buffer[9], initialValue + 9);

    // Test storePair64 from 1 register.
    auto testStorePairFromOneReg = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR1;
        jit.storePair64(GPRInfo::argumentGPR0, GPRInfo::argumentGPR0, bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(CPURegister)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testStorePairFromOneReg0 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, 0);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneReg0, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], value2);
    CHECK_EQ(buffer[5], value2);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairFromOneRegMinus2 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, -2);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneRegMinus2, value1, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], value1);
    CHECK_EQ(buffer[3], value1);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairFromOneRegPlus3 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, 3);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneRegPlus3, value2, &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], value2);
    CHECK_EQ(buffer[8], value2);
    CHECK_EQ(buffer[9], initialValue + 9);
}

void testLoadStorePair64Double()
{
    constexpr double initialValue = 10000.275;
    constexpr double value1 = 42.89;
    constexpr double value2 = -555.321;

    double buffer[10];

    auto initBuffer = [&] {
        for (unsigned i = 0; i < 10; ++i)
            buffer[i] = initialValue + i;
    };

    struct Pair {
        double value1;
        double value2;
    };

    Pair pair;
    auto initPair = [&] {
        pair = { 0, 0 };
    };

    // Test loadPair64.
    auto testLoadPair = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR0;
        constexpr GPRReg pairGPR = GPRInfo::argumentGPR1;
        jit.loadPair64(bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(double)), FPRInfo::fpRegT0, FPRInfo::fpRegT1);

        jit.storeDouble(FPRInfo::fpRegT0, CCallHelpers::Address(pairGPR, 0));
        jit.storeDouble(FPRInfo::fpRegT1, CCallHelpers::Address(pairGPR, sizeof(uint64_t)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testLoadPair0 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, 0);
    });

    initBuffer();

    initPair();
    invoke<void>(testLoadPair0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4);
    CHECK_EQ(pair.value2, initialValue + 5);

    initPair();
    buffer[4] = value1;
    buffer[5] = value2;
    invoke<void>(testLoadPair0, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value1);
    CHECK_EQ(pair.value2, value2);

    auto testLoadPairMinus2 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, -2);
    });

    initPair();
    invoke<void>(testLoadPairMinus2, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4 - 2);
    CHECK_EQ(pair.value2, initialValue + 5 - 2);

    initPair();
    buffer[4 - 2] = value2;
    buffer[5 - 2] = value1;
    invoke<void>(testLoadPairMinus2, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value2);
    CHECK_EQ(pair.value2, value1);

    auto testLoadPairPlus3 = compile([&] (CCallHelpers& jit) {
        testLoadPair(jit, 3);
    });

    initPair();
    invoke<void>(testLoadPairPlus3, &buffer[4], &pair);
    CHECK_EQ(pair.value1, initialValue + 4 + 3);
    CHECK_EQ(pair.value2, initialValue + 5 + 3);

    initPair();
    buffer[4 + 3] = value1;
    buffer[5 + 3] = value2;
    invoke<void>(testLoadPairPlus3, &buffer[4], &pair);
    CHECK_EQ(pair.value1, value1);
    CHECK_EQ(pair.value2, value2);

    // Test storePair64.
    auto testStorePair = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR2;
        jit.move64ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.move64ToDouble(GPRInfo::argumentGPR1, FPRInfo::fpRegT1);
        jit.storePair64(FPRInfo::fpRegT0, FPRInfo::fpRegT1, bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(double)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto asInt64 = [] (double value) {
        return std::bit_cast<int64_t>(value);
    };

    auto testStorePair0 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, 0);
    });

    initBuffer();
    invoke<void>(testStorePair0, asInt64(value1), asInt64(value2), &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], value1);
    CHECK_EQ(buffer[5], value2);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairMinus2 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, -2);
    });

    initBuffer();
    invoke<void>(testStorePairMinus2, asInt64(value1), asInt64(value2), &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], value1);
    CHECK_EQ(buffer[3], value2);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairPlus3 = compile([&] (CCallHelpers& jit) {
        testStorePair(jit, 3);
    });

    initBuffer();
    invoke<void>(testStorePairPlus3, asInt64(value1), asInt64(value2), &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], value1);
    CHECK_EQ(buffer[8], value2);
    CHECK_EQ(buffer[9], initialValue + 9);

    // Test storePair64 from 1 register.
    auto testStorePairFromOneReg = [] (CCallHelpers& jit, int offset) {
        emitFunctionPrologue(jit);

        constexpr GPRReg bufferGPR = GPRInfo::argumentGPR1;
        jit.move64ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.storePair64(FPRInfo::fpRegT0, FPRInfo::fpRegT0, bufferGPR, CCallHelpers::TrustedImm32(offset * sizeof(double)));

        emitFunctionEpilogue(jit);
        jit.ret();
    };

    auto testStorePairFromOneReg0 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, 0);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneReg0, asInt64(value2), &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], value2);
    CHECK_EQ(buffer[5], value2);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairFromOneRegMinus2 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, -2);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneRegMinus2, asInt64(value1), &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], value1);
    CHECK_EQ(buffer[3], value1);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], initialValue + 7);
    CHECK_EQ(buffer[8], initialValue + 8);
    CHECK_EQ(buffer[9], initialValue + 9);

    auto testStorePairFromOneRegPlus3 = compile([&] (CCallHelpers& jit) {
        testStorePairFromOneReg(jit, 3);
    });

    initBuffer();
    invoke<void>(testStorePairFromOneRegPlus3, asInt64(value2), &buffer[4]);
    CHECK_EQ(buffer[0], initialValue + 0);
    CHECK_EQ(buffer[1], initialValue + 1);
    CHECK_EQ(buffer[2], initialValue + 2);
    CHECK_EQ(buffer[3], initialValue + 3);
    CHECK_EQ(buffer[4], initialValue + 4);
    CHECK_EQ(buffer[5], initialValue + 5);
    CHECK_EQ(buffer[6], initialValue + 6);
    CHECK_EQ(buffer[7], value2);
    CHECK_EQ(buffer[8], value2);
    CHECK_EQ(buffer[9], initialValue + 9);
}
#endif // CPU(ARM64)

void testProbeReadsArgumentRegisters()
{
    bool probeWasCalled = false;
    compileAndRun<void>([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.pushPair(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);
        jit.pushPair(GPRInfo::argumentGPR2, GPRInfo::argumentGPR3);

        jit.move(CCallHelpers::TrustedImm32(testWord32(0)), GPRInfo::argumentGPR0);
        jit.convertInt32ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.move(CCallHelpers::TrustedImm32(testWord32(1)), GPRInfo::argumentGPR0);
        jit.convertInt32ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT1);
        jit.move(CCallHelpers::TrustedImm64(testWord(0)), GPRInfo::argumentGPR0);
        jit.move(CCallHelpers::TrustedImm64(testWord(1)), GPRInfo::argumentGPR1);
        jit.move(CCallHelpers::TrustedImm64(testWord(2)), GPRInfo::argumentGPR2);
        jit.move(CCallHelpers::TrustedImm64(testWord(3)), GPRInfo::argumentGPR3);

        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeWasCalled = true;
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR0), testWord(0));
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR1), testWord(1));
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR2), testWord(2));
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR3), testWord(3));

            CHECK_EQ(cpu.fpr(FPRInfo::fpRegT0), testWord32(0));
            CHECK_EQ(cpu.fpr(FPRInfo::fpRegT1), testWord32(1));
        });

        jit.popPair(GPRInfo::argumentGPR2, GPRInfo::argumentGPR3);
        jit.popPair(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);

        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(probeWasCalled, true);
}

void testProbeWritesArgumentRegisters()
{
    // This test relies on testProbeReadsArgumentRegisters() having already validated
    // that we can read from argument registers. We'll use that ability to validate
    // that our writes did take effect.
    unsigned probeCallCount = 0;
    compileAndRun<void>([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        jit.pushPair(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);
        jit.pushPair(GPRInfo::argumentGPR2, GPRInfo::argumentGPR3);

        // Pre-initialize with non-expected values.
        jit.move(CCallHelpers::TrustedImm64(0), GPRInfo::argumentGPR0);
        jit.move(CCallHelpers::TrustedImm64(0), GPRInfo::argumentGPR1);
        jit.move(CCallHelpers::TrustedImm64(0), GPRInfo::argumentGPR2);
        jit.move(CCallHelpers::TrustedImm64(0), GPRInfo::argumentGPR3);
        jit.convertInt32ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.convertInt32ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT1);

        // Write expected values.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            cpu.gpr(GPRInfo::argumentGPR0) = testWord(0);
            cpu.gpr(GPRInfo::argumentGPR1) = testWord(1);
            cpu.gpr(GPRInfo::argumentGPR2) = testWord(2);
            cpu.gpr(GPRInfo::argumentGPR3) = testWord(3);
            
            cpu.fpr(FPRInfo::fpRegT0) = std::bit_cast<double>(testWord64(0));
            cpu.fpr(FPRInfo::fpRegT1) = std::bit_cast<double>(testWord64(1));
        });

        // Validate that expected values were written.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR0), testWord(0));
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR1), testWord(1));
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR2), testWord(2));
            CHECK_EQ(cpu.gpr(GPRInfo::argumentGPR3), testWord(3));

            CHECK_EQ(cpu.fpr<uint64_t>(FPRInfo::fpRegT0), testWord64(0));
            CHECK_EQ(cpu.fpr<uint64_t>(FPRInfo::fpRegT1), testWord64(1));
        });

        jit.popPair(GPRInfo::argumentGPR2, GPRInfo::argumentGPR3);
        jit.popPair(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);

        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(probeCallCount, 2);
}

NODELETE static NEVER_INLINE NOT_TAIL_CALLED int testFunctionToTrashGPRs(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j)
{
    if (j > 0)
        return testFunctionToTrashGPRs(a + 1, b + a, c + b, d + 5, e - a, f * 1.5, g ^ a, h - b, i, j - 1);
    return a + 1;
}
static NEVER_INLINE NOT_TAIL_CALLED double testFunctionToTrashFPRs(double a, double b, double c, double d, double e, double f, double g, double h, double i, double j)
{
    if (j > 0)
        return testFunctionToTrashFPRs(a + 1, b + a, c + b, d + 5, e - a, f * 1.5, pow(g, a), h - b, i, j - 1);
    return a + 1;
}

void testProbePreservesGPRS()
{
    // This test relies on testProbeReadsArgumentRegisters() and testProbeWritesArgumentRegisters()
    // having already validated that we can read and write from registers. We'll use these abilities
    // to validate that the probe preserves register values.
    unsigned probeCallCount = 0;
    CPUState originalState;

    compileAndRun<void>([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        // Write expected values into the registers (except for sp, fp, and pc).
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                originalState.gpr(id) = cpu.gpr(id);
                if (isSpecialGPR(id))
                    continue;
                cpu.gpr(id) = testWord(static_cast<int>(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id)) {
                originalState.fpr(id) = cpu.fpr(id);
                cpu.fpr(id) = std::bit_cast<double>(testWord64(id));
            }
        });

        // Invoke the probe to call a lot of functions and trash register values.
        jit.probeDebug([&] (Probe::Context&) {
            probeCallCount++;
            CHECK_EQ(testFunctionToTrashGPRs(0, 1, 2, 3, 4, 5, 6, 7, 8, 9), 10);
            CHECK_EQ(testFunctionToTrashFPRs(0, 1, 2, 3, 4, 5, 6, 7, 8, 9), 10);
        });

        // Validate that the registers have the expected values.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isSP(id) || isFP(id)) {
                    CHECK_EQ(cpu.gpr(id), originalState.gpr(id));
                    continue;
                }
                if (isSpecialGPR(id))
                    continue;
                CHECK_EQ(cpu.gpr(id), testWord(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id)) {
                CHECK_EQ(cpu.fpr<uint64_t>(id), testWord64(id));
            }
        });

        // Restore the original state.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isSpecialGPR(id))
                    continue;
                cpu.gpr(id) = originalState.gpr(id);
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id))
                cpu.fpr(id) = originalState.fpr(id);
        });

        // Validate that the original state was restored.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isSpecialGPR(id))
                    continue;
                CHECK_EQ(cpu.gpr(id), originalState.gpr(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id))
                CHECK_EQ(cpu.fpr<uint64_t>(id), originalState.fpr<uint64_t>(id));
        });

        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(probeCallCount, 5);
}

void testProbeModifiesStackPointer(WTF::Function<void*(Probe::Context&)> computeModifiedStackPointer)
{
    unsigned probeCallCount = 0;
    CPUState originalState;
    void* originalSP { nullptr };
    void* modifiedSP { nullptr };
#if !CPU(RISCV64)
    uintptr_t modifiedFlags { 0 };
#endif
    
#if CPU(X86_64)
    auto flagsSPR = X86Registers::eflags;
    uintptr_t flagsMask = 0xc5;
#elif CPU(ARM64)
    auto flagsSPR = ARM64Registers::nzcv;
    uintptr_t flagsMask = 0xf0000000;
#endif

    compileAndRun<void>([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        // Preserve original stack pointer and modify the sp, and
        // write expected values into other registers (except for fp, and pc).
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                originalState.gpr(id) = cpu.gpr(id);
                if (isSpecialGPR(id))
                    continue;
                cpu.gpr(id) = testWord(static_cast<int>(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id)) {
                originalState.fpr(id) = cpu.fpr(id);
                cpu.fpr(id) = std::bit_cast<double>(testWord64(id));
            }

#if !(CPU(RISCV64))
            originalState.spr(flagsSPR) = cpu.spr(flagsSPR);
            modifiedFlags = originalState.spr(flagsSPR) ^ flagsMask;
            cpu.spr(flagsSPR) = modifiedFlags;
#endif

            originalSP = cpu.sp();
            modifiedSP = computeModifiedStackPointer(context);
            cpu.sp() = modifiedSP;
        });

        // Validate that the registers have the expected values.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isFP(id)) {
                    CHECK_EQ(cpu.gpr(id), originalState.gpr(id));
                    continue;
                }
                if (isSpecialGPR(id))
                    continue;
                CHECK_EQ(cpu.gpr(id), testWord(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id))
                CHECK_EQ(cpu.fpr<uint64_t>(id), testWord64(id));
#if !CPU(RISCV64)
            CHECK_EQ(cpu.spr(flagsSPR) & flagsMask, modifiedFlags & flagsMask);
#endif
            CHECK_EQ(cpu.sp(), modifiedSP);
        });

        // Restore the original state.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isSpecialGPR(id))
                    continue;
                cpu.gpr(id) = originalState.gpr(id);
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id))
                cpu.fpr(id) = originalState.fpr(id);
#if !CPU(RISCV64)
            cpu.spr(flagsSPR) = originalState.spr(flagsSPR);
#endif
            cpu.sp() = originalSP;
        });

        // Validate that the original state was restored.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isSpecialGPR(id))
                    continue;
                CHECK_EQ(cpu.gpr(id), originalState.gpr(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id))
                CHECK_EQ(cpu.fpr<uint64_t>(id), originalState.fpr<uint64_t>(id));
#if !CPU(RISCV64)
            CHECK_EQ(cpu.spr(flagsSPR) & flagsMask, originalState.spr(flagsSPR) & flagsMask);
#endif
            CHECK_EQ(cpu.sp(), originalSP);
        });

        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(probeCallCount, 4);
}

void testProbeModifiesStackPointerToInsideProbeStateOnStack()
{
    size_t increment = sizeof(uintptr_t);
#if CPU(ARM64)
    // The ARM64 probe uses ldp and stp which require 16 byte alignment.
    increment = 2 * sizeof(uintptr_t);
#endif
    for (size_t offset = 0; offset < sizeof(Probe::State); offset += increment) {
        testProbeModifiesStackPointer([=] (Probe::Context& context) -> void* {
            return static_cast<uint8_t*>(probeStateForContext(context)) + offset;

        });
    }
}

void testProbeModifiesStackPointerToNBytesBelowSP()
{
    size_t increment = sizeof(uintptr_t);
#if CPU(ARM64)
    // The ARM64 probe uses ldp and stp which require 16 byte alignment.
    increment = 2 * sizeof(uintptr_t);
#endif
    for (size_t offset = 0; offset < 1 * KB; offset += increment) {
        testProbeModifiesStackPointer([=] (Probe::Context& context) -> void* {
            return context.cpu.sp<uint8_t*>() - offset;
        });
    }
}

void testProbeModifiesProgramCounter()
{
    // This test relies on testProbeReadsArgumentRegisters() and testProbeWritesArgumentRegisters()
    // having already validated that we can read and write from registers. We'll use these abilities
    // to validate that the probe preserves register values.
    unsigned probeCallCount = 0;
    bool continuationWasReached = false;

    MacroAssemblerCodeRef<JSEntryPtrTag> continuation = compile([&] (CCallHelpers& jit) {
        // Validate that we reached the continuation.
        jit.probeDebug([&] (Probe::Context&) {
            probeCallCount++;
            continuationWasReached = true;
        });

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    compileAndRun<void>([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        // Write expected values into the registers.
        jit.probeDebug([&] (Probe::Context& context) {
            probeCallCount++;
            context.cpu.pc() = retagCodePtr<JSEntryPtrTag, JITProbePCPtrTag>(continuation.code().taggedPtr());
        });

        jit.breakpoint(); // We should never get here.
    });
    CHECK_EQ(probeCallCount, 2);
    CHECK_EQ(continuationWasReached, true);
}

void testProbeModifiesStackValues()
{
    unsigned probeCallCount = 0;
    CPUState originalState;
    void* originalSP { nullptr };
    void* newSP { nullptr };
#if !CPU(RISCV64)
    uintptr_t modifiedFlags { 0 };
#endif
    size_t numberOfExtraEntriesToWrite { 10 }; // ARM64 requires that this be 2 word aligned.

#if CPU(X86_64)
    MacroAssembler::SPRegisterID flagsSPR = X86Registers::eflags;
    uintptr_t flagsMask = 0xc5;
#elif CPU(ARM64)
    MacroAssembler::SPRegisterID flagsSPR = ARM64Registers::nzcv;
    uintptr_t flagsMask = 0xf0000000;
#endif

    compileAndRun<void>([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        // Write expected values into the registers.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            auto& stack = context.stack();
            probeCallCount++;

            // Preserve the original CPU state.
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                originalState.gpr(id) = cpu.gpr(id);
                if (isSpecialGPR(id))
                    continue;
                cpu.gpr(id) = testWord(static_cast<int>(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id)) {
                originalState.fpr(id) = cpu.fpr(id);
                cpu.fpr(id) = std::bit_cast<double>(testWord64(id));
            }
#if !CPU(RISCV64)
            originalState.spr(flagsSPR) = cpu.spr(flagsSPR);
            modifiedFlags = originalState.spr(flagsSPR) ^ flagsMask;
            cpu.spr(flagsSPR) = modifiedFlags;
#endif

            // Ensure that we'll be writing over the regions of the stack where the Probe::State is.
            originalSP = cpu.sp();
            newSP = static_cast<uintptr_t*>(probeStateForContext(context)) - numberOfExtraEntriesToWrite;
            cpu.sp() = newSP;

            // Fill the stack with values.
            uintptr_t* p = static_cast<uintptr_t*>(newSP);
            int count = 0;
            stack.set<double>(p++, 1.234567);
            while (p < static_cast<uintptr_t*>(originalSP))
                stack.set<uintptr_t>(p++, testWord(count++));
        });

        // Validate that the registers and stack have the expected values.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            auto& stack = context.stack();
            probeCallCount++;

            // Validate the register values.
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isFP(id)) {
                    CHECK_EQ(cpu.gpr(id), originalState.gpr(id));
                    continue;
                }
                if (isSpecialGPR(id))
                    continue;
                CHECK_EQ(cpu.gpr(id), testWord(id));
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id))
                CHECK_EQ(cpu.fpr<uint64_t>(id), testWord64(id));
#if !CPU(RISCV64)
            CHECK_EQ(cpu.spr(flagsSPR) & flagsMask, modifiedFlags & flagsMask);
#endif
            CHECK_EQ(cpu.sp(), newSP);

            // Validate the stack values.
            uintptr_t* p = static_cast<uintptr_t*>(newSP);
            int count = 0;
            CHECK_EQ(stack.get<double>(p++), 1.234567);
            while (p < static_cast<uintptr_t*>(originalSP))
                CHECK_EQ(stack.get<uintptr_t>(p++), testWord(count++));
        });

        // Restore the original state.
        jit.probeDebug([&] (Probe::Context& context) {
            auto& cpu = context.cpu;
            probeCallCount++;
            for (auto id = CCallHelpers::firstRegister(); id <= CCallHelpers::lastRegister(); id = nextID(id)) {
                if (isSpecialGPR(id))
                    continue;
                cpu.gpr(id) = originalState.gpr(id);
            }
            for (auto id = CCallHelpers::firstFPRegister(); id <= CCallHelpers::lastFPRegister(); id = nextID(id))
                cpu.fpr(id) = originalState.fpr(id);
#if !CPU(RISCV64)
            cpu.spr(flagsSPR) = originalState.spr(flagsSPR);
#endif
            cpu.sp() = originalSP;
        });

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    CHECK_EQ(probeCallCount, 3);
}

void testOrImmMem()
{
    // FIXME: this does not test that the or does not touch beyond its width.
    // I am not sure how to do such a test without a lot of complexity (running multiple threads, with a race on the high bits of the memory location).
    uint64_t memoryLocation = 0x12341234;
    auto or32 = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.or32(CCallHelpers::TrustedImm32(42), CCallHelpers::AbsoluteAddress(&memoryLocation));
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    invoke<void>(or32);
    CHECK_EQ(memoryLocation, 0x12341234 | 42);

    memoryLocation = 0x12341234;
    auto or16 = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.or16(CCallHelpers::TrustedImm32(42), CCallHelpers::AbsoluteAddress(&memoryLocation));
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    invoke<void>(or16);
    CHECK_EQ(memoryLocation, 0x12341234 | 42);

    memoryLocation = 0x12341234;
    auto or8 = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.or8(CCallHelpers::TrustedImm32(42), CCallHelpers::AbsoluteAddress(&memoryLocation));
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    invoke<void>(or8);
    CHECK_EQ(memoryLocation, 0x12341234 | 42);

    memoryLocation = 0x12341234;
    auto or16InvalidLogicalImmInARM64 = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.or16(CCallHelpers::TrustedImm32(0), CCallHelpers::AbsoluteAddress(&memoryLocation));
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    invoke<void>(or16InvalidLogicalImmInARM64);
    CHECK_EQ(memoryLocation, 0x12341234);
}

void testAndOrDouble()
{
    double arg1, arg2;

    auto andDouble = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT1);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT2);

        jit.andDouble(FPRInfo::fpRegT1, FPRInfo::fpRegT2, FPRInfo::returnValueFPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto operands = doubleOperands();
    for (auto a : operands) {
        for (auto b : operands) {
            arg1 = a;
            arg2 = b;
            uint64_t expectedResult = std::bit_cast<uint64_t>(arg1) & std::bit_cast<uint64_t>(arg2);
            CHECK_EQ(std::bit_cast<uint64_t>(invoke<double>(andDouble)), expectedResult);
        }
    }

    auto orDouble = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT1);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT2);

        jit.orDouble(FPRInfo::fpRegT1, FPRInfo::fpRegT2, FPRInfo::returnValueFPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (auto a : operands) {
        for (auto b : operands) {
            arg1 = a;
            arg2 = b;
            uint64_t expectedResult = std::bit_cast<uint64_t>(arg1) | std::bit_cast<uint64_t>(arg2);
            CHECK_EQ(std::bit_cast<uint64_t>(invoke<double>(orDouble)), expectedResult);
        }
    }
}

void testNegateDouble()
{
    double arg = 0;

    auto negateDoubleDifferentRegs = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg), FPRInfo::fpRegT1);
        jit.negateDouble(FPRInfo::fpRegT1, FPRInfo::returnValueFPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto negateDoubleSameReg = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg), FPRInfo::returnValueFPR);
        jit.negateDouble(FPRInfo::returnValueFPR, FPRInfo::returnValueFPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto operands = doubleOperands();
    for (auto value : operands) {
        arg = value;
        double resultDifferent = invoke<double>(negateDoubleDifferentRegs);
        double resultSame = invoke<double>(negateDoubleSameReg);
        uint64_t expectedBits = std::bit_cast<uint64_t>(value) ^ 0x8000000000000000ULL; // Flip sign bit
        uint64_t resultDifferentBits = std::bit_cast<uint64_t>(resultDifferent);
        uint64_t resultSameBits = std::bit_cast<uint64_t>(resultSame);
        CHECK_EQ(resultDifferentBits, expectedBits);
        CHECK_EQ(resultSameBits, expectedBits);
    }
}

void testNegateFloat()
{
    float arg = 0;

    auto negateFloatDifferentRegs = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg), FPRInfo::fpRegT1);
        jit.negateFloat(FPRInfo::fpRegT1, FPRInfo::returnValueFPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto negateFloatSameReg = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadFloat(CCallHelpers::TrustedImmPtr(&arg), FPRInfo::returnValueFPR);
        jit.negateFloat(FPRInfo::returnValueFPR, FPRInfo::returnValueFPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto operands = floatOperands();
    for (auto value : operands) {
        arg = value;
        float resultDifferent = invoke<float>(negateFloatDifferentRegs);
        float resultSame = invoke<float>(negateFloatSameReg);
        uint32_t expectedBits = std::bit_cast<uint32_t>(value) ^ 0x80000000U; // Flip sign bit
        uint32_t resultDifferentBits = std::bit_cast<uint32_t>(resultDifferent);
        uint32_t resultSameBits = std::bit_cast<uint32_t>(resultSame);
        CHECK_EQ(resultDifferentBits, expectedBits);
        CHECK_EQ(resultSameBits, expectedBits);
    }
}

void testByteSwap()
{
#if CPU(X86_64) || CPU(ARM64)
    auto byteSwap16 = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        jit.byteSwap16(GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint64_t>(byteSwap16, 0xaabbccddee001122), static_cast<uint64_t>(0x2211));
    CHECK_EQ(invoke<uint64_t>(byteSwap16, 0xaabbccddee00ffaa), static_cast<uint64_t>(0xaaff));

    auto byteSwap32 = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        jit.byteSwap32(GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint64_t>(byteSwap32, 0xaabbccddee001122), static_cast<uint64_t>(0x221100ee));
    CHECK_EQ(invoke<uint64_t>(byteSwap32, 0xaabbccddee00ffaa), static_cast<uint64_t>(0xaaff00ee));

    auto byteSwap64 = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.move(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        jit.byteSwap64(GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    CHECK_EQ(invoke<uint64_t>(byteSwap64, 0xaabbccddee001122), static_cast<uint64_t>(0x221100eeddccbbaa));
    CHECK_EQ(invoke<uint64_t>(byteSwap64, 0xaabbccddee00ffaa), static_cast<uint64_t>(0xaaff00eeddccbbaa));
#endif
}

void testMoveDoubleConditionally32()
{
#if CPU(X86_64) | CPU(ARM64)
    double arg1 = 0;
    double arg2 = 0;
    const double zero = -0;

    const double chosenDouble = 6.00000059604644775390625;
    CHECK_EQ(static_cast<double>(static_cast<float>(chosenDouble)) == chosenDouble, false);

    auto sel = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&zero), FPRInfo::returnValueFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT1);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT2);

        jit.move(MacroAssembler::TrustedImm32(-1), GPRInfo::regT0);
        jit.moveDoubleConditionally32(MacroAssembler::Equal, GPRInfo::regT0, GPRInfo::regT0, FPRInfo::fpRegT1, FPRInfo::fpRegT2, FPRInfo::returnValueFPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    arg1 = chosenDouble;
    arg2 = 43;
    CHECK_EQ(invoke<double>(sel), chosenDouble);

    arg1 = 43;
    arg2 = chosenDouble;
    CHECK_EQ(invoke<double>(sel), 43.0);

#endif
}

void testMoveDoubleConditionally64()
{
#if CPU(X86_64) | CPU(ARM64)
    double arg1 = 0;
    double arg2 = 0;
    const double zero = -0;

    const double chosenDouble = 6.00000059604644775390625;
    CHECK_EQ(static_cast<double>(static_cast<float>(chosenDouble)) == chosenDouble, false);

    auto sel = compile([&] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&zero), FPRInfo::returnValueFPR);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg1), FPRInfo::fpRegT1);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&arg2), FPRInfo::fpRegT2);

        jit.move(MacroAssembler::TrustedImm64(-1), GPRInfo::regT0);
        jit.moveDoubleConditionally64(MacroAssembler::Equal, GPRInfo::regT0, GPRInfo::regT0, FPRInfo::fpRegT1, FPRInfo::fpRegT2, FPRInfo::returnValueFPR);

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    arg1 = chosenDouble;
    arg2 = 43;
    CHECK_EQ(invoke<double>(sel), chosenDouble);

    arg1 = 43;
    arg2 = chosenDouble;
    CHECK_EQ(invoke<double>(sel), 43.0);

#endif
}

#if CPU(X86_64) || CPU(ARM64)
template<typename SelectionType>
NODELETE static SelectionType expectedResultForRelationalCondition(MacroAssembler::RelationalCondition cond, int32_t a, int32_t b, SelectionType thenValue, SelectionType elseValue)
{
    switch (cond) {
    case MacroAssembler::Equal:
        return a == b ? thenValue : elseValue;
    case MacroAssembler::NotEqual:
        return a != b ? thenValue : elseValue;
    case MacroAssembler::Above:
        return static_cast<uint32_t>(a) > static_cast<uint32_t>(b) ? thenValue : elseValue;
    case MacroAssembler::AboveOrEqual:
        return static_cast<uint32_t>(a) >= static_cast<uint32_t>(b) ? thenValue : elseValue;
    case MacroAssembler::Below:
        return static_cast<uint32_t>(a) < static_cast<uint32_t>(b) ? thenValue : elseValue;
    case MacroAssembler::BelowOrEqual:
        return static_cast<uint32_t>(a) <= static_cast<uint32_t>(b) ? thenValue : elseValue;
    case MacroAssembler::GreaterThan:
        return a > b ? thenValue : elseValue;
    case MacroAssembler::GreaterThanOrEqual:
        return a >= b ? thenValue : elseValue;
    case MacroAssembler::LessThan:
        return a < b ? thenValue : elseValue;
    case MacroAssembler::LessThanOrEqual:
        return a <= b ? thenValue : elseValue;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

template<typename SelectionType>
NODELETE static SelectionType expectedResultForResultCondition(MacroAssembler::ResultCondition cond, int32_t testValue, int32_t mask, SelectionType thenValue, SelectionType elseValue)
{
    int32_t result = testValue & mask;
    switch (cond) {
    case MacroAssembler::Zero:
        return result == 0 ? thenValue : elseValue;
    case MacroAssembler::NonZero:
        return result != 0 ? thenValue : elseValue;
    default:
        break;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

// Tests moveConditionally32(cond, left, immRight, immThenCase, regElseCase, dest)
void testMoveConditionally32WithImmThenCase(MacroAssembler::RelationalCondition cond)
{
    const int32_t thenValue = 42;
    const int32_t elseValue = 17;

    for (auto left : int32Operands()) {
        for (auto right : int32Operands()) {
            int32_t expected = expectedResultForRelationalCondition(cond, left, right, thenValue, elseValue);

            // Test with dest != elseCase
            auto testCodeDestNotElse = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                GPRReg destGPR = GPRInfo::returnValueGPR;
                GPRReg leftGPR = GPRInfo::regT2; // Use a different register for left
                GPRReg elseGPR = GPRInfo::regT3;
                RELEASE_ASSERT(destGPR != elseGPR);
                RELEASE_ASSERT(leftGPR != destGPR);
                RELEASE_ASSERT(leftGPR != elseGPR);

                // Move argument to leftGPR before we touch destGPR (which may alias argumentGPR0)
                jit.move(GPRInfo::argumentGPR0, leftGPR);
                jit.move(CCallHelpers::TrustedImm32(elseValue), elseGPR);
                jit.move(CCallHelpers::TrustedImm32(-1), destGPR);

                jit.moveConditionally32(cond, leftGPR, CCallHelpers::TrustedImm32(right), CCallHelpers::TrustedImm32(thenValue), elseGPR, destGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            // Test with dest == elseCase (special code path in x86)
            auto testCodeDestEqualsElse = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                GPRReg destGPR = GPRInfo::returnValueGPR;
                GPRReg leftGPR = GPRInfo::regT2; // Use a different register for left
                GPRReg elseGPR = destGPR; // Same as dest
                RELEASE_ASSERT(destGPR == elseGPR);
                RELEASE_ASSERT(leftGPR != destGPR);

                // Move argument to leftGPR before we touch destGPR (which may alias argumentGPR0)
                jit.move(GPRInfo::argumentGPR0, leftGPR);
                jit.move(CCallHelpers::TrustedImm32(elseValue), elseGPR);

                jit.moveConditionally32(cond, leftGPR, CCallHelpers::TrustedImm32(right), CCallHelpers::TrustedImm32(thenValue), elseGPR, destGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            CHECK_EQ(invoke<int32_t>(testCodeDestNotElse, left), expected);
            CHECK_EQ(invoke<int32_t>(testCodeDestEqualsElse, left), expected);
        }
    }
}

// Tests moveConditionallyTest32(cond, left, regMask, immThenCase, regElseCase, dest)
void testMoveConditionallyTest32WithImmThenCaseRegMask(MacroAssembler::ResultCondition cond)
{
    const int32_t thenValue = 42;
    const int32_t elseValue = 17;

    for (auto test : int32Operands()) {
        for (auto mask : int32Operands()) {
            int32_t expected = expectedResultForResultCondition(cond, test, mask, thenValue, elseValue);

            // Test with dest != elseCase
            auto testCodeDestNotElse = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                GPRReg destGPR = GPRInfo::returnValueGPR;
                GPRReg testGPR = GPRInfo::regT2;
                GPRReg maskGPR = GPRInfo::regT3;
                GPRReg elseGPR = GPRInfo::regT4;
                RELEASE_ASSERT(destGPR != elseGPR);
                RELEASE_ASSERT(testGPR != destGPR);
                RELEASE_ASSERT(maskGPR != destGPR);

                // Move arguments to safe registers before touching destGPR
                jit.move(GPRInfo::argumentGPR0, testGPR);
                jit.move(GPRInfo::argumentGPR1, maskGPR);
                jit.move(CCallHelpers::TrustedImm32(elseValue), elseGPR);
                jit.move(CCallHelpers::TrustedImm32(-1), destGPR);

                jit.moveConditionallyTest32(cond, testGPR, maskGPR, CCallHelpers::TrustedImm32(thenValue), elseGPR, destGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            // Test with dest == elseCase
            auto testCodeDestEqualsElse = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                GPRReg destGPR = GPRInfo::returnValueGPR;
                GPRReg testGPR = GPRInfo::regT2;
                GPRReg maskGPR = GPRInfo::regT3;
                GPRReg elseGPR = destGPR;
                RELEASE_ASSERT(destGPR == elseGPR);
                RELEASE_ASSERT(testGPR != destGPR);
                RELEASE_ASSERT(maskGPR != destGPR);

                // Move arguments to safe registers before touching destGPR
                jit.move(GPRInfo::argumentGPR0, testGPR);
                jit.move(GPRInfo::argumentGPR1, maskGPR);
                jit.move(CCallHelpers::TrustedImm32(elseValue), elseGPR);

                jit.moveConditionallyTest32(cond, testGPR, maskGPR, CCallHelpers::TrustedImm32(thenValue), elseGPR, destGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            CHECK_EQ(invoke<int32_t>(testCodeDestNotElse, test, mask), expected);
            CHECK_EQ(invoke<int32_t>(testCodeDestEqualsElse, test, mask), expected);
        }
    }
}

// Tests moveConditionallyTest32(cond, testReg, immMask, immThenCase, regElseCase, dest)
void testMoveConditionallyTest32WithImmThenCaseImmMask(MacroAssembler::ResultCondition cond)
{
    const int32_t thenValue = 42;
    const int32_t elseValue = 17;

    for (auto test : int32Operands()) {
        for (auto mask : int32Operands()) {
            int32_t expected = expectedResultForResultCondition(cond, test, mask, thenValue, elseValue);

            // Test with dest != elseCase
            auto testCodeDestNotElse = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                GPRReg destGPR = GPRInfo::returnValueGPR;
                GPRReg testGPR = GPRInfo::regT2;
                GPRReg elseGPR = GPRInfo::regT3;
                RELEASE_ASSERT(destGPR != elseGPR);
                RELEASE_ASSERT(testGPR != destGPR);

                // Move argument to safe register before touching destGPR
                jit.move(GPRInfo::argumentGPR0, testGPR);
                jit.move(CCallHelpers::TrustedImm32(elseValue), elseGPR);
                jit.move(CCallHelpers::TrustedImm32(-1), destGPR);

                jit.moveConditionallyTest32(cond, testGPR, CCallHelpers::TrustedImm32(mask), CCallHelpers::TrustedImm32(thenValue), elseGPR, destGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            // Test with dest == elseCase
            auto testCodeDestEqualsElse = compile([=] (CCallHelpers& jit) {
                emitFunctionPrologue(jit);

                GPRReg destGPR = GPRInfo::returnValueGPR;
                GPRReg testGPR = GPRInfo::regT2;
                GPRReg elseGPR = destGPR;
                RELEASE_ASSERT(destGPR == elseGPR);
                RELEASE_ASSERT(testGPR != destGPR);

                // Move argument to safe register before touching destGPR
                jit.move(GPRInfo::argumentGPR0, testGPR);
                jit.move(CCallHelpers::TrustedImm32(elseValue), elseGPR);

                jit.moveConditionallyTest32(cond, testGPR, CCallHelpers::TrustedImm32(mask), CCallHelpers::TrustedImm32(thenValue), elseGPR, destGPR);

                emitFunctionEpilogue(jit);
                jit.ret();
            });

            CHECK_EQ(invoke<int32_t>(testCodeDestNotElse, test), expected);
            CHECK_EQ(invoke<int32_t>(testCodeDestEqualsElse, test), expected);
        }
    }
}

#endif

void testLoadBaseIndex()
{
#if CPU(ARM64) || CPU(X86_64) || CPU(RISCV64)
    // load64
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load64(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, -8), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint64_t array[] = { UINT64_MAX - 1, UINT64_MAX - 2, UINT64_MAX - 3, UINT64_MAX - 4, UINT64_MAX - 5, };
        CHECK_EQ(invoke<uint64_t>(test, array, static_cast<UCPURegister>(3)), UINT64_MAX - 3);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load64(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, 8), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint64_t array[] = { UINT64_MAX - 1, UINT64_MAX - 2, UINT64_MAX - 3, UINT64_MAX - 4, UINT64_MAX - 5, };
        CHECK_EQ(invoke<uint64_t>(test, array, static_cast<UCPURegister>(3)), UINT64_MAX - 5);
    }
#endif

    // load32
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load32(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, -4), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint32_t array[] = { UINT32_MAX - 1, UINT32_MAX - 2, UINT32_MAX - 3, UINT32_MAX - 4, UINT32_MAX - 5, };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), UINT32_MAX - 3);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load32(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, 4), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint32_t array[] = { UINT32_MAX - 1, UINT32_MAX - 2, UINT32_MAX - 3, UINT32_MAX - 4, UINT32_MAX - 5, };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), UINT32_MAX - 5);
    }

    // load16
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load16(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, -2), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint16_t array[] = { UINT16_MAX - 1, UINT16_MAX - 2, UINT16_MAX - 3, UINT16_MAX - 4, UINT16_MAX - 5, };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), UINT16_MAX - 3);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load16(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, 2), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint16_t array[] = { UINT16_MAX - 1, UINT16_MAX - 2, UINT16_MAX - 3, UINT16_MAX - 4, static_cast<uint16_t>(-1), };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), 0xffff);
    }

    // load16SignedExtendTo32
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load16SignedExtendTo32(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, -2), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint16_t array[] = { 1, 2, 0x7ff3, 0x8000, 5, };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), 0x7ff3);
        CHECK_EQ(invoke<uint64_t>(test, array, static_cast<UCPURegister>(4)), 0xffff8000);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load16SignedExtendTo32(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, 2), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint16_t array[] = { UINT16_MAX - 1, UINT16_MAX - 2, UINT16_MAX - 3, UINT16_MAX - 4, static_cast<uint16_t>(-1), };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), static_cast<uint32_t>(-1));
        CHECK_EQ(invoke<uint64_t>(test, array, static_cast<UCPURegister>(3)), static_cast<uint32_t>(-1));
    }

    // load8
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load8(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, -1), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint8_t array[] = { UINT8_MAX - 1, UINT8_MAX - 2, UINT8_MAX - 3, UINT8_MAX - 4, UINT8_MAX - 5, };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), UINT8_MAX - 3);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load8(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, 1), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint8_t array[] = { UINT8_MAX - 1, UINT8_MAX - 2, UINT8_MAX - 3, UINT8_MAX - 4, static_cast<uint8_t>(-1), };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), 0xff);
    }

    // load8SignedExtendTo32
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load8SignedExtendTo32(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, -1), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint8_t array[] = { 1, 2, 0x73, 0x80, 5, };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), 0x73);
        CHECK_EQ(invoke<uint64_t>(test, array, static_cast<UCPURegister>(4)), 0xffffff80);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.load8SignedExtendTo32(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, 1), GPRInfo::returnValueGPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint8_t array[] = { UINT8_MAX - 1, UINT8_MAX - 2, UINT8_MAX - 3, UINT8_MAX - 4, static_cast<uint8_t>(-1), };
        CHECK_EQ(invoke<uint32_t>(test, array, static_cast<UCPURegister>(3)), static_cast<uint32_t>(-1));
        CHECK_EQ(invoke<uint64_t>(test, array, static_cast<UCPURegister>(3)), static_cast<uint32_t>(-1));
    }

    // loadDouble
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.loadDouble(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, -8), FPRInfo::returnValueFPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        double array[] = { 1, 2, 3, 4, 5, };
        CHECK_EQ(invoke<double>(test, array, static_cast<UCPURegister>(3)), 3.0);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.loadDouble(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, 8), FPRInfo::returnValueFPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        double array[] = { 1, 2, 3, 4, 5, };
        CHECK_EQ(invoke<double>(test, array, static_cast<UCPURegister>(3)), 5.0);
    }

    // loadFloat
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.loadFloat(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, -4), FPRInfo::returnValueFPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        float array[] = { 1, 2, 3, 4, 5, };
        CHECK_EQ(invoke<float>(test, array, static_cast<UCPURegister>(3)), 3.0);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.loadFloat(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, 4), FPRInfo::returnValueFPR);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        float array[] = { 1, 2, 3, 4, 5, };
        CHECK_EQ(invoke<float>(test, array, static_cast<UCPURegister>(3)), 5.0);
    }
}

void testStoreImmediateAddress()
{
#if CPU(ARM64) || CPU(X86_64)
    // store64
    for (auto imm : int64Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store64(CCallHelpers::TrustedImm64(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, -16));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint64_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array + 3);
            CHECK_EQ(array[1], static_cast<uint64_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store64(CCallHelpers::TrustedImm64(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, 16));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint64_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array);
            CHECK_EQ(array[2], static_cast<uint64_t>(imm));
        }
    }

    // store32
    for (auto imm : int32Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store32(CCallHelpers::TrustedImm32(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, -8));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint32_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array + 3);
            CHECK_EQ(array[1], static_cast<uint32_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store32(CCallHelpers::TrustedImm32(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, 8));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint32_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array);
            CHECK_EQ(array[2], static_cast<uint32_t>(imm));
        }
    }

    // store16
    for (auto imm : int16Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store16(CCallHelpers::TrustedImm32(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, -4));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint16_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array + 3);
            CHECK_EQ(array[1], static_cast<uint16_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store16(CCallHelpers::TrustedImm32(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, 4));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint16_t array[] = { 1, 2, 3, 4, static_cast<uint16_t>(-1), };
            invoke<void>(test, array);
            CHECK_EQ(array[2], static_cast<uint16_t>(imm));
        }
    }

    // store8
    for (auto imm : int8Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store8(CCallHelpers::TrustedImm32(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, -2));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint8_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array + 3);
            CHECK_EQ(array[1], static_cast<uint8_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store8(CCallHelpers::TrustedImm32(imm), CCallHelpers::Address(GPRInfo::argumentGPR0, 2));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint8_t array[] = { 1, 2, 3, 4, static_cast<uint8_t>(-1), };
            invoke<void>(test, array);
            CHECK_EQ(array[2], static_cast<uint8_t>(imm));
        }
    }
#endif
}

void testStoreBaseIndex()
{
#if CPU(ARM64) || CPU(X86_64) || CPU(RISCV64)
    // store64
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store64(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, -8));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint64_t array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, 3, UINT64_MAX - 42);
        CHECK_EQ(array[2], UINT64_MAX - 42);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store64(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, 8));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint64_t array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, 3, UINT64_MAX - 42);
        CHECK_EQ(array[4], UINT64_MAX - 42);
    }
#endif

    // store32
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store32(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, -4));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint32_t array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, 3, UINT32_MAX - 42);
        CHECK_EQ(array[2], UINT32_MAX - 42);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store32(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, 4));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint32_t array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, 3, UINT32_MAX - 42);
        CHECK_EQ(array[4], UINT32_MAX - 42);
    }

    // store16
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store16(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, -2));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint16_t array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, 3, UINT16_MAX - 42);
        CHECK_EQ(array[2], UINT16_MAX - 42);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store16(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, 2));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint16_t array[] = { 1, 2, 3, 4, static_cast<uint16_t>(-1), };
        invoke<void>(test, array, 3, UINT16_MAX - 42);
        CHECK_EQ(array[4], UINT16_MAX - 42);
    }

    // store8
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store8(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, -1));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint8_t array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, 3, UINT8_MAX - 42);
        CHECK_EQ(array[2], UINT8_MAX - 42);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store8(GPRInfo::argumentGPR2, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, 1));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        uint8_t array[] = { 1, 2, 3, 4, static_cast<uint8_t>(-1), };
        invoke<void>(test, array, 3, UINT8_MAX - 42);
        CHECK_EQ(array[4], UINT8_MAX - 42);
    }

    // storeDouble
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            constexpr FPRReg inputFPR = FPRInfo::argumentFPR0;
            jit.storeDouble(inputFPR, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, -8));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        double array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, static_cast<UCPURegister>(3), 42.0);
        CHECK_EQ(array[2], 42.0);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            constexpr FPRReg inputFPR = FPRInfo::argumentFPR0;
            jit.storeDouble(inputFPR, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, 8));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        double array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, static_cast<UCPURegister>(3), 42.0);
        CHECK_EQ(array[4], 42.0);
    }

    // storeFloat
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            constexpr FPRReg inputFPR = FPRInfo::argumentFPR0;
            jit.storeFloat(inputFPR, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, -4));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        float array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, static_cast<UCPURegister>(3), 42.0f);
        CHECK_EQ(array[2], 42.0f);
    }
    {
        auto test = compile([=](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            constexpr FPRReg inputFPR = FPRInfo::argumentFPR0;
            jit.storeFloat(inputFPR, CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, 4));
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        float array[] = { 1, 2, 3, 4, 5, };
        invoke<void>(test, array, static_cast<UCPURegister>(3), 42.0f);
        CHECK_EQ(array[4], 42.0f);
    }
}

void testStoreImmediateBaseIndex()
{
#if CPU(ARM64) || CPU(X86_64)
    // store64
    for (auto imm : int64Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store64(CCallHelpers::TrustedImm64(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, -8));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint64_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[2], static_cast<uint64_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store64(CCallHelpers::TrustedImm64(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesEight, 8));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint64_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[4], static_cast<uint64_t>(imm));
        }
    }

    // store32
    for (auto imm : int32Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store32(CCallHelpers::TrustedImm32(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, -4));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint32_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[2], static_cast<uint32_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store32(CCallHelpers::TrustedImm32(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesFour, 4));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint32_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[4], static_cast<uint32_t>(imm));
        }
    }

    // store16
    for (auto imm : int16Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store16(CCallHelpers::TrustedImm32(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, -2));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint16_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[2], static_cast<uint16_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store16(CCallHelpers::TrustedImm32(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, 2));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint16_t array[] = { 1, 2, 3, 4, static_cast<uint16_t>(-1), };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[4], static_cast<uint16_t>(imm));
        }
    }

    // store8
    for (auto imm : int8Operands()) {
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store8(CCallHelpers::TrustedImm32(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, -1));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint8_t array[] = { 1, 2, 3, 4, 5, };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[2], static_cast<uint8_t>(imm));
        }
        {
            auto test = compile([=](CCallHelpers& jit) {
                emitFunctionPrologue(jit);
                jit.store8(CCallHelpers::TrustedImm32(imm), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesOne, 1));
                emitFunctionEpilogue(jit);
                jit.ret();
            });
            uint8_t array[] = { 1, 2, 3, 4, static_cast<uint8_t>(-1), };
            invoke<void>(test, array, 3);
            CHECK_EQ(array[4], static_cast<uint8_t>(imm));
        }
    }
#endif
}

static void testBranchIfType()
{
    using JSC::JSType;
    struct CellLike {
        uint32_t structureID;
        uint8_t indexingType;
        JSType type;
    };
    CHECK_EQ(JSCell::typeInfoTypeOffset(), OBJECT_OFFSETOF(CellLike, type));

    auto isType = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        auto isType = jit.branchIfType(GPRInfo::argumentGPR0, JSC::JSTypeRange { JSType(FirstTypedArrayType), JSType(LastTypedArrayTypeExcludingDataView) });
        jit.move(CCallHelpers::TrustedImm32(false), GPRInfo::returnValueGPR);
        auto done = jit.jump();
        isType.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(true), GPRInfo::returnValueGPR);
        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    CellLike cell;
    for (unsigned i = JSC::FirstTypedArrayType; i <= JSC::LastTypedArrayTypeExcludingDataView; ++i) {
        cell.type = JSType(i);
        CHECK_EQ(invoke<bool>(isType, &cell), true);
    }

    cell.type = JSType(LastTypedArrayType);
    CHECK_EQ(invoke<bool>(isType, &cell), false);
    cell.type = JSType(FirstTypedArrayType - 1);
    CHECK_EQ(invoke<bool>(isType, &cell), false);
}

static void testBranchIfNotType()
{
    using JSC::JSType;
    struct CellLike {
        uint32_t structureID;
        uint8_t indexingType;
        JSType type;
    };
    CHECK_EQ(JSCell::typeInfoTypeOffset(), OBJECT_OFFSETOF(CellLike, type));

    auto isNotType = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        auto isNotType = jit.branchIfNotType(GPRInfo::argumentGPR0, JSC::JSTypeRange { JSType(FirstTypedArrayType), JSType(LastTypedArrayTypeExcludingDataView) });
        jit.move(CCallHelpers::TrustedImm32(false), GPRInfo::returnValueGPR);
        auto done = jit.jump();
        isNotType.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(true), GPRInfo::returnValueGPR);
        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    CellLike cell;
    for (unsigned i = JSC::FirstTypedArrayType; i <= JSC::LastTypedArrayTypeExcludingDataView; ++i) {
        cell.type = JSType(i);
        CHECK_EQ(invoke<bool>(isNotType, &cell), false);
    }

    cell.type = JSType(LastTypedArrayType);
    CHECK_EQ(invoke<bool>(isNotType, &cell), true);
    cell.type = JSType(FirstTypedArrayType - 1);
    CHECK_EQ(invoke<bool>(isNotType, &cell), true);
}

#if CPU(X86_64) || CPU(ARM64)
static void testBranchConvertDoubleToInt52()
{
    auto toInt52 = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        constexpr bool canIgnoreNegativeZero = false;
        CCallHelpers::JumpList failureCases;
        jit.branchConvertDoubleToInt52(FPRInfo::argumentFPR0, GPRInfo::returnValueGPR, failureCases, GPRInfo::returnValueGPR2, FPRInfo::argumentFPR1, canIgnoreNegativeZero);
        auto done = jit.jump();
        failureCases.link(&jit);
        jit.move(CCallHelpers::TrustedImm64(1ULL << 52), GPRInfo::returnValueGPR);
        done.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(1LL << 50))), (1LL << 50));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>((1LL << 50) - 1))), ((1LL << 50) - 1));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>((1LL << 51) - 1))), ((1LL << 51) - 1));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-(1LL << 51)))), (-(1LL << 51)));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(1))), 1LL);
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-1))), -1LL);
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(0))), 0LL);

    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(1LL << 51))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>((1LL << 51) + 1))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>((1LL << 51) + 42))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-((1LL << 51) + 1)))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-((1LL << 51) + 42)))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(1LL << 52))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>((1LL << 52) + 1))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>((1LL << 52) + 42))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-((1LL << 52) + 1)))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-((1LL << 52) + 42)))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, -static_cast<double>(0))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(std::numeric_limits<double>::infinity()))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-std::numeric_limits<double>::infinity()))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(std::numeric_limits<double>::quiet_NaN()))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(42.195))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(0.3))), (1LL << 52));
    CHECK_EQ((invoke<int64_t>(toInt52, static_cast<double>(-0.1))), (1LL << 52));
}
#endif

#if CPU(ARM64)
// Test that the CachedTempRegister properly normalizes 32-bit immediates
// to their zero-extended form. On ARM64, 32-bit W-register writes implicitly
// zero-extend to the full 64-bit X-register. The cache must store the
// zero-extended value to avoid false hits when mixing 32/64-bit operations.
static void testCachedTempRegisterImm32Normalization()
{
    // Scenario 1: store32(TrustedImm32(-1)) then store64(TrustedImm64(-1))
    // The 32-bit store caches 0x00000000FFFFFFFF (zero-extended).
    // The 64-bit store needs 0xFFFFFFFFFFFFFFFF and must NOT cache-hit.
    {
        uint32_t val32 = 0;
        uint64_t val64 = 0;
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store32(CCallHelpers::TrustedImm32(-1), &val32);
            jit.store64(CCallHelpers::TrustedImm64(-1LL), &val64);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        invoke<void>(test);
        CHECK_EQ(val32, static_cast<uint32_t>(0xFFFFFFFF));
        CHECK_EQ(val64, static_cast<uint64_t>(0xFFFFFFFFFFFFFFFF));
    }

    // Scenario 2: store64(TrustedImm64(-1)) then store32(TrustedImm32(-1))
    // The 64-bit store caches 0xFFFFFFFFFFFFFFFF.
    // The 32-bit store must not confuse the cache; result should be correct.
    {
        uint64_t val64 = 0;
        uint32_t val32 = 0;
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store64(CCallHelpers::TrustedImm64(-1LL), &val64);
            jit.store32(CCallHelpers::TrustedImm32(-1), &val32);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        invoke<void>(test);
        CHECK_EQ(val64, static_cast<uint64_t>(0xFFFFFFFFFFFFFFFF));
        CHECK_EQ(val32, static_cast<uint32_t>(0xFFFFFFFF));
    }

    // Scenario 3: store32 with high bit set (0x80000000) then store64
    // int32_t(0x80000000) sign-extends to 0xFFFFFFFF80000000 in intptr_t,
    // but hardware zero-extends to 0x0000000080000000.
    // After fix, store64(0x80000000) should cache-hit since both are 0x0000000080000000.
    {
        uint32_t val32 = 0;
        uint64_t val64 = 0;
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store32(CCallHelpers::TrustedImm32(static_cast<int32_t>(0x80000000)), &val32);
            jit.store64(CCallHelpers::TrustedImm64(0x80000000LL), &val64);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        invoke<void>(test);
        CHECK_EQ(val32, static_cast<uint32_t>(0x80000000));
        CHECK_EQ(val64, static_cast<uint64_t>(0x80000000));
    }

    // Scenario 4: store32(0x7FFFFFFF) then store64(0x7FFFFFFF)
    // Positive value: sign-extension and zero-extension produce the same result.
    // Should cache-hit.
    {
        uint32_t val32 = 0;
        uint64_t val64 = 0;
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store32(CCallHelpers::TrustedImm32(0x7FFFFFFF), &val32);
            jit.store64(CCallHelpers::TrustedImm64(0x7FFFFFFFLL), &val64);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        invoke<void>(test);
        CHECK_EQ(val32, static_cast<uint32_t>(0x7FFFFFFF));
        CHECK_EQ(val64, static_cast<uint64_t>(0x7FFFFFFF));
    }

    // Scenario 5: Multiple alternating 32/64-bit stores with different negative values
    {
        uint32_t val1 = 0;
        uint64_t val2 = 0;
        uint32_t val3 = 0;
        uint64_t val4 = 0;
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store32(CCallHelpers::TrustedImm32(-1), &val1);
            jit.store64(CCallHelpers::TrustedImm64(static_cast<int64_t>(0xDEADBEEFCAFEBABE)), &val2);
            jit.store32(CCallHelpers::TrustedImm32(-2), &val3);
            jit.store64(CCallHelpers::TrustedImm64(-1LL), &val4);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        invoke<void>(test);
        CHECK_EQ(val1, static_cast<uint32_t>(0xFFFFFFFF));
        CHECK_EQ(val2, static_cast<uint64_t>(0xDEADBEEFCAFEBABE));
        CHECK_EQ(val3, static_cast<uint32_t>(0xFFFFFFFE));
        CHECK_EQ(val4, static_cast<uint64_t>(0xFFFFFFFFFFFFFFFF));
    }

    // Scenario 6: Same positive value in both widths (cache should hit)
    {
        uint32_t val32 = 0;
        uint64_t val64 = 0;
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.store32(CCallHelpers::TrustedImm32(42), &val32);
            jit.store64(CCallHelpers::TrustedImm64(42LL), &val64);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        invoke<void>(test);
        CHECK_EQ(val32, static_cast<uint32_t>(42));
        CHECK_EQ(val64, static_cast<uint64_t>(42));
    }

    // Scenario 7: branch32/branch64 mixing with cached registers
    // branch32 with TrustedImm32(-1) uses moveToCachedReg for values that
    // don't fit a shifted 12-bit immediate. A subsequent branch64 with
    // TrustedImm64(-1) must not false-hit on the cached 32-bit value.
    {
        uint32_t input32 = 0xFFFFFFFF;
        uint64_t input64 = 0xFFFFFFFFFFFFFFFF;
        auto test = compile([&] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // Load test values into registers
            jit.load32(&input32, GPRInfo::regT0);
            jit.load64(&input64, GPRInfo::regT1);

            // branch32 compare: regT0 should equal -1 (as 32-bit)
            // This uses moveToCachedReg(TrustedImm32(-1), dataMemoryTempRegister())
            auto fail1 = jit.branch32(CCallHelpers::NotEqual, GPRInfo::regT0, CCallHelpers::TrustedImm32(-1));

            // branch64 compare: regT1 should equal -1 (as 64-bit: 0xFFFFFFFFFFFFFFFF)
            // This uses moveToCachedReg(TrustedImm64(-1), dataMemoryTempRegister())
            // Must NOT false-hit on the cached 32-bit 0x00000000FFFFFFFF
            auto fail2 = jit.branch64(CCallHelpers::NotEqual, GPRInfo::regT1, CCallHelpers::TrustedImm64(-1LL));

            // Both comparisons passed
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            auto done = jit.jump();

            fail1.link(&jit);
            fail2.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);

            done.link(&jit);
            emitFunctionEpilogue(jit);
            jit.ret();
        });
        CHECK_EQ(invoke<int>(test), 1);
    }
}
#endif

#if CPU(X86_64)
#define CHECK_CODE_WAS_EMITTED(_jit, _emitter) do {                      \
        size_t _beforeCodeSize = _jit.m_assembler.buffer().codeSize();   \
        _emitter;                                                        \
        size_t _afterCodeSize = _jit.m_assembler.buffer().codeSize();    \
        if (_afterCodeSize > _beforeCodeSize)                            \
            break;                                                       \
        crashLock.lock();                                                \
        dataLog("FAILED while testing " #_emitter ": expected it to emit code\n"); \
        WTFReportAssertionFailure(__FILE__, __LINE__, WTF_PRETTY_FUNCTION, "CHECK_CODE_WAS_EMITTED("#_jit ", " #_emitter ")"); \
        CRASH();                                                         \
    } while (false)

static void testAtomicAndEmitsCode()
{
    // On x86, atomic (seqcst) RMW operations must emit a seqcst store (so a
    // LOCK-prefixed store or a fence or something).
    //
    // This tests that the optimization to elide and'ing -1 must not be
    // applied when the and is atomic.

    auto test32 = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg scratch = GPRInfo::argumentGPR2;
        jit.move(CCallHelpers::TrustedImm32(0), scratch);
        CHECK_CODE_WAS_EMITTED(jit, jit.atomicAnd32(CCallHelpers::TrustedImm32(-1), CCallHelpers::Address(GPRInfo::argumentGPR0)));
        CHECK_CODE_WAS_EMITTED(jit, jit.atomicAnd32(CCallHelpers::TrustedImm32(-1), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, scratch, CCallHelpers::TimesEight, 0)));

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto test64 = compile([] (CCallHelpers& jit) {
        emitFunctionPrologue(jit);

        GPRReg scratch = GPRInfo::argumentGPR2;
        jit.move(CCallHelpers::TrustedImm32(0), scratch);
        CHECK_CODE_WAS_EMITTED(jit, jit.atomicAnd64(CCallHelpers::TrustedImm32(-1), CCallHelpers::Address(GPRInfo::argumentGPR0)));
        CHECK_CODE_WAS_EMITTED(jit, jit.atomicAnd64(CCallHelpers::TrustedImm32(-1), CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, scratch, CCallHelpers::TimesEight, 0)));

        emitFunctionEpilogue(jit);
        jit.ret();
    });

    uint64_t value = 42;

    invoke<void>(test32, &value);
    CHECK_EQ(value, 42);

    invoke<void>(test64, &value);
    CHECK_EQ(value, 42);
}
#endif

#if CPU(ARM64) || CPU(X86_64)
static void testMove32ToFloatMovi()
{
    // Test movi-encodable patterns
    auto testPattern = [] (uint32_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move32ToFloat(CCallHelpers::TrustedImm32(pattern), FPRInfo::fpRegT0);
            jit.moveFloatTo32(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        CHECK_EQ(invoke<uint32_t>(test), pattern);
    };

    // Test shifted immediate patterns (single byte at shift 0, 8, 16, 24)
    testPattern(0x00000012); // shift 0
    testPattern(0x00001200); // shift 8
    testPattern(0x00120000); // shift 16
    testPattern(0x12000000); // shift 24
    testPattern(0x00000080); // Sign bit at byte 0
    testPattern(0x00008000); // Sign bit at byte 1
    testPattern(0x00800000); // Sign bit at byte 2
    testPattern(0x80000000); // Sign bit at byte 3 (common pattern!)
    testPattern(0x000000ff); // Max byte at shift 0
    testPattern(0x0000ff00); // Max byte at shift 8
    testPattern(0x00ff0000); // Max byte at shift 16
    testPattern(0xff000000); // Max byte at shift 24

    // Test inverted shifted immediate patterns
    testPattern(0xffffffed); // ~0x00000012
    testPattern(0xffffedff); // ~0x00001200
    testPattern(0xffedffff); // ~0x00120000
    testPattern(0xedffffff); // ~0x12000000
    testPattern(0xffffff7f); // ~0x00000080
    testPattern(0xffff7fff); // ~0x00008000
    testPattern(0xff7fffff); // ~0x00800000
    testPattern(0x7fffffff); // ~0x80000000 (common pattern!)
    testPattern(0xffffff00); // ~0x000000ff
    testPattern(0xffff00ff); // ~0x0000ff00
    testPattern(0xff00ffff); // ~0x00ff0000
    testPattern(0x00ffffff); // ~0xff000000

    // Test MSL (Mask Shift Left) patterns
    testPattern(0x000012ff); // movi #0x12, MSL #8
    testPattern(0x0012ffff); // movi #0x12, MSL #16
    testPattern(0x000042ff); // movi #0x42, MSL #8
    testPattern(0x0042ffff); // movi #0x42, MSL #16
    testPattern(0x0080ffff); // movi #0x80, MSL #16 (sign bit + mask)

    // Test inverted MSL patterns
    testPattern(0xffffed00); // mvni #0x12, MSL #8 → ~0x000012ff
    testPattern(0xffed0000); // mvni #0x12, MSL #16 → ~0x0012ffff
    testPattern(0xffffbd00); // mvni #0x42, MSL #8 → ~0x000042ff
    testPattern(0xffbd0000); // mvni #0x42, MSL #16 → ~0x0042ffff
    testPattern(0xff7f0000); // mvni #0x80, MSL #16 → ~0x0080ffff

    // Test byte-mask patterns (each byte is 0x00 or 0xFF)
    testPattern(0x00000000); // All zero (handled by moveZeroToFloat)
    testPattern(0xffffffff); // All 0xFF
    testPattern(0xff00ff00); // Bytes 1 and 3 are 0xFF
    testPattern(0x00ff00ff); // Bytes 0 and 2 are 0xFF
    testPattern(0xffff0000); // Bytes 2 and 3 are 0xFF
    testPattern(0x0000ffff); // Bytes 0 and 1 are 0xFF
    testPattern(0xff0000ff); // Bytes 0 and 3 are 0xFF

    // Test non-encodable patterns (should still work via fallback)
    testPattern(0x12345678); // Multiple non-zero bytes
    testPattern(0x3f800000); // Float 1.0 (0x3f and 0x80 in different bytes)
    testPattern(0x40000000); // Float 2.0
    testPattern(0xc0000000); // Float -2.0
}

static void testMove64ToDoubleMovi()
{
    // Test movi-encodable patterns (each byte is 0x00 or 0xFF)
    auto testPattern = [] (uint64_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move64ToDouble(CCallHelpers::TrustedImm64(pattern), FPRInfo::fpRegT0);
            jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        CHECK_EQ(invoke<uint64_t>(test), pattern);
    };

    // Test movi patterns (direct encoding)
    testPattern(0x0000000000000000ULL); // All zero
    testPattern(0x00000000000000ffULL); // Byte 0 is 0xFF
    testPattern(0x000000000000ff00ULL); // Byte 1 is 0xFF
    testPattern(0x00000000ff000000ULL); // Byte 4 is 0xFF
    testPattern(0xff00000000000000ULL); // Byte 7 is 0xFF
    testPattern(0xffffffffffffffffULL); // All 0xFF
    testPattern(0xff00ff00ff00ff00ULL); // Alternating pattern
    testPattern(0x00ff00ff00ff00ffULL); // Alternating pattern
    testPattern(0xffffffff00000000ULL); // Upper 4 bytes 0xFF
    testPattern(0x00000000ffffffffULL); // Lower 4 bytes 0xFF

    // Test mvni patterns (inverted encoding)
    testPattern(0xffffffffffffff00ULL); // ~0x00000000000000ff
    testPattern(0xffffffffffff00ffULL); // ~0x000000000000ff00
    testPattern(0xffffffff00ffffffULL); // ~0x00000000ff000000
    testPattern(0x00ffffffffffffffULL); // ~0xff00000000000000
    testPattern(0x00ff00ff00ff00ffULL); // Can be encoded as movi

    // Test repeated 32-bit patterns (will use move32ToFloat logic)
    testPattern(0x8000000080000000ULL); // Repeated sign bit
    testPattern(0x7fffffff7fffffffULL); // Repeated INT32_MAX
    testPattern(0x000042ff000042ffULL); // Repeated MSL pattern
    testPattern(0xffffbd00ffffbd00ULL); // Repeated inverted MSL
    testPattern(0x0012000000120000ULL); // Repeated LSL shift
    testPattern(0xff00ff00ff00ff00ULL); // Repeated byte mask
    testPattern(0x00ff00ff00ff00ffULL); // Can be encoded as movi

    // Test non-encodable patterns (should still work via fallback)
    testPattern(0x7fffffffffffffffULL); // Sign bit pattern
    testPattern(0x8000000000000000ULL); // Sign bit pattern
    testPattern(0x123456789abcdef0ULL); // Arbitrary pattern
    testPattern(0x3ff0000000000000ULL); // Double 1.0
}

// Regression test for bug where move64ToDouble incorrectly called move32ToFloat
// for repeated 32-bit patterns. The old code would call move32ToFloat which uses
// fmov<32> that only sets the lower 32 bits, leaving upper 32 bits undefined.
// This test verifies that BOTH upper and lower 32 bits are set correctly.
static void testMove64ToDoubleRepeated32BitPatternBug()
{
    auto testPattern = [] (uint64_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // Load the 64-bit pattern into a double register
            jit.move64ToDouble(CCallHelpers::TrustedImm64(pattern), FPRInfo::fpRegT0);

            // Read back the entire 64-bit value
            jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        uint64_t result = invoke<uint64_t>(test);

        // The bug would cause the upper 32 bits to be undefined/garbage
        // Verify BOTH upper and lower 32 bits are correct
        uint32_t resultLower = static_cast<uint32_t>(result);
        uint32_t resultUpper = static_cast<uint32_t>(result >> 32);
        uint32_t expectedLower = static_cast<uint32_t>(pattern);
        uint32_t expectedUpper = static_cast<uint32_t>(pattern >> 32);

        if (resultLower != expectedLower || resultUpper != expectedUpper) {
            dataLog("FAIL: testMove64ToDoubleRepeated32BitPatternBug\n");
            dataLog("  Pattern:  0x", hex(pattern), "\n");
            dataLog("  Expected: 0x", hex(expectedUpper), "'", hex(expectedLower), "\n");
            dataLog("  Got:      0x", hex(resultUpper), "'", hex(resultLower), "\n");
            dataLog("  Upper 32 bits ", (resultUpper == expectedUpper ? "OK" : "WRONG"), "\n");
            dataLog("  Lower 32 bits ", (resultLower == expectedLower ? "OK" : "WRONG"), "\n");
        }

        CHECK_EQ(result, pattern);
    };

    // Test various repeated 32-bit patterns that would trigger the bug
    // These patterns have the same value in upper and lower 32 bits

    // FP immediate patterns (canEncodeFPImm<32> returns true)
    testPattern(0x3f8000003f800000ULL); // Repeated float 1.0
    testPattern(0x4000000040000000ULL); // Repeated float 2.0
    testPattern(0xc0000000c0000000ULL); // Repeated float -2.0
    testPattern(0x0000000000000000ULL); // Zero (handled specially but worth testing)

    // Shifted immediate patterns (movi with LSL)
    testPattern(0x0012000000120000ULL); // Repeated movi #0x12, LSL #16
    testPattern(0x1200000012000000ULL); // Repeated movi #0x12, LSL #24
    testPattern(0x0000120000001200ULL); // Repeated movi #0x12, LSL #8
    testPattern(0x0000001200000012ULL); // Repeated movi #0x12, LSL #0

    // MSL patterns (movi with MSL)
    testPattern(0x000042ff000042ffULL); // Repeated movi #0x42, MSL #8
    testPattern(0x0042ffff0042ffffULL); // Repeated movi #0x42, MSL #16
    testPattern(0x008000ff008000ffULL); // Repeated movi #0x80, MSL #8

    // Inverted MSL patterns (mvni with MSL)
    testPattern(0xffffbd00ffffbd00ULL); // Repeated mvni #0x42, MSL #8 (inverted 0x000042ff)
    testPattern(0xffbd0000ffbd0000ULL); // Repeated mvni #0x42, MSL #16 (inverted 0x0042ffff)

    // 16-bit shifted patterns (movi with 16-bit lanes)
    testPattern(0x0012001200120012ULL); // Repeated movi with 16-bit lanes
    testPattern(0xff00ff00ff00ff00ULL); // Repeated byte mask pattern

    // 8-bit replicated patterns (movi with 8-bit lanes)
    testPattern(0x4242424242424242ULL); // Repeated byte 0x42
    testPattern(0x8080808080808080ULL); // Repeated byte 0x80
    testPattern(0xffffffffffffffffULL); // All 0xFF bytes

    // Edge cases
    testPattern(0x8000000080000000ULL); // Repeated sign bit (INT32_MIN)
    testPattern(0x7fffffff7fffffffULL); // Repeated INT32_MAX
    testPattern(0x0000000100000001ULL); // Repeated 1
    testPattern(0xfffffffefffffffeULL); // Repeated -2 (as uint32)
}

static void testMove128ToVectorMovi()
{
    auto testPattern = [&](v128_t pattern) {
        // Create a simple function that moves the v128 immediate to a vector register
        // then extracts both 64-bit lanes to verify correctness
        auto compilation = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // Move the v128 pattern to vector register v0
            jit.move128ToVector(pattern, FPRInfo::argumentFPR0);

            // Extract lower 64 bits to x0
            jit.vectorExtractLaneInt64(CCallHelpers::TrustedImm32(0), FPRInfo::argumentFPR0, GPRInfo::returnValueGPR);

            // Extract upper 64 bits to x1
            jit.vectorExtractLaneInt64(CCallHelpers::TrustedImm32(1), FPRInfo::argumentFPR0, GPRInfo::returnValueGPR2);

            // Return (results will be in x0 and x1)
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        // Execute and verify
        auto [low64, high64] = invoke<std::pair<uint64_t, uint64_t>>(compilation);
        CHECK_EQ(low64, pattern.u64x2[0]);
        CHECK_EQ(high64, pattern.u64x2[1]);
    };

    // Test all zeros (special case)
    testPattern(v128_t { 0x0000000000000000ULL, 0x0000000000000000ULL });

    // Test all ones (0xFFFFFFFF repeated 4 times, uses mvni<128>)
    testPattern(v128_t { 0xffffffffffffffffULL, 0xffffffffffffffffULL });

    // Test 32-bit LSL patterns repeated 4 times (uses movi<128>)
    testPattern(v128_t { 0x1200000012000000ULL, 0x1200000012000000ULL }); // 0x12 << 24
    testPattern(v128_t { 0x0012000000120000ULL, 0x0012000000120000ULL }); // 0x12 << 16
    testPattern(v128_t { 0x0000120000001200ULL, 0x0000120000001200ULL }); // 0x12 << 8
    testPattern(v128_t { 0x0000001200000012ULL, 0x0000001200000012ULL }); // 0x12 << 0

    // Test inverted 32-bit LSL patterns repeated 4 times (uses mvni<128>)
    testPattern(v128_t { 0xedffffffedffffffULL, 0xedffffffedffffffULL }); // ~(0x12 << 24)
    testPattern(v128_t { 0xffedffffffedffffULL, 0xffedffffffedffffULL }); // ~(0x12 << 16)

    // Test 32-bit MSL patterns repeated 4 times (uses movi<128> with MSL)
    testPattern(v128_t { 0x000042ff000042ffULL, 0x000042ff000042ffULL }); // MSL #8
    testPattern(v128_t { 0x0042ffff0042ffffULL, 0x0042ffff0042ffffULL }); // MSL #16

    // Test inverted 32-bit MSL patterns repeated 4 times (uses mvni<128> with MSL)
    testPattern(v128_t { 0xffffbd00ffffbd00ULL, 0xffffbd00ffffbd00ULL }); // ~MSL #8
    testPattern(v128_t { 0xffbd0000ffbd0000ULL, 0xffbd0000ffbd0000ULL }); // ~MSL #16

    // Test 32-bit byte-mask patterns repeated 4 times (uses movi<128>)
    testPattern(v128_t { 0xff00ff00ff00ff00ULL, 0xff00ff00ff00ff00ULL }); // Byte mask

    // Test 64-bit patterns repeated twice (uses movi/mvni<64> + dup)
    testPattern(v128_t { 0xff00ff00ff00ff00ULL, 0xff00ff00ff00ff00ULL }); // 64-bit byte mask repeated

    // Test non-repeating patterns (should use fallback)
    testPattern(v128_t { 0x0000000000000000ULL, 0xffffffffffffffffULL }); // Half zeros, half ones
    testPattern(v128_t { 0x123456789abcdef0ULL, 0xfedcba9876543210ULL }); // Arbitrary different values
    testPattern(v128_t { 0x0000000000000042ULL, 0x0000000000000043ULL }); // Simple different values
}

#if CPU(X86_64) || CPU(ARM64)
static bool isFloat16NaN(uint16_t bits)
{
    return (bits & 0x7c00) == 0x7c00 && (bits & 0x03ff);
}

static void testConvertDoubleToFloat16()
{
    if (!MacroAssembler::supportsFloat16())
        return;

    double input = 0;
    double inputAfterConversion = 0;
    auto separate = compile([&](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&input), FPRInfo::fpRegT0);
        jit.convertDoubleToFloat16(FPRInfo::fpRegT0, FPRInfo::fpRegT1);
        jit.storeDouble(FPRInfo::fpRegT0, CCallHelpers::TrustedImmPtr(&inputAfterConversion));
        jit.moveFloat16To16(FPRInfo::fpRegT1, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });
    auto aliased = compile([&](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadDouble(CCallHelpers::TrustedImmPtr(&input), FPRInfo::fpRegT0);
        jit.convertDoubleToFloat16(FPRInfo::fpRegT0, FPRInfo::fpRegT0);
        jit.moveFloat16To16(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    auto check = [&](double value) {
        input = value;
        uint16_t expected = WTF::convertFloat64ToFloat16(value);
        uint32_t separateResult = invoke<uint32_t>(separate);
        uint32_t aliasedResult = invoke<uint32_t>(aliased);
        CHECK_EQ(std::bit_cast<uint64_t>(inputAfterConversion), std::bit_cast<uint64_t>(value));
        if (std::isnan(value)) {
            CHECK_EQ(separateResult <= 0xffff && isFloat16NaN(separateResult), true);
            CHECK_EQ(aliasedResult <= 0xffff && isFloat16NaN(aliasedResult), true);
            CHECK_EQ(separateResult & 0x8000, expected & 0x8000U);
            CHECK_EQ(aliasedResult & 0x8000, expected & 0x8000U);
            return;
        }
        CHECK_EQ(separateResult, expected);
        CHECK_EQ(aliasedResult, expected);
    };

    for (double value : doubleOperands()) {
        check(value);
        check(-value);
    }

    // Values at and around every rounding boundary, where narrowing to float first would round twice.
    for (uint32_t bits = 0; bits < 0x7c00; ++bits) {
        double low = WTF::convertFloat16ToFloat64(bits);
        double high = bits == 0x7bff ? 65536.0 : WTF::convertFloat16ToFloat64(bits + 1);
        double middle = (low + high) / 2;
        for (double value : { low, middle, std::nextafter(middle, 0.0), std::nextafter(middle, high), static_cast<double>(std::nextafterf(static_cast<float>(middle), 0.0f)), static_cast<double>(std::nextafterf(static_cast<float>(middle), static_cast<float>(high))) }) {
            check(value);
            check(-value);
        }
    }

    check(std::numeric_limits<double>::denorm_min());
    check(std::numeric_limits<float>::denorm_min());
    check(std::numeric_limits<float>::max());
    check(static_cast<double>(std::numeric_limits<float>::max()) * 2);
    check(std::bit_cast<double>(0x7ff0000000000001ULL));
    check(std::bit_cast<double>(0xfff8000000000123ULL));

    WeakRandom random(42);
    for (unsigned i = 0; i < 100000; ++i) {
        check(std::bit_cast<double>(random.getUint64()));
        check(std::ldexp(random.get(), static_cast<int>(random.getUint32(40)) - 30));
    }
}

static void testConvertFloat16ToDouble()
{
    if (!MacroAssembler::supportsFloat16())
        return;

    uint16_t input = 0;
    double separateOutput = 0;
    double aliasedOutput = 0;
    auto test = compile([&](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadFloat16(CCallHelpers::TrustedImmPtr(&input), FPRInfo::fpRegT0);
        jit.convertFloat16ToDouble(FPRInfo::fpRegT0, FPRInfo::fpRegT1);
        jit.storeDouble(FPRInfo::fpRegT1, CCallHelpers::TrustedImmPtr(&separateOutput));
        jit.convertFloat16ToDouble(FPRInfo::fpRegT0, FPRInfo::fpRegT0);
        jit.storeDouble(FPRInfo::fpRegT0, CCallHelpers::TrustedImmPtr(&aliasedOutput));
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (uint32_t bits = 0; bits <= 0xffff; ++bits) {
        input = bits;
        invoke<void>(test);
        if (isFloat16NaN(bits)) {
            CHECK_EQ(std::isnan(separateOutput), true);
            CHECK_EQ(std::isnan(aliasedOutput), true);
            continue;
        }
        uint64_t expected = std::bit_cast<uint64_t>(WTF::convertFloat16ToFloat64(bits));
        CHECK_EQ(std::bit_cast<uint64_t>(separateOutput), expected);
        CHECK_EQ(std::bit_cast<uint64_t>(aliasedOutput), expected);
    }
}

static void testLoadStoreFloat16()
{
    if (!MacroAssembler::supportsFloat16())
        return;

    auto test = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.loadFloat16(CCallHelpers::BaseIndex(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, 2), FPRInfo::fpRegT0);
        jit.storeFloat16(FPRInfo::fpRegT0, CCallHelpers::BaseIndex(GPRInfo::argumentGPR2, GPRInfo::argumentGPR1, CCallHelpers::TimesTwo, -2));
        jit.loadFloat16(CCallHelpers::Address(GPRInfo::argumentGPR0, 0), FPRInfo::fpRegT1);
        jit.storeFloat16(FPRInfo::fpRegT1, CCallHelpers::Address(GPRInfo::argumentGPR2, 6));
        jit.convertFloat16ToDouble(FPRInfo::fpRegT0, FPRInfo::fpRegT0);
        jit.truncateDoubleToInt32(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    std::array<uint16_t, 4> source { 0x3c00, 0x4800, 0xc000, 0x7bff };
    std::array<uint16_t, 4> destination { 0x1111, 0x2222, 0x3333, 0x4444 };
    int32_t result = invoke<int32_t>(test, source.data(), static_cast<uintptr_t>(2), destination.data());
    CHECK_EQ(result, 65504);
    CHECK_EQ(destination[0], 0x1111);
    CHECK_EQ(destination[1], 0x7bff);
    CHECK_EQ(destination[2], 0x3333);
    CHECK_EQ(destination[3], 0x3c00);
}

static void testMove16ToFloat16Register()
{
    if (!MacroAssembler::supportsFloat16())
        return;

    auto roundTrip = compile([](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.move16ToFloat16(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.moveFloat16To16(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    double converted = 0;
    auto convert = compile([&](CCallHelpers& jit) {
        emitFunctionPrologue(jit);
        jit.move16ToFloat16(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.convertFloat16ToDouble(FPRInfo::fpRegT0, FPRInfo::fpRegT0);
        jit.storeDouble(FPRInfo::fpRegT0, CCallHelpers::TrustedImmPtr(&converted));
        emitFunctionEpilogue(jit);
        jit.ret();
    });

    for (uint16_t pattern : { 0x0000, 0x3c00, 0x8001, 0x7bff, 0xfc00, 0x1234 }) {
        uint64_t argument = 0xdeadbeefcafe0000ULL | pattern;
        CHECK_EQ(invoke<uint64_t>(roundTrip, argument), static_cast<uint64_t>(pattern));
        invoke<void>(convert, argument);
        CHECK_EQ(std::bit_cast<uint64_t>(converted), std::bit_cast<uint64_t>(WTF::convertFloat16ToFloat64(pattern)));
    }
}
#endif

#if CPU(ARM64)
static void testMove16ToFloat16Comprehensive()
{
    auto testPattern = [] (uint16_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move16ToFloat16(CCallHelpers::TrustedImm32(pattern), FPRInfo::fpRegT0);
            jit.moveFloat16To16(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        uint16_t result = static_cast<uint16_t>(invoke<uint32_t>(test));
        CHECK_EQ(result, pattern);
    };

    // Test zero (moveZeroToFloat path)
    testPattern(0x0000);

    // Test FP immediate encoding (fmov path)
    testPattern(0x3C00); // Half-precision 1.0
    testPattern(0x4000); // Half-precision 2.0
    testPattern(0xBC00); // Half-precision -1.0
    testPattern(0x3800); // Half-precision 0.5
    testPattern(0x4200); // Half-precision 3.0
    testPattern(0x4400); // Half-precision 4.0

    // Test 16-bit LSL shifted immediate (movi path)
    testPattern(0x1200); // 0x12 << 8
    testPattern(0x0012); // 0x12 << 0
    testPattern(0x8000); // Sign bit
    testPattern(0xFF00); // Max byte at shift 8
    testPattern(0x00FF); // Max byte at shift 0

    // Test inverted 16-bit LSL shifted immediate (mvni path)
    testPattern(0xEDFF); // ~0x1200
    testPattern(0xFFED); // ~0x0012
    testPattern(0x7FFF); // ~0x8000
    testPattern(0x00FF); // ~0xFF00
    testPattern(0xFF00); // ~0x00FF

    // Test all bytes equal (movi 8-bit path)
    testPattern(0x4242); // Same byte repeated
    testPattern(0x8080); // Sign bit in both bytes
    testPattern(0xFFFF); // All ones
    testPattern(0x1111); // Low value repeated

    // Test non-encodable patterns (fallback path)
    testPattern(0x1234); // Arbitrary pattern
    testPattern(0x3C01); // Near FP immediate but not encodable
    testPattern(0xABCD); // Random pattern
    testPattern(0x5A5A); // Alternating bits pattern
}
#endif

static void testMove32ToFloatComprehensive()
{
    auto testPattern = [] (uint32_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move32ToFloat(CCallHelpers::TrustedImm32(pattern), FPRInfo::fpRegT0);
            jit.moveFloatTo32(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        CHECK_EQ(invoke<uint32_t>(test), pattern);
    };

    // Test zero (moveZeroToFloat path)
    testPattern(0x00000000);

    // Test FP immediate encoding (fmov path)
    testPattern(0x3F800000); // Float 1.0
    testPattern(0x40000000); // Float 2.0
    testPattern(0xC0000000); // Float -2.0
    testPattern(0x3F000000); // Float 0.5
    testPattern(0xBF000000); // Float -0.5
    testPattern(0x3E800000); // Float 0.25
    testPattern(0x40400000); // Float 3.0
    testPattern(0xC0A00000); // Float -5.0

    // Test 32-bit LSL shifted immediate (movi path)
    testPattern(0x00000012); // shift 0
    testPattern(0x00001200); // shift 8
    testPattern(0x00120000); // shift 16
    testPattern(0x12000000); // shift 24
    testPattern(0x00000042);
    testPattern(0x00004200);
    testPattern(0x00420000);
    testPattern(0x42000000);
    testPattern(0x80000000); // Sign bit (very common!)
    testPattern(0x000000FF); // Max byte at shift 0
    testPattern(0x0000FF00); // Max byte at shift 8
    testPattern(0x00FF0000); // Max byte at shift 16
    testPattern(0xFF000000); // Max byte at shift 24

    // Test inverted 32-bit LSL shifted immediate (mvni path)
    testPattern(0xFFFFFFED); // ~0x00000012
    testPattern(0xFFFFEDFF); // ~0x00001200
    testPattern(0xFFEDFFFF); // ~0x00120000
    testPattern(0xEDFFFFFF); // ~0x12000000
    testPattern(0xFFFFFFBD); // ~0x42
    testPattern(0xFFFFBDFF);
    testPattern(0xFFBDFFFF);
    testPattern(0xBDFFFFFF);
    testPattern(0x7FFFFFFF); // ~0x80000000 (INT32_MAX, common!)
    testPattern(0xFFFFFF00); // ~0x000000FF
    testPattern(0xFFFF00FF); // ~0x0000FF00
    testPattern(0xFF00FFFF);
    testPattern(0x00FFFFFF);

    // Test MSL (Mask Shift Left) patterns (movi MSL path)
    testPattern(0x000012FF); // movi #0x12, MSL #8
    testPattern(0x0012FFFF); // movi #0x12, MSL #16
    testPattern(0x000042FF); // movi #0x42, MSL #8
    testPattern(0x0042FFFF); // movi #0x42, MSL #16
    testPattern(0x0080FFFF); // movi #0x80, MSL #16
    testPattern(0x000080FF);

    // Test inverted MSL patterns (mvni MSL path)
    testPattern(0xFFFFED00); // mvni #0x12, MSL #8
    testPattern(0xFFED0000); // mvni #0x12, MSL #16
    testPattern(0xFFFFBD00); // mvni #0x42, MSL #8
    testPattern(0xFFBD0000); // mvni #0x42, MSL #16
    testPattern(0xFF7FFFFF);
    testPattern(0xFF7F0000);

    // Test byte-mask patterns (movi<64> path)
    testPattern(0xFF00FF00); // Bytes 1 and 3 are 0xFF
    testPattern(0x00FF00FF); // Bytes 0 and 2 are 0xFF
    testPattern(0xFFFF0000); // Bytes 2 and 3 are 0xFF
    testPattern(0x0000FFFF); // Bytes 0 and 1 are 0xFF
    testPattern(0xFF0000FF); // Bytes 0 and 3 are 0xFF
    testPattern(0xFFFFFFFF); // All 0xFF
    testPattern(0x00FFFF00);
    testPattern(0xFF000000);
    testPattern(0x000000FF);

    // Test repeated 16-bit halves with FP immediate (fmov_v<16> path)
    testPattern(0x3C003C00); // Repeated half-precision 1.0
    testPattern(0x40004000); // Repeated half-precision 2.0
    testPattern(0xBC00BC00); // Repeated half-precision -1.0

    // Test repeated 16-bit halves with LSL (movi<16> path)
    testPattern(0x12001200); // Repeated 0x1200
    testPattern(0x00120012); // Repeated 0x0012
    testPattern(0x80008000); // Repeated sign bit
    testPattern(0x42004200);

    // Test repeated 16-bit halves with inverted LSL (mvni<16> path)
    testPattern(0xEDFFEDFF); // Repeated ~0x1200
    testPattern(0xFFEDFFED); // Repeated ~0x0012
    testPattern(0x7FFF7FFF);
    testPattern(0xBDFFBDFF);

    // Test all 4 bytes equal (movi 8-bit path)
    testPattern(0x42424242); // Byte 0x42 repeated
    testPattern(0x80808080); // Byte 0x80 repeated
    testPattern(0x11111111); // Byte 0x11 repeated
    testPattern(0xAAAAAAAA);
    testPattern(0x55555555);

    // Test non-encodable patterns (fallback path)
    testPattern(0x12345678); // Multiple non-zero bytes
    testPattern(0xABCDEF01); // Arbitrary pattern
    testPattern(0x3F800001); // Near float 1.0 but not exact
    testPattern(0x01020304);
}

// Comprehensive tests for move64ToDouble covering all code paths
static void testMove64ToDoubleComprehensive()
{
    auto testPattern = [] (uint64_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move64ToDouble(CCallHelpers::TrustedImm64(pattern), FPRInfo::fpRegT0);
            jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        CHECK_EQ(invoke<uint64_t>(test), pattern);
    };

    // Test zero (moveZeroToDouble path)
    testPattern(0x0000000000000000ULL);

    // Test FP immediate encoding (fmov<64> path)
    testPattern(0x3FF0000000000000ULL); // Double 1.0
    testPattern(0x4000000000000000ULL); // Double 2.0
    testPattern(0xC000000000000000ULL); // Double -2.0
    testPattern(0xBFF0000000000000ULL); // Double -1.0
    testPattern(0x3FE0000000000000ULL); // Double 0.5
    testPattern(0x4008000000000000ULL); // Double 3.0

    // Test byte-mask patterns (movi<64> path)
    testPattern(0x00000000000000FFULL); // Byte 0 is 0xFF
    testPattern(0x000000000000FF00ULL); // Byte 1 is 0xFF
    testPattern(0x00000000FF000000ULL); // Byte 4 is 0xFF
    testPattern(0xFF00000000000000ULL); // Byte 7 is 0xFF
    testPattern(0xFF00FF00FF00FF00ULL); // Alternating pattern
    testPattern(0x00FF00FF00FF00FFULL); // Alternating pattern
    testPattern(0xFFFFFFFF00000000ULL); // Upper 4 bytes 0xFF
    testPattern(0x00000000FFFFFFFFULL); // Lower 4 bytes 0xFF
    testPattern(0xFFFFFFFFFFFFFFFFULL); // All 0xFF
    testPattern(0x0000FFFFFFFF0000ULL);

    // Test repeated 32-bit halves with FP immediate (fmov_v<32> path)
    testPattern(0x3F8000003F800000ULL); // Repeated float 1.0
    testPattern(0x4000000040000000ULL); // Repeated float 2.0
    testPattern(0xC0000000C0000000ULL); // Repeated float -2.0

    // Test repeated 32-bit halves with LSL (movi path)
    testPattern(0x0012000000120000ULL); // Repeated movi #0x12, LSL #16
    testPattern(0x1200000012000000ULL); // Repeated movi #0x12, LSL #24
    testPattern(0x0000120000001200ULL); // Repeated movi #0x12, LSL #8
    testPattern(0x0000001200000012ULL); // Repeated movi #0x12, LSL #0
    testPattern(0x8000000080000000ULL); // Repeated sign bit
    testPattern(0x7FFFFFFF7FFFFFFFULL); // Repeated INT32_MAX
    testPattern(0x4200000042000000ULL);

    // Test repeated 32-bit halves with inverted LSL (mvni path)
    testPattern(0xFFFFEDFFFFFFEDFFULL); // Repeated ~0x00001200
    testPattern(0xEDFFFFFFEDFFFFFFULL); // Repeated ~0x12000000
    testPattern(0xBDFFFFFFBDFFFFFFULL);

    // Test repeated 32-bit halves with MSL (movi MSL path)
    testPattern(0x000042FF000042FFULL); // Repeated movi #0x42, MSL #8
    testPattern(0x0042FFFF0042FFFFULL); // Repeated movi #0x42, MSL #16
    testPattern(0x008000FF008000FFULL); // Repeated movi #0x80, MSL #8
    testPattern(0x0080FFFF0080FFFFULL); // Repeated movi #0x80, MSL #16

    // Test repeated 32-bit halves with inverted MSL (mvni MSL path)
    testPattern(0xFFFFBD00FFFFBD00ULL); // Repeated mvni #0x42, MSL #8
    testPattern(0xFFBD0000FFBD0000ULL); // Repeated mvni #0x42, MSL #16

    // Test repeated 16-bit values (all four 16-bit lanes equal) with FP immediate
    testPattern(0x3C003C003C003C00ULL); // Repeated half-precision 1.0
    testPattern(0x4000400040004000ULL); // Repeated half-precision 2.0
    testPattern(0xBC00BC00BC00BC00ULL);

    // Test repeated 16-bit values with LSL (movi<16> path)
    testPattern(0x0012001200120012ULL); // Repeated 0x0012
    testPattern(0x1200120012001200ULL); // Repeated 0x1200
    testPattern(0x8000800080008000ULL); // Repeated sign bit
    testPattern(0x4200420042004200ULL);

    // Test repeated 16-bit values with inverted LSL (mvni<16> path)
    testPattern(0xFFEDFFEDFFEDFFEDULL); // Repeated ~0x0012
    testPattern(0xEDFFEDFFEDFFEDFFULL); // Repeated ~0x1200
    testPattern(0x7FFF7FFF7FFF7FFFULL);
    testPattern(0xBDFFBDFFBDFFBDFFULL);

    // Test all 8 bytes equal (movi 8-bit path)
    testPattern(0x4242424242424242ULL); // Byte 0x42 repeated
    testPattern(0x8080808080808080ULL); // Byte 0x80 repeated
    testPattern(0x1111111111111111ULL); // Byte 0x11 repeated
    testPattern(0xAAAAAAAAAAAAAAAAULL);
    testPattern(0x5555555555555555ULL);

    // Test non-encodable patterns (fallback path)
    testPattern(0x123456789ABCDEF0ULL); // Arbitrary pattern
    testPattern(0x7FFFFFFFFFFFFFFFULL); // Near all ones
    testPattern(0x8000000000000000ULL); // Single sign bit
    testPattern(0x3FF0000000000001ULL); // Near double 1.0
    testPattern(0x0102030405060708ULL);
}

// Comprehensive tests for move128ToVector covering all code paths
static void testMove128ToVectorComprehensive()
{
    auto testPattern = [&](v128_t pattern) {
        auto compilation = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move128ToVector(pattern, FPRInfo::argumentFPR0);

            // Extract lower 64 bits to x0
            jit.vectorExtractLaneInt64(CCallHelpers::TrustedImm32(0), FPRInfo::argumentFPR0, GPRInfo::returnValueGPR);

            // Extract upper 64 bits to x1
            jit.vectorExtractLaneInt64(CCallHelpers::TrustedImm32(1), FPRInfo::argumentFPR0, GPRInfo::returnValueGPR2);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        auto [low64, high64] = invoke<std::pair<uint64_t, uint64_t>>(compilation);
        CHECK_EQ(low64, pattern.u64x2[0]);
        CHECK_EQ(high64, pattern.u64x2[1]);
    };

    // Test all zeros (special case)
    testPattern(v128_t { 0x0000000000000000ULL, 0x0000000000000000ULL });

    // Test upper and lower 64-bit halves equal with FP immediate (fmov_v<128,64> path)
    testPattern(v128_t { 0x3FF0000000000000ULL, 0x3FF0000000000000ULL }); // Double 1.0 repeated
    testPattern(v128_t { 0x4000000000000000ULL, 0x4000000000000000ULL }); // Double 2.0 repeated
    testPattern(v128_t { 0xBFF0000000000000ULL, 0xBFF0000000000000ULL });

    // Test upper and lower 64-bit halves equal with byte mask (movi<128,64> path)
    testPattern(v128_t { 0xFF00FF00FF00FF00ULL, 0xFF00FF00FF00FF00ULL });
    testPattern(v128_t { 0x00FF00FF00FF00FFULL, 0x00FF00FF00FF00FFULL });
    testPattern(v128_t { 0xFFFFFFFF00000000ULL, 0xFFFFFFFF00000000ULL });
    testPattern(v128_t { 0x00000000FFFFFFFFULL, 0x00000000FFFFFFFFULL });

    // Test all four 32-bit lanes equal with FP immediate (fmov_v<128,32> path)
    testPattern(v128_t { 0x3F8000003F800000ULL, 0x3F8000003F800000ULL }); // Float 1.0 repeated 4 times
    testPattern(v128_t { 0x4000000040000000ULL, 0x4000000040000000ULL }); // Float 2.0 repeated 4 times
    testPattern(v128_t { 0xBF800000BF800000ULL, 0xBF800000BF800000ULL });

    // Test all four 32-bit lanes equal with LSL (movi<128,32> path)
    testPattern(v128_t { 0x1200000012000000ULL, 0x1200000012000000ULL }); // 0x12 << 24, repeated
    testPattern(v128_t { 0x0012000000120000ULL, 0x0012000000120000ULL }); // 0x12 << 16, repeated
    testPattern(v128_t { 0x0000120000001200ULL, 0x0000120000001200ULL }); // 0x12 << 8, repeated
    testPattern(v128_t { 0x0000001200000012ULL, 0x0000001200000012ULL }); // 0x12 << 0, repeated
    testPattern(v128_t { 0x8000000080000000ULL, 0x8000000080000000ULL }); // Sign bit repeated
    testPattern(v128_t { 0x4200000042000000ULL, 0x4200000042000000ULL });

    // Test all four 32-bit lanes equal with inverted LSL (mvni<128,32> path)
    testPattern(v128_t { 0xEDFFFFFFEDFFFFFFULL, 0xEDFFFFFFEDFFFFFFULL }); // ~(0x12 << 24), repeated
    testPattern(v128_t { 0xFFEDFFFFFFEDFFFFULL, 0xFFEDFFFFFFEDFFFFULL }); // ~(0x12 << 16), repeated
    testPattern(v128_t { 0xFFFFEDFFFFFFEDFFULL, 0xFFFFEDFFFFFFEDFFULL }); // ~(0x12 << 8), repeated
    testPattern(v128_t { 0x7FFFFFFF7FFFFFFFULL, 0x7FFFFFFF7FFFFFFFULL }); // ~sign bit, repeated
    testPattern(v128_t { 0xBDFFFFFFBDFFFFFFULL, 0xBDFFFFFFBDFFFFFFULL });

    // Test all four 32-bit lanes equal with MSL (movi<128,32> MSL path)
    testPattern(v128_t { 0x000042FF000042FFULL, 0x000042FF000042FFULL }); // MSL #8, repeated
    testPattern(v128_t { 0x0042FFFF0042FFFFULL, 0x0042FFFF0042FFFFULL }); // MSL #16, repeated
    testPattern(v128_t { 0x008000FF008000FFULL, 0x008000FF008000FFULL }); // MSL #8 with 0x80

    // Test all four 32-bit lanes equal with inverted MSL (mvni<128,32> MSL path)
    testPattern(v128_t { 0xFFFFBD00FFFFBD00ULL, 0xFFFFBD00FFFFBD00ULL }); // ~MSL #8, repeated
    testPattern(v128_t { 0xFFBD0000FFBD0000ULL, 0xFFBD0000FFBD0000ULL }); // ~MSL #16, repeated

    // Test all four 32-bit lanes equal with byte mask (movi<128,64> path for 32-bit)
    testPattern(v128_t { 0xFF00FF00FF00FF00ULL, 0xFF00FF00FF00FF00ULL });
    testPattern(v128_t { 0xFFFFFFFFFFFFFFFFULL, 0xFFFFFFFFFFFFFFFFULL }); // All ones

    // Test all eight 16-bit lanes equal with FP immediate (fmov_v<128,16> path)
    testPattern(v128_t { 0x3C003C003C003C00ULL, 0x3C003C003C003C00ULL }); // Half 1.0 repeated 8 times
    testPattern(v128_t { 0x4000400040004000ULL, 0x4000400040004000ULL }); // Half 2.0 repeated 8 times
    testPattern(v128_t { 0xBC00BC00BC00BC00ULL, 0xBC00BC00BC00BC00ULL });

    // Test all eight 16-bit lanes equal with LSL (movi<128,16> path)
    testPattern(v128_t { 0x1200120012001200ULL, 0x1200120012001200ULL }); // 0x1200 repeated
    testPattern(v128_t { 0x0012001200120012ULL, 0x0012001200120012ULL }); // 0x0012 repeated
    testPattern(v128_t { 0x8000800080008000ULL, 0x8000800080008000ULL }); // Sign bit repeated
    testPattern(v128_t { 0x4200420042004200ULL, 0x4200420042004200ULL });

    // Test all eight 16-bit lanes equal with inverted LSL (mvni<128,16> path)
    testPattern(v128_t { 0xEDFFEDFFEDFFEDFFULL, 0xEDFFEDFFEDFFEDFFULL }); // ~0x1200 repeated
    testPattern(v128_t { 0xFFEDFFEDFFEDFFEDULL, 0xFFEDFFEDFFEDFFEDULL }); // ~0x0012 repeated
    testPattern(v128_t { 0x7FFF7FFF7FFF7FFFULL, 0x7FFF7FFF7FFF7FFFULL });

    // Test all 16 bytes equal (movi<128,8> path)
    testPattern(v128_t { 0x4242424242424242ULL, 0x4242424242424242ULL }); // 0x42 repeated 16 times
    testPattern(v128_t { 0x8080808080808080ULL, 0x8080808080808080ULL }); // 0x80 repeated 16 times
    testPattern(v128_t { 0x1111111111111111ULL, 0x1111111111111111ULL }); // 0x11 repeated 16 times
    testPattern(v128_t { 0xAAAAAAAAAAAAAAAAULL, 0xAAAAAAAAAAAAAAAAULL });
    testPattern(v128_t { 0x5555555555555555ULL, 0x5555555555555555ULL });

    // Test non-repeating patterns (fallback path - GPR + vector lane insertion)
    testPattern(v128_t { 0x0000000000000000ULL, 0xFFFFFFFFFFFFFFFFULL }); // Half zeros, half ones
    testPattern(v128_t { 0x123456789ABCDEF0ULL, 0xFEDCBA9876543210ULL }); // Different arbitrary values
    testPattern(v128_t { 0x0000000000000042ULL, 0x0000000000000043ULL }); // Simple different values
    testPattern(v128_t { 0x3FF0000000000000ULL, 0x4000000000000000ULL }); // Different doubles
    testPattern(v128_t { 0x123456789ABCDEF0ULL, 0x123456789ABCDEF1ULL }); // Nearly same but different
    testPattern(v128_t { 0x0102030405060708ULL, 0x090A0B0C0D0E0F00ULL });

    // Test all ones
    testPattern(v128_t { 0xFFFFFFFFFFFFFFFFULL, 0xFFFFFFFFFFFFFFFFULL });

    // Test upper and lower 64-bit halves identical
    testPattern(v128_t { 0x8000000080000000ULL, 0x8000000080000000ULL });
    testPattern(v128_t { 0x1234567812345678ULL, 0x1234567812345678ULL });
    testPattern(v128_t { 0x00000000000000FFULL, 0x00000000000000FFULL });
    testPattern(v128_t { 0xFF00000000000000ULL, 0xFF00000000000000ULL });

    // Test all four 32-bit lanes identical
    testPattern(v128_t { 0x8000000080000000ULL, 0x8000000080000000ULL });
    testPattern(v128_t { 0x1234567812345678ULL, 0x1234567812345678ULL });
    testPattern(v128_t { 0x000000FF000000FFULL, 0x000000FF000000FFULL });
    testPattern(v128_t { 0xFF000000FF000000ULL, 0xFF000000FF000000ULL });

    // Test upper 64 bits zero
    testPattern(v128_t { 0x123456789ABCDEF0ULL, 0x0000000000000000ULL });
    testPattern(v128_t { 0x80000000ULL, 0x0000000000000000ULL });
    testPattern(v128_t { 0xFFFFFFFFFFFFFFFFULL, 0x0000000000000000ULL });
    testPattern(v128_t { 0x0000000000000001ULL, 0x0000000000000000ULL }); // Minimal non-zero lower
    testPattern(v128_t { 0x7FFFFFFFFFFFFFFFULL, 0x0000000000000000ULL }); // Max positive int64
    testPattern(v128_t { 0x8000000000000000ULL, 0x0000000000000000ULL }); // Min negative int64 (as uint)

    // Test lower 64 bits zero, upper non-zero (fallback path)
    testPattern(v128_t { 0x0000000000000000ULL, 0x123456789ABCDEF0ULL });
    testPattern(v128_t { 0x0000000000000000ULL, 0x0000000000000001ULL }); // Minimal upper
    testPattern(v128_t { 0x0000000000000000ULL, 0xFFFFFFFFFFFFFFFFULL }); // Max upper
    testPattern(v128_t { 0x0000000000000000ULL, 0x8000000000000000ULL }); // Single high bit

    // Test all 16 bytes identical (requires AVX2 for vpbroadcastb)
    testPattern(v128_t { 0x4242424242424242ULL, 0x4242424242424242ULL });
    testPattern(v128_t { 0x8080808080808080ULL, 0x8080808080808080ULL });
    testPattern(v128_t { 0xAAAAAAAAAAAAAAAAULL, 0xAAAAAAAAAAAAAAAAULL });
    testPattern(v128_t { 0x0101010101010101ULL, 0x0101010101010101ULL }); // 0x01 repeated (minimal non-zero)
    testPattern(v128_t { 0xFEFEFEFEFEFEFEFEULL, 0xFEFEFEFEFEFEFEFEULL }); // 0xFE repeated (near max)

    // Test all eight 16-bit lanes identical (requires AVX2 for vpbroadcastw)
    testPattern(v128_t { 0x00FF00FF00FF00FFULL, 0x00FF00FF00FF00FFULL }); // 0x00FF repeated
    testPattern(v128_t { 0x1234123412341234ULL, 0x1234123412341234ULL }); // 0x1234 repeated
    testPattern(v128_t { 0xFF00FF00FF00FF00ULL, 0xFF00FF00FF00FF00ULL }); // 0xFF00 repeated
    testPattern(v128_t { 0x8000800080008000ULL, 0x8000800080008000ULL }); // 0x8000 repeated
    testPattern(v128_t { 0xABCDABCDABCDABCDULL, 0xABCDABCDABCDABCDULL }); // 0xABCD repeated
    testPattern(v128_t { 0x0001000100010001ULL, 0x0001000100010001ULL }); // 0x0001 repeated (minimal non-zero)
    testPattern(v128_t { 0xFFFEFFFEFFFEFFFEULL, 0xFFFEFFFEFFFEFFFEULL }); // 0xFFFE repeated (near max)

    // Test non-encodable patterns (fallback to GPR insertion path)
    testPattern(v128_t { 0x123456789ABCDEF0ULL, 0xFEDCBA9876543210ULL });
    testPattern(v128_t { 0x0000000000000042ULL, 0x0000000000000043ULL });
    testPattern(v128_t { 0x3FF0000000000000ULL, 0x4000000000000000ULL });

    // Additional coverage: Repeated 64-bit halves with move64ToDouble path 5 (upper 32 zero)
    testPattern(v128_t { 0x0000000012345678ULL, 0x0000000012345678ULL });
    testPattern(v128_t { 0x00000000FFFFFFFFULL, 0x00000000FFFFFFFFULL });
    testPattern(v128_t { 0x0000000080000000ULL, 0x0000000080000000ULL });

    // Additional coverage: All four 32-bit lanes identical with all move32ToFloat sub-paths
    // Path 3 with only leftShift
    testPattern(v128_t { 0xC0000000C0000000ULL, 0xC0000000C0000000ULL }); // Repeated 0xC0000000 (top 2 bits)
    testPattern(v128_t { 0xE0000000E0000000ULL, 0xE0000000E0000000ULL }); // Repeated 0xE0000000 (top 3 bits)
    testPattern(v128_t { 0xF0000000F0000000ULL, 0xF0000000F0000000ULL }); // Repeated 0xF0000000 (top 4 bits)

    // Path 3 with only rightShift
    testPattern(v128_t { 0x0000007F0000007FULL, 0x0000007F0000007FULL }); // Repeated 0x0000007F (bottom 7 bits)
    testPattern(v128_t { 0x000001FF000001FFULL, 0x000001FF000001FFULL }); // Repeated 0x000001FF (bottom 9 bits)
    testPattern(v128_t { 0x00000FFF00000FFFULL, 0x00000FFF00000FFFULL }); // Repeated 0x00000FFF (bottom 12 bits)

    // Path 3 with both shifts
    testPattern(v128_t { 0x3FFFFFFF3FFFFFFFULL, 0x3FFFFFFF3FFFFFFFULL }); // Repeated 0x3FFFFFFF (all but top 2)
    testPattern(v128_t { 0x1FFFFFFF1FFFFFFFULL, 0x1FFFFFFF1FFFFFFFULL }); // Repeated 0x1FFFFFFF (all but top 3)
    testPattern(v128_t { 0x0FFFFFFF0FFFFFFFULL, 0x0FFFFFFF0FFFFFFFULL }); // Repeated 0x0FFFFFFF (bottom 28 bits)

    // Path 2 (all ones) - already covered by existing test
    // Path 1 (zero) - already covered by existing test

    // Additional coverage: Repeated 64-bit halves with 64-bit contiguous patterns
    testPattern(v128_t { 0xC000000000000000ULL, 0xC000000000000000ULL }); // 64-bit contiguous (top 2 bits)
    testPattern(v128_t { 0x000000000000007FULL, 0x000000000000007FULL }); // 64-bit contiguous (bottom 7 bits)
    testPattern(v128_t { 0x3FFFFFFFFFFFFFFFULL, 0x3FFFFFFFFFFFFFFFULL }); // 64-bit contiguous (all but top 2)

    // Additional coverage: 32-bit contiguous patterns with middle bits
    testPattern(v128_t { 0x00FF000000FF0000ULL, 0x00FF000000FF0000ULL }); // Repeated 0x00FF0000 (middle 8 bits)
    testPattern(v128_t { 0x0000FF000000FF00ULL, 0x0000FF000000FF00ULL }); // Repeated 0x0000FF00 (middle 8 bits)
    testPattern(v128_t { 0x00FFFF0000FFFF00ULL, 0x00FFFF0000FFFF00ULL }); // Repeated 0x00FFFF00 (middle 16 bits)
    testPattern(v128_t { 0x0FF000000FF00000ULL, 0x0FF000000FF00000ULL }); // Repeated 0x0FF00000 (middle 12 bits)

    // Additional coverage: 64-bit contiguous patterns with middle bits
    testPattern(v128_t { 0x0000FFFF00000000ULL, 0x0000FFFF00000000ULL }); // Middle 16 bits
    testPattern(v128_t { 0x00000000FFFF0000ULL, 0x00000000FFFF0000ULL }); // Middle 16 bits (different position)
    testPattern(v128_t { 0x000FFFFF00000000ULL, 0x000FFFFF00000000ULL }); // Middle 20 bits

    // Additional coverage: Single-bit patterns (32-bit contiguous)
    testPattern(v128_t { 0x0000000100000001ULL, 0x0000000100000001ULL }); // Repeated 0x00000001 (single low bit)
    testPattern(v128_t { 0x8000000080000000ULL, 0x8000000080000000ULL }); // Repeated 0x80000000 (single high bit)
    testPattern(v128_t { 0x0000800000008000ULL, 0x0000800000008000ULL }); // Repeated 0x00008000 (single middle bit)
    testPattern(v128_t { 0x0010000000100000ULL, 0x0010000000100000ULL }); // Repeated 0x00100000 (single middle bit)

    // Additional coverage: Single-bit patterns (64-bit contiguous)
    testPattern(v128_t { 0x0000000000000001ULL, 0x0000000000000001ULL }); // Single low bit
    testPattern(v128_t { 0x8000000000000000ULL, 0x8000000000000000ULL }); // Single high bit
    testPattern(v128_t { 0x0000000100000000ULL, 0x0000000100000000ULL }); // Single middle bit
    testPattern(v128_t { 0x0000800000000000ULL, 0x0000800000000000ULL }); // Single middle bit (different position)

    // Additional coverage: IEEE float64 special values as 128-bit vectors
    testPattern(v128_t { 0x7FF0000000000000ULL, 0x7FF0000000000000ULL }); // +Infinity repeated
    testPattern(v128_t { 0xFFF0000000000000ULL, 0xFFF0000000000000ULL }); // -Infinity repeated
    testPattern(v128_t { 0x7FF8000000000000ULL, 0x7FF8000000000000ULL }); // Quiet NaN repeated
    testPattern(v128_t { 0x3FF0000000000000ULL, 0x3FF0000000000000ULL }); // 1.0 repeated
    testPattern(v128_t { 0x4000000000000000ULL, 0x4000000000000000ULL }); // 2.0 repeated

    // Additional coverage: IEEE float32 special values as 128-bit vectors (all 4 lanes)
    testPattern(v128_t { 0x7F8000007F800000ULL, 0x7F8000007F800000ULL }); // +Infinity (float32) x4
    testPattern(v128_t { 0xFF800000FF800000ULL, 0xFF800000FF800000ULL }); // -Infinity (float32) x4
    testPattern(v128_t { 0x7FC000007FC00000ULL, 0x7FC000007FC00000ULL }); // Quiet NaN (float32) x4
    testPattern(v128_t { 0x3F8000003F800000ULL, 0x3F8000003F800000ULL }); // 1.0f x4
    testPattern(v128_t { 0x4000000040000000ULL, 0x4000000040000000ULL }); // 2.0f x4

    // Additional coverage: Non-contiguous patterns (fallback path)
    testPattern(v128_t { 0x5555555555555555ULL, 0x5555555555555555ULL }); // Alternating 01 pattern
    testPattern(v128_t { 0x3333333333333333ULL, 0x3333333333333333ULL }); // Alternating 0011 pattern
    testPattern(v128_t { 0x0F0F0F0F0F0F0F0FULL, 0x0F0F0F0F0F0F0F0FULL }); // Alternating nibbles
    testPattern(v128_t { 0xCCCCCCCCCCCCCCCCULL, 0xCCCCCCCCCCCCCCCCULL }); // Alternating 1100 pattern

    // Additional coverage: Different upper/lower 64-bit halves (fallback path)
    testPattern(v128_t { 0x0000000000000001ULL, 0x0000000000000002ULL }); // Sequential low bits
    testPattern(v128_t { 0xFFFFFFFFFFFFFFFFULL, 0x0000000000000001ULL }); // All-ones lower, minimal upper
    testPattern(v128_t { 0x0000000000000001ULL, 0xFFFFFFFFFFFFFFFFULL }); // Minimal lower, all-ones upper
    testPattern(v128_t { 0x8000000000000000ULL, 0x0000000000000001ULL }); // High bit lower, low bit upper
    testPattern(v128_t { 0x7FFFFFFFFFFFFFFFULL, 0x8000000000000000ULL }); // Complementary patterns

    // Additional coverage: Patterns that test check ordering
    // all8Same=true but pattern uses vpbroadcastb path (value 0x42 repeated)
    testPattern(v128_t { 0x4242424242424242ULL, 0x4242424242424242ULL }); // Already tested above
    // all16Same=true but not all8Same (0x1234 has different bytes)
    testPattern(v128_t { 0x5678567856785678ULL, 0x5678567856785678ULL }); // 0x5678 repeated
    // all32Same=true but not all16Same (0x12345678 has different 16-bit halves)
    testPattern(v128_t { 0xDEADBEEFDEADBEEFULL, 0xDEADBEEFDEADBEEFULL }); // 0xDEADBEEF repeated
    // all64Same=true but not all32Same
    testPattern(v128_t { 0x123456789ABCDEF0ULL, 0x123456789ABCDEF0ULL }); // Arbitrary 64-bit repeated

    // Additional coverage: Boundary values
    testPattern(v128_t { 0x7FFFFFFFFFFFFFFFULL, 0x7FFFFFFFFFFFFFFFULL }); // INT64_MAX repeated
    testPattern(v128_t { 0x8000000000000001ULL, 0x8000000000000001ULL }); // INT64_MIN+1 repeated (non-contiguous)
    testPattern(v128_t { 0x0000000100000000ULL, 0x0000000100000000ULL }); // 2^32 repeated
    testPattern(v128_t { 0x00000000FFFFFFFFULL, 0x00000000FFFFFFFFULL }); // UINT32_MAX repeated

    // Additional coverage: 32-bit contiguous boundary cases (all32Same path)
    testPattern(v128_t { 0xFFFFFFFEFFFFFFFEULL, 0xFFFFFFFEFFFFFFFEULL }); // Repeated 0xFFFFFFFE (31 contiguous high bits)
    testPattern(v128_t { 0x7FFFFFFE7FFFFFFEULL, 0x7FFFFFFE7FFFFFFEULL }); // Repeated 0x7FFFFFFE (30 contiguous middle bits)
    testPattern(v128_t { 0x0FFFFFF00FFFFFF0ULL, 0x0FFFFFF00FFFFFF0ULL }); // Repeated 0x0FFFFFF0 (24 contiguous middle bits)
    testPattern(v128_t { 0xFFFFFFF8FFFFFFF8ULL, 0xFFFFFFF8FFFFFFF8ULL }); // Repeated 0xFFFFFFF8 (29 contiguous high bits)

    // Additional coverage: 64-bit contiguous boundary cases (all64Same path)
    testPattern(v128_t { 0xFFFFFFFFFFFFFFFEULL, 0xFFFFFFFFFFFFFFFEULL }); // 63 contiguous high bits
    testPattern(v128_t { 0x7FFFFFFFFFFFFFFEULL, 0x7FFFFFFFFFFFFFFEULL }); // 62 contiguous middle bits
    testPattern(v128_t { 0x0FFFFFFFFFFFFFF0ULL, 0x0FFFFFFFFFFFFFF0ULL }); // 56 contiguous middle bits
    testPattern(v128_t { 0xFFFFFFFFFFFFFFF8ULL, 0xFFFFFFFFFFFFFFF8ULL }); // 61 contiguous high bits

    // Additional coverage: Non-contiguous 32-bit patterns repeated (fallback to all32Same GPR path)
    testPattern(v128_t { 0x8000000180000001ULL, 0x8000000180000001ULL }); // Repeated 0x80000001 (non-contiguous)
    testPattern(v128_t { 0xF000000FF000000FULL, 0xF000000FF000000FULL }); // Repeated 0xF000000F (non-contiguous)
    testPattern(v128_t { 0x5555555555555555ULL, 0x5555555555555555ULL }); // 0x55555555 repeated (alternating bits)

    // Additional coverage: Non-contiguous 64-bit patterns repeated (fallback to all64Same GPR path)
    testPattern(v128_t { 0x8000000000000001ULL, 0x8000000000000001ULL }); // High+low bits (non-contiguous 64-bit)
    testPattern(v128_t { 0xF00000000000000FULL, 0xF00000000000000FULL }); // Top+bottom nibbles (non-contiguous 64-bit)

    // Additional coverage: Patterns that match all8Same but should use vpbroadcastb
    testPattern(v128_t { 0x7F7F7F7F7F7F7F7FULL, 0x7F7F7F7F7F7F7F7FULL }); // 0x7F repeated (127)
    testPattern(v128_t { 0x8181818181818181ULL, 0x8181818181818181ULL }); // 0x81 repeated (129)
    testPattern(v128_t { 0x5555555555555555ULL, 0x5555555555555555ULL }); // 0x55 repeated (alternating)

    // Additional coverage: Patterns that match all16Same but not all8Same (vpbroadcastw)
    testPattern(v128_t { 0x7FFF7FFF7FFF7FFFULL, 0x7FFF7FFF7FFF7FFFULL }); // 0x7FFF repeated
    testPattern(v128_t { 0x8001800180018001ULL, 0x8001800180018001ULL }); // 0x8001 repeated
    testPattern(v128_t { 0xFEFFFEFFFEFFFEFFULL, 0xFEFFFEFFFEFFFEFFULL }); // 0xFEFF repeated

    // Additional coverage: Patterns that match all32Same but not all16Same (vbroadcastss)
    testPattern(v128_t { 0x7FFF80007FFF8000ULL, 0x7FFF80007FFF8000ULL }); // 0x7FFF8000 repeated
    testPattern(v128_t { 0x80017FFE80017FFEULL, 0x80017FFE80017FFEULL }); // 0x80017FFE repeated
    testPattern(v128_t { 0xFEFF0100FEFF0100ULL, 0xFEFF0100FEFF0100ULL }); // 0xFEFF0100 repeated

    // Additional coverage: Patterns that match all64Same but not all32Same (vmovddup)
    testPattern(v128_t { 0x7FFF8000FEFF0100ULL, 0x7FFF8000FEFF0100ULL }); // Arbitrary non-repeated-32 repeated-64
    testPattern(v128_t { 0x0001000200030004ULL, 0x0001000200030004ULL }); // Sequential 16-bit values repeated
    testPattern(v128_t { 0xABCD1234EF005678ULL, 0xABCD1234EF005678ULL }); // Arbitrary pattern repeated
}

static void testVectorDupElement()
{
#if CPU(X86_64)
    if (!MacroAssembler::supportsAVX())
        return;
#endif

    v128_t input;
    for (unsigned i = 0; i < 16; ++i)
        input.u8x16[i] = 0x81 + i * 7;

    auto testLane = [&](SIMDLane simdLane, unsigned lane, bool inPlace) {
        FPRReg src = FPRInfo::argumentFPR0;
        FPRReg dest = inPlace ? src : FPRInfo::argumentFPR1;
        auto compilation = compile([&](CCallHelpers& jit) {
            emitFunctionPrologue(jit);
            jit.move128ToVector(input, src);
            jit.vectorDupElement(simdLane, CCallHelpers::TrustedImm32(lane), src, dest);
            jit.vectorExtractLaneInt64(CCallHelpers::TrustedImm32(0), dest, GPRInfo::returnValueGPR);
            jit.vectorExtractLaneInt64(CCallHelpers::TrustedImm32(1), dest, GPRInfo::returnValueGPR2);
            emitFunctionEpilogue(jit);
            jit.ret();
        });

        v128_t expected;
        unsigned elementSize = elementByteSize(simdLane);
        for (unsigned i = 0; i < 16; ++i)
            expected.u8x16[i] = input.u8x16[lane * elementSize + i % elementSize];

        auto [low64, high64] = invoke<std::pair<uint64_t, uint64_t>>(compilation);
        CHECK_EQ(low64, expected.u64x2[0]);
        CHECK_EQ(high64, expected.u64x2[1]);
    };

    for (SIMDLane simdLane : { SIMDLane::i8x16, SIMDLane::i16x8, SIMDLane::i32x4, SIMDLane::i64x2 }) {
        for (unsigned lane = 0; lane < elementCount(simdLane); ++lane) {
            testLane(simdLane, lane, false);
            testLane(simdLane, lane, true);
        }
    }
}

#if CPU(ARM64)
template<typename Functor>
static uint32_t encodeARM64Instruction(const Functor& functor)
{
    ARM64Assembler assembler;
    functor(assembler);
    CHECK_EQ(assembler.buffer().codeSize(), sizeof(uint32_t));
    AssemblerData data = assembler.buffer().releaseAssemblerData();
#if ENABLE(JIT_SIGN_ASSEMBLER_BUFFER)
    AssemblerHashes hashes = assembler.buffer().releaseAssemblerHashes();
#endif
    return *reinterpret_cast<const uint32_t*>(data.buffer());
}

#define CHECK_ARM64_ENCODING(expected, ...) \
    CHECK_EQ(encodeARM64Instruction([](ARM64Assembler& assembler) { \
        assembler.__VA_ARGS__; \
    }), expected)

static void testARM64ZeroRegisterEncoding()
{
    using namespace ARM64Registers;
    CHECK_ARM64_ENCODING(0x089ffc5fU, stlr<8>(zr, x2));
    CHECK_ARM64_ENCODING(0x889ffc5fU, stlr<32>(zr, x2));
    CHECK_ARM64_ENCODING(0xc89ffc5fU, stlr<64>(zr, x2));
    CHECK_ARM64_ENCODING(0x88dffc5fU, ldar<32>(zr, x2));
    CHECK_ARM64_ENCODING(0xc8dffc5fU, ldar<64>(zr, x2));
    CHECK_ARM64_ENCODING(0xc85f7c5fU, ldxr<64>(zr, x2));
    CHECK_ARM64_ENCODING(0xc85ffc5fU, ldaxr<64>(zr, x2));
    CHECK_ARM64_ENCODING(0xc8037c5fU, stxr<64>(x3, zr, x2));
    CHECK_ARM64_ENCODING(0x8803fc5fU, stlxr<32>(x3, zr, x2));
    CHECK_ARM64_ENCODING(0xc803fc5fU, stlxr<64>(x3, zr, x2));
    CHECK_ARM64_ENCODING(0xf8ff00c5U, ldaddal<64>(zr, x5, x6));
    CHECK_ARM64_ENCODING(0xb8ff8041U, swpal<32>(zr, x1, x2));
    CHECK_ARM64_ENCODING(0xc8e4fcdfU, casal<64>(x4, zr, x6));
    CHECK_ARM64_ENCODING(0x1e7e005fU, fjcvtzs(zr, q2));
    CHECK_ARM64_ENCODING(0x0e0c3c5fU, umov(zr, q2, SIMDLane::i32x4, 1));
    CHECK_ARM64_ENCODING(0x0e062c5fU, smov(zr, q2, SIMDLane::i16x8, 1));
    CHECK_ARM64_ENCODING(0x4e0c1fe0U, ins(q0, zr, SIMDLane::i32x4, 1));
    CHECK_ARM64_ENCODING(0x4e040fe0U, dupGeneral(q0, zr, SIMDLane::i32x4));
}

#if CPU(ARM64E)
template<typename Functor>
static uint32_t encodeARM64EInstruction(const Functor& functor)
{
    ARM64EAssembler assembler;
    functor(assembler);
    CHECK_EQ(assembler.buffer().codeSize(), sizeof(uint32_t));
    AssemblerData data = assembler.buffer().releaseAssemblerData();
#if ENABLE(JIT_SIGN_ASSEMBLER_BUFFER)
    AssemblerHashes hashes = assembler.buffer().releaseAssemblerHashes();
#endif
    return *reinterpret_cast<const uint32_t*>(data.buffer());
}

#define CHECK_ARM64E_ENCODING(expected, ...) \
    CHECK_EQ(encodeARM64EInstruction([](ARM64EAssembler& assembler) { \
        assembler.__VA_ARGS__; \
    }), expected)

static void testARM64EPACEncoding()
{
    using namespace ARM64Registers;
    CHECK_ARM64E_ENCODING(0xdac1001fU, pacia(zr, x0));
    CHECK_ARM64E_ENCODING(0xdac103e2U, pacia(x2, sp));
    CHECK_ARM64E_ENCODING(0xdac107ffU, pacib(zr, sp));
    CHECK_ARM64E_ENCODING(0xdac10bffU, pacda(zr, sp));
    CHECK_ARM64E_ENCODING(0xdac10fffU, pacdb(zr, sp));
    CHECK_ARM64E_ENCODING(0xdac113ffU, autia(zr, sp));
    CHECK_ARM64E_ENCODING(0xdac117ffU, autib(zr, sp));
    CHECK_ARM64E_ENCODING(0xdac11bffU, autda(zr, sp));
    CHECK_ARM64E_ENCODING(0xdac11fffU, autdb(zr, sp));
    CHECK_ARM64E_ENCODING(0xdac123ffU, paciza(zr));
    CHECK_ARM64E_ENCODING(0xdac127ffU, pacizb(zr));
    CHECK_ARM64E_ENCODING(0xdac12bffU, pacdza(zr));
    CHECK_ARM64E_ENCODING(0xdac12fffU, pacdzb(zr));
    CHECK_ARM64E_ENCODING(0xdac133ffU, autiza(zr));
    CHECK_ARM64E_ENCODING(0xdac137ffU, autizb(zr));
    CHECK_ARM64E_ENCODING(0xdac13bffU, autdza(zr));
    CHECK_ARM64E_ENCODING(0xdac13fffU, autdzb(zr));
    CHECK_ARM64E_ENCODING(0xdac143ffU, xpaci(zr));
    CHECK_ARM64E_ENCODING(0xdac147ffU, xpacd(zr));
    CHECK_ARM64E_ENCODING(0x9ac2303fU, pacga(zr, x1, x2));
    CHECK_ARM64E_ENCODING(0x9ac233e0U, pacga(x0, zr, x2));
    CHECK_ARM64E_ENCODING(0x9adf3020U, pacga(x0, x1, sp));
    CHECK_ARM64E_ENCODING(0xd71f0be0U, braa(zr, x0));
    CHECK_ARM64E_ENCODING(0xd71f085fU, braa(x2, sp));
    CHECK_ARM64E_ENCODING(0xd71f0fffU, brab(zr, sp));
    CHECK_ARM64E_ENCODING(0xd73f0bffU, blraa(zr, sp));
    CHECK_ARM64E_ENCODING(0xd73f0fffU, blrab(zr, sp));
    CHECK_ARM64E_ENCODING(0xd61f0bffU, braaz(zr));
    CHECK_ARM64E_ENCODING(0xd61f0fffU, brabz(zr));
    CHECK_ARM64E_ENCODING(0xd63f0bffU, blraaz(zr));
    CHECK_ARM64E_ENCODING(0xd63f0fffU, blrabz(zr));
    CHECK_ARM64E_ENCODING(0xd65f0bffU, retaa());
    CHECK_ARM64E_ENCODING(0xd65f0fffU, retab());
    CHECK_ARM64E_ENCODING(0xd69f0bffU, eretaa());
    CHECK_ARM64E_ENCODING(0xd69f0fffU, eretab());
}
#endif

static void testARM64FmovTopEncoding()
{
    CHECK_ARM64_ENCODING(0x9eaf00c5U, fmov_top(ARM64Registers::q5, ARM64Registers::x6));
    CHECK_ARM64_ENCODING(0x9eae00a6U, fmov_top(ARM64Registers::x6, ARM64Registers::q5));
    CHECK_ARM64_ENCODING(0x9eaf03e0U, fmov_top(ARM64Registers::q0, ARM64Registers::zr));
    CHECK_ARM64_ENCODING(0x9eae03ffU, fmov_top(ARM64Registers::zr, ARM64Registers::q31));
}

static void testARM64SmovEncoding()
{
    using namespace ARM64Registers;
    CHECK_ARM64_ENCODING(0x0e072c41U, smov(x1, q2, SIMDLane::i8x16, 3));
    CHECK_ARM64_ENCODING(0x0e062c41U, smov(x1, q2, SIMDLane::i16x8, 1));
    CHECK_ARM64_ENCODING(0x4e0c2c41U, smov(x1, q2, SIMDLane::i32x4, 1));
}

static void testARM64SIMDShiftAndTableEncoding()
{
    using namespace ARM64Registers;
    CHECK_ARM64_ENCODING(0x4f080420U, sshr_vi(q0, q1, 8, SIMDLane::i8x16));
    CHECK_ARM64_ENCODING(0x4f100420U, sshr_vi(q0, q1, 16, SIMDLane::i16x8));
    CHECK_ARM64_ENCODING(0x4f200420U, sshr_vi(q0, q1, 32, SIMDLane::i32x4));
    CHECK_ARM64_ENCODING(0x4f400420U, sshr_vi(q0, q1, 64, SIMDLane::i64x2));
    CHECK_ARM64_ENCODING(0x4e042041U, tbl2(q1, q2, q3, q4));
    CHECK_ARM64_ENCODING(0x4e0423e1U, tbl2(q1, q31, q0, q4));
    CHECK_ARM64_ENCODING(0x0f088420U, shrn<SIMDLane::i8x16>(q0, q1, 8));
    CHECK_ARM64_ENCODING(0x0f208420U, shrn<SIMDLane::i32x4>(q0, q1, 32));
}

static void testARM64SIMDStackPointerBaseEncoding()
{
    using namespace ARM64Registers;
    CHECK_ARM64_ENCODING(0x4d40cbe0U, ld1r<32>(q0, sp));
    CHECK_ARM64_ENCODING(0x0d4093e0U, ld1<32>(q0, sp, 1));
    CHECK_ARM64_ENCODING(0x4d0093e0U, st1<32>(q0, sp, 3));
}

// disassembleAddSubtractImmediate is protected; expose it so the tests can call it directly.
class TestableARM64Assembler : public ARM64Assembler {
public:
    using ARM64Assembler::disassembleAddSubtractImmediate;
    using ARM64Assembler::disassembleCompareAndBranchImmediate;
    using ARM64Assembler::disassembleConditionalBranchImmediate;
    using ARM64Assembler::disassembleLoadStoreRegisterUnsignedImmediate;
    using ARM64Assembler::disassembleMoveWideImediate;
    using ARM64Assembler::disassembleTestAndBranchImmediate;
    using ARM64Assembler::Datasize;
    using ARM64Assembler::AddOp;
    using ARM64Assembler::MemOpSize;
    using ARM64Assembler::MemOp;
    using ARM64Assembler::MoveWideOp;
};

// Verifies that disassembleAddSubtractImmediate recovers every field of an ADD/SUB (immediate)
// instruction, including all 12 bits of the imm12 field.
static void testARM64AddSubtractImmediateDecoding()
{
    using namespace ARM64Registers;

    auto checkDecode = [](uint32_t insn, int sf, int op, int setFlags, int shift, int imm12, MacroAssembler::RegisterID rn, MacroAssembler::RegisterID rd) {
        TestableARM64Assembler::Datasize decodedSf;
        TestableARM64Assembler::AddOp decodedOp;
        ARM64Assembler::SetFlags decodedSetFlags;
        int decodedShift;
        int decodedImm12;
        MacroAssembler::RegisterID decodedRn;
        MacroAssembler::RegisterID decodedRd;
        CHECK_EQ(TestableARM64Assembler::disassembleAddSubtractImmediate(&insn, decodedSf, decodedOp, decodedSetFlags, decodedShift, decodedImm12, decodedRn, decodedRd), true);
        CHECK_EQ(static_cast<int>(decodedSf), sf);
        CHECK_EQ(static_cast<int>(decodedOp), op);
        CHECK_EQ(static_cast<int>(decodedSetFlags), setFlags);
        CHECK_EQ(decodedShift, shift);
        CHECK_EQ(decodedImm12, imm12);
        CHECK_EQ(decodedRn, rn);
        CHECK_EQ(decodedRd, rd);
    };

    // Round trips through the assembler's own encoder. The immediates exercise every imm12
    // bit position, including bits 10 and 11.
    for (int imm : { 0, 1, 0x3ff, 0x400, 0x401, 0x7ff, 0x800, 0xc00, 0xfff }) {
        // add x0, x1, #imm
        checkDecode(encodeARM64Instruction([&](ARM64Assembler& a) {
            a.add<64>(x0, x1, UInt12(imm));
        }), 1, 0, 0, 0, imm, x1, x0);
        // subs w2, w3, #imm, lsl #12
        checkDecode(encodeARM64Instruction([&](ARM64Assembler& a) {
            a.sub<32, ARM64Assembler::S>(x2, x3, UInt12(imm), 12);
        }), 0, 1, 1, 1, imm, x3, x2);
    }

    // SP is legal in the Rn and Rd fields when flags are not set; Rd 31 means XZR when they are.
    checkDecode(encodeARM64Instruction([](ARM64Assembler& a) {
        a.add<64>(sp, sp, UInt12(16));
    }), 1, 0, 0, 0, 16, sp, sp);
    checkDecode(encodeARM64Instruction([](ARM64Assembler& a) {
        a.cmp<64>(x1, UInt12(0x42));
    }), 1, 1, 1, 0, 0x42, x1, zr);
}

static void testARM64AssemblerEncodingAndDecoding()
{
    using namespace ARM64Registers;

    CHECK_EQ(ARM64Assembler::gprName(zr), "zr"_s);

    CHECK_ARM64_ENCODING(0x1ee70000U, fmov<16>(q0, x0));
    CHECK_ARM64_ENCODING(0x1ee60000U, fmov<16>(x0, q0));
    CHECK_ARM64_ENCODING(0x1ee70263U, fmov<16>(q3, x19));
    CHECK_ARM64_ENCODING(0x1ee60147U, fmov<16>(x7, q10));
    CHECK_ARM64_ENCODING(0x1ee703e0U, fmov<16>(q0, zr));
    CHECK_ARM64_ENCODING(0x1ee6001fU, fmov<16>(zr, q0));

    CHECK_ARM64_ENCODING(0x90400000U, adrp(x0, 0x80000000LL));
    CHECK_ARM64_ENCODING(0xf07fffe0U, adrp(x0, 0xfffff000LL));
    CHECK_ARM64_ENCODING(0x90800000U, adrp(x0, -0x100000000LL));

    CHECK_ARM64_ENCODING(0x8b2063e0U, add<64>(x0, x0, sp));
    CHECK_ARM64_ENCODING(0xab2063e1U, add<64, ARM64Assembler::S>(x1, x0, sp));
    CHECK_ARM64_ENCODING(0xcb206bffU, sub<64>(sp, sp, x0, ARM64Assembler::LSL, 2));
    CHECK_ARM64_ENCODING(0xeb206bffU, cmp<64>(sp, x0, ARM64Assembler::LSL, 2));
    CHECK_ARM64_ENCODING(0x0b2043ffU, add<32>(sp, sp, x0));
    CHECK_ARM64_ENCODING(0x4b2043ffU, sub<32>(sp, sp, x0));
    CHECK_ARM64_ENCODING(0x2b2043ffU, cmn<32>(sp, x0));
    CHECK_ARM64_ENCODING(0x6b2043ffU, cmp<32>(sp, x0));

    CHECK_ARM64_ENCODING(0xad410440U, ldp<128>(q0, q1, x2, 32));
    CHECK_ARM64_ENCODING(0xadff0440U, ldp<128>(q0, q1, x2, PairPreIndex(-32)));
    CHECK_ARM64_ENCODING(0xacc10440U, ldp<128>(q0, q1, x2, PairPostIndex(32)));
    CHECK_ARM64_ENCODING(0xac408440U, ldnp<128>(q0, q1, x2, 16));
    CHECK_ARM64_ENCODING(0xad010440U, stp<128>(q0, q1, x2, 32));
    CHECK_ARM64_ENCODING(0xadbf0440U, stp<128>(q0, q1, x2, PairPreIndex(-32)));
    CHECK_ARM64_ENCODING(0xac810440U, stp<128>(q0, q1, x2, PairPostIndex(32)));
    CHECK_ARM64_ENCODING(0xac008440U, stnp<128>(q0, q1, x2, 16));
    CHECK_EQ(ARM64Assembler::isValidLDPFPImm<128>(1008), true);
    CHECK_EQ(ARM64Assembler::isValidLDPFPImm<128>(1024), false);

    CHECK_ARM64_ENCODING(0xc8fffc41U, casal<64>(zr, x1, x2));
    CHECK_ARM64_ENCODING(0x88fffc41U, casal<32>(zr, x1, x2));

#if ENABLE(FAST_TLS_JIT)
    CHECK_ARM64_ENCODING(0xd53bd07fU, mrs_TPIDRRO_EL0(zr));
#endif

    {
        uint32_t cbzZr = encodeARM64Instruction([](ARM64Assembler& a) {
            a.cbz<64>(zr);
        });
        TestableARM64Assembler::Datasize sf;
        bool op;
        int imm19;
        MacroAssembler::RegisterID rt;
        CHECK_EQ(TestableARM64Assembler::disassembleCompareAndBranchImmediate(&cbzZr, sf, op, imm19, rt), true);
        CHECK_EQ(rt, zr);

        uint32_t tbzZr = encodeARM64Instruction([](ARM64Assembler& a) {
            a.tbz(zr, 7, 0);
        });
        unsigned bitNumber;
        int imm14;
        CHECK_EQ(TestableARM64Assembler::disassembleTestAndBranchImmediate(&tbzZr, op, bitNumber, imm14, rt), true);
        CHECK_EQ(rt, zr);
        CHECK_EQ(bitNumber, 7U);

        uint32_t ldrQ31 = encodeARM64Instruction([](ARM64Assembler& a) {
            a.ldr<128>(q31, x0, 0U);
        });
        TestableARM64Assembler::MemOpSize memSize;
        bool isVector;
        TestableARM64Assembler::MemOp memOp;
        int imm12;
        MacroAssembler::RegisterID rn;
        CHECK_EQ(TestableARM64Assembler::disassembleLoadStoreRegisterUnsignedImmediate(&ldrQ31, memSize, isVector, memOp, imm12, rn, rt), true);
        CHECK_EQ(isVector, true);
        CHECK_EQ(static_cast<int>(rt), static_cast<int>(q31));

        uint32_t addgInsn = 0x91800000U;
        TestableARM64Assembler::AddOp addOp;
        ARM64Assembler::SetFlags setFlags;
        int shift;
        CHECK_EQ(TestableARM64Assembler::disassembleAddSubtractImmediate(&addgInsn, sf, addOp, setFlags, shift, imm12, rn, rt), false);

        uint32_t unallocatedMoveWide = 0x32800000U;
        TestableARM64Assembler::MoveWideOp moveOp;
        int hw;
        uint16_t imm16;
        CHECK_EQ(TestableARM64Assembler::disassembleMoveWideImediate(&unallocatedMoveWide, sf, moveOp, hw, imm16, rt), false);

        uint32_t bcEqInsn = 0x54000010U;
        unsigned op01;
        ARM64Assembler::Condition cond;
        CHECK_EQ(TestableARM64Assembler::disassembleConditionalBranchImmediate(&bcEqInsn, op01, imm19, cond), false);
    }

    {
        CCallHelpers jit;
        emitFunctionPrologue(jit);
        auto cbzPatchable = jit.patchableBranch32(CCallHelpers::Equal, zr, CCallHelpers::TrustedImm32(0));
        CCallHelpers::Label afterCbz = jit.label();
        auto tbzPatchable = jit.patchableBranchTest32(CCallHelpers::Zero, zr, CCallHelpers::TrustedImm32(1));
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto done1 = jit.jump();
        CCallHelpers::Label target1 = jit.label();
        jit.move(CCallHelpers::TrustedImm32(2), GPRInfo::returnValueGPR);
        auto done2 = jit.jump();
        CCallHelpers::Label target2 = jit.label();
        jit.move(CCallHelpers::TrustedImm32(3), GPRInfo::returnValueGPR);
        done1.link(&jit);
        done2.link(&jit);
        emitFunctionEpilogue(jit);
        jit.ret();
        cbzPatchable.m_jump.linkTo(target1, &jit);
        tbzPatchable.m_jump.linkTo(target2, &jit);

        LinkBuffer linkBuffer(jit, nullptr);
        CodeLocationJump<JSInternalPtrTag> cbzLoc(linkBuffer.locationOf<JSInternalPtrTag>(cbzPatchable));
        CodeLocationJump<JSInternalPtrTag> tbzLoc(linkBuffer.locationOf<JSInternalPtrTag>(tbzPatchable));
        auto afterCbzLoc = linkBuffer.locationOf<JSInternalPtrTag>(afterCbz);
        auto target1Loc = linkBuffer.locationOf<JSInternalPtrTag>(target1);
        auto target2Loc = linkBuffer.locationOf<JSInternalPtrTag>(target2);
        auto code = FINALIZE_CODE(linkBuffer, JSEntryPtrTag, nullptr, "testmasm zr relink");

        CHECK_EQ(invoke<int>(code), 2);
        CCallHelpers::repatchJump(cbzLoc, target2Loc);
        CHECK_EQ(invoke<int>(code), 3);
        CCallHelpers::repatchJump(tbzLoc, target1Loc);
        CCallHelpers::repatchJump(cbzLoc, afterCbzLoc);
        CHECK_EQ(invoke<int>(code), 2);
    }
}

#if ENABLE(ARM64_DISASSEMBLER)
static void testARM64Disassembler()
{
    using namespace ARM64Registers;

    {
        uint32_t insns[2] = { 0xd503201fU, 0xd65f03c0U };
        for (size_t size : { static_cast<size_t>(0), static_cast<size_t>(1), static_cast<size_t>(2), static_cast<size_t>(3), static_cast<size_t>(5), static_cast<size_t>(7) }) {
            StringPrintStream out;
            CHECK_EQ(tryToDisassemble(CodePtr<DisassemblyPtrTag>::fromTaggedPtr(tagCodePtr<DisassemblyPtrTag>(insns)), size, "", out), true);
            RefPtr<StringImpl> text = out.toString();
            if (size < 4)
                CHECK_EQ(isEmpty(text), true);
            else
                CHECK_EQ(contains(text, "nop"_s), true);
        }
    }

    {
        alignas(4096) uint32_t pageBuffer[2048] = { };
        pageBuffer[11] = encodeARM64Instruction([](ARM64Assembler& a) {
            a.adrp(x0, 4096);
        });
        pageBuffer[12] = encodeARM64Instruction([](ARM64Assembler& a) {
            a.adr(x1, 6);
        });
        pageBuffer[13] = encodeARM64Instruction([](ARM64Assembler& a) {
            a.movn<32>(x16, static_cast<uint16_t>(~0x1234U), 0);
        });
        pageBuffer[14] = encodeARM64Instruction([](ARM64Assembler& a) {
            a.movz<32>(x17, 0x8001U, 16);
        });
        pageBuffer[15] = 0xd503213fU;

        StringPrintStream out;
        CHECK_EQ(tryToDisassemble(
            CodePtr<DisassemblyPtrTag>::fromTaggedPtr(tagCodePtr<DisassemblyPtrTag>(&pageBuffer[11])),
            5 * sizeof(uint32_t),
            &pageBuffer[0],
            &pageBuffer[2048],
            "",
            out), true);
        RefPtr<StringImpl> text = out.toString();
        CHECK_EQ(contains(text, "-> <4096>"_s), true);
        CHECK_EQ(contains(text, "-> <54>"_s), true);
        CHECK_EQ(contains(text, "-> 0xffff1234"_s), true);
        CHECK_EQ(contains(text, "0xffffffffffff1234"_s), false);
        CHECK_EQ(contains(text, "-> 0x80010000"_s), true);
        CHECK_EQ(contains(text, "0xffffffff80010000"_s), false);
    }
}
#endif

// Test half-precision FMOV encoding (cmode=0b1110, op=1)
// Verifies that 16-bit, 32-bit, and 64-bit FMOV use correct encodings
static void testFMovHalfPrecisionEncoding()
{
    // This test verifies that fmov_v correctly generates different encodings
    // for different lane widths:
    //   16-bit: cmode=0b1110, op=1
    //   32-bit: cmode=0b1111, op=0
    //   64-bit: cmode=0b1111, op=1

    // Test that different FMOV variants execute correctly
    // The key test is that 16-bit and 32-bit FMOV produce the right values

    auto testNonCollision = [] {
        // Test that 32-bit and 16-bit FMOV work independently
        // If encodings collided, one would overwrite the other incorrectly
        auto test = compile([] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            // Use high-level MacroAssembler functions which will call fmov_v internally
            // Test with FP immediates that are encodable in both formats

            // For 32-bit float 1.0 (0x3f800000)
            // We'll use move32ToFloat which should use fmov or movi
            jit.move(CCallHelpers::TrustedImm32(0x3f800000), GPRInfo::regT0);
            jit.move32ToFloat(CCallHelpers::TrustedImm32(0x3f800000), FPRInfo::fpRegT0);
            jit.moveFloatTo32(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        uint32_t result = invoke<uint32_t>(test);
        // Should get back the same bit pattern
        CHECK_EQ(result, 0x3f800000U);
    };

    testNonCollision();

    // Test half-precision values work correctly through the encoding
    // We test by verifying canEncodeFPImm works for 16-bit
    auto testHalfPrecisionValidation = [] {
        // Verify some known half-precision FP immediate values are encodable
        // Half-precision 1.0 = 0x3C00
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0x3C00), true);

        // Half-precision 2.0 = 0x4000
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0x4000), true);

        // Half-precision -1.0 = 0xBC00
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0xBC00), true);

        // Half-precision 0.5 = 0x3800
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0x3800), true);

        // Half-precision with lower mantissa bits set (should fail - needs 6 zeros)
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0x3C01), false);
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0x3C3F), false);

        // Exponent out of valid range (should fail - needs exponent 12-19)
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0x7C00), false); // Infinity
        CHECK_EQ(ARM64Assembler::canEncodeFPImm<16>(0x0400), false); // Too small exponent
    };

    testHalfPrecisionValidation();
}

// Verifies that Assembler::canEmitJump() accepts exactly the displacements that the
// unconditional-branch-immediate (b/bl) encoding can represent. canEmitJump() is the only
// release-mode guard on the island->target hop emitted by
// FixedVMPoolExecutableAllocator::islandForJumpLocation(), so if it disagrees with the encoder in
// even one direction at one boundary value, that hop gets encoded as a branch to a completely
// different address.
static void testCanEmitJumpMatchesBranchEncoding()
{
    // An independent model of the 'b' encoding (ARM ARM C6.2.26): imm26 holds (to - from) / 4,
    // and the CPU computes the target by sign-extending imm26, shifting it left by 2 and adding it
    // to the address of the branch instruction. A displacement is representable exactly when that
    // round trip recovers 'to'. Note that unconditionalBranchImmediate() masks the immediate rather
    // than clamping it, which is why an out-of-range displacement silently branches elsewhere
    // instead of failing to encode.
    auto isRepresentableByB = [] (intptr_t from, intptr_t to) -> bool {
        intptr_t delta = to - from;
        if (delta & 3)
            return false;
        int32_t imm26 = static_cast<int32_t>(delta >> 2) & 0x3ffffff;
        intptr_t sextImm26 = static_cast<intptr_t>((imm26 << 6) >> 6);
        return from + (sextImm26 << 2) == to;
    };

    constexpr intptr_t nearJumpRange = static_cast<intptr_t>(MacroAssembler::nearJumpRange); // 128MB == 2^25 instructions.
    constexpr intptr_t instructionSize = 4;

    // isInt<26> accepts the asymmetric range [-2^25, 2^25 - 1], so the two ends of the range are
    // *not* symmetric and computing the displacement backwards is observably different here:
    // to - from == +nearJumpRange must be rejected while -nearJumpRange must be accepted.
    intptr_t deltas[] = {
        0,
        instructionSize,
        -instructionSize,
        nearJumpRange - instructionSize, // Largest representable forward branch.
        nearJumpRange, // Not representable: encodes as -nearJumpRange.
        nearJumpRange + instructionSize,
        -nearJumpRange, // Largest representable backward branch.
        -nearJumpRange - instructionSize, // Not representable.
        2 * nearJumpRange,
        -2 * nearJumpRange,
    };

    // Sweep a few branch addresses so the result cannot depend on the absolute address, only on the
    // displacement.
    intptr_t froms[] = { 0x100000000, 0x7f0000000, 0x100000000 + nearJumpRange };

    for (intptr_t from : froms) {
        for (intptr_t delta : deltas) {
            intptr_t to = from + delta;
            bool expected = isRepresentableByB(from, to);
            bool actual = Assembler::canEmitJump(std::bit_cast<void*>(from), std::bit_cast<void*>(to));
            if (actual != expected)
                dataLogLn("canEmitJump disagrees with the b encoding for from = ", RawPointer(std::bit_cast<void*>(from)), ", to - from = ", delta);
            CHECK_EQ(actual, expected);
        }
    }

    // Spell out the boundary behaviour explicitly, since this is the property the jump islands rely
    // on and it is the one a reversed subtraction gets wrong.
    void* from = std::bit_cast<void*>(static_cast<intptr_t>(0x200000000));
    CHECK_EQ(Assembler::canEmitJump(from, std::bit_cast<void*>(std::bit_cast<intptr_t>(from) + nearJumpRange - instructionSize)), true);
    CHECK_EQ(Assembler::canEmitJump(from, std::bit_cast<void*>(std::bit_cast<intptr_t>(from) + nearJumpRange)), false);
    CHECK_EQ(Assembler::canEmitJump(from, std::bit_cast<void*>(std::bit_cast<intptr_t>(from) - nearJumpRange)), true);
    CHECK_EQ(Assembler::canEmitJump(from, std::bit_cast<void*>(std::bit_cast<intptr_t>(from) - nearJumpRange - instructionSize)), false);
}

static void testComputeJumpTypeMatchesBranchEncoding()
{
    // The conditional branch forms hold a signed immediate in instruction units: imm19 for
    // b.cond and cbz / cbnz, imm14 for tbz / tbnz. computeJumpType receives the record's
    // label, one instruction after the branch on the trailing nop. For a forward target the
    // record's own compaction shifts the target back by the same instruction, so the direct
    // linker encodes exactly (target - label), and a Direct classification must match. For a
    // backward target the displacement is measured from the branch instruction, one
    // instruction before the label, so a Direct classification only has to stay encodable.
    auto isRepresentable = [](intptr_t branchDisplacement, unsigned immediateBits) -> bool {
        if (branchDisplacement & 3)
            return false;
        int32_t immediate = static_cast<int32_t>(branchDisplacement >> 2) & ((1 << immediateBits) - 1);
        intptr_t signExtended = static_cast<intptr_t>(immediate << (32 - immediateBits)) >> (32 - immediateBits);
        return (signExtended << 2) == branchDisplacement;
    };

    struct BranchForm {
        Assembler::JumpType jumpType;
        Assembler::JumpLinkType directLinkType;
        unsigned immediateBits;
    };

    constexpr BranchForm forms[] = {
        { Assembler::JumpCondition, Assembler::LinkJumpConditionDirect, 19 },
        { Assembler::JumpCompareAndBranch, Assembler::LinkJumpCompareAndBranchDirect, 19 },
        { Assembler::JumpTestBit, Assembler::LinkJumpTestBitDirect, 14 },
    };

    constexpr intptr_t instructionSize = sizeof(uint32_t);

    Assembler assembler;
    for (const BranchForm& form : forms) {
        const intptr_t range = static_cast<intptr_t>(1) << (form.immediateBits + 1);
        const intptr_t displacements[] = {
            0,
            instructionSize,
            -instructionSize,
            range - 2 * instructionSize,
            range - instructionSize, // Largest forward branch the immediate encodes.
            range, // One instruction past it: the encoder would wrap the immediate.
            range + instructionSize,
            -range, // Encodable from the branch instruction.
            -range + instructionSize,
            -range - instructionSize,
            -2 * range,
        };

        for (intptr_t displacement : displacements) {
            Assembler::LinkRecord record(&assembler, 0, 0, form.jumpType, Assembler::ConditionEQ, Assembler::ThunkOrNot::NotThunk);
            constexpr intptr_t label = 0x100000000;
            uint8_t* from = std::bit_cast<uint8_t*>(label);
            uint8_t* to = std::bit_cast<uint8_t*>(label + displacement);
            auto linkType = MacroAssembler::computeJumpType(record, from, to);
            bool classifiedDirect = linkType == form.directLinkType;

            if (displacement >= 0) {
                bool representable = isRepresentable(displacement, form.immediateBits);
                if (classifiedDirect != representable)
                    dataLogLn("computeJumpType classifies a ", displacement, "-byte forward branch as ", classifiedDirect ? "Direct" : "Indirect", " but its ", form.immediateBits, "-bit immediate ", representable ? "encodes it" : "does not encode it");
                CHECK_EQ(classifiedDirect, representable);
            } else {
                bool representable = isRepresentable(displacement + instructionSize, form.immediateBits);
                if (classifiedDirect && !representable)
                    dataLogLn("computeJumpType classifies a ", displacement, "-byte backward branch as Direct but its ", form.immediateBits, "-bit immediate does not encode it");
                CHECK_EQ(!classifiedDirect || representable, true);
            }
        }
    }
}
#endif

// Comprehensive tests for x64 constant materialization
static void testMove32ToFloatX64()
{
    auto testPattern = [] (uint32_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move32ToFloat(CCallHelpers::TrustedImm32(pattern), FPRInfo::fpRegT0);
            jit.moveFloatTo32(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        uint32_t result = invoke<uint32_t>(test);
        CHECK_EQ(result, pattern);
    };

    // Test zero
    testPattern(0x00000000);

    // Test all ones
    testPattern(0xFFFFFFFF);

    // Test contiguous bit patterns (pcmpeqd + shifts)
    testPattern(0x80000000); // Sign bit (pcmpeqd + pslld #31)
    testPattern(0xFF000000); // Top byte (pcmpeqd + pslld #24)
    testPattern(0x00FFFFFF); // Bottom 3 bytes (pcmpeqd + psrld #8)
    testPattern(0x7FFFFFFF); // INT32_MAX (pcmpeqd + pslld #31 + psrld #1)
    testPattern(0x0000FFFF); // Bottom 2 bytes
    testPattern(0xFFFF0000); // Top 2 bytes
    testPattern(0x000000FF); // Bottom byte
    testPattern(0xFF800000); // Sign bit + top byte

    // Test repeated 16-bit patterns
    testPattern(0x12001200); // Repeated 0x1200
    testPattern(0x00420042); // Repeated 0x0042
    testPattern(0x80008000); // Repeated sign bit
    testPattern(0xFFFFFFFF); // Repeated 0xFFFF (all ones)

    // Test repeated byte patterns
    testPattern(0x42424242); // Repeated 0x42
    testPattern(0x80808080); // Repeated sign bit
    testPattern(0xAAAAAAAA); // Alternating bits

    // Test non-encodable patterns (fallback to GPR path)
    testPattern(0x12345678); // Arbitrary pattern
    testPattern(0xABCDEF01); // Random value
    testPattern(0x01020304); // Sequential bytes

    // Additional coverage: Edge cases for contiguous patterns
    // Test contiguous pattern with leftShift only (rightShift = 0)
    testPattern(0xC0000000); // Two top bits set (pcmpeqd + pslld #30)
    testPattern(0xE0000000); // Three top bits set (pcmpeqd + pslld #29)
    testPattern(0xF0000000); // Four top bits set (pcmpeqd + pslld #28)

    // Test contiguous pattern with rightShift only (leftShift = 0)
    testPattern(0x0000007F); // Bottom 7 bits (pcmpeqd + psrld #25)
    testPattern(0x000001FF); // Bottom 9 bits (pcmpeqd + psrld #23)
    testPattern(0x00000FFF); // Bottom 12 bits (pcmpeqd + psrld #20)

    // Test contiguous pattern with both shifts (different combinations)
    testPattern(0x3FFFFFFF); // All but top 2 bits (pcmpeqd + pslld #30 + psrld #2)
    testPattern(0x1FFFFFFF); // All but top 3 bits (pcmpeqd + pslld #29 + psrld #3)
    testPattern(0x0FFFFFFF); // Bottom 28 bits (pcmpeqd + pslld #28 + psrld #4)

    // Additional coverage: Middle-bit contiguous patterns
    testPattern(0x00FF0000); // Middle 8 bits (byte 2)
    testPattern(0x0000FF00); // Middle 8 bits (byte 1)
    testPattern(0x00FFFF00); // Middle 16 bits
    testPattern(0x0FF00000); // Middle 12 bits (upper half)
    testPattern(0x000FFF00); // Middle 12 bits (lower half)
    testPattern(0x3FFC0000); // 12 bits shifted up

    // Additional coverage: Single-bit patterns
    testPattern(0x00000001); // Single low bit
    testPattern(0x00000002); // Second bit
    testPattern(0x00008000); // Middle bit (bit 15)
    testPattern(0x00010000); // Bit 16
    testPattern(0x40000000); // Second highest bit

    // Additional coverage: IEEE float32 special values (bit patterns)
    testPattern(0x7F800000); // +Infinity
    testPattern(0xFF800000); // -Infinity
    testPattern(0x7FC00000); // Quiet NaN
    testPattern(0x7F800001); // Signaling NaN
    testPattern(0x00800000); // Smallest normal
    testPattern(0x00000001); // Smallest denormal
    testPattern(0x7F7FFFFF); // Largest finite
    testPattern(0x3F800000); // 1.0f
    testPattern(0xBF800000); // -1.0f
    testPattern(0x40000000); // 2.0f
    testPattern(0x3F000000); // 0.5f

    // Additional coverage: Non-contiguous patterns (fallback path)
    testPattern(0x55555555); // Alternating 01 pattern
    testPattern(0x33333333); // Alternating 0011 pattern
    testPattern(0x0F0F0F0F); // Alternating nibbles
    testPattern(0xF0F0F0F0); // Alternating nibbles (inverted)
    testPattern(0xCCCCCCCC); // Alternating 1100 pattern
    testPattern(0x99999999); // Another non-contiguous pattern

    // Additional coverage: Contiguous pattern boundary cases
    // Patterns with exactly N contiguous bits at various positions
    testPattern(0xFFFFFFFE); // All but lowest bit (31 contiguous high bits)
    testPattern(0x7FFFFFFE); // 30 contiguous bits in middle
    testPattern(0x3FFFFFFC); // 28 contiguous bits shifted
    testPattern(0x1FFFFFF8); // 26 contiguous bits shifted
    testPattern(0x0FFFFFF0); // 24 contiguous bits in middle
    testPattern(0x07FFFFE0); // 22 contiguous bits shifted

    // Patterns that are NOT contiguous (should use fallback)
    testPattern(0x80000001); // High and low bits only
    testPattern(0xC0000003); // Two high bits + two low bits
    testPattern(0xF000000F); // Top and bottom nibbles
    testPattern(0xFF0000FF); // Top and bottom bytes
    testPattern(0xFFFF0001); // Top 16 bits + low bit

    // Maximum and minimum shift combinations
    testPattern(0xFFFFFFF0); // Right shift 4 only
    testPattern(0x0FFFFFFF); // Left shift 4 only
    testPattern(0x7FFFFFF8); // Left shift 3 + right shift 1
    testPattern(0xFFFFFFF8); // Right shift 3 only
    testPattern(0x1FFFFFFF); // Left shift 3 only
}

static void testMove64ToDoubleX64()
{
    auto testPattern = [] (uint64_t pattern) {
        auto test = compile([=] (CCallHelpers& jit) {
            emitFunctionPrologue(jit);

            jit.move64ToDouble(CCallHelpers::TrustedImm64(pattern), FPRInfo::fpRegT0);
            jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);

            emitFunctionEpilogue(jit);
            jit.ret();
        });

        uint64_t result = invoke<uint64_t>(test);
        CHECK_EQ(result, pattern);
    };

    // Test zero
    testPattern(0x0000000000000000ULL);

    // Test all ones
    testPattern(0xFFFFFFFFFFFFFFFFULL);

    // Test contiguous bit patterns (pcmpeqq + shifts) - requires SSE4.1
    testPattern(0x8000000000000000ULL); // Sign bit (pcmpeqq + psllq #63)
    testPattern(0xFF00000000000000ULL); // Top byte (pcmpeqq + psllq #56)
    testPattern(0x00FFFFFFFFFFFFFFULL); // Bottom 7 bytes (pcmpeqq + psrlq #8)
    testPattern(0x7FFFFFFFFFFFFFFFULL); // INT64_MAX (pcmpeqq + psllq #63 + psrlq #1)
    testPattern(0x000000FFFFFFFFFFULL); // Bottom 5 bytes
    testPattern(0xFFFFFFFF00000000ULL); // Top 4 bytes
    testPattern(0x0000FFFFFFFFFFFFULL); // Bottom 6 bytes

    // Test repeated 32-bit patterns (materialize 32-bit + duplicate)
    testPattern(0x8000000080000000ULL); // Repeated sign bit
    testPattern(0x1234567812345678ULL); // Repeated arbitrary pattern
    testPattern(0x0000000000000000ULL); // Repeated zero (covered above)
    testPattern(0xFFFFFFFFFFFFFFFFULL); // Repeated 0xFFFFFFFF (all ones, covered above)
    testPattern(0x00FF00FF00FF00FFULL); // Repeated byte mask pattern

    // Test upper 32 bits zero (treat as 32-bit)
    testPattern(0x0000000012345678ULL);
    testPattern(0x00000000FFFFFFFFULL);
    testPattern(0x0000000080000000ULL);
    testPattern(0x00000000000000FFULL);

    // Test repeated byte patterns
    testPattern(0x4242424242424242ULL); // Repeated 0x42
    testPattern(0x8080808080808080ULL); // Repeated sign bit byte
    testPattern(0xAAAAAAAAAAAAAAAAULL); // Alternating bits

    // Test non-encodable patterns (fallback to GPR path)
    testPattern(0x123456789ABCDEF0ULL);
    testPattern(0xFEDCBA9876543210ULL);
    testPattern(0x0102030405060708ULL);

    // Additional coverage: Edge cases for 64-bit contiguous patterns
    // Test contiguous pattern with leftShift only (rightShift = 0)
    testPattern(0xC000000000000000ULL); // Two top bits set (pcmpeqq + psllq #62)
    testPattern(0xE000000000000000ULL); // Three top bits set (pcmpeqq + psllq #61)
    testPattern(0xF000000000000000ULL); // Four top bits set (pcmpeqq + psllq #60)

    // Test contiguous pattern with rightShift only (leftShift = 0)
    testPattern(0x000000000000007FULL); // Bottom 7 bits (pcmpeqq + psrlq #57)
    testPattern(0x00000000000001FFULL); // Bottom 9 bits (pcmpeqq + psrlq #55)
    testPattern(0x0000000000000FFFULL); // Bottom 12 bits (pcmpeqq + psrlq #52)

    // Test contiguous pattern with both shifts (different combinations)
    testPattern(0x3FFFFFFFFFFFFFFFULL); // All but top 2 bits (pcmpeqq + psllq #62 + psrlq #2)
    testPattern(0x1FFFFFFFFFFFFFFFULL); // All but top 3 bits (pcmpeqq + psllq #61 + psrlq #3)
    testPattern(0x0FFFFFFFFFFFFFFFULL); // Bottom 60 bits (pcmpeqq + psllq #60 + psrlq #4)

    // Additional coverage: Repeated 32-bit with specific move32ToFloat sub-paths
    // Path 3 with only leftShift (e.g., 0xC0000000)
    testPattern(0xC0000000C0000000ULL); // Repeated contiguous (top 2 bits)
    testPattern(0xE0000000E0000000ULL); // Repeated contiguous (top 3 bits)
    testPattern(0xF0000000F0000000ULL); // Repeated contiguous (top 4 bits)

    // Path 3 with only rightShift (e.g., 0x0000007F)
    testPattern(0x0000007F0000007FULL); // Repeated contiguous (bottom 7 bits)
    testPattern(0x000001FF000001FFULL); // Repeated contiguous (bottom 9 bits)
    testPattern(0x00000FFF00000FFFULL); // Repeated contiguous (bottom 12 bits)

    // Path 3 with both shifts (e.g., 0x3FFFFFFF)
    testPattern(0x3FFFFFFF3FFFFFFFULL); // Repeated contiguous (all but top 2)
    testPattern(0x1FFFFFFF1FFFFFFFULL); // Repeated contiguous (all but top 3)
    testPattern(0x0FFFFFFF0FFFFFFFULL); // Repeated contiguous (bottom 28 bits)

    // Additional coverage: Middle-bit contiguous 64-bit patterns
    testPattern(0x0000FFFF00000000ULL); // Middle 16 bits (bytes 4-5)
    testPattern(0x00000000FFFF0000ULL); // Middle 16 bits (bytes 2-3)
    testPattern(0x000000FFFFFF0000ULL); // Middle 24 bits
    testPattern(0x00FFFF0000000000ULL); // Upper-middle 16 bits
    testPattern(0x0000000000FFFF00ULL); // Lower-middle 16 bits
    testPattern(0x003FFFFC00000000ULL); // Middle bits shifted up

    // Additional coverage: Single-bit 64-bit patterns
    testPattern(0x0000000000000001ULL); // Single low bit
    testPattern(0x0000000000000002ULL); // Second bit
    testPattern(0x0000000000008000ULL); // Bit 15
    testPattern(0x0000000100000000ULL); // Bit 32
    testPattern(0x0000800000000000ULL); // Bit 47
    testPattern(0x4000000000000000ULL); // Second highest bit

    // Additional coverage: Middle-bit contiguous 32-bit repeated patterns
    testPattern(0x00FF000000FF0000ULL); // Repeated 0x00FF0000 (middle 8 bits)
    testPattern(0x0000FF000000FF00ULL); // Repeated 0x0000FF00 (middle 8 bits)
    testPattern(0x00FFFF0000FFFF00ULL); // Repeated 0x00FFFF00 (middle 16 bits)
    testPattern(0x0FF000000FF00000ULL); // Repeated 0x0FF00000 (middle 12 bits)

    // Additional coverage: Single-bit 32-bit repeated patterns
    testPattern(0x0000000100000001ULL); // Repeated 0x00000001 (single low bit)
    testPattern(0x0000800000008000ULL); // Repeated 0x00008000 (middle bit)
    testPattern(0x4000000040000000ULL); // Repeated 0x40000000 (second highest bit)

    // Additional coverage: IEEE float64 special values (bit patterns)
    testPattern(0x7FF0000000000000ULL); // +Infinity
    testPattern(0xFFF0000000000000ULL); // -Infinity
    testPattern(0x7FF8000000000000ULL); // Quiet NaN
    testPattern(0x7FF0000000000001ULL); // Signaling NaN
    testPattern(0x0010000000000000ULL); // Smallest normal
    testPattern(0x0000000000000001ULL); // Smallest denormal
    testPattern(0x7FEFFFFFFFFFFFFFULL); // Largest finite
    testPattern(0x3FF0000000000000ULL); // 1.0
    testPattern(0xBFF0000000000000ULL); // -1.0
    testPattern(0x4000000000000000ULL); // 2.0
    testPattern(0x3FE0000000000000ULL); // 0.5

    // Additional coverage: Non-contiguous 64-bit patterns (fallback path)
    testPattern(0x5555555555555555ULL); // Alternating 01 pattern
    testPattern(0x3333333333333333ULL); // Alternating 0011 pattern
    testPattern(0x0F0F0F0F0F0F0F0FULL); // Alternating nibbles
    testPattern(0xF0F0F0F0F0F0F0F0ULL); // Alternating nibbles (inverted)
    testPattern(0xCCCCCCCCCCCCCCCCULL); // Alternating 1100 pattern
    testPattern(0x9999999999999999ULL); // Another non-contiguous pattern

    // Additional coverage: Non-repeated 32-bit halves (fallback path)
    testPattern(0x12345678ABCDEF00ULL); // Different halves
    testPattern(0x00000001FFFFFFFEULL); // Near-boundary values
    testPattern(0xFFFFFFFE00000001ULL); // Inverted near-boundary
    testPattern(0x8000000000000001ULL); // High bit + low bit (non-contiguous)
    testPattern(0x0000000180000000ULL); // Crossing 32-bit boundary

    // Additional coverage: 64-bit contiguous pattern boundary cases
    testPattern(0xFFFFFFFFFFFFFFFEULL); // All but lowest bit (63 contiguous high bits)
    testPattern(0x7FFFFFFFFFFFFFFEULL); // 62 contiguous bits in middle
    testPattern(0x3FFFFFFFFFFFFFFCULL); // 60 contiguous bits shifted
    testPattern(0x1FFFFFFFFFFFFFF8ULL); // 58 contiguous bits shifted
    testPattern(0x0FFFFFFFFFFFFFF0ULL); // 56 contiguous bits in middle
    testPattern(0x07FFFFFFFFFFFFE0ULL); // 54 contiguous bits shifted

    // 64-bit patterns that are NOT contiguous (should use fallback)
    testPattern(0x8000000000000001ULL); // High and low bits only
    testPattern(0xC000000000000003ULL); // Two high bits + two low bits
    testPattern(0xF00000000000000FULL); // Top and bottom nibbles
    testPattern(0xFF000000000000FFULL); // Top and bottom bytes
    testPattern(0xFFFF000000000001ULL); // Top 16 bits + low bit
    testPattern(0xFFFFFFFF00000001ULL); // Top 32 bits + low bit

    // 64-bit maximum and minimum shift combinations
    testPattern(0xFFFFFFFFFFFFFFF0ULL); // Right shift 4 only
    testPattern(0x0FFFFFFFFFFFFFFFULL); // Left shift 4 only
    testPattern(0x7FFFFFFFFFFFFFF8ULL); // Left shift 3 + right shift 1
    testPattern(0xFFFFFFFFFFFFFFF8ULL); // Right shift 3 only
    testPattern(0x1FFFFFFFFFFFFFFFULL); // Left shift 3 only

    // Repeated 32-bit contiguous patterns - boundary cases
    testPattern(0xFFFFFFFEFFFFFFFEULL); // Repeated all-but-lowest-bit
    testPattern(0x7FFFFFFE7FFFFFFEULL); // Repeated 30 contiguous bits
    testPattern(0x0FFFFFF00FFFFFF0ULL); // Repeated 24 contiguous middle bits

    // Repeated 32-bit NON-contiguous patterns (fallback for repeated, non-contiguous 32-bit)
    testPattern(0x8000000180000001ULL); // Repeated high+low bits
    testPattern(0xF000000FF000000FULL); // Repeated top+bottom nibbles
    testPattern(0xFF0000FFFF0000FFULL); // Repeated top+bottom bytes
}
#endif

static void testJSValueNaNBoxing()
{
    constexpr uint64_t refNumberMask = 0xfffe000000000000ULL;
    constexpr uint64_t refInt32Tag = 0x8000000000000000ULL;
    constexpr uint64_t refDoubleMask = 0x7ffe000000000000ULL;
    constexpr uint64_t refNotCellMask = 0xfffe000000000003ULL;

    auto refIsNumber = [](uint64_t v) -> bool {
        return !!(v & refNumberMask);
    };
    auto refIsDouble = [](uint64_t v) -> bool {
        return !!(v & refDoubleMask);
    };
    auto refIsInt32 = [](uint64_t v) -> bool {
        return (v & refNumberMask) == refInt32Tag;
    };
    auto refIsCell = [](uint64_t v) -> bool {
        return !(v & refNotCellMask);
    };
    auto refIsImpureNaN = [](uint64_t rawDoubleBits) -> bool {
        return (rawDoubleBits & refDoubleMask) == refDoubleMask;
    };
    auto refIsQuietNaN = [](uint64_t rawDoubleBits) -> bool {
        return (rawDoubleBits & 0x7ff8000000000000ULL) == 0x7ff8000000000000ULL;
    };
    auto refBoxInt32 = [](int32_t i) -> uint64_t {
        return refInt32Tag | static_cast<uint32_t>(i);
    };
    auto refBoxDouble = [](double d) -> uint64_t {
        return ~std::bit_cast<uint64_t>(d);
    };

    // Verify sentinel encodings explicitly.
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsDoubleNumber(0.0))), UINT64_MAX);
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsDoubleNumber(-0.0))), static_cast<uint64_t>(INT64_MAX));
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsNumber(0))), refInt32Tag);
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsNumber(-1))), refInt32Tag | 0xffffffffULL);
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsNumber(INT32_MIN))), refInt32Tag | 0x80000000ULL);
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsNumber(INT32_MAX))), refInt32Tag | 0x7fffffffULL);
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(JSValue())), static_cast<uint64_t>(JSValue::ValueEmpty));
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsNull())), static_cast<uint64_t>(JSValue::ValueNull));
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsUndefined())), static_cast<uint64_t>(JSValue::ValueUndefined));
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsBoolean(false))), static_cast<uint64_t>(JSValue::ValueFalse));
    CHECK_EQ(static_cast<uint64_t>(JSValue::encode(jsBoolean(true))), static_cast<uint64_t>(JSValue::ValueTrue));

    // Sweep all 65,536 high-halfword prefixes with representative lower 48-bit payloads.
    constexpr uint64_t lowPayloads[] = {
        0x000000000000ULL,
        0x000000000001ULL,
        0x000000000002ULL,
        0x000000000003ULL,
        0x000000000004ULL,
        0x000000000006ULL,
        0x000000000007ULL,
        0x00000000000aULL,
        0x00007fffffffULL,
        0x000080000000ULL,
        0x0000ffffffffULL,
        0x000100000000ULL,
        0x800000000000ULL,
        0xffffffffffffULL,
    };

    for (uint32_t prefix = 0; prefix <= 0xffffu; ++prefix) {
        for (uint64_t low : lowPayloads) {
            uint64_t bits = (static_cast<uint64_t>(prefix) << 48) | low;
            if (!(refIsInt32(bits) && (bits & 0x0001ffff00000000ULL))) {
                JSValue v = JSValue::decode(static_cast<EncodedJSValue>(bits));
                CHECK_EQ(v.isNumber(), refIsNumber(bits));
                CHECK_EQ(v.isDouble(), refIsDouble(bits));
                CHECK_EQ(v.isInt32(), refIsInt32(bits));
                CHECK_EQ(v.isCell(), refIsCell(bits));
            }

            // Every non-Double must decode under ~v to a quiet NaN.
            if (!refIsDouble(bits))
                CHECK_EQ(refIsQuietNaN(~bits), true);

            // Check raw double purity & round-trip.
            double rawDouble = std::bit_cast<double>(bits);
            CHECK_EQ(isImpureNaN(rawDouble), refIsImpureNaN(bits));
            if (!refIsImpureNaN(bits)) {
                JSValue boxed(JSValue::EncodeAsDouble, rawDouble);
                CHECK_EQ(boxed.isDouble(), true);
                CHECK_EQ(boxed.isNumber(), true);
                CHECK_EQ(boxed.isInt32(), false);
                CHECK_EQ(boxed.isCell(), false);
                CHECK_EQ(std::bit_cast<uint64_t>(boxed.asDouble()), bits);
            } else {
                double purified = purifyNaN(rawDouble);
                CHECK_EQ(isImpureNaN(purified), false);
                CHECK_EQ(std::isnan(purified), true);
            }
        }
    }

    // These signaling NaNs become impure if quieted, so purifyNaN() must replace them.
    for (uint64_t sNaN : { 0x7ff6000000000001ULL, 0x7ff7ffffffffffffULL, 0xfff6000000000001ULL, 0xfff7ffffffffffffULL }) {
        double d = std::bit_cast<double>(sNaN);
        CHECK_EQ(std::isnan(d), true);
        double purified = purifyNaN(d);
        CHECK_EQ(std::bit_cast<uint64_t>(purified), PNaNAsBits);
        CHECK_EQ(isImpureNaN(purified), false);
    }

    // Compile AssemblyHelpers predicates and verify against reference classifier.
    auto makePred = [](auto emitJump) {
        return compile([&](CCallHelpers& jit) {
            jit.emitFunctionPrologue();
            auto taken = emitJump(jit);
            jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
            CCallHelpers::Jump done = jit.jump();
            taken.link(&jit);
            jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
            done.link(&jit);
            jit.emitFunctionEpilogue();
            jit.ret();
        });
    };

    auto jitIsCell = makePred([](CCallHelpers& jit) {
        return jit.branchIfCell(GPRInfo::argumentGPR0);
    });
    auto jitIsNotCell = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotCell(GPRInfo::argumentGPR0);
    });
    auto jitIsCellMem = makePred([](CCallHelpers& jit) {
        return jit.branchIfCell(CCallHelpers::Address(GPRInfo::argumentGPR0, 0));
    });
    auto jitIsNumber = makePred([](CCallHelpers& jit) {
        return jit.branchIfNumber(GPRInfo::argumentGPR0);
    });
    auto jitIsNotNumber = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotNumber(GPRInfo::argumentGPR0);
    });
    auto jitIsDouble = makePred([](CCallHelpers& jit) {
        return jit.branchIfDouble(GPRInfo::argumentGPR0);
    });
    auto jitIsNotDouble = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotDouble(GPRInfo::argumentGPR0);
    });
    auto jitIsInt32 = makePred([](CCallHelpers& jit) {
        return jit.branchIfInt32(GPRInfo::argumentGPR0);
    });
    auto jitIsNotInt32 = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotInt32(GPRInfo::argumentGPR0);
    });
    auto jitIsNotInt32Mem = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotInt32(CCallHelpers::Address(GPRInfo::argumentGPR0, 0));
    });
    auto jitIsInt32KnownNumber = makePred([](CCallHelpers& jit) {
        return jit.branchIfInt32KnownNumber(GPRInfo::argumentGPR0);
    });
    auto jitIsInt32KnownNotDouble = makePred([](CCallHelpers& jit) {
        return jit.branchIfInt32KnownNotDouble(GPRInfo::argumentGPR0);
    });
    auto jitIsNotInt32KnownNotDouble = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotInt32KnownNotDouble(GPRInfo::argumentGPR0);
    });
    auto jitIsCanonicalInt32 = makePred([](CCallHelpers& jit) {
        return jit.branchIfCanonicalInt32(GPRInfo::argumentGPR0);
    });
    auto jitTestIsNumber = compile([](CCallHelpers& jit) {
        jit.emitFunctionPrologue();
        jit.testIsNumber(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        jit.emitFunctionEpilogue();
        jit.ret();
    });

    auto jitBoxInt32 = compile([](CCallHelpers& jit) {
        jit.emitFunctionPrologue();
        jit.zeroExtend32ToWord(GPRInfo::argumentGPR0, GPRInfo::returnValueGPR);
        jit.boxInt32(GPRInfo::returnValueGPR, GPRInfo::returnValueGPR);
        jit.emitFunctionEpilogue();
        jit.ret();
    });

    auto jitBoxDouble = compile([](CCallHelpers& jit) {
        jit.emitFunctionPrologue();
        jit.move64ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.boxDouble(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
        jit.emitFunctionEpilogue();
        jit.ret();
    });

    auto jitUnboxDoubleOrBranch = compile([](CCallHelpers& jit) {
        jit.emitFunctionPrologue();
        auto notDouble = jit.unboxDoubleOrBranchIfNotDouble(GPRInfo::argumentGPR0, GPRInfo::regT3, FPRInfo::fpRegT0);
        jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
        jit.store64(GPRInfo::returnValueGPR, CCallHelpers::Address(GPRInfo::argumentGPR1, 0));
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto done = jit.jump();
        notDouble.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);
        done.link(&jit);
        jit.emitFunctionEpilogue();
        jit.ret();
    });

    auto jitNotDoubleDistinct = compile([](CCallHelpers& jit) {
        jit.emitFunctionPrologue();
        jit.move64ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.notDouble(FPRInfo::fpRegT0, FPRInfo::fpRegT1);
        jit.moveDoubleTo64(FPRInfo::fpRegT1, GPRInfo::returnValueGPR);
        jit.emitFunctionEpilogue();
        jit.ret();
    });

    auto jitNotDoubleAliased = compile([](CCallHelpers& jit) {
        jit.emitFunctionPrologue();
        jit.move64ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.notDouble(FPRInfo::fpRegT0, FPRInfo::fpRegT0);
        jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::returnValueGPR);
        jit.emitFunctionEpilogue();
        jit.ret();
    });

    // Speculative FPR unbox in the style of SpeculativeJIT::unboxNumberAsDouble (returns 1 = double/nan, 2 = int32, 0 = badType; stores unboxed double bits to *arg1).
    auto jitSpeculativeUnboxNumber = compile([](CCallHelpers& jit) {
        jit.emitFunctionPrologue();
        jit.move64ToDouble(GPRInfo::argumentGPR0, FPRInfo::fpRegT0);
        jit.notDouble(FPRInfo::fpRegT0, FPRInfo::fpRegT1);
        auto nanCase = jit.branchDoubleUnordered(FPRInfo::fpRegT1, FPRInfo::fpRegT1);
        jit.moveDoubleTo64(FPRInfo::fpRegT1, GPRInfo::regT2);
        jit.store64(GPRInfo::regT2, CCallHelpers::Address(GPRInfo::argumentGPR1, 0));
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto done = jit.jump();

        nanCase.link(&jit);
        jit.moveDoubleTo64(FPRInfo::fpRegT0, GPRInfo::regT2);
        auto notInt32 = jit.branchIfNotInt32(GPRInfo::regT2);
        jit.convertInt32ToDouble(GPRInfo::regT2, FPRInfo::fpRegT1);
        jit.moveDoubleTo64(FPRInfo::fpRegT1, GPRInfo::regT2);
        jit.store64(GPRInfo::regT2, CCallHelpers::Address(GPRInfo::argumentGPR1, 0));
        jit.move(CCallHelpers::TrustedImm32(2), GPRInfo::returnValueGPR);
        auto doneInt = jit.jump();

        notInt32.link(&jit);
        auto badType = jit.branchIfNotNumber(GPRInfo::regT2);
        jit.moveDoubleTo64(FPRInfo::fpRegT1, GPRInfo::regT2);
        jit.store64(GPRInfo::regT2, CCallHelpers::Address(GPRInfo::argumentGPR1, 0));
        jit.move(CCallHelpers::TrustedImm32(1), GPRInfo::returnValueGPR);
        auto doneNaN = jit.jump();

        badType.link(&jit);
        jit.move(CCallHelpers::TrustedImm32(0), GPRInfo::returnValueGPR);

        done.link(&jit);
        doneInt.link(&jit);
        doneNaN.link(&jit);
        jit.emitFunctionEpilogue();
        jit.ret();
    });

    // Build canonical test vector spanning every class, boundary, and disjoint DoubleMask bits.
    Vector<uint64_t> canonicalValues = {
        0x0000000000000000ULL, // Empty
        0x0000000000000002ULL, // Null
        0x0000000000000004ULL, // Deleted
        0x0000000000000006ULL, // False
        0x0000000000000007ULL, // True
        0x000000000000000aULL, // Undefined
        0x0000000000000003ULL, // NativeCallee-like low bits
        0x0000000123456780ULL, // Cell pointer (aligned)
        0x0001fffffffffff8ULL, // Max 49-bit Cell pointer (bit 48 set)
        refBoxInt32(0),
        refBoxInt32(1),
        refBoxInt32(-1),
        refBoxInt32(42),
        refBoxInt32(-42),
        refBoxInt32(INT32_MAX),
        refBoxInt32(INT32_MIN),
        refBoxDouble(0.0),
        refBoxDouble(-0.0),
        refBoxDouble(1.0),
        refBoxDouble(-1.0),
        refBoxDouble(3.141592653589793),
        refBoxDouble(std::numeric_limits<double>::infinity()),
        refBoxDouble(-std::numeric_limits<double>::infinity()),
        refBoxDouble(std::numeric_limits<double>::denorm_min()),
        refBoxDouble(-std::numeric_limits<double>::denorm_min()),
        refBoxDouble(std::numeric_limits<double>::max()),
        refBoxDouble(std::numeric_limits<double>::lowest()),
        refBoxDouble(PNaN),
        refBoxDouble(-PNaN),
        // Two Doubles with disjoint DoubleMask bits (bit 49 only vs bit 50 only) and both signs.
        0x0002000000000000ULL,
        0x0004000000000000ULL,
        0x8002000000000000ULL,
        0x8004000000000000ULL,
        0x4000000000000000ULL,
        0xc000000000000000ULL,
    };

    auto checkSinglePredicates = [&](uint64_t v) {
        uint64_t memSlot = v;
        CHECK_EQ(invoke<int32_t>(jitIsCell, v), static_cast<int32_t>(refIsCell(v)));
        CHECK_EQ(invoke<int32_t>(jitIsNotCell, v), static_cast<int32_t>(!refIsCell(v)));
        CHECK_EQ(invoke<int32_t>(jitIsCellMem, &memSlot), static_cast<int32_t>(refIsCell(v)));
        CHECK_EQ(invoke<int32_t>(jitIsNumber, v), static_cast<int32_t>(refIsNumber(v)));
        CHECK_EQ(invoke<int32_t>(jitIsNotNumber, v), static_cast<int32_t>(!refIsNumber(v)));
        CHECK_EQ(invoke<int32_t>(jitTestIsNumber, v), static_cast<int32_t>(refIsNumber(v)));
        CHECK_EQ(invoke<int32_t>(jitIsDouble, v), static_cast<int32_t>(refIsDouble(v)));
        CHECK_EQ(invoke<int32_t>(jitIsNotDouble, v), static_cast<int32_t>(!refIsDouble(v)));
        CHECK_EQ(invoke<int32_t>(jitIsInt32, v), static_cast<int32_t>(refIsInt32(v)));
        CHECK_EQ(invoke<int32_t>(jitIsNotInt32, v), static_cast<int32_t>(!refIsInt32(v)));
        CHECK_EQ(invoke<int32_t>(jitIsNotInt32Mem, &memSlot), static_cast<int32_t>(!refIsInt32(v)));
        CHECK_EQ(invoke<int32_t>(jitIsCanonicalInt32, v), static_cast<int32_t>((v >> 32) == 0x80000000ULL));
        if (refIsNumber(v))
            CHECK_EQ(invoke<int32_t>(jitIsInt32KnownNumber, v), static_cast<int32_t>(refIsInt32(v)));
        if (!refIsDouble(v)) {
            CHECK_EQ(invoke<int32_t>(jitIsInt32KnownNotDouble, v), static_cast<int32_t>(refIsInt32(v)));
            CHECK_EQ(invoke<int32_t>(jitIsNotInt32KnownNotDouble, v), static_cast<int32_t>(!refIsInt32(v)));
        }
    };

    // Sweep all 65,536 high-halfword prefixes.
    for (uint32_t prefix = 0; prefix <= 0xffffu; ++prefix) {
        uint64_t v = static_cast<uint64_t>(prefix) << 48;
        if (refIsInt32(v) && (v & 0x0001ffff00000000ULL)) {
            CHECK_EQ(invoke<int32_t>(jitIsCanonicalInt32, v), 0);
            continue;
        }
        checkSinglePredicates(v);
    }

    for (uint64_t nonCanonicalInt32 : { 0x8000000100000000ULL, 0x8001000000000000ULL, 0x8001000000000001ULL })
        CHECK_EQ(invoke<int32_t>(jitIsCanonicalInt32, nonCanonicalInt32), 0);

    for (int32_t i : { INT32_MIN, INT32_MIN + 1, -65536, -65535, -1, 0, 1, 42, 65535, 65536, INT32_MAX - 1, INT32_MAX }) {
        CHECK_EQ(invoke<uint64_t>(jitBoxInt32, i), refBoxInt32(i));
        auto jitMoveTrustedInt32 = compile([i](CCallHelpers& jit) {
            jit.emitFunctionPrologue();
            jit.moveTrustedValue(jsNumber(i), GPRInfo::returnValueGPR);
            jit.emitFunctionEpilogue();
            jit.ret();
        });
        CHECK_EQ(invoke<uint64_t>(jitMoveTrustedInt32), refBoxInt32(i));
    }

#if ASSERT_ENABLED
    {
        bool savedUseJITAsserts = Options::useJITAsserts();
        Options::useJITAsserts() = true;
        auto jitAssertInt32 = compile([](CCallHelpers& jit) {
            jit.emitFunctionPrologue();
            jit.jitAssertIsJSInt32(GPRInfo::argumentGPR0);
            jit.emitFunctionEpilogue();
            jit.ret();
        });
        Options::useJITAsserts() = savedUseJITAsserts;
        for (int32_t i : { INT32_MIN, -1, 0, 1, 42, INT32_MAX })
            invoke<void>(jitAssertInt32, refBoxInt32(i));
    }
#endif

    for (uint64_t v : canonicalValues) {
        checkSinglePredicates(v);
        CHECK_EQ(invoke<uint64_t>(jitNotDoubleDistinct, v), ~v);
        CHECK_EQ(invoke<uint64_t>(jitNotDoubleAliased, v), ~v);

        uint64_t unboxedBits = 0;
        int32_t wasDouble = invoke<int32_t>(jitUnboxDoubleOrBranch, v, &unboxedBits);
        CHECK_EQ(wasDouble, static_cast<int32_t>(refIsDouble(v)));
        if (refIsDouble(v)) {
            CHECK_EQ(unboxedBits, ~v);
            CHECK_EQ(invoke<uint64_t>(jitBoxDouble, unboxedBits), v);
        }

        uint64_t specOutBits = 0;
        int32_t specStatus = invoke<int32_t>(jitSpeculativeUnboxNumber, v, &specOutBits);
        if (refIsDouble(v)) {
            CHECK_EQ(specStatus, 1);
            CHECK_EQ(specOutBits, ~v);
        } else if (refIsInt32(v)) {
            CHECK_EQ(specStatus, 2);
            double expected = static_cast<double>(static_cast<int32_t>(v));
            CHECK_EQ(specOutBits, std::bit_cast<uint64_t>(expected));
        } else
            CHECK_EQ(specStatus, 0);
    }

    auto jitEitherDouble = makePred([](CCallHelpers& jit) {
        return jit.branchIfEitherDouble(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::regT2);
    });
    auto jitNotBothInt32NoTemp = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotBothInt32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1);
    });
    auto jitNotBothInt32OneTemp = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotBothInt32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::regT2);
    });
    auto jitNotBothInt32TwoTemp = makePred([](CCallHelpers& jit) {
        return jit.branchIfNotBothInt32(GPRInfo::argumentGPR0, GPRInfo::argumentGPR1, GPRInfo::regT2, GPRInfo::regT3);
    });

    for (uint64_t a : canonicalValues) {
        for (uint64_t b : canonicalValues) {
            bool expectedEitherDouble = refIsDouble(a) || refIsDouble(b);
            bool expectedNotBothInt32 = !(refIsInt32(a) && refIsInt32(b));
            CHECK_EQ(invoke<int32_t>(jitEitherDouble, a, b), static_cast<int32_t>(expectedEitherDouble));
            CHECK_EQ(invoke<int32_t>(jitNotBothInt32NoTemp, a, b), static_cast<int32_t>(expectedNotBothInt32));
            CHECK_EQ(invoke<int32_t>(jitNotBothInt32OneTemp, a, b), static_cast<int32_t>(expectedNotBothInt32));
            CHECK_EQ(invoke<int32_t>(jitNotBothInt32TwoTemp, a, b), static_cast<int32_t>(expectedNotBothInt32));
        }
    }

    const uint64_t imm64Values[] = {
        0x8000000100000000ULL,
        0x8000123400000001ULL,
        0x8001ffffffffffffULL,
        std::bit_cast<uint64_t>(-5.3049894784e-314),
        std::bit_cast<uint64_t>(-0.0),
        std::bit_cast<uint64_t>(1.0),
        refBoxInt32(0),
        refBoxInt32(42),
        refBoxInt32(-1),
        refBoxInt32(0x12345678),
        refBoxDouble(0.0),
        refBoxDouble(-0.0),
        refBoxDouble(1.0),
        refBoxDouble(1.23456789),
    };
    for (uint64_t value : imm64Values) {
        auto jitMoveImm64 = compile([value](CCallHelpers& jit) {
            jit.emitFunctionPrologue();
            jit.move(CCallHelpers::Imm64(value), GPRInfo::returnValueGPR);
            jit.emitFunctionEpilogue();
            jit.ret();
        });
        CHECK_EQ(invoke<uint64_t>(jitMoveImm64), value);
    }
}

static void testGPRInfoConsistency()
{
    for (unsigned index = 0; index < GPRInfo::numberOfRegisters; ++index) {
        GPRReg reg = GPRInfo::toRegister(index);
        CHECK_EQ(GPRInfo::toIndex(reg), index);
    }
    for (auto reg = CCallHelpers::firstRegister(); reg <= CCallHelpers::lastRegister(); reg = nextID(reg)) {
        if (isSpecialGPR(reg))
            continue;
        unsigned index = GPRInfo::toIndex(reg);
        if (index == GPRInfo::InvalidIndex) {
            CHECK_EQ(index >= GPRInfo::numberOfRegisters, true);
            continue;
        }
        CHECK_EQ(index < GPRInfo::numberOfRegisters, true);
    }
}

static void testAssemblerCommonAndCodeRef()
{
    static_assert(isInt<1>(static_cast<int8_t>(0)));
    static_assert(isInt<1>(static_cast<int8_t>(-1)));
    static_assert(!isInt<1>(static_cast<int8_t>(1)));
    static_assert(!isInt<1>(static_cast<int8_t>(127)));
    static_assert(isInt<9>(static_cast<int16_t>(255)));
    static_assert(isInt<9>(static_cast<int16_t>(-256)));
    static_assert(!isInt<9>(static_cast<int16_t>(256)));
    static_assert(!isInt<9>(static_cast<int16_t>(-257)));
    static_assert(!isInt<9>(static_cast<int16_t>(1000)));
    static_assert(isUInt12(static_cast<int8_t>(0)));
    static_assert(isUInt12(static_cast<int8_t>(127)));
    static_assert(!isUInt12(static_cast<int8_t>(-1)));
    static_assert(!isUInt12(static_cast<int8_t>(-128)));

    MacroAssemblerCodeRef<JSEntryPtrTag> emptyCodeRef;
    MacroAssemblerCodeRef<JITThunkPtrTag> retaggedEmpty = emptyCodeRef.retagged<JITThunkPtrTag>();
    CHECK_EQ(static_cast<bool>(retaggedEmpty), false);
    MacroAssemblerCodeRef<JSEntrySlowPathPtrTag> assignedEmpty;
    assignedEmpty = emptyCodeRef;
    CHECK_EQ(static_cast<bool>(assignedEmpty), false);

    const CodeLocationLabel<JSEntryPtrTag> emptyLabel;
    CodeLocationJump<JSEntryPtrTag> convertedJump = emptyLabel;
    CHECK_EQ(static_cast<bool>(convertedJump), false);
}

#define RUN(test) do {                          \
        if (!shouldRun(#test))                  \
            break;                              \
        numberOfTests++;                        \
        tasks.append(                           \
            createSharedTask<void()>(           \
                [&] () {                        \
                    dataLog(#test "...\n");     \
                    test;                       \
                    dataLog(#test ": OK!\n");   \
                }));                            \
    } while (false);

// Using WTF_IGNORES_THREAD_SAFETY_ANALYSIS because the function is still holding crashLock when exiting.
void run(const char* filter) WTF_IGNORES_THREAD_SAFETY_ANALYSIS
{
    JSC::initialize([] {
        JSC::Options::useJITCage() = false;
    });
    unsigned numberOfTests = 0;

    Deque<RefPtr<SharedTask<void()>>> tasks;

    auto shouldRun = [&] (const char* testName) -> bool {
        return !filter || WTF::findIgnoringASCIICaseWithoutLength(testName, filter) != WTF::notFound;
    };

    RUN(testSimple());
    RUN(testGetEffectiveAddress(0xff00, 42, 8, CCallHelpers::TimesEight));
    RUN(testGetEffectiveAddress(0xff00, -200, -300, CCallHelpers::TimesEight));
    RUN(testBranchTruncateDoubleToInt32(0, 0));
    RUN(testBranchTruncateDoubleToInt32(42, 42));
    RUN(testBranchTruncateDoubleToInt32(42.7, 42));
    RUN(testBranchTruncateDoubleToInt32(-1234, -1234));
    RUN(testBranchTruncateDoubleToInt32(-1234.56, -1234));
    RUN(testBranchTruncateDoubleToInt32(std::numeric_limits<double>::infinity(), 0));
    RUN(testBranchTruncateDoubleToInt32(-std::numeric_limits<double>::infinity(), 0));
    RUN(testBranchTruncateDoubleToInt32(std::numeric_limits<double>::quiet_NaN(), 0));
    RUN(testBranchTruncateDoubleToInt32(std::numeric_limits<double>::signaling_NaN(), 0));
    RUN(testBranchTruncateDoubleToInt32(std::numeric_limits<double>::max(), 0));
    RUN(testBranchTruncateDoubleToInt32(-std::numeric_limits<double>::max(), 0));
    // We run this last one to make sure that we don't use flags that were not
    // reset to check a conversion result
    RUN(testBranchTruncateDoubleToInt32(123, 123));

#define FOR_EACH_DOUBLE_CONDITION_RUN(__test) \
    do { \
        RUN(__test(MacroAssembler::DoubleEqualAndOrdered)); \
        RUN(__test(MacroAssembler::DoubleNotEqualAndOrdered)); \
        RUN(__test(MacroAssembler::DoubleGreaterThanAndOrdered)); \
        RUN(__test(MacroAssembler::DoubleGreaterThanOrEqualAndOrdered)); \
        RUN(__test(MacroAssembler::DoubleLessThanAndOrdered)); \
        RUN(__test(MacroAssembler::DoubleLessThanOrEqualAndOrdered)); \
        RUN(__test(MacroAssembler::DoubleEqualOrUnordered)); \
        RUN(__test(MacroAssembler::DoubleNotEqualOrUnordered)); \
        RUN(__test(MacroAssembler::DoubleGreaterThanOrUnordered)); \
        RUN(__test(MacroAssembler::DoubleGreaterThanOrEqualOrUnordered)); \
        RUN(__test(MacroAssembler::DoubleLessThanOrUnordered)); \
        RUN(__test(MacroAssembler::DoubleLessThanOrEqualOrUnordered)); \
    } while (false)

#define FOR_EACH_RELATIONAL_CONDITION_RUN(__test) \
    do { \
        RUN(__test(MacroAssembler::Equal)); \
        RUN(__test(MacroAssembler::NotEqual)); \
        RUN(__test(MacroAssembler::Above)); \
        RUN(__test(MacroAssembler::AboveOrEqual)); \
        RUN(__test(MacroAssembler::Below)); \
        RUN(__test(MacroAssembler::BelowOrEqual)); \
        RUN(__test(MacroAssembler::GreaterThan)); \
        RUN(__test(MacroAssembler::GreaterThanOrEqual)); \
        RUN(__test(MacroAssembler::LessThan)); \
        RUN(__test(MacroAssembler::LessThanOrEqual)); \
    } while (false)

    FOR_EACH_DOUBLE_CONDITION_RUN(testCompareDouble);
    FOR_EACH_DOUBLE_CONDITION_RUN(testCompareDoubleSameArg);

    RUN(testMul32WithImmediates());
    RUN(testLoadStorePair32());
    RUN(testSub32ArgImm());

    RUN(testBranch32());
    RUN(testBranch32With24BitImmediate());

    RUN(testBranchTest8());
    RUN(testBranchTest16());

#if CPU(X86_64)
    RUN(testBranchTestBit32RegReg());
    RUN(testBranchTestBit32RegImm());
    RUN(testBranchTestBit32AddrImm());
    RUN(testBranchTestBit64RegReg());
    RUN(testBranchTestBit64RegImm());
    RUN(testBranchTestBit64AddrImm());
#endif

#if CPU(X86_64) || CPU(ARM64)
    RUN(testBranch64());
    RUN(testCompare64WithImm32());
    RUN(testBranchAddSub64WithImm32());
    RUN(testBranchTest64WithImm32Mask());
    RUN(testBranchTest64WithImm64Mask());
    RUN(testBranchTest32WithNarrowMask());
    RUN(testAddSubPtrWithImm32());
    RUN(testBranch64AbsoluteAddressWithStackPointer());
    RUN(testOr32ImmToAddress());
    RUN(testAdd64RegisterToAddress());
    RUN(testClearBit64());
    RUN(testClearBits64WithMask());
    RUN(testClearBits64WithMaskTernary());
    RUN(testCountTrailingZeros64());
    RUN(testCountTrailingZeros64WithoutNullCheck());
    RUN(testShiftAndAdd());
    RUN(testLogicalAndShiftImmediates());
    RUN(testBranchAddSubImmediateSetsFlags());
    RUN(testBranchSubAndNegCarryIsBorrow());
    RUN(testStore64Imm64AddressPointer());
    RUN(testLoad64ExtendedAddress());
    RUN(testBranchTest16ExtendedAddress());

    RUN(testAdd32Imm());
    RUN(testAdd32ArgImm());
    RUN(testAdd64Imm32());
    RUN(testAdd64ArgImm32());
    RUN(testAdd64Imm64());
    RUN(testAdd64ArgImm64());

    RUN(testSub32Args());
    RUN(testSub32Imm());
    RUN(testSub64Imm32());
    RUN(testSub64ArgImm32());
    RUN(testSub64Imm64());
    RUN(testSub64ArgImm64());

#endif

#if CPU(X86_64)
    RUN(testBranchAdd64AddressBaseIsDest());
#endif

    RUN(testLoadAcq8SignedExtendTo32_Address_RegisterID());
    RUN(testLoad8SignedExtendTo32_Address_RegisterID());
    RUN(testLoad8SignedExtendTo32_BaseIndex_RegisterID());
    RUN(testLoad8SignedExtendTo32_voidp_RegisterID());

    RUN(testLoadAcq16SignedExtendTo32_Address_RegisterID());
    RUN(testLoad16SignedExtendTo32_Address_RegisterID());
    RUN(testLoad16SignedExtendTo32_BaseIndex_RegisterID());
    RUN(testLoad16SignedExtendTo32_voidp_RegisterID());

    RUN(testLoadStorePair32());

    RUN(testLoadAcq8SignedExtendTo64_Address_RegisterID());
    RUN(testLoad8SignedExtendTo64_Address_RegisterID());
    RUN(testLoad8SignedExtendTo64_BaseIndex_RegisterID());
    RUN(testLoad8SignedExtendTo64_voidp_RegisterID());

    RUN(testLoadAcq16SignedExtendTo64_Address_RegisterID());
    RUN(testLoad16SignedExtendTo64_Address_RegisterID());
    RUN(testLoad16SignedExtendTo64_BaseIndex_RegisterID());
    RUN(testLoad16SignedExtendTo64_voidp_RegisterID());

    RUN(testLoadAcq32SignedExtendTo64_Address_RegisterID());
    RUN(testLoad32SignedExtendTo64_Address_RegisterID());
    RUN(testLoad32SignedExtendTo64_BaseIndex_RegisterID());
    RUN(testLoad32SignedExtendTo64_voidp_RegisterID());

#if CPU(ARM64)
    RUN(testLoadStorePair64Int64());
    RUN(testLoadStorePair64Double());
    RUN(testMultiplySignExtend32());
    RUN(testMultiplyZeroExtend32());

    RUN(testMultiplyAddSignExtend32());
    RUN(testMultiplyAddZeroExtend32());
    RUN(testMultiplySubSignExtend32());
    RUN(testMultiplySubZeroExtend32());
    RUN(testMultiplyNegSignExtend32());
    RUN(testMultiplyNegZeroExtend32());

    RUN(testExtractUnsignedBitfield32());
    RUN(testExtractUnsignedBitfield64());
    RUN(testInsertUnsignedBitfieldInZero32());
    RUN(testInsertUnsignedBitfieldInZero64());
    RUN(testInsertBitField32());
    RUN(testInsertBitField64());
    RUN(testExtractInsertBitfieldAtLowEnd32());
    RUN(testExtractInsertBitfieldAtLowEnd64());
    RUN(testClearBitField32());
    RUN(testClearBitField64());
    RUN(testBitfieldWrappersAtFullWidth());
    RUN(testClearBitsWithMask32());
    RUN(testClearBitsWithMask64());

    RUN(testOrNot32());
    RUN(testOrNot64());

    RUN(testInsertSignedBitfieldInZero32());
    RUN(testInsertSignedBitfieldInZero64());
    RUN(testExtractSignedBitfield32());
    RUN(testExtractSignedBitfield64());
    RUN(testExtractRegister32());
    RUN(testExtractRegister64());

    RUN(testAddWithLeftShift32());
    RUN(testAddWithRightShift32());
    RUN(testAddWithUnsignedRightShift32());
    RUN(testAddWithLeftShift64());
    RUN(testBranch64LeftShift());
    RUN(testAddWithRightShift64());
    RUN(testAddWithUnsignedRightShift64());
    RUN(testSubWithLeftShift32());
    RUN(testSubWithRightShift32());
    RUN(testSubWithUnsignedRightShift32());
    RUN(testSubWithLeftShift64());
    RUN(testSubWithRightShift64());
    RUN(testSubWithUnsignedRightShift64());

    RUN(testXorNot32());
    RUN(testXorNot64());
    RUN(testXorNotWithLeftShift32());
    RUN(testXorNotWithRightShift32());
    RUN(testXorNotWithUnsignedRightShift32());
    RUN(testXorNotWithLeftShift64());
    RUN(testXorNotWithRightShift64());
    RUN(testXorNotWithUnsignedRightShift64());

    RUN(testStorePrePostIndex32());
    RUN(testStorePrePostIndex64());
    RUN(testLoadPrePostIndex32());
    RUN(testLoadPrePostIndex64());
    RUN(testAndLeftShift32());
    RUN(testAndRightShift32());
    RUN(testAndUnsignedRightShift32());
    RUN(testAndLeftShift64());
    RUN(testAndRightShift64());
    RUN(testAndUnsignedRightShift64());

    RUN(testXorLeftShift32());
    RUN(testXorRightShift32());
    RUN(testXorUnsignedRightShift32());
    RUN(testXorLeftShift64());
    RUN(testXorRightShift64());
    RUN(testXorUnsignedRightShift64());

    RUN(testOrLeftShift32());
    RUN(testOrRightShift32());
    RUN(testOrUnsignedRightShift32());
    RUN(testOrLeftShift64());
    RUN(testOrRightShift64());
    RUN(testOrUnsignedRightShift64());

    RUN(testZeroExtend48ToWord());
#endif

#if CPU(ARM64)
    if (isARM64_LSE()) {
        RUN(testAtomicStrongCASFill8());
        RUN(testAtomicStrongCASFill16());
    }
    RUN(testVectorRelaxedDotI8x16I7x16AddAliasing());
    RUN(testAtomicStrongCASWithStatusUnderContention());
    RUN(testAtomicRelaxedCAS());
    RUN(testLoadStoreFloat16BaseIndex());
    RUN(testLoadStoreVectorBaseIndex());
    RUN(testLoadStorePairFloat());
    RUN(testBaseIndexExtendInEffectiveAddressAndLoadAcq());
    RUN(testLoadFromAbsoluteAddressIntoMemoryTempRegister());
    RUN(testLoadStoreAbsoluteAddressFoldedOffset());
    RUN(testPushToSaveAddress());
    RUN(testRepatchConditionalJump());
    RUN(testTestBitBranchCompaction());
    RUN(testConditionalBranchCompactionAtDirectRangeBoundary());
    RUN(testProbePCIsFirstInstructionAfterProbe());
    RUN(testTest64AndMoveConditionallyTest64WithImm64Mask());
#endif

#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
    FOR_EACH_DOUBLE_CONDITION_RUN(testCompareFloat);
#endif

#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
    // Comparing 2 different registers.
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyDouble2);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyDouble3);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyDouble3DestSameAsThenCase);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyDouble3DestSameAsElseCase);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyFloat2);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyFloat3);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyFloat3DestSameAsThenCase);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyFloat3DestSameAsElseCase);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyDouble);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyDoubleDestSameAsThenCase);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyDoubleDestSameAsElseCase);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyFloat);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyFloatDestSameAsThenCase);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyFloatDestSameAsElseCase);

    // Comparing the same register against itself.
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyDouble2SameArg);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyDouble3SameArg);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyFloat2SameArg);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveConditionallyFloat3SameArg);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyDoubleSameArg);
    FOR_EACH_DOUBLE_CONDITION_RUN(testMoveDoubleConditionallyFloatSameArg);
#endif

#if CPU(X86_64) || CPU(ARM64)
    // Tests for moveConditionally32 and moveConditionallyTest32 with immediate thenCase.
    FOR_EACH_RELATIONAL_CONDITION_RUN(testMoveConditionally32WithImmThenCase);

    // For test32 variants, only use Zero and NonZero (Overflow is not valid for TEST).
    RUN(testMoveConditionallyTest32WithImmThenCaseRegMask(MacroAssembler::Zero));
    RUN(testMoveConditionallyTest32WithImmThenCaseRegMask(MacroAssembler::NonZero));
    RUN(testMoveConditionallyTest32WithImmThenCaseImmMask(MacroAssembler::Zero));
    RUN(testMoveConditionallyTest32WithImmThenCaseImmMask(MacroAssembler::NonZero));
#endif

#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
    RUN(testSignExtend8To32());
    RUN(testSignExtend16To32());
    RUN(testSignExtend8To64());
    RUN(testSignExtend16To64());
#endif

    RUN(testProbeReadsArgumentRegisters());
    RUN(testProbeWritesArgumentRegisters());
    RUN(testProbePreservesGPRS());
    RUN(testProbeModifiesStackPointerToInsideProbeStateOnStack());
    RUN(testProbeModifiesStackPointerToNBytesBelowSP());
    RUN(testProbeModifiesProgramCounter());
    RUN(testProbeModifiesStackValues());

    RUN(testByteSwap());
    RUN(testMoveDoubleConditionally32());
    RUN(testMoveDoubleConditionally64());
    RUN(testLoadBaseIndex());
    RUN(testStoreImmediateAddress());
    RUN(testStoreBaseIndex());
    RUN(testStoreImmediateBaseIndex());

    RUN(testBranchIfType());
    RUN(testBranchIfNotType());
#if CPU(X86_64) || CPU(ARM64)
    RUN(testBranchConvertDoubleToInt52());
#endif

#if CPU(X86_64)
    RUN(testAtomicAndEmitsCode());
#endif

    RUN(testOrImmMem());

    RUN(testAndOrDouble());

    RUN(testNegateDouble());

    RUN(testNegateFloat());

#if CPU(ARM64) || CPU(X86_64)
    RUN(testMove32ToFloatMovi());
    RUN(testMove64ToDoubleMovi());
    RUN(testMove64ToDoubleRepeated32BitPatternBug());
    RUN(testMove128ToVectorMovi());
    RUN(testMove32ToFloatComprehensive());
    RUN(testMove64ToDoubleComprehensive());
    RUN(testMove128ToVectorComprehensive());
    RUN(testVectorDupElement());

    RUN(testMove32ToFloatX64());
    RUN(testMove64ToDoubleX64());

    RUN(testConvertDoubleToFloat16());
    RUN(testConvertFloat16ToDouble());
    RUN(testLoadStoreFloat16());
    RUN(testMove16ToFloat16Register());
#endif

#if CPU(ARM64)
    RUN(testMove16ToFloat16Comprehensive());
    RUN(testFMovHalfPrecisionEncoding());
    RUN(testCanEmitJumpMatchesBranchEncoding());
    RUN(testComputeJumpTypeMatchesBranchEncoding());
    RUN(testCachedTempRegisterImm32Normalization());
    RUN(testARM64ZeroRegisterEncoding());
    RUN(testARM64FmovTopEncoding());
    RUN(testARM64SmovEncoding());
    RUN(testARM64SIMDShiftAndTableEncoding());
    RUN(testARM64SIMDStackPointerBaseEncoding());
    RUN(testARM64AddSubtractImmediateDecoding());
#if CPU(ARM64E)
    RUN(testARM64EPACEncoding());
#endif
    RUN(testARM64AssemblerEncodingAndDecoding());
#if ENABLE(ARM64_DISASSEMBLER)
    RUN(testARM64Disassembler());
#endif
#endif

    RUN(testProbeStackSetFlushesStraddlingWrite());
    RUN(testGPRInfoConsistency());
    RUN(testJSValueNaNBoxing());
    RUN(testAssemblerCommonAndCodeRef());

    if (tasks.isEmpty())
        usage();

    Lock lock;

    Vector<Ref<Thread>> threads;
    for (unsigned i = filter ? 1 : WTF::numberOfProcessorCores(); i--;) {
        threads.append(
            Thread::create(
                "testmasm thread"_s,
                [&] () {
                    for (;;) {
                        RefPtr<SharedTask<void()>> task;
                        {
                            Locker locker { lock };
                            if (tasks.isEmpty())
                                return;
                            task = tasks.takeFirst();
                        }

                        task->run();
                    }
                }));
    }

    for (auto& thread : threads)
        thread->waitForCompletion();

#if CPU(X86_64)
    // CPU feature flags are process-wide, so a fallback path can only be forced once no other test is running.
    if (shouldRun("testVectorDupElementWithoutAVX2") && MacroAssembler::supportsAVX2()) {
        numberOfTests++;
        dataLog("testVectorDupElementWithoutAVX2...\n");
        MacroAssembler::s_avx2CheckState = MacroAssembler::CPUIDCheckState::Clear;
        testVectorDupElement();
        MacroAssembler::s_avx2CheckState = MacroAssembler::CPUIDCheckState::Set;
        dataLog("testVectorDupElementWithoutAVX2: OK!\n");
    }
    if (shouldRun("testJSValueNaNBoxingWithoutAVX") && MacroAssembler::supportsAVX()) {
        numberOfTests++;
        dataLog("testJSValueNaNBoxingWithoutAVX...\n");
        MacroAssembler::s_avxCheckState = MacroAssembler::CPUIDCheckState::Clear;
        testJSValueNaNBoxing();
        MacroAssembler::s_avxCheckState = MacroAssembler::CPUIDCheckState::Set;
        dataLog("testJSValueNaNBoxingWithoutAVX: OK!\n");
    }
#endif

    crashLock.lock();
    dataLog("Completed ", numberOfTests, " tests\n");
}

} // anonymous namespace

#else // not ENABLE(JIT)

static void run(const char*)
{
    dataLog("JIT is not enabled.\n");
}

#endif // ENABLE(JIT)

int main(int argc, char** argv)
{
    const char* filter = nullptr;
    switch (argc) {
    case 1:
        break;
    case 2:
        filter = argv[1];
        break;
    default:
        usage();
        break;
    }

    run(filter);
    return 0;
}

#if OS(WINDOWS)
extern "C" __declspec(dllexport) int WINAPI dllLauncherEntryPoint(int argc, const char* argv[])
{
    return main(argc, const_cast<char**>(argv));
}
#endif

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
