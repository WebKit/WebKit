/*
 * Copyright (C) 2015-2024 Apple Inc. All rights reserved.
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
#include "WebHeapAgent.h"

#include "CustomElementRegistry.h"
#include "DOMWindow.h"
#include "Document.h"
#include "InstrumentingAgents.h"
#include "JSCustomElementInterface.h"
#include "JSDOMBindingSecurity.h"
#include "JSDOMWindowBase.h"
#include "JSElement.h"
#include "JSNode.h"
#include "JSWindowProxy.h"
#include "LocalDOMWindow.h"
#include "WebConsoleAgent.h"
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/InspectorProtocolTypes.h>
#include <JavaScriptCore/JSFunction.h>
#include <wtf/Borrow.h>
#include <wtf/Lock.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebHeapAgent);

struct GarbageCollectionData {
    Inspector::Protocol::Heap::GarbageCollection::Type type;
    Seconds startTime;
    Seconds endTime;
};

class SendGarbageCollectionEventsTask final : public CanMakeThreadSafeCheckedPtr<SendGarbageCollectionEventsTask> {
    WTF_MAKE_TZONE_ALLOCATED(SendGarbageCollectionEventsTask);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SendGarbageCollectionEventsTask);
public:
    SendGarbageCollectionEventsTask(WebHeapAgent&);
    void addGarbageCollection(GarbageCollectionData&&);
    void reset();
private:
    void timerFired();

    const CheckedRef<WebHeapAgent> m_agent;
    Lock m_collectionsLock;
    Vector<GarbageCollectionData> m_collections WTF_GUARDED_BY_LOCK(m_collectionsLock);
    RunLoop::Timer m_timer;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(SendGarbageCollectionEventsTask);

SendGarbageCollectionEventsTask::SendGarbageCollectionEventsTask(WebHeapAgent& agent)
    : m_agent(agent)
    , m_timer(RunLoop::currentSingleton(), "SendGarbageCollectionEventsTask::Timer"_s, this, &SendGarbageCollectionEventsTask::timerFired)
{
}

void SendGarbageCollectionEventsTask::addGarbageCollection(GarbageCollectionData&& collection)
{
    {
        Locker locker { m_collectionsLock };
        m_collections.append(WTF::move(collection));
    }

    if (!m_timer.isActive())
        m_timer.startOneShot(0_s);
}

void SendGarbageCollectionEventsTask::reset()
{
    {
        Locker locker { m_collectionsLock };
        m_collections.clear();
    }

    m_timer.stop();
}

void SendGarbageCollectionEventsTask::timerFired()
{
    Vector<GarbageCollectionData> collectionsToSend;

    {
        Locker locker { m_collectionsLock };
        m_collections.swap(collectionsToSend);
    }

    m_agent->dispatchGarbageCollectionEventsAfterDelay(WTF::move(collectionsToSend));
}

WebHeapAgent::WebHeapAgent(WebAgentContext& context)
    : InspectorHeapAgent(context)
    , m_instrumentingAgents(context.instrumentingAgents)
    , m_sendGarbageCollectionEventsTask(makeUniqueRef<SendGarbageCollectionEventsTask>(*this))
{
}

WebHeapAgent::~WebHeapAgent() = default;

void WebHeapAgent::didCreateFrontendAndBackend()
{
    InspectorHeapAgent::didCreateFrontendAndBackend();

    Ref agents = m_instrumentingAgents.get();
    ASSERT(agents->persistentWebHeapAgent() != this);
    agents->setPersistentWebHeapAgent(this);
}

void WebHeapAgent::willDestroyFrontendAndBackend(DisconnectReason reason)
{
    InspectorHeapAgent::willDestroyFrontendAndBackend(reason);

    Ref agents = m_instrumentingAgents.get();
    ASSERT(agents->persistentWebHeapAgent() == this);
    agents->setPersistentWebHeapAgent(nullptr);
}

Inspector::Protocol::ErrorStringOr<void> WebHeapAgent::disable()
{
    m_sendGarbageCollectionEventsTask->reset();

    return InspectorHeapAgent::disable();
}

void WebHeapAgent::mainFrameNavigated()
{
    // The frontend drops all of its heap snapshots when the main frame navigates.
    clearHeapSnapshots();
}

RefPtr<StringImpl> WebHeapAgent::heapSnapshotBuilderOverrideClassName(const JSC::HeapSnapshotBuilder& builder, JSC::JSCell* cell, StringImpl* currentClassName)
{
    if (equal(currentClassName, "HTMLElement"_s)) {
        if (auto* jsElement = dynamicDowncast<JSElement>(cell)) {
            Ref element = jsElement->wrapped();
            if (element->isDefinedCustomElement()) {
                if (RefPtr customElementRegistry = element->customElementRegistry()) {
                    if (RefPtr customElementInterface = customElementRegistry->findInterface(element)) {
                        if (JSC::JSObject* customElementConstructorObject = customElementInterface->constructor()) {
                            if (JSC::JSFunction* customElementConstructorFunction = dynamicDowncast<JSC::JSFunction>(customElementConstructorObject)) {
                                RefPtr<StringImpl> customElementClassName = customElementConstructorFunction->calculatedDisplayName(customElementConstructorFunction->vm());
                                if (customElementClassName)
                                    return customElementClassName;
                            }
                        }
                    }
                }
            }
        }
    }

    return JSC::HeapSnapshotBuilder::Client::heapSnapshotBuilderOverrideClassName(builder, cell, currentClassName);
}

bool WebHeapAgent::heapSnapshotBuilderIsElement(const JSC::HeapSnapshotBuilder&, JSC::JSCell* cell)
{
    return dynamicDowncast<JSNode>(cell);
}

bool WebHeapAgent::canCreateInjectedScript(JSC::JSGlobalObject& globalObject) const
{
    auto* window = dynamicDowncast<JSDOMWindowBase>(globalObject);
    if (!window)
        return true;

    // The access check below uses this window's document as the active document.
    RefPtr localWindow = dynamicDowncast<LocalDOMWindow>(window->wrapped());
    if (!localWindow || !localWindow->document())
        return false;

    // The injected script reaches its global object through the window proxy, which stands for the frame's current
    // window once the frame navigates away.
    Ref currentWindow = window->proxy().wrapped();
    return BindingSecurity::shouldAllowAccessToDOMWindow(&globalObject, currentWindow.get(), DoNotReportSecurityError);
}

void WebHeapAgent::dispatchGarbageCollectedEvent(Inspector::Protocol::Heap::GarbageCollection::Type type, Seconds startTime, Seconds endTime)
{
    // Dispatch the event asynchronously because this method may be
    // called between collection and sweeping and we don't want to
    // create unexpected JavaScript allocations that the Sweeper does
    // not expect to encounter. JavaScript allocations could happen
    // with WebKitLegacy's in process inspector which shares the same
    // VM as the inspected page.

    GarbageCollectionData data = {type, startTime, endTime};
    m_sendGarbageCollectionEventsTask->addGarbageCollection(WTF::move(data));
}

void WebHeapAgent::dispatchGarbageCollectionEventsAfterDelay(Vector<GarbageCollectionData>&& collections)
{
    for (auto& collection : borrow(collections))
        InspectorHeapAgent::dispatchGarbageCollectedEvent(collection.type, collection.startTime, collection.endTime);
}

} // namespace WebCore
