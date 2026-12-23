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
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/PlatformExportMacros.h>
#include <algorithm>
#include <cstddef>
#include <wtf/Compiler.h>

namespace WebCore {

struct GCRootedMalloc {
    WEBCORE_EXPORT static void* malloc(size_t byteSize);
    WEBCORE_EXPORT static void* tryMalloc(size_t byteSize);
    WEBCORE_EXPORT static void* realloc(void* ptr, size_t byteSize);
    WEBCORE_EXPORT static void* tryRealloc(void* ptr, size_t byteSize);
    WEBCORE_EXPORT static void free(void* ptr);

    static constexpr ALWAYS_INLINE size_t nextCapacity(size_t capacity)
    {
        return std::max(capacity + capacity / 2, capacity + 1);
    }
};

#if ASSERT_ENABLED
WEBCORE_EXPORT void assertGCRootedContainerIsOnCurrentThreadStack(const void*);
#endif

} // namespace WebCore
