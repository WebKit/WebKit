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

#if ENABLE(SCRIPT_SOURCE_PROFILING)

#include <wtf/text/WTFString.h>

namespace WebKit {

enum class ScriptSourceType : uint8_t {
    Program,
    Eval,
    Function,
    Module,
};

struct ProfiledScriptSource {
    ScriptSourceType type { ScriptSourceType::Program };
    String sourceURL;
    String source;
    uint64_t originalSize { 0 };
    String pageURL;
    String frameURL;
};

namespace ScriptSourceProfilingClient {
size_t maximumSourceSize();
size_t maximumURLSize();
} // namespace ScriptSourceProfilingClient

inline size_t maximumProfiledSourceSize() { return ScriptSourceProfilingClient::maximumSourceSize(); }
inline unsigned maximumProfiledSourceLength() { return static_cast<unsigned>(maximumProfiledSourceSize()); }
inline unsigned maximumProfiledURLLength() { return static_cast<unsigned>(ScriptSourceProfilingClient::maximumURLSize()); }

constexpr size_t maximumProfiledScriptSourcesPerMessage = 4096;

inline size_t maximumProfiledScriptSourceCharactersPerMessage()
{
    return std::max<size_t>(4 * 1024 * 1024, static_cast<size_t>(maximumProfiledSourceLength()) + 3 * static_cast<size_t>(maximumProfiledURLLength()));
}

} // namespace WebKit

#endif // ENABLE(SCRIPT_SOURCE_PROFILING)
