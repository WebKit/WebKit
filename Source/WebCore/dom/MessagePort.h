/*
 * Copyright (C) 2008 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/EventTarget.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/MessagePortChannel.h>
#include <WebCore/MessagePortIdentifier.h>
#include <WebCore/MessageWithMessagePorts.h>
#include <wtf/Deque.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/WeakPtr.h>

namespace JSC {
class CallFrame;
class JSGlobalObject;
class JSObject;
class JSValue;
}

namespace WebCore {

class JSDOMGlobalObject;
class LocalFrame;
class MessagePortDirectDelivery;
enum class MessagePortRemovalReason : bool;
class SerializedScriptValue;
class WebCoreOpaqueRoot;

struct StructuredSerializeOptions;

template<typename> class ExceptionOr;

class MessagePort final : public ActiveDOMObject, public EventTarget, public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<MessagePort> {
    WTF_MAKE_NONCOPYABLE(MessagePort);
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(MessagePort, WEBCORE_EXPORT);
public:
    static Ref<MessagePort> create(ScriptExecutionContext&, const MessagePortIdentifier& local, const MessagePortIdentifier& remote);
    WEBCORE_EXPORT virtual ~MessagePort();

    // ActiveDOMObject.
    void ref() const final { ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr::ref(); }
    void deref() const final { ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr::deref(); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    ExceptionOr<void> postMessage(JSC::JSGlobalObject&, JSC::JSValue message, StructuredSerializeOptions&&);
    ExceptionOr<void> postMessage(JSC::JSGlobalObject&, JSC::JSValue message, Vector<JSC::Strong<JSC::JSObject>>&&);

    void start();
    void close();
    void entangle();

    using MessageHandler = Function<void(JSDOMGlobalObject&, SerializedScriptValue&)>;
    void setMessageHandler(MessageHandler&&);

    // Returns nullptr if the passed-in vector is empty.
    static ExceptionOr<Vector<TransferredMessagePort>> disentanglePorts(Vector<Ref<MessagePort>>&&);
    static Vector<Ref<MessagePort>> entanglePorts(ScriptExecutionContext&, Vector<TransferredMessagePort>&&);

    NODELETE WEBCORE_EXPORT static bool isMessagePortAliveForTesting(const MessagePortIdentifier&);
    WEBCORE_EXPORT static void notifyMessageAvailable(const MessagePortIdentifier&);
    WEBCORE_EXPORT static void notifyAllConnectionsClosed();
#if ASSERT_ENABLED
    // Such a port must not get messages through MessagePortChannelProvider.
    WEBCORE_EXPORT static bool takesOnlyDirectMessages(const MessagePortIdentifier&);
#endif

    WEBCORE_EXPORT void messageAvailable();
    bool isStarted() const { return m_state == State::Started; }
    bool isDetached() const { return m_state == State::Disentangled; }

    void dispatchMessages();

    // Returns null if there is no entangled port, or if the entangled port is run by a different thread.
    // This is used solely to enable a GC optimization. Some platforms may not be able to determine ownership
    // of the remote port (since it may live cross-process) - those platforms may always return null.
    NODELETE MessagePort* locallyEntangledPort() const;

    const MessagePortIdentifier& identifier() const LIFETIME_BOUND { return m_identifier; }
    const MessagePortIdentifier& remoteIdentifier() const LIFETIME_BOUND { return m_remoteIdentifier; }

    // EventTarget.
    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::MessagePort; }
    ScriptExecutionContext* scriptExecutionContext() const final;
    void refEventTarget() final { ref(); }
    void derefEventTarget() final { deref(); }

    void dispatchEvent(Event&) final;

    TransferredMessagePort disentangle();
    // FIXME: remove lenientDisentangle() after fixing its call sites - it only exists to
    // avoid tripping an assert when trying to disentangle an already closed port
    TransferredMessagePort lenientDisentangle();
    static Ref<MessagePort> entangle(ScriptExecutionContext&, TransferredMessagePort&&);

    // Short-circuits message delivery for same-context ports. Should only be used for
    // ports that have never been shippped, to avoid potential message reordering.
    NODELETE static void entangleLocally(MessagePort&, MessagePort&);

private:
    MessagePort(ScriptExecutionContext&, const MessagePortIdentifier& local, const MessagePortIdentifier& remote);

    bool addEventListener(const AtomString& eventType, Ref<EventListener>&&, const AddEventListenerOptions&) final;
    using EventTarget::addEventListener;
    bool removeEventListener(const AtomString& eventType, EventListener&, const EventListenerOptions&) final;
    void drainOneLocalMessage();
    void unregister();
    void queueMessageEvents(Vector<MessageWithMessagePorts>&&);

    void removeDirectDelivery(MessagePortRemovalReason);

    // ActiveDOMObject.
    void contextDestroyed() final;
    void stop() final { close(); }
    bool virtualHasPendingActivity() const final;

    // A port starts out its life entangled, and remains entangled until it is closed or transferred.
    // The spec implies an intermediate "detached, still entangled" state while the port is
    // in flight, but we don't do this - the original port is disentangled immediately when sent,
    // and the channel is re-attached later, upon reception, to the new port. See https://github.com/whatwg/html/issues/12490
    enum class State : uint8_t { NotStartedYet, Started, Disentangled };
    State m_state { State::NotStartedYet };
    bool m_hasMessageOrMessageErrorEventListener { false };
    // Set when the provider lost its record of this port's channel while the port was entangled locally.
    bool m_isUnknownToProvider { false };
    bool m_isRegistered { true };

    MessagePortIdentifier m_identifier;
    MessagePortIdentifier m_remoteIdentifier;

    MessageHandler m_messageHandler;
    Deque<MessageWithMessagePorts> m_localQueue;
    ThreadSafeWeakPtr<MessagePort> m_localPartner;
    unsigned m_newLocalMessages { 0 };
    RefPtr<MessagePortDirectDelivery> m_directDelivery;
};

NODELETE WebCoreOpaqueRoot root(MessagePort*);

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENTTARGET(MessagePort)
