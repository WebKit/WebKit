/*
 * Copyright (C) 2015-2025 Apple Inc. All rights reserved.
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

#include <WebCore/DFABytecodeInterpreter.h>
#include <WebCore/StyleSheetContents.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>

namespace WebCore::ContentExtensions {

class CompiledContentExtension;

class ContentExtension : public RefCounted<ContentExtension> {
public:
    enum class ShouldCompileCSS : bool { No, Yes };
    static Ref<ContentExtension> create(const String& identifier, Ref<CompiledContentExtension>&&, URL&&, ShouldCompileCSS);

    const String& identifier() const LIFETIME_BOUND { return m_identifier; }
    const URL& extensionBaseURL() const LIFETIME_BOUND { return m_extensionBaseURL; }
    const CompiledContentExtension& compiledExtension() const LIFETIME_BOUND { return m_compiledExtension.get(); }
    NODELETE StyleSheetContents* globalDisplayNoneStyleSheet() LIFETIME_BOUND;

    // Returns the sorted, unique locations of the actions that match the load, before IgnorePreviousRules and IgnoreFollowingRules are applied.
    Vector<uint32_t> matchingActionLocations(const String& url, const URL& topURL, const URL& frameURL, ResourceFlags) const;

private:
    ContentExtension(const String& identifier, Ref<CompiledContentExtension>&&, URL&&, ShouldCompileCSS);
    uint32_t findFirstIgnoreRule() const;

    struct CachedURLActions {
        URL url;
        // Actions whose top URL or frame URL condition matches url.
        DFABytecodeInterpreter::Actions actions;
        // Root "if" actions that apply to url.
        Vector<uint64_t> matchingRootIfActions;
        // Root "unless" actions that don't apply to url. Keeping these instead of the ones that do keeps entries small.
        DFABytecodeInterpreter::Actions excludedRootUnlessActions;
    };
    static constexpr size_t urlActionsCacheSize = 8;
    using URLActionsCache = Vector<CachedURLActions, urlActionsCacheSize>;

    struct RootConditionActions {
        HashSet<uint64_t> ifActions;
        Vector<uint64_t> unlessActions;
        bool isEmpty() const { return ifActions.isEmpty() && unlessActions.isEmpty(); }
    };

    const CachedURLActions& cachedURLActions(URLActionsCache&, std::span<const uint8_t> bytecode, const RootConditionActions&, const URL&) const LIFETIME_BOUND;

    String m_identifier;
    const Ref<CompiledContentExtension> m_compiledExtension;
    URL m_extensionBaseURL;

    const RefPtr<StyleSheetContents> m_globalDisplayNoneStyleSheet;
    void compileGlobalDisplayNoneStyleSheet();

    mutable URLActionsCache m_topURLActionsCache;
    mutable URLActionsCache m_frameURLActionsCache;

    // Actions of rules whose url-filter matches every URL, split once by flags and condition.
    // The URL filter interpreter skips them, so a load does not test each of them again.
    Vector<uint32_t> m_universalActions;
    Vector<std::pair<ResourceFlags, Vector<uint32_t>>> m_rootActionsWithoutConditionByFlags;
    RootConditionActions m_rootTopURLActions;
    RootConditionActions m_rootFrameURLActions;

    mutable DFABytecodeInterpreter m_urlFiltersInterpreter;
};

} // namespace WebCore::ContentExtensions

#endif // ENABLE(CONTENT_EXTENSIONS)
