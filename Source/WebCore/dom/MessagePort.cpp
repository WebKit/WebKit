/*
 * Copyright (C) 2008-2026 Apple Inc. All rights reserved.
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

#include "config.h"
#include "MessagePort.h"

#include "ContextDestructionObserverInlines.h"
#include "Document.h"
#include "EventNames.h"
#include "ExceptionOr.h"
#include "JSDOMGlobalObject.h"
#include "JSMessagePort.h"
#include "Logging.h"
#include "MessageEvent.h"
#include "MessagePortChannelProvider.h"
#include "MessagePortDirectDelivery.h"
#include "MessageWithMessagePorts.h"
#include "StructuredSerializeOptions.h"
#include "WebCoreOpaqueRoot.h"
#include "WorkerGlobalScope.h"
#include "WorkerThread.h"
#include <JavaScriptCore/TopExceptionScope.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Lock.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MessagePort);

static Lock allMessagePortsLock;
NODELETE static HashMap<MessagePortIdentifier, ThreadSafeWeakPtr<MessagePort>>& allMessagePorts() WTF_REQUIRES_LOCK(allMessagePortsLock)
{
    static NeverDestroyed<HashMap<MessagePortIdentifier, ThreadSafeWeakPtr<MessagePort>>> map;
    return map;
}

NODELETE static HashMap<MessagePortIdentifier, ScriptExecutionContextIdentifier>& portToContextIdentifier() WTF_REQUIRES_LOCK(allMessagePortsLock)
{
    static NeverDestroyed<HashMap<MessagePortIdentifier, ScriptExecutionContextIdentifier>> map;
    return map;
}

void MessagePort::setMessageHandler(MessageHandler&& messageHandler)
{
    ASSERT(!m_messageHandler);
    m_messageHandler = WTF::move(messageHandler);
    start();
}

bool MessagePort::isMessagePortAliveForTesting(const MessagePortIdentifier& identifier)
{
    Locker locker { allMessagePortsLock };
    return allMessagePorts().contains(identifier);
}

void MessagePort::notifyMessageAvailable(const MessagePortIdentifier& identifier)
{
    std::optional<ScriptExecutionContextIdentifier> scriptExecutionContextIdentifier;
    ThreadSafeWeakPtr<MessagePort> weakPort;
    {
        Locker locker { allMessagePortsLock };
        scriptExecutionContextIdentifier = portToContextIdentifier().getOptional(identifier);
        weakPort = allMessagePorts().get(identifier);
    }
    if (!scriptExecutionContextIdentifier)
        return;

    ScriptExecutionContext::ensureOnContextThread(*scriptExecutionContextIdentifier, [weakPort = WTF::move(weakPort)](auto&) {
        if (RefPtr port = weakPort.get())
            port->messageAvailable();
    });
}

void MessagePort::notifyAllConnectionsClosed()
{
    ASSERT(isMainThread());
    Vector<std::pair<ScriptExecutionContextIdentifier, ThreadSafeWeakPtr<MessagePort>>> entries;
    {
        Locker locker { allMessagePortsLock };
        entries.reserveInitialCapacity(allMessagePorts().size());
        for (auto& [identifier, weakPort] : allMessagePorts()) {
            if (auto contextIdentifier = portToContextIdentifier().getOptional(identifier))
                entries.append({ *contextIdentifier, weakPort });
        }
    }

    for (auto& [contextIdentifier, weakPort] : entries) {
        ScriptExecutionContext::ensureOnContextThread(contextIdentifier, [weakPort = WTF::move(weakPort)](auto&) {
            RefPtr port = weakPort.get();
            if (!port || port->isDetached())
                return;
            // Locally entangled ports deliver without the provider, so they stay usable.
            // lenientDisentangle() gives the provider their channel again if one of them is ever shipped.
            if (port->m_localPartner.get()) {
                port->m_isUnknownToProvider = true;
                return;
            }
            port->m_state = State::Disentangled;
            port->removeDirectEndpoint();
            port->removeAllEventListeners();
        });
    }
}

Ref<MessagePort> MessagePort::create(ScriptExecutionContext& scriptExecutionContext, const MessagePortIdentifier& local, const MessagePortIdentifier& remote)
{
    Ref messagePort = adoptRef(*new MessagePort(scriptExecutionContext, local, remote));
    messagePort->suspendIfNeeded();
    return messagePort;
}

MessagePort::MessagePort(ScriptExecutionContext& scriptExecutionContext, const MessagePortIdentifier& local, const MessagePortIdentifier& remote)
    : ActiveDOMObject(&scriptExecutionContext)
    , m_identifier(local)
    , m_remoteIdentifier(remote)
{
    LOG_WITH_STREAM(MessagePorts, stream << "Created MessagePort "_s << m_identifier.logString() << " ("_s << this << ") in process "_s << (Process::identifier().toUInt64()));

    Locker locker { allMessagePortsLock };
    // We disable threading assertions since the allMessagePorts() is used from multiple threads in a safe way, using a lock.
    allMessagePorts().set(m_identifier, ThreadSafeWeakPtr { *this });
    portToContextIdentifier().set(m_identifier, scriptExecutionContext.identifier());

    if (is<WorkerOrWorkletGlobalScope>(scriptExecutionContext)) {
        MessagePortDirectDelivery::singleton().addPort(m_identifier);
        m_hasDirectEndpoint = true;
    }

    // Make sure the WeakPtrFactory gets initialized eagerly on the thread the MessagePort gets constructed on for thread-safety reasons.
    EventTarget::initializeWeakPtrFactory();

    scriptExecutionContext.createdMessagePort(*this);

    // Don't need to call processMessageWithMessagePortsSoon() here, because the port will not be opened until start() is invoked.
}

MessagePort::~MessagePort()
{
    LOG_WITH_STREAM(MessagePorts, stream << "Destroyed MessagePort "_s << m_identifier.logString() << " ("_s << this << ") in process "_s << (Process::identifier().toUInt64()));

    Locker locker { allMessagePortsLock };

    auto iterator = allMessagePorts().find(m_identifier);
    if (iterator != allMessagePorts().end()) {
        // ThreadSafeWeakPtr::get() returns null as soon as the object has started destruction.
        if (RefPtr messagePort = iterator->value.get(); !messagePort) {
            allMessagePorts().remove(iterator);
            portToContextIdentifier().remove(m_identifier);
        }
    }

    if (!isDetached())
        close();

    if (RefPtr context = scriptExecutionContext())
        context->destroyedMessagePort(*this);
}

void MessagePort::entangle()
{
    protect(MessagePortChannelProvider::fromContext(*protect(scriptExecutionContext())))->entangleLocalPortInThisProcessToRemote(m_identifier, m_remoteIdentifier);
}

ExceptionOr<void> MessagePort::postMessage(JSC::JSGlobalObject& globalObject, JSC::JSValue messageValue, StructuredSerializeOptions&& options)
{
    LOG_WITH_STREAM(MessagePorts, stream << "Attempting to post message to port "_s << m_identifier.logString() << " (to be received by port "_s << m_remoteIdentifier.logString() << ")"_s);

    bool isDoomed = false;
    for (auto& transferable : options.transfer) {
        RefPtr port = JSMessagePort::toWrapped(globalObject.vm(), transferable.get());
        if (!port)
            continue;
        if (port->identifier() == m_identifier)
            return Exception { ExceptionCode::DataCloneError };
        if (port->identifier() == m_remoteIdentifier)
            isDoomed = true;
    }

    Vector<Ref<MessagePort>> ports;
    auto messageData = SerializedScriptValue::create(globalObject, messageValue, WTF::move(options.transfer), ports, SerializationForStorage::No);
    if (messageData.hasException())
        return messageData.releaseException();

    Vector<TransferredMessagePort> transferredPorts;
    if (!ports.isEmpty()) {
        auto disentangleResult = MessagePort::disentanglePorts(WTF::move(ports));
        if (disentangleResult.hasException())
            return disentangleResult.releaseException();
        transferredPorts = disentangleResult.releaseReturnValue();
    }

    if (isDetached() || isDoomed) {
        if (!isDetached())
            protect(scriptExecutionContext())->addConsoleMessage(MessageSource::JS, MessageLevel::Warning, "MessagePort was posted to itself, causing the communication channel to be lost."_s);
        ensureOnMainThread([transferredPorts = WTF::move(transferredPorts)] {
            for (auto& port : transferredPorts)
                MessagePortChannelProvider::singleton().messagePortClosed(port.first);
        });
        return { };
    }
    ASSERT(scriptExecutionContext());

    MessageWithMessagePorts message { messageData.releaseReturnValue(), WTF::move(transferredPorts) };

    LOG_WITH_STREAM(MessagePorts, stream << "Actually posting message to port "_s << m_identifier.logString() << " (to be received by port "_s << m_remoteIdentifier.logString() << ")"_s);

    if (RefPtr partner = m_localPartner) {
        partner->m_localQueue.append(WTF::move(message));
        ++partner->m_newLocalMessages;
        if (partner->isStarted()) {
            queueTaskKeepingObjectAlive(*partner, TaskSource::PostedMessageQueue, [](auto& port) mutable {
                port.dispatchMessages();
            });
        }
        return { };
    }

    Ref provider = MessagePortChannelProvider::fromContext(*protect(scriptExecutionContext()));
    if (!m_hasDirectEndpoint) {
        provider->postMessageToRemote(WTF::move(message), m_remoteIdentifier);
        return { };
    }

    // Once paired, both ports take their messages from MessagePortChannelProvider before their direct ones.
    auto result = MessagePortDirectDelivery::singleton().post(WTF::move(message), m_identifier, m_remoteIdentifier, provider);
    if (result != MessagePortDirectDelivery::PostResult::None)
        notifyMessageAvailable(m_remoteIdentifier);
    if (result == MessagePortDirectDelivery::PostResult::Paired)
        messageAvailable();
    return { };
}

void MessagePort::removeDirectEndpoint()
{
    if (std::exchange(m_hasDirectEndpoint, false))
        MessagePortDirectDelivery::singleton().removePort(m_identifier, m_remoteIdentifier);
}

ExceptionOr<void> MessagePort::postMessage(JSC::JSGlobalObject& globalObject, JSC::JSValue messageValue, Vector<JSC::Strong<JSC::JSObject>>&& transfer)
{
    return postMessage(globalObject, messageValue, StructuredSerializeOptions { WTF::move(transfer) });
}

TransferredMessagePort MessagePort::disentangle()
{
    ASSERT(!isDetached());
    return lenientDisentangle();
}

TransferredMessagePort MessagePort::lenientDisentangle()
{
    m_state = State::Disentangled;

    Ref context = *scriptExecutionContext();
    RefPtr localSibling = m_localPartner;
    if (std::exchange(m_isUnknownToProvider, false)) {
        protect(MessagePortChannelProvider::fromContext(context))->createNewMessagePortChannel(m_identifier, m_remoteIdentifier);
        if (localSibling)
            localSibling->m_isUnknownToProvider = false;
        else {
            // The other port was closed while the provider didn't know the channel.
            ensureOnMainThread([remoteIdentifier = m_remoteIdentifier] {
                MessagePortChannelProvider::singleton().messagePortClosed(remoteIdentifier);
            });
        }
    }
    if (localSibling) {
        localSibling->m_localPartner = nullptr;
        m_localPartner = nullptr;
    }

    // Drain messages before disentanglement:
    auto localMessagesToQueue = std::exchange(m_localQueue, { });
    m_newLocalMessages = 0;
    for (auto& message : localMessagesToQueue)
        protect(MessagePortChannelProvider::fromContext(context))->postMessageToRemote(WTF::move(message), m_identifier);

    removeDirectEndpoint();
    protect(MessagePortChannelProvider::fromContext(context))->messagePortDisentangled(m_identifier);

    // We can't receive any messages or generate any events after this, so remove ourselves from the list of active ports.
    context->destroyedMessagePort(*this);
    context->willDestroyActiveDOMObject(*this);
    context->willDestroyDestructionObserver(*this);

    observeContext(nullptr);

    return { identifier(), remoteIdentifier() };
}

// Invoked to notify us that there are messages available for this port.
// This code may be called from another thread, and so should not call any non-threadsafe APIs (i.e. should not call into the entangled channel or access mutable variables).
void MessagePort::messageAvailable()
{
    // This MessagePort object might be disentangled because the port is being transferred,
    // in which case we'll notify it that messages are available once a new end point is created.
    RefPtr context = scriptExecutionContext();
    if (!context || context->activeDOMObjectsAreSuspended())
        return;

    context->processMessageForPortSoon(m_identifier, [pendingActivity = makePendingActivity(*this)] { });
}

void MessagePort::start()
{
    if (m_state != State::NotStartedYet)
        return;

    ASSERT(scriptExecutionContext());
    m_state = State::Started;

    if (m_localPartner.get() && m_localQueue.isEmpty())
        return;

    protect(scriptExecutionContext())->processMessageForPortSoon(m_identifier, [pendingActivity = makePendingActivity(*this)] { });
}

void MessagePort::close()
{
    if (isDetached())
        return;
    m_state = State::Disentangled;

    m_localQueue.clear();
    m_newLocalMessages = 0;
    if (RefPtr partner = m_localPartner)
        partner->m_localPartner = nullptr;
    m_localPartner = nullptr;

    removeDirectEndpoint();
    ensureOnMainThread([identifier = m_identifier] {
        MessagePortChannelProvider::singleton().messagePortClosed(identifier);
    });

    removeAllEventListeners();
    m_messageHandler = { };
}

void MessagePort::contextDestroyed()
{
    ASSERT(scriptExecutionContext());

    close();
    ActiveDOMObject::contextDestroyed();
}

void MessagePort::dispatchMessages()
{
    ASSERT(m_state != State::NotStartedYet);

    // Messages for contexts that are not fully active get dispatched too, but JSAbstractEventListener::handleEvent() doesn't call handlers for these.
    // The HTML5 spec specifies that any messages sent to a document that is not fully active should be dropped, so this behavior is OK.
    RefPtr context = scriptExecutionContext();
    if (!context || context->activeDOMObjectsAreSuspended() || isDetached())
        return;

    LOG_WITH_STREAM(MessagePorts, stream << "Dispatching messages on MessagePort "_s << m_identifier.logString() << " ("_s << this << ")"_s);
    while (m_newLocalMessages) {
        --m_newLocalMessages;
        queueTaskKeepingObjectAlive(*this, TaskSource::PostedMessageQueue, [](auto& port) {
            LOG_WITH_STREAM(MessagePorts, stream << "Draining one local message on MessagePort "_s << port.m_identifier.logString() << " ("_s << &port << ")"_s);
            port.drainOneLocalMessage();
        });
    }

    // Scheduling message handling on a locally entangled port can cause races if
    // the port is later disentangled:
    if (m_localPartner.get())
        return;

    // Once paired and past its first take from MessagePortChannelProvider, a port gets all its messages directly.
    uint64_t pairingOfTake = 0;
    if (m_hasDirectEndpoint) {
        auto directMessages = MessagePortDirectDelivery::singleton().takeMessages(m_identifier, 0);
        if (directMessages) {
            queueMessageEvents(WTF::move(*directMessages));
            return;
        }
        pairingOfTake = directMessages.error();
    }

    auto messagesTakenHandler = [pendingActivity = makePendingActivity(*this), pairingOfTake](Vector<MessageWithMessagePorts>&& messages, CompletionHandler<void()>&& completionCallback) mutable {
        auto scopeExit = makeScopeExit(WTF::move(completionCallback));

        LOG_WITH_STREAM(MessagePorts, stream << "MessagePort "_s << pendingActivity->object().m_identifier.logString() << " ("_s << &pendingActivity->object() << ") dispatching "_s << messages.size() << " messages"_s);

        Ref port = pendingActivity->object();
        port->queueMessageEvents(WTF::move(messages));
        if (!pairingOfTake)
            return;
        if (auto directMessages = MessagePortDirectDelivery::singleton().takeMessages(port->m_identifier, pairingOfTake))
            port->queueMessageEvents(WTF::move(*directMessages));
    };

    protect(MessagePortChannelProvider::fromContext(*context))->takeAllMessagesForPort(m_identifier, WTF::move(messagesTakenHandler));
}

void MessagePort::queueMessageEvents(Vector<MessageWithMessagePorts>&& messages)
{
    RefPtr context = scriptExecutionContext();
    if (!context || !context->globalObject())
        return;

    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
    auto* globalObject = context->globalObject();
    Ref vm = globalObject->vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    RefPtr workerGlobalScope = dynamicDowncast<WorkerGlobalScope>(*context);
    for (auto& message : messages) {
        // close() in Worker onmessage handler should prevent next message from dispatching.
        if (workerGlobalScope && workerGlobalScope->isClosing())
            return;

        if (m_messageHandler) {
            ASSERT(message.transferredPorts.isEmpty());
            m_messageHandler(*downcast<JSDOMGlobalObject>(globalObject), message.message.releaseNonNull());
            continue;
        }

        auto ports = MessagePort::entanglePorts(*context, WTF::move(message.transferredPorts));
        auto event = MessageEvent::create(*globalObject, message.message.releaseNonNull(), { }, { }, { }, WTF::move(ports));
        if (scope.exception()) [[unlikely]] {
            // Currently, we assume that the only way we can get here is if we have a termination.
            RELEASE_ASSERT(vm->hasPendingTerminationException());
            return;
        }

        // Per specification, each MessagePort object has a task source called the port message queue.
        queueTaskKeepingObjectAlive(*this, TaskSource::PostedMessageQueue, [event = WTF::move(event)](auto& port) {
            port.dispatchEvent(event.event);
        });
    }
}

void MessagePort::drainOneLocalMessage()
{
    RefPtr context = scriptExecutionContext();
    if (!context || !context->globalObject() || context->activeDOMObjectsAreSuspended() || isDetached())
        return;

    ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
    if (auto* workerGlobalScope = dynamicDowncast<WorkerGlobalScope>(*context)) {
        if (workerGlobalScope->isClosing())
            return;
    }

    auto* globalObject = context->globalObject();
    Ref vm = globalObject->vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    auto message = m_localQueue.takeFirst();

    if (m_messageHandler) {
        ASSERT(message.transferredPorts.isEmpty());
        m_messageHandler(*downcast<JSDOMGlobalObject>(globalObject), message.message.releaseNonNull());
        return;
    }

    auto ports = MessagePort::entanglePorts(*context, WTF::move(message.transferredPorts));
    auto event = MessageEvent::create(*globalObject, message.message.releaseNonNull(), { }, { }, { }, WTF::move(ports));
    if (scope.exception()) [[unlikely]] {
        // Currently, we assume that the only way we can get here is if we have a termination.
        RELEASE_ASSERT(vm->hasPendingTerminationException());
        return;
    }
    dispatchEvent(event.event);
}

void MessagePort::dispatchEvent(Event& event)
{
    if (isDetached())
        return;

    if (RefPtr globalScope = dynamicDowncast<WorkerGlobalScope>(scriptExecutionContext())) {
        if (globalScope->isClosing())
            return;
    }

    EventTarget::dispatchEvent(event);
}

// https://html.spec.whatwg.org/multipage/web-messaging.html#ports-and-garbage-collection
bool MessagePort::virtualHasPendingActivity() const
{
    // If the ScriptExecutionContext has been shut down on this object close()'ed, we can GC.
    if (!scriptExecutionContext() || isDetached())
        return false;

    // If this MessagePort has no message or messageerror event listener then there is no point in keeping it alive.
    if (!m_hasMessageOrMessageErrorEventListener)
        return false;

    return true;
}

MessagePort* MessagePort::locallyEntangledPort() const
{
    // FIXME: As the header describes, this is an optional optimization.
    // Even in the new async model we should be able to get it right.
    return nullptr;
}

ExceptionOr<Vector<TransferredMessagePort>> MessagePort::disentanglePorts(Vector<Ref<MessagePort>>&& ports)
{
    if (ports.isEmpty())
        return Vector<TransferredMessagePort> { };

    // Walk the incoming array - if there are any duplicate ports, or null ports or cloned ports, throw an error (per section 8.3.3 of the HTML5 spec).
    HashSet<Ref<MessagePort>> portSet;
    for (auto& port : ports) {
        if (port->isDetached() || !portSet.add(port).isNewEntry)
            return Exception { ExceptionCode::DataCloneError };
    }

    // Passed-in ports passed validity checks, so we can disentangle them.
    return WTF::map(ports, [](auto& port) {
        return port->disentangle();
    });
}

Vector<Ref<MessagePort>> MessagePort::entanglePorts(ScriptExecutionContext& context, Vector<TransferredMessagePort>&& transferredPorts)
{
    LOG_WITH_STREAM(MessagePorts, stream << "Entangling "_s << transferredPorts.size() << " transferred ports to ScriptExecutionContext "_s << context.url().string() << " ("_s << &context << ")"_s);

    if (transferredPorts.isEmpty())
        return { };

    return WTF::map(WTF::move(transferredPorts), [&](auto&& port) -> Ref<MessagePort> {
        return MessagePort::entangle(context, WTF::move(port));
    });
}

Ref<MessagePort> MessagePort::entangle(ScriptExecutionContext& context, TransferredMessagePort&& transferredPort)
{
    Ref port = MessagePort::create(context, transferredPort.first, transferredPort.second);
    port->entangle();
    return port;
}

// FIXME: avoid SUPPRESS_NODELETE with lazyInitialize() - ThreadSafeWeakPtr still unsupported
SUPPRESS_NODELETE void MessagePort::entangleLocally(MessagePort& port1, MessagePort& port2)
{
    ASSERT(port1.scriptExecutionContext() == port2.scriptExecutionContext());
    ASSERT(port2.identifier() == port1.m_remoteIdentifier);
    ASSERT(port1.identifier() == port2.m_remoteIdentifier);
    // Assertions ensure the assignment doesn't violate NODELETE.
    ASSERT(!port1.m_localPartner.get());
    ASSERT(!port2.m_localPartner.get());
    port1.m_localPartner = port2;
    port2.m_localPartner = port1;
}

bool MessagePort::addEventListener(const AtomString& eventType, Ref<EventListener>&& listenerMoveIn, const AddEventListenerOptions& options)
{
    Ref listener = WTF::move(listenerMoveIn);
    if (eventType == eventNames().messageEvent) {
        if (listener->isAttribute())
            start();
        m_hasMessageOrMessageErrorEventListener = true;
    } else if (eventType == eventNames().messageerrorEvent)
        m_hasMessageOrMessageErrorEventListener = true;

    return EventTarget::addEventListener(eventType, WTF::move(listener), options);
}

bool MessagePort::removeEventListener(const AtomString& eventType, EventListener& listener, const EventListenerOptions& options)
{
    bool result = EventTarget::removeEventListener(eventType, listener, options);

    if (!hasEventListeners(eventNames().messageEvent) && !hasEventListeners(eventNames().messageerrorEvent))
        m_hasMessageOrMessageErrorEventListener = false;

    return result;
}

ScriptExecutionContext* MessagePort::scriptExecutionContext() const
{
    return ActiveDOMObject::scriptExecutionContext();
}

WebCoreOpaqueRoot root(MessagePort* port)
{
    return WebCoreOpaqueRoot { port };
}

} // namespace WebCore
