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

#if ENABLE(WEBASSEMBLY)

#include "Options.h"
#include "WasmOps.h"
#include "WasmParser.h"
#include <wtf/MathExtras.h>
#include <wtf/Variant.h>

namespace JSC::Wasm {

// Matches raw bytecode at loop entry (including inlined callees) so OMG can replace simple copy,
// fill, compare and shift-until-bit loops before emitting the loop body. Only memory 0 at offset 0
// matches, never a multi-memory access.
class ByteLoopIdiom {
public:
    struct CopyOrFill {
        enum class Kind : uint8_t {
            // for (; n; --n) mem[d++] = mem[s++];
            CopyForward,
            // for (; n; --n) mem[--d] = mem[--s];
            CopyBackward,
            // for (; n; --n) mem[d++] = v;
            Fill,
        };

        Kind kind;
        uint32_t destinationLocal { 0 };
        uint32_t operandLocal { 0 };
        uint32_t countLocal { 0 };

        bool isFill() const { return kind == Kind::Fill; }
        bool isBackward() const { return kind == Kind::CopyBackward; }
    };

    // do { mem[d] = mem[s]; s += w; d += w; } while (d <u e); (w in { 1, 2, 4, 8 }, either pointer compared with e)
    struct CopyToEnd {
        uint32_t destinationLocal { 0 };
        uint32_t sourceLocal { 0 };
        uint32_t endLocal { 0 };
        uint8_t elementSize { 1 };
        bool comparesSource { false };
    };

    // do { --e; c = x <u K; x = t = x << 1; } while (c); (K = 2^k, 1 <= k <= 30)
    struct ShiftUntilBit {
        uint32_t valueLocal { 0 };
        uint32_t conditionLocal { 0 };
        uint32_t counterLocal { 0 };
        uint32_t tempLocal { 0 };
        uint32_t bound { 0 };
    };

    // do { ca = mem[a]; cb = mem[b]; if (ca == cb) { ++a; ++b; } } while (ca == cb && --n);
    // Branches past the enclosing block when all n bytes match.
    struct Compare {
        uint32_t firstLocal { 0 };
        uint32_t secondLocal { 0 };
        uint32_t countLocal { 0 };
        uint32_t firstByteLocal { 0 };
        uint32_t secondByteLocal { 0 };
    };

    Variant<CopyOrFill, CopyToEnd, ShiftUntilBit, Compare> payload;

    bool usesMemory() const
    {
        return WTF::switchOn(payload,
            [](const CopyOrFill&) { return true; },
            [](const CopyToEnd&) { return true; },
            [](const ShiftUntilBit&) { return false; },
            [](const Compare&) { return true; });
    }
    bool isCompare() const { return std::holds_alternative<Compare>(payload); }

    template<typename Functor>
    bool allLocals(const Functor& predicate) const
    {
        return WTF::switchOn(payload,
            [&](const CopyOrFill& idiom) {
                return predicate(idiom.destinationLocal)
                    && predicate(idiom.operandLocal)
                    && predicate(idiom.countLocal);
            },
            [&](const CopyToEnd& idiom) {
                return predicate(idiom.destinationLocal)
                    && predicate(idiom.sourceLocal)
                    && predicate(idiom.endLocal);
            },
            [&](const ShiftUntilBit& idiom) {
                return predicate(idiom.valueLocal)
                    && predicate(idiom.conditionLocal)
                    && predicate(idiom.counterLocal)
                    && predicate(idiom.tempLocal);
            },
            [&](const Compare& idiom) {
                return predicate(idiom.firstLocal)
                    && predicate(idiom.secondLocal)
                    && predicate(idiom.countLocal)
                    && predicate(idiom.firstByteLocal)
                    && predicate(idiom.secondByteLocal);
            });
    }

