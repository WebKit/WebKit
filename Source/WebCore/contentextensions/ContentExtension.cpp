/*
 * Copyright (C) 2015-2021 Apple Inc. All rights reserved.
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

#include "config.h"
#include "ContentExtension.h"

#include "CSSParserContext.h"
#include "CompiledContentExtension.h"
#include "ContentExtensionParser.h"
#include "ContentExtensionsBackend.h"
#include "ProcessWarming.h"
#include "StyleSheetContents.h"
#include <algorithm>
#include <wtf/Borrow.h>
#include <wtf/text/StringBuilder.h>

#if ENABLE(CONTENT_EXTENSIONS)

namespace WebCore::ContentExtensions {

Ref<ContentExtension> ContentExtension::create(const String& identifier, Ref<CompiledContentExtension>&& compiledExtension, URL&& extensionBaseURL, ShouldCompileCSS shouldCompileCSS)
{
    return adoptRef(*new ContentExtension(identifier, WTF::move(compiledExtension), WTF::move(extensionBaseURL), shouldCompileCSS));
}

ContentExtension::ContentExtension(const String& identifier, Ref<CompiledContentExtension>&& compiledExtension, URL&& extensionBaseURL, ShouldCompileCSS shouldCompileCSS)
    : m_identifier(identifier)
    , m_compiledExtension(WTF::move(compiledExtension))
    , m_extensionBaseURL(WTF::move(extensionBaseURL))
    , m_urlFiltersInterpreter(m_compiledExtension->urlFiltersBytecode(), DFABytecodeInterpreter::EnableResumeCache::Yes, DFABytecodeInterpreter::SkipRootActions::Yes)
{
    auto rootActions = DFABytecodeInterpreter(m_compiledExtension->urlFiltersBytecode()).rootActions();
    m_universalActions = rootActions.withoutFlags.map([](uint64_t actionLocation) {
        return static_cast<uint32_t>(actionLocation);
    });

    for (uint64_t actionAndFlags : rootActions.withFlags) {
        ResourceFlags flags = actionAndFlags >> 32;
        switch (static_cast<ActionCondition>(flags & ActionConditionMask)) {
        case ActionCondition::None: {
            auto index = m_rootActionsWithoutConditionByFlags.findIf([&](auto& entry) {
                return entry.first == flags;
            });
            if (index == notFound) {
                index = m_rootActionsWithoutConditionByFlags.size();
                m_rootActionsWithoutConditionByFlags.append({ flags, { } });
            }
            m_rootActionsWithoutConditionByFlags[index].second.append(static_cast<uint32_t>(actionAndFlags));
            break;
        }
        case ActionCondition::IfTopURL:
            m_rootTopURLActions.ifActions.add(actionAndFlags);
            break;
        case ActionCondition::UnlessTopURL:
            m_rootTopURLActions.unlessActions.append(actionAndFlags);
            break;
        case ActionCondition::IfFrameURL:
            m_rootFrameURLActions.ifActions.add(actionAndFlags);
            break;
        case ActionCondition::UnlessFrameURL:
            m_rootFrameURLActions.unlessActions.append(actionAndFlags);
            break;
        }
    }
    for (auto& entry : borrow(m_rootActionsWithoutConditionByFlags))
        entry.second.shrinkToFit();
    m_rootActionsWithoutConditionByFlags.shrinkToFit();
    m_rootTopURLActions.unlessActions.shrinkToFit();
    m_rootFrameURLActions.unlessActions.shrinkToFit();

    if (shouldCompileCSS == ShouldCompileCSS::Yes)
        compileGlobalDisplayNoneStyleSheet();
    else {
        // Without CSS, css-display-none actions do nothing, so there is no need to deserialize them on every load.
        auto serializedActions = m_compiledExtension->serializedActions();
        m_universalActions.removeAllMatching([&](uint32_t location) {
            auto serializedActionSize = serializedActions.size();
            RELEASE_ASSERT(location < serializedActionSize, location, serializedActionSize);
            return serializedActions[location] == WTF::alternativeIndexV<CSSDisplayNoneSelectorAction, ActionData>;
        });
    }
    m_universalActions.shrinkToFit();
}

Vector<uint32_t> ContentExtension::matchingActionLocations(const String& url, const URL& topURL, const URL& frameURL, ResourceFlags flags) const
{
    auto actions = m_urlFiltersInterpreter.interpret(url, flags);

    const CachedURLActions* topURLActions = nullptr;
    auto topURLActionsForLoad = [&] -> const CachedURLActions& {
        if (!topURLActions)
            topURLActions = &cachedURLActions(m_topURLActionsCache, m_compiledExtension->topURLFiltersBytecode(), m_rootTopURLActions, topURL);
        return *topURLActions;
    };
    const CachedURLActions* frameURLActions = nullptr;
    auto frameURLActionsForLoad = [&] -> const CachedURLActions& {
        if (!frameURLActions)
            frameURLActions = &cachedURLActions(m_frameURLActionsCache, m_compiledExtension->frameURLFiltersBytecode(), m_rootFrameURLActions, frameURL);
        return *frameURLActions;
    };

    Vector<uint32_t> locations;
    locations.reserveInitialCapacity(actions.size() + m_universalActions.size());

    for (uint64_t actionAndFlags : actions) {
        bool conditionHolds = [&] {
            switch (static_cast<ActionCondition>((actionAndFlags >> 32) & ActionConditionMask)) {
            case ActionCondition::None:
                return true;
            case ActionCondition::IfTopURL:
                return topURLActionsForLoad().actions.contains(actionAndFlags);
            case ActionCondition::UnlessTopURL:
                return !topURLActionsForLoad().actions.contains(actionAndFlags);
            case ActionCondition::IfFrameURL:
                return frameURLActionsForLoad().actions.contains(actionAndFlags);
            case ActionCondition::UnlessFrameURL:
                return !frameURLActionsForLoad().actions.contains(actionAndFlags);
            }
            ASSERT_NOT_REACHED();
            return false;
        }();
        if (conditionHolds)
            locations.append(static_cast<uint32_t>(actionAndFlags));
    }

    for (auto& [flagsToCheck, actionLocations] : borrow(m_rootActionsWithoutConditionByFlags)) {
        if (DFABytecodeInterpreter::flagsMatch(flagsToCheck, flags))
            locations.appendVector(actionLocations);
    }

    auto appendRootConditionActions = [&](const CachedURLActions& cachedActions, const RootConditionActions& rootConditionActions) {
        for (uint64_t actionAndFlags : cachedActions.matchingRootIfActions) {
            if (DFABytecodeInterpreter::flagsMatch(actionAndFlags >> 32, flags))
                locations.append(static_cast<uint32_t>(actionAndFlags));
        }
        for (uint64_t actionAndFlags : rootConditionActions.unlessActions) {
            if (DFABytecodeInterpreter::flagsMatch(actionAndFlags >> 32, flags) && !cachedActions.excludedRootUnlessActions.contains(actionAndFlags))
                locations.append(static_cast<uint32_t>(actionAndFlags));
        }
    };
    if (!m_rootTopURLActions.isEmpty())
        appendRootConditionActions(topURLActionsForLoad(), m_rootTopURLActions);
    if (!m_rootFrameURLActions.isEmpty())
        appendRootConditionActions(frameURLActionsForLoad(), m_rootFrameURLActions);

    locations.appendVector(m_universalActions);

    // Rules that share an action can reach it through more than one path, for example a universal rule and a URL-specific one.
    std::ranges::sort(locations);
    removeRepeatedElements(locations);
    return locations;
}

uint32_t ContentExtension::findFirstIgnoreRule() const
{
    auto serializedActions = m_compiledExtension->serializedActions();
    uint32_t currentActionIndex = 0;
    while (currentActionIndex < serializedActions.size()) {
        if (serializedActions[currentActionIndex] == WTF::alternativeIndexV<IgnorePreviousRulesAction, ActionData> || serializedActions[currentActionIndex] == WTF::alternativeIndexV<IgnoreFollowingRulesAction, ActionData>)
            return currentActionIndex;
        currentActionIndex += DeserializedAction::serializedLength(serializedActions, currentActionIndex);
    }
    return std::numeric_limits<uint32_t>::max();
}

StyleSheetContents* ContentExtension::globalDisplayNoneStyleSheet()
{
    return m_globalDisplayNoneStyleSheet.get();
}

void ContentExtension::compileGlobalDisplayNoneStyleSheet()
{
    ProcessWarming::initializeNames();

    uint32_t firstIgnoreRule = findFirstIgnoreRule();

    auto serializedActions = m_compiledExtension->serializedActions();

    auto inGlobalDisplayNoneStyleSheet = [&](const uint32_t location) {
        auto serializedActionSize = serializedActions.size();
        RELEASE_ASSERT(location < serializedActionSize, location, serializedActionSize);
        return location < firstIgnoreRule && serializedActions[location] == WTF::alternativeIndexV<CSSDisplayNoneSelectorAction, ActionData>;
    };

    StringBuilder css;
    for (uint32_t universalActionLocation : m_universalActions) {
        if (inGlobalDisplayNoneStyleSheet(universalActionLocation)) {
            if (!css.isEmpty())
                css.append(',');
            auto action = DeserializedAction::deserialize(serializedActions, universalActionLocation);
            ASSERT(std::holds_alternative<CSSDisplayNoneSelectorAction>(action.data()));
            if (auto* actionData = std::get_if<CSSDisplayNoneSelectorAction>(&action.data()))
                css.append(actionData->string);
        }
    }
    if (css.isEmpty())
        return;
    css.append('{');
    css.append(ContentExtensionsBackend::displayNoneCSSRule());
    css.append('}');

    Ref styleSheet = StyleSheetContents::create(contentExtensionCSSParserContext());
    styleSheet->setIsUserStyleSheet(true);
    if (styleSheet->parseString(css.toString()))
        lazyInitialize(m_globalDisplayNoneStyleSheet, WTF::move(styleSheet));

    // These actions don't need to be applied individually any more. They will all be applied to every page as a precompiled style sheet.
    m_universalActions.removeAllMatching(inGlobalDisplayNoneStyleSheet);
}

auto ContentExtension::cachedURLActions(URLActionsCache& cache, std::span<const uint8_t> bytecode, const RootConditionActions& rootConditionActions, const URL& url) const -> const CachedURLActions&
{
    auto index = cache.findIf([&](auto& entry) {
        return entry.url == url;
    });
    if (index != notFound) {
        // Keep the most recently used entry first.
        if (index) {
            auto entry = WTF::move(borrow(cache)[index]);
            cache.removeAt(index);
            cache.insert(0, WTF::move(entry));
        }
        return cache[0];
    }

    // Every rule with a top URL or frame URL condition has flags, so these DFAs only have
    // TestFlagsAndAppendAction instructions, and interpreting with all flags finds all matches.
    // A null URL matches no condition.
    DFABytecodeInterpreter::Actions actions;
    if (!url.isNull()) {
        DFABytecodeInterpreter interpreter(bytecode);
        actions = interpreter.interpret(url.string(), AllResourceFlags);
        ASSERT(interpreter.rootActions().withoutFlags.isEmpty());
    }

    Vector<uint64_t> matchingRootIfActions;
    if (actions.size() < rootConditionActions.ifActions.size()) {
        for (uint64_t action : actions) {
            if (rootConditionActions.ifActions.contains(action))
                matchingRootIfActions.append(action);
        }
    } else {
        for (uint64_t action : rootConditionActions.ifActions) {
            if (actions.contains(action))
                matchingRootIfActions.append(action);
        }
    }
    DFABytecodeInterpreter::Actions excludedRootUnlessActions;
    if (!actions.isEmpty()) {
        for (uint64_t action : rootConditionActions.unlessActions) {
            if (actions.contains(action))
                excludedRootUnlessActions.add(action);
        }
    }

    if (cache.size() == urlActionsCacheSize)
        cache.removeLast();
    cache.insert(0, { url, WTF::move(actions), WTF::move(matchingRootIfActions), WTF::move(excludedRootUnlessActions) });
    return cache[0];
}

} // namespace WebCore::ContentExtensions

#endif // ENABLE(CONTENT_EXTENSIONS)
