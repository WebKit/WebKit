/*
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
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
#include "StackFrame.h"

#include "CodeBlock.h"
#include "DebuggerPrimitives.h"
#include "FunctionExecutable.h"
#include "JSCellInlines.h"
#include "JSFunctionInlines.h"
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

namespace JSC {

StackFrame::StackFrame(VM& vm, JSCell* owner, JSCell* callee)
    : m_frameData(JSFrameData {
        WriteBarrier<JSCell>(vm, owner, callee),
        WriteBarrier<CodeBlock>(),
        BytecodeIndex()
    })
{
}

StackFrame::StackFrame(VM& vm, JSCell* owner, JSCell* callee, CodeBlock* codeBlock, BytecodeIndex bytecodeIndex)
    : m_frameData(JSFrameData {
        WriteBarrier<JSCell>(vm, owner, callee),
        WriteBarrier<CodeBlock>(vm, owner, codeBlock),
        bytecodeIndex
    })
{
}

StackFrame::StackFrame(VM& vm, JSCell* owner, JSCell* callee, CodeBlock* codeBlock, BytecodeIndex bytecodeIndex, bool isAsyncFrame)
    : m_frameData(JSFrameData {
        WriteBarrier<JSCell>(vm, owner, callee),
        WriteBarrier<CodeBlock>(vm, owner, codeBlock),
        bytecodeIndex,
        isAsyncFrame
    })
{
}

StackFrame::StackFrame(VM& vm, JSCell* owner, CodeBlock* codeBlock, BytecodeIndex bytecodeIndex)
    : m_frameData(JSFrameData {
        WriteBarrier<JSCell>(),
        WriteBarrier<CodeBlock>(vm, owner, codeBlock),
        bytecodeIndex
    })
{
}

StackFrame::StackFrame(Wasm::IndexOrName indexOrName)
    : m_frameData(WasmFrameData { WTF::move(indexOrName), 0 })
{
}

StackFrame::StackFrame(Wasm::IndexOrName indexOrName, size_t functionIndex)
    : m_frameData(WasmFrameData { WTF::move(indexOrName), functionIndex })
{
}

StackFrame::StackFrame(VM& vm, JSCell* owner, JSCell* callee, bool isAsyncFrame)
    : m_frameData(JSFrameData {
        WriteBarrier<JSCell>(vm, owner, callee),
        WriteBarrier<CodeBlock>(),
        BytecodeIndex(),
        isAsyncFrame
    })
{
}

bool StackFrame::hasBytecodeIndex() const
{
    if (auto* jsFrame = std::get_if<JSFrameData>(&m_frameData))
        return !!jsFrame->bytecodeIndex;
    return false;
}

BytecodeIndex StackFrame::bytecodeIndex() const
{
    ASSERT(hasBytecodeIndex());
    return std::get<JSFrameData>(m_frameData).bytecodeIndex;
}

template<typename Visitor>
void StackFrame::visitAggregate(Visitor& visitor)
{
    WTF::switchOn(m_frameData,
        [&visitor](const JSFrameData& jsFrame) {
            if (jsFrame.callee)
                visitor.append(jsFrame.callee);
            if (jsFrame.codeBlock)
                visitor.append(jsFrame.codeBlock);
        },
        [](const WasmFrameData&) { }
    );
}
template void StackFrame::visitAggregate(AbstractSlotVisitor&);
template void StackFrame::visitAggregate(SlotVisitor&);

bool StackFrame::isMarked(VM& vm) const
{
    return WTF::switchOn(m_frameData,
        [&vm](const JSFrameData& jsFrame) {
            return (!jsFrame.callee || vm.heap.isMarked(jsFrame.callee.get())) && (!jsFrame.codeBlock || vm.heap.isMarked(jsFrame.codeBlock.get()));
        },
        [](const WasmFrameData&) { return true; }
    );
}

SourceID StackFrame::sourceID() const
{
    if (auto* jsFrame = std::get_if<JSFrameData>(&m_frameData)) {
        if (!jsFrame->codeBlock)
            return noSourceID;
        return jsFrame->codeBlock->ownerExecutable()->sourceID();
    }
    return noSourceID;
}

static RefPtr<StringImpl> processSourceURL(VM& vm, const JSC::StackFrame& frame, RefPtr<StringImpl>&& sourceURL, AllowURLOverride allowOverride = AllowURLOverride::Yes)
{
    if (allowOverride == AllowURLOverride::Yes && vm.clientData && (!protocolIsInHTTPFamily(sourceURL.get()) && !protocolIs(sourceURL.get(), "blob"_s))) {
        RefPtr<StringImpl> overrideURL = vm.clientData->overrideSourceURL(frame, sourceURL.get());
        if (overrideURL)
            return overrideURL;
    }

    if (sourceURL)
        return WTF::move(sourceURL);
    return StringImpl::emptySingleton();
}

RefPtr<StringImpl> StackFrame::sourceURL(VM& vm, AllowURLOverride allowOverride) const
{
    return WTF::switchOn(m_frameData,
        [&vm, allowOverride, this](const JSFrameData& jsFrame) -> RefPtr<StringImpl> {
            if (isAsyncFrameWithoutCodeBlock()) {
                ASSERT(jsFrame.callee);
                ASSERT(!jsFrame.codeBlock);
                JSFunction* calleeFn = dynamicDowncast<JSFunction>(jsFrame.callee.get());
                return processSourceURL(vm, *this, calleeFn->jsExecutable()->sourceURL(), allowOverride);
            }

            if (!jsFrame.codeBlock)
                return "[native code]"_si;
            return processSourceURL(vm, *this, jsFrame.codeBlock->ownerExecutable()->sourceURL(), allowOverride);
        },
        [](const WasmFrameData& wasmFrame) -> RefPtr<StringImpl> {
            RefPtr moduleName = wasmFrame.functionIndexOrName.moduleName();
            if (isEmpty(moduleName))
                return makeString("wasm-function["_s, wasmFrame.functionIndex, ']').releaseImpl();
            return makeString(moduleName, ":wasm-function["_s, wasmFrame.functionIndex, ']').releaseImpl();
        }
    );
}

RefPtr<StringImpl> StackFrame::sourceURLStripped(VM& vm) const
{
    return WTF::switchOn(m_frameData,
        [&vm, this](const JSFrameData& jsFrame) -> RefPtr<StringImpl> {
            if (isAsyncFrameWithoutCodeBlock()) {
                ASSERT(jsFrame.callee);
                ASSERT(!jsFrame.codeBlock);
                JSFunction* calleeFn = dynamicDowncast<JSFunction>(jsFrame.callee.get());
                return processSourceURL(vm, *this, calleeFn->jsExecutable()->sourceURLStripped());
            }

            if (!jsFrame.codeBlock)
                return "[native code]"_si;
            return processSourceURL(vm, *this, jsFrame.codeBlock->ownerExecutable()->sourceURLStripped());
        },
        [](const WasmFrameData& wasmFrame) -> RefPtr<StringImpl> {
            RefPtr moduleName = wasmFrame.functionIndexOrName.moduleName();
            if (isEmpty(moduleName))
                return makeString("wasm-function["_s, wasmFrame.functionIndex, ']').releaseImpl();
            return makeString(moduleName, ":wasm-function["_s, wasmFrame.functionIndex, ']').releaseImpl();
        }
    );
}

RefPtr<StringImpl> StackFrame::functionName(VM& vm) const
{
    return WTF::switchOn(m_frameData,
        [&vm](const JSFrameData& jsFrame) -> RefPtr<StringImpl> {
            if (jsFrame.codeBlock) {
                switch (jsFrame.codeBlock->codeType()) {
                case EvalCode:
                    return "eval code"_si;
                case ModuleCode:
                    return "module code"_si;
                case GlobalCode:
                    return "global code"_si;
                case FunctionCode:
                    break;
                }
            }
            RefPtr<StringImpl> name;
            if (jsFrame.callee && jsFrame.callee->isObject())
                name = getCalculatedDisplayName(vm, uncheckedDowncast<JSObject>(jsFrame.callee.get()));
            else if (jsFrame.codeBlock) {
                if (auto* executable = dynamicDowncast<FunctionExecutable>(jsFrame.codeBlock->ownerExecutable()))
                    name = executable->ecmaName().impl();
            }

            if (!name)
                return StringImpl::emptySingleton();

            if (jsFrame.m_isAsyncFrame)
                return makeString("async "_s, name).releaseImpl();

            return name;
        },
        [](const WasmFrameData& wasmFrame) -> RefPtr<StringImpl> {
            if (wasmFrame.functionIndexOrName.isEmpty() || !wasmFrame.functionIndexOrName.nameSection())
                return "wasm-stub"_si;
            if (wasmFrame.functionIndexOrName.isIndex())
                return WTF::toString(wasmFrame.functionIndexOrName.index());
            RefPtr name = wasmFrame.functionIndexOrName.name();
            if (isEmpty(name))
                return StringImpl::emptySingleton();
            return name;
        }
    );
}

LineColumn StackFrame::computeLineAndColumn() const
{
    if (auto* jsFrame = std::get_if<JSFrameData>(&m_frameData)) {
        if (!jsFrame->codeBlock)
            return { };
        auto lineColumn = jsFrame->codeBlock->lineColumnForBytecodeIndex(jsFrame->bytecodeIndex);

        ScriptExecutable* executable = jsFrame->codeBlock->ownerExecutable();
        if (std::optional<int> overrideLineNumber = executable->overrideLineNumber(jsFrame->codeBlock->vm()))
            lineColumn.line = overrideLineNumber.value();

        return lineColumn;
    }
    return { };
}

// A `data:` URL is the whole script, so one frame can be tens of thousands of characters long.
// Sentry caps its own stack lines at 1024, so use the same number.
// FIXME: other schemes, and other places that print a source URL, are not capped.
// https://bugs.webkit.org/show_bug.cgi?id=323716
static constexpr unsigned maximumDataURLLengthInStackTrace = 1024;

static StringView truncateLongDataURL(StringView sourceURL)
{
    if (sourceURL.length() <= maximumDataURLLengthInStackTrace)
        return sourceURL;
    if (!protocolIs(sourceURL, "data"_s))
        return sourceURL;

    // Don't cut in the middle of a %XX escape, or the URL won't decode.
    unsigned length = maximumDataURLLengthInStackTrace;
    size_t lastPercent = sourceURL.reverseFind('%', length - 1);
    if (lastPercent != notFound && length - lastPercent < 3)
        length = lastPercent;
    return sourceURL.left(length);
}

void StackFrame::appendTo(VM& vm, StringBuilder& builder) const
{
    RefPtr<StringImpl> functionName = this->functionName(vm);
    // sourceURL points into fullSourceURL, so keep fullSourceURL around.
    RefPtr<StringImpl> fullSourceURL = this->sourceURLStripped(vm);

    auto sourceURL = truncateLongDataURL(fullSourceURL);

    if (sourceURL.isEmpty() || !hasLineAndColumnInfo()) {
        builder.append(functionName, '@', sourceURL);
        return;
    }

    auto lineColumn = computeLineAndColumn();
    builder.append(functionName, '@', sourceURL, ':', lineColumn.line, ':', lineColumn.column);
}

} // namespace JSC