    static std::optional<ByteLoopIdiom> match(std::span<const uint8_t> source, size_t bodyOffset)
    {
        if (!Options::useWasmByteLoopReplacement()) [[unlikely]]
            return std::nullopt;
        if (bodyOffset >= source.size() || source[bodyOffset] != OpType::GetLocal)
            return std::nullopt;

        Cursor cursor(source, bodyOffset);
        uint32_t firstLocal;
        uint8_t secondOpcode;
        if (!cursor.opcodeWithImmediate(OpType::GetLocal, firstLocal) || !cursor.peekOpcode(secondOpcode))
            return std::nullopt;

        switch (secondOpcode) {
        case OpType::GetLocal: {
            uint32_t secondLocal;
            uint8_t thirdOpcode;
            if (!cursor.opcodeWithImmediate(OpType::GetLocal, secondLocal) || !cursor.peekOpcode(thirdOpcode))
                return std::nullopt;
            if (thirdOpcode == OpType::I32Store8)
                return matchFill(cursor, firstLocal, secondLocal);
            return matchCopyForwardOrToEnd(cursor, firstLocal, secondLocal);
        }
        case OpType::I32Const: {
            uint8_t writeOpcode;
            if (!cursor.constantOne() || !cursor.opcode(OpType::I32Sub) || !cursor.writeSameLocal(firstLocal, writeOpcode))
                return std::nullopt;
            if (writeOpcode == OpType::TeeLocal)
                return matchCopyBackward(cursor, firstLocal);
            return matchShiftUntilBit(cursor, firstLocal);
        }
        case OpType::I32Load8U:
            return matchCompare(cursor, firstLocal);
        default:
            return std::nullopt;
        }
    }

private:
    class Cursor final : public Parser<void> {
    public:
        Cursor(std::span<const uint8_t> source, size_t offset)
            : Parser<void>(source)
        {
            m_offset = offset;
        }

        bool peekOpcode(uint8_t& byte) const
        {
            return peekUInt8(byte);
        }

        bool opcode(OpType expected)
        {
            uint8_t byte;
            return parseUInt8(byte) && byte == expected;
        }

        bool opcodeWithImmediate(OpType expected, uint32_t& result)
        {
            return opcode(expected) && parseVarUInt32(result);
        }

        bool constantOne()
        {
            int32_t value;
            return constant(value) && value == 1;
        }

        bool constant(int32_t& value)
        {
            return opcode(OpType::I32Const) && parseVarInt32(value);
        }

        bool memoryAccess(OpType expected)
        {
            return opcode(expected) && accessImmediates();
        }

        // Only memory 0 at offset 0 matches; a memory index follows the alignment when bit 6 is set.
        bool accessImmediates()
        {
            uint32_t alignment;
            uint64_t offset;
            return parseVarUInt32(alignment)
                && !(alignment & (1 << 6))
                && parseVarUInt64(offset)
                && !offset;
        }

        bool updateLocalByOne(OpType arithmetic, OpType write, uint32_t& local)
        {
            return updateLocalBy(1, arithmetic, write, local);
        }

        bool writeSameLocal(uint32_t expected, uint8_t& writeOpcode)
        {
            uint32_t written;
            if (!peekOpcode(writeOpcode) || (writeOpcode != OpType::SetLocal && writeOpcode != OpType::TeeLocal))
                return false;
            return opcodeWithImmediate(static_cast<OpType>(writeOpcode), written) && written == expected;
        }

        bool updateLocalBy(int32_t step, OpType arithmetic, uint8_t& writeOpcode, uint32_t& local)
        {
            uint32_t read;
            int32_t value;
            if (!opcodeWithImmediate(OpType::GetLocal, read)
                || !constant(value)
                || value != step
                || !opcode(arithmetic)
                || !writeSameLocal(read, writeOpcode))
                return false;
            local = read;
            return true;
        }

        bool updateLocalBy(int32_t step, OpType arithmetic, OpType write, uint32_t& local)
        {
            uint8_t writeOpcode;
            return updateLocalBy(step, arithmetic, writeOpcode, local) && writeOpcode == write;
        }

        bool voidIf()
        {
            int8_t blockType;
            return opcode(OpType::If) && parseInt7(blockType) && static_cast<TypeKind>(blockType) == TypeKind::Void;
        }

        bool branchTo(OpType expected, uint32_t expectedTarget)
        {
            uint32_t target;
            return opcodeWithImmediate(expected, target) && target == expectedTarget;
        }

