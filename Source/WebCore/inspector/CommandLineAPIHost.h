/*
 * Copyright (C) 2007, 2013 Apple Inc. All rights reserved.
 * Copyright (C) 2009 Google Inc. All rights reserved.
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

#pragma once

#include <JavaScriptCore/PerGlobalObjectWrapperWorld.h>
#include <WebCore/InstrumentingAgents.h>
#include <memory>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace JSC {
class JSValue;
}

namespace WebCore {

class Database;
class EventTarget;
class JSDOMGlobalObject;
class Node;
class Storage;

#if ENABLE(WEB_RTC)
class RTCLogsCallback;
#endif

struct EventListenerInfo;

class CommandLineAPIHost : public RefCounted<CommandLineAPIHost>, public CanMakeWeakPtr<CommandLineAPIHost> {
public:
    class InspectedObjectSlot;

    NODELETE static Ref<CommandLineAPIHost> create(Ref<InspectedObjectSlot>&&, InstrumentingAgents*);
    ~CommandLineAPIHost() = default;

    void copyText(const String& text);

    class InspectableObject {
        WTF_MAKE_TZONE_ALLOCATED(InspectableObject);
    public:
        virtual JSC::JSValue get(JSC::JSGlobalObject&);
        virtual ~InspectableObject() = default;
    };

    // Holds $0. Under Site Isolation, a page and the frame targets of its frames in this process share one slot,
    // as there is one $0 per page without Site Isolation.
    class InspectedObjectSlot : public RefCounted<InspectedObjectSlot> {
        WTF_MAKE_TZONE_ALLOCATED(InspectedObjectSlot);
    public:
        static Ref<InspectedObjectSlot> create();

        InspectableObject& object() const LIFETIME_BOUND { return *m_object; }
        void setObject(std::unique_ptr<InspectableObject>&&, CommandLineAPIHost& setter);
        // Does nothing if another connected host set the object, so that a clear can't undo a selection made
        // through another target that shares this slot, whichever command arrives first.
        void clearObject(CommandLineAPIHost& clearer);
        void reset();

        // Counts the injected script managers that have a frontend, and resets when the last one goes away, so
        // that the slot doesn't keep the inspected node alive. A host that loses its frontend stops protecting the
        // object from clearObject().
        void addClient();
        void removeClient(CommandLineAPIHost*);

    private:
        InspectedObjectSlot();

        std::unique_ptr<InspectableObject> m_object;
        WeakPtr<CommandLineAPIHost> m_setter;
        unsigned m_clientCount { 0 };
    };

    void addInspectedObject(std::unique_ptr<InspectableObject>);
    // Makes $0 evaluate to null, as for a node that the evaluating context cannot access.
    void clearInspectedObject();
    JSC::JSValue inspectedObject(JSC::JSGlobalObject&);
    bool inspect(JSC::JSGlobalObject&, JSC::JSValue objectToInspect, JSC::JSValue hints);
    bool inspectNode(JSC::JSGlobalObject&, Node&);

    struct ListenerEntry {
        JSC::Strong<JSC::JSObject> listener;
        bool useCapture;
        bool passive;
        bool once;
    };

    using EventListenersRecord = Vector<KeyValuePair<String, Vector<ListenerEntry>>>;
    EventListenersRecord getEventListeners(JSC::JSGlobalObject&, EventTarget&);

#if ENABLE(WEB_RTC)
    void gatherRTCLogs(JSC::JSGlobalObject&, RefPtr<RTCLogsCallback>&&);
#endif

    String storageId(Storage&);

    JSC::JSValue wrapper(JSC::JSGlobalObject*, JSDOMGlobalObject*);
    void removeWrapper(JSC::JSGlobalObject*);
    void clearAllWrappers();

private:
    CommandLineAPIHost(Ref<InspectedObjectSlot>&&, InstrumentingAgents*);

    const Ref<InspectedObjectSlot> m_inspectedObjectSlot;
    WeakPtr<InstrumentingAgents> m_instrumentingAgents;
    Inspector::PerGlobalObjectWrapperWorld m_wrappers;
};

} // namespace WebCore
