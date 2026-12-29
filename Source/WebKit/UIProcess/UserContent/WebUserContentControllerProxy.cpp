/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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
#include "WebUserContentControllerProxy.h"

#include "APIArray.h"
#include "APIContentWorld.h"
#include "APIUserScript.h"
#include "APIUserStyleSheet.h"
#include "InjectUserScriptImmediately.h"
#include "JavaScriptEvaluationResult.h"
#include "NetworkContentRuleListManagerMessages.h"
#include "NetworkProcessProxy.h"
#include "WebPageCreationParameters.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include "WebScriptMessageHandler.h"
#include "WebUserContentControllerMessages.h"
#include <WebCore/SerializedScriptValue.h>
#include <WebCore/SharedMemory.h>
#include <wtf/Borrow.h>
#include <wtf/CheckedPtr.h>

#if ENABLE(CONTENT_EXTENSIONS)
#include "APIContentRuleList.h"
#include "WebCompiledContentRuleList.h"
#endif

#if ENABLE(WK_WEB_EXTENSIONS)
#include "WebExtensionMatchPattern.h"
#endif

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebKit {

using namespace WebCore;

NODELETE static HashMap<UserContentControllerIdentifier, WeakRef<WebUserContentControllerProxy>>& webUserContentControllerProxies()
{
    static NeverDestroyed<HashMap<UserContentControllerIdentifier, WeakRef<WebUserContentControllerProxy>>> proxies;
    return proxies;
}

WebUserContentControllerProxy* WebUserContentControllerProxy::get(UserContentControllerIdentifier identifier)
{
    return webUserContentControllerProxies().get(identifier);
}
    
WebUserContentControllerProxy::WebUserContentControllerProxy()
    : m_userScripts(API::Array::create())
    , m_userStyleSheets(API::Array::create())
{
    webUserContentControllerProxies().add(identifier(), *this);
}

WebUserContentControllerProxy::~WebUserContentControllerProxy()
{
    webUserContentControllerProxies().remove(identifier());
#if ENABLE(CONTENT_EXTENSIONS)
    for (Ref process : m_networkProcesses)
        process->didDestroyWebUserContentControllerProxy(*this);
#endif
}

#if ENABLE(CONTENT_EXTENSIONS)
void WebUserContentControllerProxy::addNetworkProcess(NetworkProcessProxy& proxy)
{
    m_networkProcesses.add(proxy);
}

void WebUserContentControllerProxy::removeNetworkProcess(NetworkProcessProxy& proxy)
{
    m_networkProcesses.remove(proxy);
}
#endif

IPC::TransferString WebUserContentControllerProxy::cachedTransferString(const String& string) const
{
#if PLATFORM(COCOA)
    if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::EnableUserScriptAndUserStyleInterning)) {
        auto result = IPC::TransferString::create(string);
        RELEASE_ASSERT(result);
        return *result;
    }
#endif

    if (auto maybeTransferString = m_transferStringCache.getOptional(string))
        return *maybeTransferString;

    auto result = IPC::TransferString::create(string);
    RELEASE_ASSERT(result);

    if (result->shouldCache())
        m_transferStringCache.set(string, *result);

    return *result;
}

void WebUserContentControllerProxy::resetTransferStringCache()
{
    // We could be more granular about clearing the cache when user scripts or user style sheets are
    // removed. But since that is a rare operation, and this is just a cache, just clearing the
    // entire cache on any removal seems fine.
    m_transferStringCache.clear();
}

WebCoreUserScriptData WebUserContentControllerProxy::dataFromUserScript(const API::UserScript& userScript, WebProcessProxy& process) const
{
    CheckedRef script = userScript.userScript();

    std::optional<WebCore::PageIdentifier> pageID;
    if (RefPtr page = userScript.page())
        pageID = page->webPageIDInProcess(process);

    return { cachedTransferString(script->source()), script->url(), script->allowlist(), script->blocklist(), script->injectionTime(), script->injectedFrames(), script->matchParentFrame(), pageID };
}

