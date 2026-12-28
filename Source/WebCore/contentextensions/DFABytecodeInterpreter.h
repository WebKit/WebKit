/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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

#if ENABLE(CONTENT_EXTENSIONS)

#include <WebCore/ContentExtensionRule.h>
#include <WebCore/ContentExtensionsDebugging.h>
#include <WebCore/DFABytecode.h>
#include <wtf/DataLog.h>
#include <wtf/HashSet.h>

namespace WebCore::ContentExtensions {

class DFABytecodeInterpreter {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(DFABytecodeInterpreter, WEBCORE_EXPORT);
public:
    enum class EnableResumeCache : bool { No, Yes };
    // With SkipRootActions::Yes, interpret() leaves out every action on the first DFA's root.
    // The caller gets them once from rootActions() and applies them itself.
    enum class SkipRootActions : bool { No, Yes };
    WEBCORE_EXPORT DFABytecodeInterpreter(std::span<const uint8_t> bytecode, EnableResumeCache = EnableResumeCache::No, SkipRootActions = SkipRootActions::No);

    using Actions = HashSet<uint64_t>;

    struct DFACheckpoint {
        static constexpr uint32_t terminatedBeforeCheckpoint = std::numeric_limits<uint32_t>::max();
        uint32_t programCounter { 0 };
        Actions actions;
    };
    struct ResumeSlot {
        String url;
        ResourceFlags flags { 0 };
        Vector<DFACheckpoint> perDFA;
    };
    using ResumeSlots = Vector<ResumeSlot, 4>;

    // The actions on the first DFA's root come from rules whose url-filter matches every URL.
    struct RootActions {
        Vector<uint64_t> withoutFlags;
        Vector<uint64_t> withFlags; // (flags << 32) | action location
    };

    WEBCORE_EXPORT Actions interpret(const String&, ResourceFlags);
    WEBCORE_EXPORT RootActions rootActions() const;

    NODELETE static bool flagsMatch(ResourceFlags flagsToCheck, ResourceFlags loadFlags)
    {
        ResourceFlags loadTypeFlags = flagsToCheck & LoadTypeMask;
        ResourceFlags loadContextFlags = flagsToCheck & LoadContextMask;
        ResourceFlags resourceTypeFlags = flagsToCheck & ResourceTypeMask;
        ResourceFlags requestMethodFlags = flagsToCheck & RequestMethodMask;

        bool loadTypeMatches = loadTypeFlags ? (loadTypeFlags & loadFlags) : true;
        bool loadContextMatches = loadContextFlags ? (loadContextFlags & loadFlags) : true;
        bool resourceTypeMatches = resourceTypeFlags ? (resourceTypeFlags & loadFlags) : true;
        ResourceFlags requestMethod = loadFlags & RequestMethodMask;
        bool requestMethodMatches = requestMethodFlags ? (requestMethodFlags == requestMethod || requestMethod == RequestMethodMask) : true;

        return loadTypeMatches && loadContextMatches && resourceTypeMatches && requestMethodMatches;
    }

private:
    uint32_t endOfRootActions() const;
    void interpretAppendAction(unsigned& programCounter, Actions&);
    void interpretTestFlagsAndAppendAction(unsigned& programCounter, ResourceFlags, Actions&);

    template<bool caseSensitive>
    NODELETE void interpretJumpTable(std::span<const Latin1Character> url, uint32_t& urlIndex, uint32_t& programCounter);

    const std::span<const uint8_t> m_bytecode;
    const std::unique_ptr<ResumeSlots> m_resumeCache;
    const std::optional<uint32_t> m_endOfRootActions;
};

} // namespace WebCore::ContentExtensions

#endif // ENABLE(CONTENT_EXTENSIONS)
