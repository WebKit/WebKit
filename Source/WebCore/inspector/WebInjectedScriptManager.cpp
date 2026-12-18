/*
 * Copyright (C) 2013-2025 Apple Inc. All rights reserved.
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
#include "WebInjectedScriptManager.h"

#include "CommandLineAPIModule.h"
#include "Document.h"
#include "JSExecState.h"
#include "LocalDOMWindow.h"
#include <JavaScriptCore/InjectedScriptHost.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebInjectedScriptManager);

Ref<WebInjectedScriptManager> WebInjectedScriptManager::create(InspectorEnvironment& environment, Ref<InjectedScriptHost>&& host, InstrumentingAgents& instrumentingAgents, RefPtr<CommandLineAPIHost::InspectedObjectSlot>&& sharedInspectedObjectSlot)
{
    return adoptRef(*new WebInjectedScriptManager(environment, WTF::move(host), instrumentingAgents, WTF::move(sharedInspectedObjectSlot)));
}

WebInjectedScriptManager::WebInjectedScriptManager(InspectorEnvironment& environment, Ref<InjectedScriptHost>&& host, InstrumentingAgents& instrumentingAgents, RefPtr<CommandLineAPIHost::InspectedObjectSlot>&& sharedInspectedObjectSlot)
    : InjectedScriptManager(environment, WTF::move(host))
    , m_instrumentingAgents(instrumentingAgents)
    , m_inspectedObjectSlot(sharedInspectedObjectSlot ? Ref { *sharedInspectedObjectSlot } : CommandLineAPIHost::InspectedObjectSlot::create())
    , m_ownsInspectedObjectSlot(!sharedInspectedObjectSlot)
{
}

WebInjectedScriptManager::~WebInjectedScriptManager()
{
    ASSERT(!m_clientCount);
    if (m_clientCount > 0) {
        m_clientCount = 0;
        m_inspectedObjectSlot->removeClient(protect(m_commandLineAPIHost).get());
        disconnect();
    }
}

void WebInjectedScriptManager::addClient()
{
    ++m_clientCount;
    if (m_clientCount == 1) {
        connect();
        m_inspectedObjectSlot->addClient();
    }
}

void WebInjectedScriptManager::removeClient()
{
    ASSERT(m_clientCount > 0);
    --m_clientCount;
    if (!m_clientCount) {
        // FIXME <https://webkit.org/b/305415>: Figure out why the commandLineAPIHost may still be used after the last client disconnects, and call disconnect here instead.
        discardInjectedScripts();
        m_inspectedObjectSlot->removeClient(protect(m_commandLineAPIHost).get());
    }
}

void WebInjectedScriptManager::connect()
{
    InjectedScriptManager::connect();

    m_commandLineAPIHost = CommandLineAPIHost::create(m_inspectedObjectSlot.copyRef(), m_instrumentingAgents.get());
}

void WebInjectedScriptManager::disconnect()
{
    InjectedScriptManager::disconnect();

    m_commandLineAPIHost = nullptr;
}

void WebInjectedScriptManager::discardInjectedScripts()
{
    InjectedScriptManager::discardInjectedScripts();

    if (m_commandLineAPIHost)
        protect(m_commandLineAPIHost)->clearAllWrappers();

    if (m_ownsInspectedObjectSlot)
        m_inspectedObjectSlot->reset();
}

std::optional<Inspector::Protocol::Runtime::ExecutionContextId> WebInjectedScriptManager::discardInjectedScriptFor(JSC::JSGlobalObject& globalObject)
{
    auto id = InjectedScriptManager::discardInjectedScriptFor(globalObject);
    if (id && m_commandLineAPIHost)
        protect(m_commandLineAPIHost)->removeWrapper(&globalObject);
    return id;
}

void WebInjectedScriptManager::didCreateInjectedScript(const Inspector::InjectedScript& injectedScript)
{
    // A manager that was never connected to a frontend has no CommandLineAPIHost.
    if (!m_commandLineAPIHost)
        return;

    CommandLineAPIModule::injectIfNeeded(this, injectedScript);
}

void WebInjectedScriptManager::discardInjectedScriptsFor(LocalDOMWindow& window)
{
    if (m_scriptStateToId.isEmpty())
        return;

    RefPtr document = window.document();
    if (!document)
        return;

    m_idToInjectedScript.removeIf([document](auto& entry) {
        return executionContext(entry.value.globalObject()) == document;
    });
    m_scriptStateToId.removeIf([this, document](auto& entry) {
        if (executionContext(entry.key) != document)
            return false;
        protect(injectedScriptHost())->removeWrapper(entry.key);
        if (m_commandLineAPIHost)
            protect(m_commandLineAPIHost)->removeWrapper(entry.key);
        return true;
    });
}

} // namespace WebCore