WebCoreUserStyleSheetData WebUserContentControllerProxy::dataFromUserStyleSheet(const API::UserStyleSheet& userStyleSheet, WebProcessProxy& process) const
{
    auto& sheet = userStyleSheet.userStyleSheet();

    std::optional<WebCore::PageIdentifier> pageID;
    if (RefPtr page = userStyleSheet.page())
        pageID = page->webPageIDInProcess(process);

    return { cachedTransferString(sheet.source()), sheet.url(), sheet.allowlist(), sheet.blocklist(), sheet.injectedFrames(), sheet.matchParentFrame(), sheet.level(), pageID, sheet.persistsAcrossDocuments() };
}

UserContentControllerParameters WebUserContentControllerProxy::parametersForProcess(WebProcessProxy& process) const
{
    m_processes.add(process);

    Vector<WebUserScriptData> userScripts;
    for (RefPtr userScript : m_userScripts->elementsOfType<API::UserScript>()) {
        if (userScript->isOrphaned())
            continue;

        userScripts.append({ userScript->identifier(), Ref { userScript->contentWorld() }->worldDataForProcess(process), dataFromUserScript(*userScript, process) });
    }

    Vector<WebUserStyleSheetData> userStyleSheets;
    for (RefPtr userStyleSheet : m_userStyleSheets->elementsOfType<API::UserStyleSheet>()) {
        if (userStyleSheet->isOrphaned())
            continue;
        userStyleSheets.append({ userStyleSheet->identifier(), Ref { userStyleSheet->contentWorld() }->worldDataForProcess(process), dataFromUserStyleSheet(*userStyleSheet, process) });
    }

    Vector<WebJSBufferData> buffers;
    for (auto& [pair, buffer] : borrow(m_buffers)) {
        if (RefPtr world = API::ContentWorld::worldForIdentifier(pair.first))
            buffers.append(WebJSBufferData { buffer, world->worldDataForProcess(process), pair.second });
    }

    auto messageHandlers = WTF::map(m_scriptMessageHandlers, [&](auto entry) {
        return WebScriptMessageHandlerData { entry.value->identifier(), protect(entry.value->world())->worldDataForProcess(process), entry.value->name() };
    });

    return {
        identifier()
        , WTF::move(userScripts)
        , WTF::move(userStyleSheets)
        , WTF::move(messageHandlers)
        , WTF::move(buffers)
#if ENABLE(CONTENT_EXTENSIONS)
        , contentRuleListData()
#endif
    };
}

#if ENABLE(CONTENT_EXTENSIONS)
Vector<std::pair<WebCompiledContentRuleListData, URL>> WebUserContentControllerProxy::contentRuleListData() const
{
    return WTF::map(m_contentRuleLists, [](const auto& keyValue) -> std::pair<WebCompiledContentRuleListData, URL> {
        return { keyValue.value.first->compiledRuleList().data(), keyValue.value.second };
    });
}
#endif

void WebUserContentControllerProxy::addUserScript(API::UserScript& userScript, InjectUserScriptImmediately immediately)
{
    Ref<API::ContentWorld> world = userScript.contentWorld();

    m_userScripts->elements().append(&userScript);

    if (userScript.isOrphaned())
        return;

    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::AddUserScripts({ { userScript.identifier(), world->worldDataForProcess(process), dataFromUserScript(userScript, process) } }, immediately), identifier());
}

void WebUserContentControllerProxy::removeUserScript(API::UserScript& userScript)
{
    Ref<API::ContentWorld> world = userScript.contentWorld();

    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveUserScript(world->identifier(), userScript.identifier()), identifier());

    m_userScripts->elements().removeAll(&userScript);
    resetTransferStringCache();
}

