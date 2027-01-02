/*
 * Copyright (C) 2025 Igalia S.L. All rights reserved.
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
#include "BidiSessionAgent.h"

#include <wtf/text/TextStream.h>

#if ENABLE(WEBDRIVER_BIDI)

#include "BidiEventNames.h"
#include "BidiScriptAgent.h"
#include "Logging.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProcessor.h"
#include "WebDriverBidiProtocolObjects.h"
#include "WebPageProxy.h"
#include <wtf/Borrow.h>
#include <wtf/HashSet.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UUID.h>

namespace WebKit {

using namespace Inspector;

template<typename Module>
static consteval bool hasValidEventNames()
{
    if (Module::s_name.isEmpty() || Module::s_eventNames.empty())
        return false;

    for (auto eventName : Module::s_eventNames) {
        if (eventName.length() <= Module::s_name.length() + 1)
            return false;
        for (size_t index = 0; index < Module::s_name.length(); ++index) {
            if (eventName[index] != Module::s_name[index])
                return false;
        }
        if (eventName[Module::s_name.length()] != '.')
            return false;
    }

    return true;
}

static_assert(hasValidEventNames<BidiEventNames::BrowsingContext::Module>(), "Every browsingContext event name must belong to its module");
static_assert(hasValidEventNames<BidiEventNames::Input::Module>(), "Every input event name must belong to its module");
static_assert(hasValidEventNames<BidiEventNames::Log::Module>(), "Every log event name must belong to its module");
static_assert(hasValidEventNames<BidiEventNames::Network::Module>(), "Every network event name must belong to its module");
static_assert(hasValidEventNames<BidiEventNames::Script::Module>(), "Every script event name must belong to its module");

template<typename Module>
static bool addExpandedEventNamesForModule(const String& requestedName, HashSet<AtomString>& eventNames)
{
    if (requestedName == Module::s_name) {
        for (auto eventName : Module::s_eventNames)
            eventNames.add(AtomString { eventName });
        return true;
    }

    for (auto eventName : Module::s_eventNames) {
        if (requestedName == eventName) {
            eventNames.add(AtomString { eventName });
            return true;
        }
    }

    return false;
}

static bool addExpandedEventNames(const String& requestedName, HashSet<AtomString>& eventNames)
{
    return addExpandedEventNamesForModule<BidiEventNames::BrowsingContext::Module>(requestedName, eventNames)
        || addExpandedEventNamesForModule<BidiEventNames::Input::Module>(requestedName, eventNames)
        || addExpandedEventNamesForModule<BidiEventNames::Log::Module>(requestedName, eventNames)
        || addExpandedEventNamesForModule<BidiEventNames::Network::Module>(requestedName, eventNames)
        || addExpandedEventNamesForModule<BidiEventNames::Script::Module>(requestedName, eventNames);
}

static bool shouldReplayRealmCreatedEvents(const HashSet<AtomString>& events)
{
    return events.contains(AtomString { BidiEventNames::Script::RealmCreated });
}

static bool subscriptionMatchesScope(const BidiEventSubscription& subscription, const HashSet<RefPtr<StringImpl>>& browsingContexts)
{
    if (subscription.isGlobal())
        return true;

    for (const auto& browsingContext : browsingContexts) {
        if (subscription.browsingContextIDs.contains(browsingContext))
            return true;
    }

    return false;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiSessionAgent);

BidiSessionAgent::BidiSessionAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_sessionDomainDispatcher(BidiSessionBackendDispatcher::create(backendDispatcher, this))
{
}

BidiSessionAgent::~BidiSessionAgent() = default;

void BidiSessionAgent::subscribe(Ref<JSON::Array>&& eventsMoveIn, RefPtr<JSON::Array>&& contextsMoveIn, RefPtr<JSON::Array>&& userContexts, Inspector::CommandCallback<Inspector::Protocol::BidiSession::SubscriptionID>&& callback)
{
    const Ref events = WTF::move(eventsMoveIn);
    const RefPtr contexts = WTF::move(contextsMoveIn);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!events->length(), InvalidParameter, "At least one event name must be provided."_s);

    String subscriptionID = WTF::createVersion4UUIDString();

    HashSet<AtomString> atomEventNames;
    for (const auto& event : events.get()) {
        String eventName = event->asString();

        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(eventName.isEmpty(), InvalidParameter, "Event name must be a valid string."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!addExpandedEventNames(eventName, atomEventNames), InvalidParameter, "Unknown event or module name."_s);
    }

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(contexts && userContexts, InvalidParameter, "Contexts and user contexts cannot be used together."_s);

    if (userContexts) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!userContexts->length(), InvalidParameter, "At least one user context must be provided."_s);

        RefPtr session = m_session;
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

        for (Ref userContextValue : *userContexts) {
            RefPtr<StringImpl> userContext;
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!userContextValue->asString(userContext), InvalidParameter, "User context must be a valid string."_s);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session->isValidUserContext(userContext.get()), NoSuchUserContext);
        }
    }

    // FIXME: Support by-userContext subscriptions
    // https://webkit.org/b/309502
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(userContexts && userContexts->length(), NotImplemented, "Subscriptions by userContext are not supported yet."_s);

    HashSet<RefPtr<StringImpl>> browsingContextIDs;
    if (contexts) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!contexts->length(), InvalidParameter, "At least one browsing context must be provided."_s);

        RefPtr session = m_session;
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

        for (const auto& context : *contexts) {
            String browsingContext = context->asString();
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(browsingContext.isEmpty(), InvalidParameter, "Browsing context must be a valid non-empty string."_s);

            auto pageAndFrameHandles = session->extractBrowsingContextHandles(browsingContext.impl());
            ASYNC_FAIL_IF_UNEXPECTED_RESULT(pageAndFrameHandles);

            browsingContextIDs.add(WTF::move(pageAndFrameHandles.value().first));
        }
    }

    LOG_WITH_STREAM(Automation, stream << "BidiSessionAgent::subscribe: adding subscriptionID="_s << subscriptionID << ", events="_s << events->toJSONString());
    m_eventSubscriptions.add(subscriptionID, BidiEventSubscription { subscriptionID, WTF::move(atomEventNames), WTF::move(browsingContextIDs), { } });
    m_knownSubscriptionIDs.add(subscriptionID);
    subscriptionsDidChange();

    if (shouldReplayRealmCreatedEvents(m_eventSubscriptions.get(subscriptionID).events)) {
        RefPtr session = m_session;
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);
        session->bidiProcessor().scriptAgent().emitEventsForActiveRealms(m_eventSubscriptions.get(subscriptionID).browsingContextIDs);
    }

    callback({ subscriptionID.releaseImpl() });
}

void BidiSessionAgent::unsubscribeByEventName(RefPtr<JSON::Array>&& eventsMoveIn, Inspector::CommandCallback<void>&& callback)
{
    const RefPtr events = WTF::move(eventsMoveIn);
IGNORE_GCC_WARNINGS_BEGIN("format-overflow")
    LOG_WITH_STREAM(Automation, stream << "BidiSessionAgent::unsubscribeByEventName: events="_s << (events ? events->toJSONString() : "null"_s));
IGNORE_GCC_WARNINGS_END

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!events || !events->length(), InvalidParameter, "At least one event name must be provided."_s);

    HashMap<String, BidiEventSubscription> subscriptionsToKeep;
    HashSet<String> matchedEvents;
    HashSet<AtomString> eventNames;
    for (const auto& event : *events) {
        String eventName = event->asString();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(eventName.isEmpty(), InvalidParameter, "Event name must be a valid non-empty string."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!addExpandedEventNames(eventName, eventNames), InvalidParameter, "Unknown event or module name."_s);
    }

    // https://w3c.github.io/webdriver-bidi/#command-session-unsubscribe
    // Unsubscribing by event name only removes events from global subscriptions. Subscriptions
    // to specific browsing contexts or user contexts can only be removed by their ID.
    for (const auto& subscription : borrow(m_eventSubscriptions)) {
        auto commonEventNames = eventNames.intersectionWith(subscription.value.events);
        if (commonEventNames.isEmpty() || !subscription.value.isGlobal()) {
            subscriptionsToKeep.add(subscription.value.id, subscription.value);
            continue;
        }

        auto currentSubscriptionEventNames = subscription.value.events;
        for (const auto& eventName : commonEventNames) {
            matchedEvents.add(eventName);
            currentSubscriptionEventNames.remove(eventName);
        }
        if (!currentSubscriptionEventNames.isEmpty()) {
            auto clonedSubscription = subscription.value;
            clonedSubscription.events = currentSubscriptionEventNames;
            subscriptionsToKeep.add(clonedSubscription.id, WTF::move(clonedSubscription));
        }
    }

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(matchedEvents.size() != eventNames.size(), InvalidParameter, "Some events are not subscribed to."_s);

    // Only modify the actual subscriptions after we validated all requested events.
    // A subscription whose events were all removed stays a known subscription ID, as the spec requires.
    m_eventSubscriptions = WTF::move(subscriptionsToKeep);
    subscriptionsDidChange();

    callback({ });
}

void BidiSessionAgent::unsubscribe(RefPtr<JSON::Array>&& subscriptionsMoveIn, RefPtr<JSON::Array>&& events, Inspector::CommandCallback<void>&& callback)
{
    const RefPtr subscriptions = WTF::move(subscriptionsMoveIn);
IGNORE_GCC_WARNINGS_BEGIN("format-overflow")
    LOG_WITH_STREAM(Automation, stream << "BidiSessionAgent::unsubscribe: subscriptions="_s << (subscriptions ? subscriptions->toJSONString() : "null"_s) << ", events="_s << (events ? events->toJSONString() : "null"_s));
IGNORE_GCC_WARNINGS_END

    if (!subscriptions) {
        unsubscribeByEventName(WTF::move(events), WTF::move(callback));
        return;
    }

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!subscriptions->length(), InvalidParameter, "At least one subscription ID must be provided."_s);

    Vector<String> subscriptionIDs;
    for (auto& subscription : *subscriptions) {
        String subscriptionID = subscription->asString();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!subscriptionID, InvalidParameter, "Subscription ID must be a valid string."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!m_knownSubscriptionIDs.contains(subscriptionID), InvalidParameter, "At least one subscription ID is unknown."_s);
        subscriptionIDs.append(subscriptionID);
    }

    for (const auto& id : borrow(subscriptionIDs)) {
        m_eventSubscriptions.remove(id);
        m_knownSubscriptionIDs.remove(id);
    }
    subscriptionsDidChange();

    callback({ });
}

void BidiSessionAgent::subscriptionsDidChange()
{
    m_subscribedEventNames.clear();
    for (const auto& subscription : borrow(m_eventSubscriptions).values())
        m_subscribedEventNames.addAll(subscription.events);

    if (RefPtr session = m_session)
        session->bidiSubscriptionsDidChange();
}

bool BidiSessionAgent::eventIsEnabled(const String& eventName, const HashSet<RefPtr<StringImpl>>& browsingContexts)
{
    // https://w3c.github.io/webdriver-bidi/#event-is-enabled
    AtomString atomEventName { eventName };

    if (!m_subscribedEventNames.contains(atomEventName))
        return false;

    for (const auto& subscription : borrow(m_eventSubscriptions)) {
        if (subscription.value.events.contains(atomEventName) && subscriptionMatchesScope(subscription.value, browsingContexts))
            return true;
    }

    return false;
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
