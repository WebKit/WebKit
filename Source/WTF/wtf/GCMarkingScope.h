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

#include <wtf/Assertions.h>
#include <wtf/Compiler.h>
#include <wtf/ExportMacros.h>

namespace WTF {

// Marks code that may run concurrently on GC marker threads. The scope is entered on every marker
// thread, including the main thread, so that thread-unsafe operations are caught deterministically
// instead of only when a helper thread happens to process the object.
class GCMarkingScope {
public:
#if !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
    NODELETE WTF_EXPORT_PRIVATE GCMarkingScope();
    NODELETE WTF_EXPORT_PRIVATE ~GCMarkingScope();
    NODELETE WTF_EXPORT_PRIVATE static bool isActive();
#else
    ALWAYS_INLINE GCMarkingScope() { }
    ALWAYS_INLINE ~GCMarkingScope() { }
    static constexpr bool isActive() { return false; }
#endif

    GCMarkingScope(const GCMarkingScope&) = delete;
    GCMarkingScope(GCMarkingScope&&) = delete;
    GCMarkingScope& operator=(const GCMarkingScope&) = delete;
    GCMarkingScope& operator=(GCMarkingScope&&) = delete;
};

NODELETE ALWAYS_INLINE void assertIsNotInGCMarkingScope()
{
    ASSERT_WITH_SECURITY_IMPLICATION(!GCMarkingScope::isActive());
}

} // namespace WTF

using WTF::GCMarkingScope;
using WTF::assertIsNotInGCMarkingScope;