void WebUserContentControllerProxy::removeUserScripts(const Vector<Ref<API::UserScript>>& userScripts)
{
    if (userScripts.isEmpty())
        return;

    // Remove everything in one pass over the list, since removing one script at a time is quadratic.
    HashSet<const API::Object*> removedUserScripts;
    for (auto& userScript : borrow(userScripts)) {
        Ref<API::ContentWorld> world = userScript->contentWorld();

        for (Ref process : m_processes)
            process->send(Messages::WebUserContentController::RemoveUserScript(world->identifier(), userScript->identifier()), identifier());

        removedUserScripts.add(userScript.ptr());
    }

    m_userScripts->elements().removeAllMatching([&](auto& element) {
        return removedUserScripts.contains(element.get());
    });
    resetTransferStringCache();
}

void WebUserContentControllerProxy::removeAllUserScripts(API::ContentWorld& world)
{
    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveAllUserScripts({ world.identifier() }), identifier());

    m_userScripts->removeAllOfTypeMatching<API::UserScript>([&](const auto& userScript) {
        return &userScript->contentWorld() == &world;
    });
    resetTransferStringCache();
}

#if ENABLE(WK_WEB_EXTENSIONS)
void WebUserContentControllerProxy::removeAllUserScripts(RemoveWebExtensions removeWebExtensions)
#else
void WebUserContentControllerProxy::removeAllUserScripts()
#endif
{
#if ENABLE(WK_WEB_EXTENSIONS)
    if (removeWebExtensions == RemoveWebExtensions::Yes)
#endif
    {
        HashCountedSet<RefPtr<API::ContentWorld>> worlds;
        for (RefPtr userScript : m_userScripts->elementsOfType<API::UserScript>())
            worlds.add(&userScript->contentWorld());

        auto worldIdentifiers = WTF::map(worlds, [](auto& entry) {
            return entry.key->identifier();
        });

        for (Ref process : m_processes)
            process->send(Messages::WebUserContentController::RemoveAllUserScripts(worldIdentifiers), identifier());

        m_userScripts->elements().clear();
        resetTransferStringCache();

        return;
    }

#if ENABLE(WK_WEB_EXTENSIONS)
    ASSERT(removeWebExtensions == RemoveWebExtensions::No);

    const Vector scriptsToRemove = [&] {
        Vector<Ref<API::UserScript>> scriptsToRemove;
        for (RefPtr userScript : m_userScripts->elementsOfType<API::UserScript>()) {
            if (WebExtensionMatchPattern::isWebExtensionURL(userScript->userScript().url()))
                continue;
            scriptsToRemove.append(*userScript);
        }
        return scriptsToRemove;
    }();

    removeUserScripts(scriptsToRemove);
#endif
}

void WebUserContentControllerProxy::addUserStyleSheet(API::UserStyleSheet& userStyleSheet)
{
    Ref<API::ContentWorld> world = userStyleSheet.contentWorld();

    m_userStyleSheets->elements().append(&userStyleSheet);

    if (userStyleSheet.isOrphaned())
        return;

    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::AddUserStyleSheets({ { userStyleSheet.identifier(), world->worldDataForProcess(process), dataFromUserStyleSheet(userStyleSheet, process) } }), identifier());
}

void WebUserContentControllerProxy::removeUserStyleSheet(API::UserStyleSheet& userStyleSheet)
{
    Ref<API::ContentWorld> world = userStyleSheet.contentWorld();

    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveUserStyleSheet(world->identifier(), userStyleSheet.identifier()), identifier());

    m_userStyleSheets->elements().removeAll(&userStyleSheet);
    resetTransferStringCache();
}

void WebUserContentControllerProxy::removeUserStyleSheets(const Vector<Ref<API::UserStyleSheet>>& userStyleSheets)
{
    if (userStyleSheets.isEmpty())
        return;

    HashSet<const API::Object*> removedUserStyleSheets;
    for (auto& userStyleSheet : borrow(userStyleSheets)) {
        Ref<API::ContentWorld> world = userStyleSheet->contentWorld();

        for (Ref process : m_processes)
            process->send(Messages::WebUserContentController::RemoveUserStyleSheet(world->identifier(), userStyleSheet->identifier()), identifier());

        removedUserStyleSheets.add(userStyleSheet.ptr());
    }

    m_userStyleSheets->elements().removeAllMatching([&](auto& element) {
        return removedUserStyleSheets.contains(element.get());
    });
    resetTransferStringCache();
}

