/*
 * Copyright (C) 2009 Google Inc. All rights reserved.
 * Copyright (C) 2009, 2011, 2012, 2016, 2022 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#if ENABLE(NOTIFICATIONS)

#include "Notification.h"

#include "ContextDestructionObserverInlines.h"
#include "DedicatedWorkerGlobalScope.h"
#include "Document.h"
#include "DocumentEventLoop.h"
#include "DocumentSecurityOrigin.h"
#include "Event.h"
#include "EventNames.h"
#include "FrameDestructionObserverInlines.h"
#include "JSDOMConvertEnumeration.h"
#include "JSDOMConvertStrings.h"
#include "JSDOMPromiseDeferred.h"
#include "LocalDOMWindow.h"
#include "MessagePort.h"
#include "NotificationClient.h"
#include "NotificationData.h"
#include "NotificationEvent.h"
#include "NotificationPayload.h"
#include "NotificationPermissionCallback.h"
#include "NotificationResourcesLoader.h"
#include "ServiceWorkerGlobalScope.h"
#include "WindowEventLoop.h"
#include "WindowFocusAllowedIndicator.h"
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/JSONObject.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(Notification);

static Lock nonPersistentNotificationMapLock;
NODELETE static HashMap<WTF::UUID, WeakRef<Notification, WeakPtrImplWithEventTargetData>>& nonPersistentNotificationMap() WTF_REQUIRES_LOCK(nonPersistentNotificationMapLock)
{
    static NeverDestroyed<HashMap<WTF::UUID, WeakRef<Notification, WeakPtrImplWithEventTargetData>>> map;
    return map;
}

static Seconds s_persistentNotificationMinimumLifetime { silentPushTimeoutForProduction };

void Notification::setOverridePersistentNotificationMinimumLifetime(Seconds lifetime)
{
    s_persistentNotificationMinimumLifetime = lifetime;
}

static void addNotificationToMapIfNecessary(Notification& notification)
{
    if (notification.isPersistent())
        return;

    Locker locker { nonPersistentNotificationMapLock };
    ASSERT(!nonPersistentNotificationMap().contains(notification.identifier()));
    nonPersistentNotificationMap().add(notification.identifier(), notification);
}

static ExceptionOr<Ref<SerializedScriptValue>> createSerializedScriptValue(ScriptExecutionContext& context, JSC::JSValue value)
{
    auto globalObject = context.globalObject();
    if (!globalObject)
        return Exception { ExceptionCode::TypeError, "Notification cannot be created without a global object"_s };

    Vector<Ref<MessagePort>> dummyPorts;
    return SerializedScriptValue::create(*globalObject, value, { }, dummyPorts, SerializationForStorage::Yes);
}

ExceptionOr<Ref<Notification>> Notification::create(ScriptExecutionContext& context, String&& title, Options&& options)
{
    if (context.isServiceWorkerGlobalScope())
        return Exception { ExceptionCode::TypeError, "Notification cannot be directly created in a ServiceWorkerGlobalScope"_s };

    auto dataResult = createSerializedScriptValue(context, options.data);
    if (dataResult.hasException())
        return dataResult.releaseException();

    auto notification = adoptRef(*new Notification(context, WTF::UUID::createVersion4(), WTF::move(title), WTF::move(options), dataResult.releaseReturnValue()));
    notification->suspendIfNeeded();
    addNotificationToMapIfNecessary(notification);
    notification->showSoon();
    return notification;
}

ExceptionOr<Ref<Notification>> Notification::createForServiceWorker(ScriptExecutionContext& context, String&& title, Options&& options, const URL& serviceWorkerRegistrationURL)
{
    auto dataResult = createSerializedScriptValue(context, options.data);
    if (dataResult.hasException())
        return dataResult.releaseException();

    auto notification = adoptRef(*new Notification(context, WTF::UUID::createVersion4(), WTF::move(title), WTF::move(options), dataResult.releaseReturnValue()));
    notification->m_serviceWorkerRegistrationURL = serviceWorkerRegistrationURL;
    notification->suspendIfNeeded();
    addNotificationToMapIfNecessary(notification);
    return notification;
}

Ref<Notification> Notification::create(ScriptExecutionContext& context, NotificationData&& data)
{
#if ENABLE(DECLARATIVE_WEB_PUSH)
    Options options { data.direction, WTF::move(data.language), WTF::move(data.body), data.navigateURL.string(), WTF::move(data.tag), WTF::move(data.iconURL), data.silent, JSC::jsNull() };
#else
    Options options { data.direction, WTF::move(data.language), WTF::move(data.body), WTF::move(data.tag), WTF::move(data.iconURL), data.silent, JSC::jsNull() };
#endif
    auto notification = adoptRef(*new Notification(context, data.notificationID, WTF::move(data.title), WTF::move(options), SerializedScriptValue::createFromWireBytes(WTF::move(data.data))));
    notification->suspendIfNeeded();
    notification->m_serviceWorkerRegistrationURL = WTF::move(data.serviceWorkerRegistrationURL);
    if (data.creationTime)
        notification->m_creationTime = data.creationTime;
    addNotificationToMapIfNecessary(notification);
    return notification;
}

Ref<Notification> Notification::create(ScriptExecutionContext& context, const URL& registrationURL, const NotificationPayload& payload)
{
    Options options;
    if (payload.options) {
#if ENABLE(DECLARATIVE_WEB_PUSH)
        options = { payload.options->dir, payload.options->lang, payload.options->body, payload.defaultActionURL.string(), payload.options->tag, payload.options->icon, payload.options->silent, JSC::jsNull() };
#else
        options = { payload.options->dir, payload.options->lang, payload.options->body, payload.options->tag, payload.options->icon, payload.options->silent, JSC::jsNull() };
#endif
    }

    RefPtr<SerializedScriptValue> dataScriptValue;
    if (payload.options && !payload.options->dataJSONString.isEmpty() && context.globalObject()) {
        JSC::JSLockHolder lock(context.globalObject());
        auto value = JSONParse(context.globalObject(), payload.options->dataJSONString);
        dataScriptValue = SerializedScriptValue::convert(*context.globalObject(), value);
    }

    if (!dataScriptValue)
        dataScriptValue = SerializedScriptValue::nullValue();

    auto notification = adoptRef(*new Notification(context, WTF::UUID::createVersion4(), payload.title, WTF::move(options), dataScriptValue.releaseNonNull()));

    notification->suspendIfNeeded();
    notification->m_serviceWorkerRegistrationURL = registrationURL;
    addNotificationToMapIfNecessary(notification);
    return notification;
}

Notification::Notification(ScriptExecutionContext& context, WTF::UUID identifier, const String& title, Options&& options, Ref<SerializedScriptValue>&& dataForBindings)
    : ActiveDOMObject(&context)
    , m_identifier(identifier)
    , m_title(title.isolatedCopy())
    , m_direction(options.dir)
    , m_lang(WTF::move(options.lang).isolatedCopy())
    , m_body(WTF::move(options.body).isolatedCopy())
    , m_tag(WTF::move(options.tag).isolatedCopy())
    , m_dataForBindings(WTF::move(dataForBindings))
    , m_silent(options.silent)
    , m_state(Idle)
    , m_creationTime(WallTime::now())
{
    if (context.isDocument())
        m_notificationSource = NotificationSource::Document;
    else if (context.isServiceWorkerGlobalScope())
        m_notificationSource = NotificationSource::ServiceWorker;
    else if (is<DedicatedWorkerGlobalScope>(context))
        m_notificationSource = NotificationSource::DedicatedWorker;
    else
        RELEASE_ASSERT_NOT_REACHED();

#if ENABLE(DECLARATIVE_WEB_PUSH)
    if (!options.navigate.isEmpty()) {
        auto navigate = context.parseURL(WTF::move(options.navigate).isolatedCopy());
        if (navigate.isValid())
            m_navigate = WTF::move(navigate);
    }
#endif

    if (!options.icon.isEmpty()) {
        auto iconURL = context.parseURL(WTF::move(options.icon).isolatedCopy());
        if (iconURL.isValid())
            m_icon = iconURL;
    }
}

Notification::~Notification()
{
    if (!isPersistent()) {
        Locker locker { nonPersistentNotificationMapLock };
        ASSERT(nonPersistentNotificationMap().get(identifier()) == this);
        nonPersistentNotificationMap().remove(identifier());
    }

    stopResourcesLoader();
}

void Notification::stopResourcesLoader()
{
    if (!m_resourcesLoader)
        return;

    m_resourcesLoader->stop();
    ASSERT(!m_resourcesLoader);
}

void Notification::showSoon()
{
    queueTaskKeepingObjectAlive(*this, TaskSource::UserInteraction, [](auto& notification) {
        notification.show();
    });
}

void Notification::markAsShown()
{
    m_state = Showing;
}

void Notification::show(CompletionHandler<void()>&& callback)
{
    CompletionHandlerCallingScope scope { WTF::move(callback) };

    // prevent double-showing
    if (m_state != Idle)
        return;

    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    auto* client = context->notificationClient();
    if (!client)
        return;

    if (client->checkPermission(context.get()) != Permission::Granted) {
        switch (m_notificationSource) {
        case NotificationSource::DedicatedWorker:
        case NotificationSource::Document:
            dispatchErrorEvent();
            break;
        case NotificationSource::ServiceWorker:
            // We did a permission check when ServiceWorkerRegistration::showNotification() was called.
            // If permission has since been revoked, then silently failing here is expected behavior.
            break;
        }
        return;
    }

    // Wait for any fetches to complete and notification's image resource, icon resource, and badge resource to be set (if any),
    // as well as the icon resources for the notification's actions (if any).
    m_resourcesLoader = makeUnique<NotificationResourcesLoader>(*this);
    m_resourcesLoader->start([this, protectedThis = Ref { *this }, client, callback = scope.release()](RefPtr<NotificationResources>&& resources) mutable {
        CompletionHandlerCallingScope scope { WTF::move(callback) };

        RefPtr context = scriptExecutionContext();

        m_resources = WTF::move(resources);
        if (m_state == Idle && context && client->show(*context, data(), this->resources(), scope.release()))
            m_state = Showing;
        m_resourcesLoader = nullptr;
    });
}

void Notification::close()
{
    switch (m_state) {
    case Idle:
        stopResourcesLoader();
        break;
    case Showing:
        if (isPersistent() && WallTime::now() - m_creationTime < s_persistentNotificationMinimumLifetime) {
            if (RefPtr context = scriptExecutionContext())
                context->addConsoleMessage(MessageSource::Security, MessageLevel::Error, "Persistent notifications cannot be closed shortly after they are shown."_s);
            return;
        }
        if (auto* client = clientFromContext())
            client->cancel(data());
        break;
    case Closed:
        break;
    }
}

NotificationClient* Notification::clientFromContext()
{
    if (RefPtr context = scriptExecutionContext())
        return context->notificationClient();
    return nullptr;
}

void Notification::stop()
{
    ActiveDOMObject::stop();

    stopResourcesLoader();

    if (!m_serviceWorkerRegistrationURL.isNull())
        return;

    if (auto* client = clientFromContext())
        client->notificationObjectDestroyed(data());
}

void Notification::suspend(ReasonForSuspension)
{
    close();
}

void Notification::finalize()
{
    if (m_state == Closed)
        return;
    m_state = Closed;
}

void Notification::dispatchShowEvent()
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
    ASSERT(!isPersistent());

    if (m_notificationSource == NotificationSource::ServiceWorker)
        return;

    queueTaskToDispatchEvent(*this, TaskSource::UserInteraction, Event::create(eventNames().showEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

void Notification::dispatchClickEvent()
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
    ASSERT(m_notificationSource != NotificationSource::ServiceWorker);
    ASSERT(!isPersistent());

    queueTaskKeepingObjectAlive(*this, TaskSource::UserInteraction, [](auto& notification) {
        WindowFocusAllowedIndicator windowFocusAllowed;
        notification.dispatchEvent(Event::create(eventNames().clickEvent, Event::CanBubble::No, Event::IsCancelable::No));
    });
}

void Notification::dispatchCloseEvent()
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
    ASSERT(m_notificationSource != NotificationSource::ServiceWorker);
    ASSERT(!isPersistent());

    queueTaskToDispatchEvent(*this, TaskSource::UserInteraction, Event::create(eventNames().closeEvent, Event::CanBubble::No, Event::IsCancelable::No));
    finalize();
}

void Notification::dispatchErrorEvent()
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
    ASSERT(m_notificationSource != NotificationSource::ServiceWorker);
    ASSERT(!isPersistent());

    queueTaskToDispatchEvent(*this, TaskSource::UserInteraction, Event::create(eventNames().errorEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

JSC::JSValue Notification::dataForBindings(JSC::JSGlobalObject& globalObject)
{
    return m_dataForBindings->deserialize(globalObject, &globalObject, SerializationErrorMode::NonThrowing);
}

auto Notification::permission(ScriptExecutionContext& context) -> Permission
{
    auto* client = context.notificationClient();
    if (!client)
        return Permission::Default;

    if (!context.isSecureContext())
        return Permission::Denied;

    return client->checkPermission(&context);
}

void Notification::requestPermission(Document& document, RefPtr<NotificationPermissionCallback>&& callback, Ref<DeferredPromise>&& promise)
{
    auto resolvePromiseAndCallback = [document = protect(document), callback = WTF::move(callback), promise = WTF::move(promise)](Permission permission) mutable {
        protect(document->eventLoopTaskGroup())->queueTask(TaskSource::DOMManipulation, [callback = WTF::move(callback), promise = WTF::move(promise), permission] mutable {
            if (callback)
                callback->invoke(permission);
            promise->resolve<IDLEnumeration<NotificationPermission>>(permission);
        });
    };

    auto* client = static_cast<ScriptExecutionContext&>(document).notificationClient();
    if (!client)
        return resolvePromiseAndCallback(Permission::Denied);

    if (!document.isSecureContext()) {
        document.addConsoleMessage(MessageSource::Security, MessageLevel::Error, "The Notification permission may only be requested in a secure context."_s);
        return resolvePromiseAndCallback(Permission::Denied);
    }

    if (!document.isSameOriginAsTopDocument()) {
        document.addConsoleMessage(MessageSource::Security, MessageLevel::Error, "The Notification permission may only be requested in a browsing context with the same security origin as the top level browsing context."_s);
        return resolvePromiseAndCallback(Permission::Denied);
    }

    RefPtr frame = document.frame();
    RefPtr window = frame ? frame->window() : nullptr;
    if (!window || !window->consumeTransientActivation()) {
        document.addConsoleMessage(MessageSource::Security, MessageLevel::Error, "Notification prompting can only be done from a user gesture."_s);
        return resolvePromiseAndCallback(Permission::Denied);
    }

    client->requestPermission(document, WTF::move(resolvePromiseAndCallback));
}

void Notification::eventListenersDidChange()
{
    m_hasRelevantEventListener = hasEventListeners(eventNames().auxclickEvent)
        || hasEventListeners(eventNames().clickEvent)
        || hasEventListeners(eventNames().closeEvent)
        || hasEventListeners(eventNames().errorEvent)
        || hasEventListeners(eventNames().showEvent);
}

// A Notification object must not be garbage collected while the list of notifications contains its corresponding
// notification and it has an event listener whose type is click, show, close, or error.
// See https://notifications.spec.whatwg.org/#garbage-collection
bool Notification::virtualHasPendingActivity() const
{
    return m_state == Showing && m_hasRelevantEventListener;
}

NotificationData Notification::data() const
{
    Ref context = *scriptExecutionContext();
    auto sessionID = context->sessionID();
    RELEASE_ASSERT(sessionID);

    return {
#if ENABLE(DECLARATIVE_WEB_PUSH)
        m_navigate,
#else
        { },
#endif
        m_title,
        m_body,
        m_icon.string(),
        m_tag,
        m_lang,
        m_direction,
        protect(context->securityOrigin())->toString(),
        m_serviceWorkerRegistrationURL,
        identifier(),
        context->identifier(),
        *sessionID,
        m_creationTime,
        m_dataForBindings->wireBytes(),
        m_silent
    };
}

ScriptExecutionContext* Notification::scriptExecutionContext() const
{
    return ActiveDOMObject::scriptExecutionContext();
}

void Notification::ensureOnNotificationThread(ScriptExecutionContextIdentifier contextIdentifier, WTF::UUID notificationIdentifier, Function<void(Notification*)>&& task)
{
    ScriptExecutionContext::ensureOnContextThread(contextIdentifier, [notificationIdentifier = notificationIdentifier, task = WTF::move(task)](auto&) mutable {
        RefPtr<Notification> notification;
        {
            Locker locker { nonPersistentNotificationMapLock };
            notification = nonPersistentNotificationMap().get(notificationIdentifier);
        }
        task(notification.get());
    });
}

void Notification::ensureOnNotificationThread(const NotificationData& notification, Function<void(Notification*)>&& task)
{
    RELEASE_ASSERT(notification.contextIdentifier);
    ensureOnNotificationThread(*notification.contextIdentifier, notification.notificationID, WTF::move(task));
}

} // namespace WebCore

#endif // ENABLE(NOTIFICATIONS)
