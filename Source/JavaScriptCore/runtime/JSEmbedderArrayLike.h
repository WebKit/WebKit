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

#include <JavaScriptCore/EmbedderArrayLike.h>
#include <JavaScriptCore/JSObject.h>
#include <bit>

namespace JSC {

// The layout contract of objects whose JSType is EmbedderArrayLikeType. They are embedder GC
// wrappers: header and butterfly (16 bytes), then either the EmbedderArrayLike itself, embedded in
// the cell, or, when the cell's perCellBit is set, a pointer to it (an out-of-line wrapper of an
// object embedded in another cell). Either way the object outlives any use while the JS object is
// alive.
ALWAYS_INLINE EmbedderArrayLike& embedderArrayLikeForObject(JSObject* object)
{
    ASSERT(object->type() == EmbedderArrayLikeType);
    static_assert(sizeof(JSNonFinalObject) == 16);
    uintptr_t body = std::bit_cast<uintptr_t>(object) + sizeof(JSNonFinalObject);
    if (object->perCellBit()) [[unlikely]]
        return **std::bit_cast<EmbedderArrayLike**>(body);
    return *std::bit_cast<EmbedderArrayLike*>(body);
}

} // namespace JSC