void WebUserContentControllerProxy::removeAllUserStyleSheets(API::ContentWorld& world)
{
    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveAllUserStyleSheets({ world.identifier() }), identifier());

    m_userStyleSheets->removeAllOfTypeMatching<API::UserStyleSheet>([&](const auto& userStyleSheet) {
        return &userStyleSheet->contentWorld() == &world;
    });
    resetTransferStringCache();
}

#if ENABLE(WK_WEB_EXTENSIONS)
void WebUserContentControllerProxy::removeAllUserStyleSheets(RemoveWebExtensions removeWebExtensions)
#else
void WebUserContentControllerProxy::removeAllUserStyleSheets()
#endif
{
#if ENABLE(WK_WEB_EXTENSIONS)
    if (removeWebExtensions == RemoveWebExtensions::Yes)
#endif
    {
        HashCountedSet<RefPtr<API::ContentWorld>> worlds;
        for (RefPtr userStyleSheet : m_userStyleSheets->elementsOfType<API::UserStyleSheet>())
            worlds.add(&userStyleSheet->contentWorld());

        auto worldIdentifiers = WTF::map(worlds, [](auto& entry) {
            return entry.key->identifier();
        });

        for (Ref process : m_processes)
            process->send(Messages::WebUserContentController::RemoveAllUserStyleSheets(worldIdentifiers), identifier());

        m_userStyleSheets->elements().clear();
        resetTransferStringCache();

        return;
    }

#if ENABLE(WK_WEB_EXTENSIONS)
    ASSERT(removeWebExtensions == RemoveWebExtensions::No);

    const Vector styleSheetsToRemove = [&] {
        Vector<Ref<API::UserStyleSheet>> styleSheetsToRemove;
        for (RefPtr userStyleSheet : m_userStyleSheets->elementsOfType<API::UserStyleSheet>()) {
            if (WebExtensionMatchPattern::isWebExtensionURL(userStyleSheet->userStyleSheet().url()))
                continue;
            styleSheetsToRemove.append(*userStyleSheet);
        }
        return styleSheetsToRemove;
    }();

    removeUserStyleSheets(styleSheetsToRemove);
#endif
}

bool WebUserContentControllerProxy::addUserScriptMessageHandler(WebScriptMessageHandler& handler)
{
    Ref world = handler.world();

    for (auto& existingHandler : m_scriptMessageHandlers.values()) {
        if (existingHandler->name() == handler.name() && existingHandler->world().identifier() == world->identifier())
            return false;
    }

    m_scriptMessageHandlers.add(handler.identifier(), handler);

    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::AddUserScriptMessageHandlers({ { handler.identifier(), world->worldDataForProcess(process), handler.name() } }), identifier());
    
    return true;
}

void WebUserContentControllerProxy::removeUserMessageHandlerForName(const String& name, API::ContentWorld& world)
{
    bool removed = false;
    m_scriptMessageHandlers.removeIf([&](auto& entry) {
        if (removed || entry.value->name() != name || entry.value->world().identifier() != world.identifier())
            return false;

        for (Ref process : m_processes)
            process->send(Messages::WebUserContentController::RemoveUserScriptMessageHandler(world.identifier(), entry.value->identifier()), identifier());

        removed = true;
        return true;
    });
}

void WebUserContentControllerProxy::removeAllUserMessageHandlers(API::ContentWorld& world)
{
    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveAllUserScriptMessageHandlersForWorlds({ world.identifier() }), identifier());

    m_scriptMessageHandlers.removeIf([&](auto& entry) {
        return entry.value->world().identifier() == world.identifier();
    });
}

