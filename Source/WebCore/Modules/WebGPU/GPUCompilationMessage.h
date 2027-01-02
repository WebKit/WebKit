/*
 * Copyright (C) 2021-2025 Apple Inc. All rights reserved.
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

#if ENABLE(WEBGPU)

#include "GPUCompilationMessageType.h"
#include <WebCore/WebGPUCppAPI.h>
#include <cstdint>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class GPUCompilationMessage : public RefCounted<GPUCompilationMessage> {
public:
    static Ref<GPUCompilationMessage> create(const ::WebGPU::CompilationMessage& backing)
    {
        return adoptRef(*new GPUCompilationMessage(backing));
    }

    NODELETE const String& message() const LIFETIME_BOUND;
    NODELETE GPUCompilationMessageType type() const;
    NODELETE uint64_t lineNum() const;
    NODELETE uint64_t linePos() const;
    NODELETE uint64_t offset() const;
    NODELETE uint64_t length() const;

private:
    GPUCompilationMessage(const ::WebGPU::CompilationMessage& backing)
        : m_message(backing.message.get())
        , m_type(backing.type)
        , m_lineNum(backing.lineNum)
        , m_linePos(backing.linePos)
        , m_offset(backing.offset)
        , m_length(backing.length)
    {
    }

    const String m_message;
    const ::WebGPU::CompilationMessageType m_type;
    const uint64_t m_lineNum;
    const uint64_t m_linePos;
    const uint64_t m_offset;
    const uint64_t m_length;
};

}

#endif // ENABLE(WEBGPU)