        bool continueThenEndOfBody()
        {
            return branchTo(OpType::BrIf, 0) && opcode(OpType::End);
        }

        bool loadThenStore(uint8_t& elementSize)
        {
            uint8_t byte;
            if (!parseUInt8(byte))
                return false;
            OpType store;
            switch (byte) {
            case OpType::I32Load8U:
                elementSize = 1;
                store = OpType::I32Store8;
                break;
            case OpType::I32Load16U:
                elementSize = 2;
                store = OpType::I32Store16;
                break;
            case OpType::I32Load:
                elementSize = 4;
                store = OpType::I32Store;
                break;
            case OpType::I64Load:
                elementSize = 8;
                store = OpType::I64Store;
                break;
            default:
                return false;
            }
            return accessImmediates() && memoryAccess(store);
        }
    };

    static bool areDistinct(std::initializer_list<uint32_t> list)
    {
        auto locals = std::span(list);
        for (size_t i = 0; i < locals.size(); ++i) {
            for (size_t j = i + 1; j < locals.size(); ++j) {
                if (locals[i] == locals[j])
                    return false;
            }
        }
        return true;
    }

    static std::optional<ByteLoopIdiom> matchCopyForwardOrToEnd(Cursor& cursor, uint32_t destinationLocal, uint32_t sourceLocal)
    {
        uint8_t elementSize;
        uint32_t firstAdvanced;
        uint32_t secondAdvanced;
        uint8_t writeOpcode;
        if (!cursor.loadThenStore(elementSize)
            || !cursor.updateLocalBy(elementSize, OpType::I32Add, OpType::SetLocal, firstAdvanced)
            || !cursor.updateLocalBy(elementSize, OpType::I32Add, writeOpcode, secondAdvanced)
            || std::minmax(firstAdvanced, secondAdvanced) != std::minmax(destinationLocal, sourceLocal))
            return std::nullopt;

        if (writeOpcode == OpType::SetLocal) {
            uint32_t countLocal;
            if (elementSize != 1
                || !cursor.updateLocalByOne(OpType::I32Sub, OpType::TeeLocal, countLocal)
                || !cursor.continueThenEndOfBody()
                || !areDistinct({ destinationLocal, sourceLocal, countLocal }))
                return std::nullopt;
            return ByteLoopIdiom { CopyOrFill { CopyOrFill::Kind::CopyForward, destinationLocal, sourceLocal, countLocal } };
        }

        uint32_t endLocal;
        if (!cursor.opcodeWithImmediate(OpType::GetLocal, endLocal)
            || !cursor.opcode(OpType::I32LtU)
            || !cursor.continueThenEndOfBody()
            || !areDistinct({ destinationLocal, sourceLocal, endLocal }))
            return std::nullopt;
        return ByteLoopIdiom { CopyToEnd { destinationLocal, sourceLocal, endLocal, elementSize, secondAdvanced == sourceLocal } };
    }

    static std::optional<ByteLoopIdiom> matchCopyBackward(Cursor& cursor, uint32_t destinationLocal)
    {
        uint32_t sourceLocal;
        uint32_t countLocal;
        if (!cursor.updateLocalByOne(OpType::I32Sub, OpType::TeeLocal, sourceLocal)
            || !cursor.memoryAccess(OpType::I32Load8U)
            || !cursor.memoryAccess(OpType::I32Store8)
            || !cursor.updateLocalByOne(OpType::I32Sub, OpType::TeeLocal, countLocal)
            || !cursor.continueThenEndOfBody()
            || !areDistinct({ destinationLocal, sourceLocal, countLocal }))
            return std::nullopt;
        return ByteLoopIdiom { CopyOrFill { CopyOrFill::Kind::CopyBackward, destinationLocal, sourceLocal, countLocal } };
    }