void WebUserContentControllerProxy::removeAllUserMessageHandlers()
{
    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveAllUserScriptMessageHandlers(), identifier());

    m_scriptMessageHandlers.clear();
}

void WebUserContentControllerProxy::didPostMessage(WebPageProxy& page, FrameInfoData&& frameInfoData, ScriptMessageHandlerIdentifier messageHandlerID, JavaScriptEvaluationResult&& message, CompletionHandler<void(std::expected<WebKit::JavaScriptEvaluationResult, String>&&)>&& reply) const
{
    RefPtr handler = m_scriptMessageHandlers.get(messageHandlerID);
    if (!handler)
        return reply(makeUnexpected(String()));
    handler->client().didPostMessage(page, WTF::move(frameInfoData), handler->world(), WTF::move(message), WTF::move(reply));
}

#if ENABLE(CONTENT_EXTENSIONS)
void WebUserContentControllerProxy::addContentRuleList(API::ContentRuleList& contentRuleList, const WTF::URL& extensionBaseURL)
{
    m_contentRuleLists.set(contentRuleList.name(), std::make_pair(Ref { contentRuleList }, extensionBaseURL));

    auto& data = contentRuleList.compiledRuleList().data();

    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::AddContentRuleLists({ { data, extensionBaseURL } }), identifier());

    for (Ref process : m_networkProcesses)
        process->send(Messages::NetworkContentRuleListManager::AddContentRuleLists { identifier(), { { data, extensionBaseURL } } }, 0);
}

void WebUserContentControllerProxy::removeContentRuleList(const String& name)
{
    m_contentRuleLists.remove(name);

    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveContentRuleList(name), identifier());

    for (Ref process : m_networkProcesses)
        process->send(Messages::NetworkContentRuleListManager::RemoveContentRuleList { identifier(), name }, 0);
}

#if ENABLE(WK_WEB_EXTENSIONS)
void WebUserContentControllerProxy::removeAllContentRuleLists(RemoveWebExtensions removeWebExtensions)
#else
void WebUserContentControllerProxy::removeAllContentRuleLists()
#endif
{
#if ENABLE(WK_WEB_EXTENSIONS)
    if (removeWebExtensions == RemoveWebExtensions::Yes)
#endif
    {
        m_contentRuleLists.clear();

        for (Ref process : m_processes)
            process->send(Messages::WebUserContentController::RemoveAllContentRuleLists(), identifier());

        for (Ref process : m_networkProcesses)
            process->send(Messages::NetworkContentRuleListManager::RemoveAllContentRuleLists { identifier() }, 0);

        return;
    }

#if ENABLE(WK_WEB_EXTENSIONS)
    ASSERT(removeWebExtensions == RemoveWebExtensions::No);

    const Vector ruleListsToRemove = [&] {
        Vector<String> ruleListsToRemove;
        for (auto& entry : borrow(m_contentRuleLists)) {
            const auto& contentRuleListName = entry.key;
            const auto& extensionBaseURL = std::get<URL>(entry.value);

            if (!WebExtensionMatchPattern::isWebExtensionURL(extensionBaseURL))
                ruleListsToRemove.append(contentRuleListName);
        }
        return ruleListsToRemove;
    }();

    for (auto& name : ruleListsToRemove)
        removeContentRuleList(name);
#endif
}
#endif

void WebUserContentControllerProxy::addJSBuffer(Ref<WebCore::SharedMemory>&& buffer, API::ContentWorld& world, const String& name)
{
    m_buffers.set({ world.identifier(), name }, buffer);
    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::AddJSBuffer(WebJSBufferData { buffer, world.worldDataForProcess(process), name }), identifier());
}

void WebUserContentControllerProxy::removeJSBuffer(API::ContentWorld& world, const String& name)
{
    m_buffers.remove({ world.identifier(), name });
    for (Ref process : m_processes)
        process->send(Messages::WebUserContentController::RemoveJSBuffer(world.identifier(), name), identifier());
}

} // namespace WebKit
