/*
 * Copyright (C) 2007-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Matt Lilek <webkit@mattlilek.com>
 * Copyright (C) 2010 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CommandLineAPIHost.h"

#include "DOMWrapperWorld.h"
#include "Database.h"
#include "Document.h"
#include "DocumentPage.h"
#include "EventTarget.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInspectorController.h"
#include "InspectorDOMAgent.h"
#include "InspectorDOMStorageAgent.h"
#include "JSCommandLineAPIHost.h"
#include "JSDOMGlobalObject.h"
#include "JSEventListener.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "NodeDocument.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "PagePasteboardContext.h"
#include "Pasteboard.h"
#include "ScriptController.h"
#include "Settings.h"
#include "Storage.h"
#include "WebConsoleAgent.h"
#include "WebInjectedScriptManager.h"
#include <JavaScriptCore/InjectedScript.h>
#include <JavaScriptCore/InjectedScriptBase.h>
#include <JavaScriptCore/InspectorAgent.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/ObjectConstructor.h>
#include <wtf/Borrow.h>
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/JSONValues.h>
#include <wtf/RefPtr.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(WEB_RTC)
#include "JSRTCPeerConnection.h"
#include "RTCLogsCallback.h"
#endif

namespace WebCore {

using namespace JSC;
using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(CommandLineAPIHost::InspectableObject);
WTF_MAKE_TZONE_ALLOCATED_IMPL(CommandLineAPIHost::InspectedObjectSlot);

namespace {

class InaccessibleInspectableObject final : public CommandLineAPIHost::InspectableObject {
public:
    JSC::JSValue get(JSC::JSGlobalObject&) final { return JSC::jsNull(); }
};

} // namespace

Ref<CommandLineAPIHost::InspectedObjectSlot> CommandLineAPIHost::InspectedObjectSlot::create()
{
    return adoptRef(*new InspectedObjectSlot);
}

CommandLineAPIHost::InspectedObjectSlot::InspectedObjectSlot()
    : m_object(makeUnique<InspectableObject>())
{
}

void CommandLineAPIHost::InspectedObjectSlot::setObject(std::unique_ptr<InspectableObject>&& object, CommandLineAPIHost& setter)
{
    ASSERT(object);
    m_object = WTF::move(object);
    m_setter = setter;
}

void CommandLineAPIHost::InspectedObjectSlot::clearObject(CommandLineAPIHost& clearer)
{
    if (RefPtr setter = m_setter; setter && setter != &clearer)
        return;

    m_object = makeUnique<InaccessibleInspectableObject>();
    m_setter = nullptr;
}

void CommandLineAPIHost::InspectedObjectSlot::reset()
{
    m_object = makeUnique<InspectableObject>();
    m_setter = nullptr;
}

void CommandLineAPIHost::InspectedObjectSlot::addClient()
{
    ++m_clientCount;
}

void CommandLineAPIHost::InspectedObjectSlot::removeClient(CommandLineAPIHost* host)
{
    ASSERT(m_clientCount);

    if (host && m_setter.get() == host)
        m_setter = nullptr;

    if (!--m_clientCount)
        reset();
}

Ref<CommandLineAPIHost> CommandLineAPIHost::create(Ref<InspectedObjectSlot>&& inspectedObjectSlot, InstrumentingAgents* instrumentingAgents)
{
    return adoptRef(*new CommandLineAPIHost(WTF::move(inspectedObjectSlot), instrumentingAgents));
}

CommandLineAPIHost::CommandLineAPIHost(Ref<InspectedObjectSlot>&& inspectedObjectSlot, InstrumentingAgents* instrumentingAgents)
    : m_inspectedObjectSlot(WTF::move(inspectedObjectSlot))
    , m_instrumentingAgents(instrumentingAgents)
{
}

bool CommandLineAPIHost::inspectNode(JSC::JSGlobalObject& lexicalGlobalObject, Node& node)
{
    RefPtr document = &node.document();
    if (RefPtr templateHost = document->templateDocumentHost())
        document = templateHost;

    RefPtr frame = document->frame();
    if (!frame || frame->document() != document.get() || !frame->settings().siteIsolationEnabled())
        return false;

    RefPtr page = frame->page();
    if (!page)
        return false;

    // Never redirect a node across pages (e.g. window.open() or opener in the same process).
    if (auto* domGlobalObject = dynamicDowncast<JSDOMGlobalObject>(&lexicalGlobalObject)) {
        if (RefPtr evalDocument = dynamicDowncast<Document>(domGlobalObject->scriptExecutionContext())) {
            if (evalDocument->page() != page.get())
                return true;
        }
    }

    RefPtr hostAgents = m_instrumentingAgents;
    if (!hostAgents)
        return false;

    Ref controller = frame->inspectorController();
    Ref frameAgents = controller->instrumentingAgents();
    if (hostAgents == frameAgents.ptr()) {
        if (CheckedPtr agent = hostAgents->persistentInspectorAgent(); agent && agent->enabled())
            return false;

        // Legacy frontends do not enable Inspector on frame targets; keep the DOM.inspect fallback.
        if (!PageInspectorController::isCoveredByPageDOMAgent(*frame)) {
            controller->inspect(node);
            return true;
        }
        return false;
    }

    // The page target already covers the main frame and same-process frames below it.
    if (hostAgents == &page->inspectorController().instrumentingAgents() && PageInspectorController::isCoveredByPageDOMAgent(*frame))
        return false;

    // Under Site Isolation, route a node of another frame in this process through that frame's target so its DOM agent can push it.
    if (controller->hasFrontends()) {
        if (CheckedPtr targetAgent = frameAgents->persistentInspectorAgent(); targetAgent && targetAgent->enabled()) {
            CheckedRef script = frame->script();
            if (auto* globalObject = script->globalObject(mainThreadNormalWorldSingleton())) {
                Ref injectedScriptManager = controller->injectedScriptManager();
                auto injectedScript = injectedScriptManager->injectedScriptFor(globalObject);
                if (!injectedScript.hasNoValue()) {
                    auto value = InspectorDOMAgent::nodeAsScriptValue(*globalObject, &node);
                    if (value.isObject()) {
                        injectedScript.inspectObject(value);
                        return true;
                    }
                }
            }
        }
    }

    if (!PageInspectorController::isCoveredByPageDOMAgent(*frame)) {
        controller->inspect(node);
        return true;
    }

    return false;
}

bool CommandLineAPIHost::inspect(JSC::JSGlobalObject& lexicalGlobalObject, JSC::JSValue object, JSC::JSValue hints)
{
    RefPtr agents = m_instrumentingAgents;
    if (!agents)
        return false;

    CheckedPtr inspectorAgent = agents->persistentInspectorAgent();
    if (!inspectorAgent || !inspectorAgent->enabled())
        return false;

    auto objectValue = Inspector::toInspectorValue(&lexicalGlobalObject, object);
    if (!objectValue)
        return false;

    auto objectObject = objectValue->asObject();
    if (!objectObject)
        return false;

    auto hintsValue = Inspector::toInspectorValue(&lexicalGlobalObject, hints);
    if (!hintsValue)
        return false;

    auto hintsObject = hintsValue->asObject();
    if (!hintsObject)
        return false;

    auto remoteObject = Inspector::Protocol::BindingTraits<Inspector::Protocol::Runtime::RemoteObject>::runtimeCast(objectObject.releaseNonNull());
    inspectorAgent->inspect(WTF::move(remoteObject), hintsObject.releaseNonNull());
    return true;
}

CommandLineAPIHost::EventListenersRecord CommandLineAPIHost::getEventListeners(JSGlobalObject& lexicalGlobalObject, EventTarget& target)
{
    RefPtr scriptExecutionContext = target.scriptExecutionContext();
    if (!scriptExecutionContext)
        return { };

    EventListenersRecord result;

    VM& vm = lexicalGlobalObject.vm();

    for (auto& eventType : target.eventTypes()) {
        Vector<CommandLineAPIHost::ListenerEntry> entries;

        for (auto& eventListener : borrow(target.eventListeners(eventType))) {
            if (!is<JSEventListener>(eventListener->callback()))
                continue;

            auto& jsListener = downcast<JSEventListener>(eventListener->callback());

            // Hide listeners from other contexts.
            if (jsListener.isolatedWorld() != &currentWorld(lexicalGlobalObject))
                continue;

            auto* function = jsListener.ensureJSFunction(*scriptExecutionContext);
            if (!function)
                continue;

            entries.append({ Strong<JSObject>(vm, function), eventListener->useCapture(), eventListener->isPassive(), eventListener->isOnce() });
        }

        if (!entries.isEmpty())
            result.append({ eventType, WTF::move(entries) });
    }

    return result;
}

#if ENABLE(WEB_RTC)
void CommandLineAPIHost::gatherRTCLogs(JSGlobalObject& globalObject, RefPtr<RTCLogsCallback>&& callback)
{
    RefPtr document = dynamicDowncast<Document>(downcast<JSDOMGlobalObject>(&globalObject)->scriptExecutionContext());
    if (!document)
        return;

    if (!callback) {
        document->stopGatheringRTCLogs();
        return;
    }

    document->startGatheringRTCLogs([callback = callback.releaseNonNull()] (auto&& logType, auto&& logMessage, auto&& logLevel, auto&& connection) mutable {
        ASSERT(!logType.isNull());
        ASSERT(!logMessage.isNull());

        callback->invoke({ WTF::move(logType), WTF::move(logMessage), WTF::move(logLevel), WTF::move(connection) });
    });
}
#endif

void CommandLineAPIHost::copyText(const String& text)
{
    Pasteboard::createForCopyAndPaste({ })->writePlainText(text, Pasteboard::CannotSmartReplace);
}

JSC::JSValue CommandLineAPIHost::InspectableObject::get(JSC::JSGlobalObject&)
{
    return { };
}

void CommandLineAPIHost::addInspectedObject(std::unique_ptr<CommandLineAPIHost::InspectableObject> object)
{
    m_inspectedObjectSlot->setObject(WTF::move(object), *this);
}

void CommandLineAPIHost::clearInspectedObject()
{
    m_inspectedObjectSlot->clearObject(*this);
}

JSC::JSValue CommandLineAPIHost::inspectedObject(JSC::JSGlobalObject& lexicalGlobalObject)
{
    JSC::JSLockHolder lock(&lexicalGlobalObject);
    auto scriptValue = m_inspectedObjectSlot->object().get(lexicalGlobalObject);
    return scriptValue ? scriptValue : jsUndefined();
}

String CommandLineAPIHost::storageId(Storage& storage)
{
    return InspectorDOMStorageAgent::storageId(storage);
}

JSValue CommandLineAPIHost::wrapper(JSGlobalObject* exec, JSDOMGlobalObject* globalObject)
{
    JSValue value = m_wrappers.getWrapper(globalObject);
    if (value)
        return value;

    JSObject* prototype = JSCommandLineAPIHost::createPrototype(exec->vm(), *globalObject);
    Structure* structure = JSCommandLineAPIHost::createStructure(exec->vm(), globalObject, prototype);
    JSCommandLineAPIHost* commandLineAPIHost = JSCommandLineAPIHost::create(structure, globalObject, Ref { *this });
    m_wrappers.addWrapper(globalObject, commandLineAPIHost);

    return commandLineAPIHost;
}

void CommandLineAPIHost::removeWrapper(JSGlobalObject* globalObject)
{
    m_wrappers.removeWrapper(globalObject);
}

void CommandLineAPIHost::clearAllWrappers()
{
    m_wrappers.clearAllWrappers();
}

} // namespace WebCore