    static std::optional<ByteLoopIdiom> matchShiftUntilBit(Cursor& cursor, uint32_t counterLocal)
    {
        uint32_t compared;
        uint32_t conditionLocal;
        uint32_t shifted;
        uint32_t tempLocal;
        uint32_t written;
        uint32_t tested;
        int32_t bound;
        if (!cursor.opcodeWithImmediate(OpType::GetLocal, compared)
            || !cursor.constant(bound)
            || !cursor.opcode(OpType::I32LtU)
            || !cursor.opcodeWithImmediate(OpType::SetLocal, conditionLocal)
            || !cursor.opcodeWithImmediate(OpType::GetLocal, shifted)
            || !cursor.constantOne()
            || !cursor.opcode(OpType::I32Shl)
            || !cursor.opcodeWithImmediate(OpType::TeeLocal, tempLocal)
            || !cursor.opcodeWithImmediate(OpType::SetLocal, written)
            || !cursor.opcodeWithImmediate(OpType::GetLocal, tested)
            || !cursor.continueThenEndOfBody())
            return std::nullopt;
        if (compared != shifted || shifted != written || tested != conditionLocal)
            return std::nullopt;
        // Keeping bound <= 2^30 ensures the total shift count stays below 32 so i32.shl cannot wrap.
        if (bound < 2 || bound > (1 << 30) || !hasOneBitSet(static_cast<uint32_t>(bound)))
            return std::nullopt;
        if (!areDistinct({ shifted, conditionLocal, counterLocal, tempLocal }))
            return std::nullopt;
        return ByteLoopIdiom { ShiftUntilBit { shifted, conditionLocal, counterLocal, tempLocal, static_cast<uint32_t>(bound) } };
    }

    static std::optional<ByteLoopIdiom> matchCompare(Cursor& cursor, uint32_t firstLocal)
    {
        uint32_t firstByteLocal;
        uint32_t secondLocal;
        uint32_t secondByteLocal;
        uint32_t firstAdvanced;
        uint32_t secondAdvanced;
        uint32_t countLocal;
        if (!cursor.memoryAccess(OpType::I32Load8U)
            || !cursor.opcodeWithImmediate(OpType::TeeLocal, firstByteLocal)
            || !cursor.opcodeWithImmediate(OpType::GetLocal, secondLocal)
            || !cursor.memoryAccess(OpType::I32Load8U)
            || !cursor.opcodeWithImmediate(OpType::TeeLocal, secondByteLocal)
            || !cursor.opcode(OpType::I32Eq)
            || !cursor.voidIf()
            || !cursor.updateLocalByOne(OpType::I32Add, OpType::SetLocal, firstAdvanced)
            || !cursor.updateLocalByOne(OpType::I32Add, OpType::SetLocal, secondAdvanced)
            || !cursor.updateLocalByOne(OpType::I32Sub, OpType::TeeLocal, countLocal)
            || !cursor.branchTo(OpType::BrIf, 1)
            || !cursor.branchTo(OpType::Br, 2)
            || !cursor.opcode(OpType::End)
            || !cursor.opcode(OpType::End))
            return std::nullopt;
        if (std::minmax(firstAdvanced, secondAdvanced) != std::minmax(firstLocal, secondLocal))
            return std::nullopt;
        if (!areDistinct({ firstLocal, secondLocal, countLocal, firstByteLocal, secondByteLocal }))
            return std::nullopt;
        return ByteLoopIdiom { Compare { firstLocal, secondLocal, countLocal, firstByteLocal, secondByteLocal } };
    }

    static std::optional<ByteLoopIdiom> matchFill(Cursor& cursor, uint32_t destinationLocal, uint32_t operandLocal)
    {
        uint32_t advanced;
        uint32_t countLocal;
        if (!cursor.memoryAccess(OpType::I32Store8)
            || !cursor.updateLocalByOne(OpType::I32Add, OpType::SetLocal, advanced)
            || !cursor.updateLocalByOne(OpType::I32Sub, OpType::TeeLocal, countLocal)
            || !cursor.continueThenEndOfBody()
            || advanced != destinationLocal
            || !areDistinct({ destinationLocal, operandLocal, countLocal }))
            return std::nullopt;
        return ByteLoopIdiom { CopyOrFill { CopyOrFill::Kind::Fill, destinationLocal, operandLocal, countLocal } };
    }
};

} // namespace JSC::Wasm

#endif // ENABLE(WEBASSEMBLY)
