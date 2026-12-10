/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "WebDriverBidiProcessor.h"

#include "AutomationBackendDispatchers.h"
#include <optional>
#include <wtf/text/TextStream.h>

#if ENABLE(WEBDRIVER_BIDI)

#include "BidiBrowserAgent.h"
#include "BidiBrowsingContextAgent.h"
#include "BidiDigitalCredentialsAgent.h"
#include "BidiEmulationAgent.h"
#include "BidiInputAgent.h"
#include "BidiNetworkAgent.h"
#include "BidiPermissionsAgent.h"
#include "BidiScriptAgent.h"
#include "BidiSessionAgent.h"
#include "BidiStorageAgent.h"
#include "Logging.h"
#include "WebAutomationSession.h"
#include <JavaScriptCore/InspectorBackendDispatcher.h>
#include <JavaScriptCore/InspectorFrontendRouter.h>
#include <JavaScriptCore/MathCommon.h>
#include <cmath>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringToIntegerConversion.h>

namespace WebKit {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebDriverBidiProcessor);

WebDriverBidiProcessor::WebDriverBidiProcessor(WebAutomationSession& session)
    : m_session(session)
    , m_frontendRouter(FrontendRouter::create())
    , m_backendDispatcher(BackendDispatcher::create(m_frontendRouter.copyRef()))
    , m_browserAgent(makeUniqueRef<BidiBrowserAgent>(session, m_backendDispatcher))
    , m_browsingContextAgent(BidiBrowsingContextAgent::create(session, m_backendDispatcher))
    , m_digitalCredentialsAgent(makeUniqueRef<BidiDigitalCredentialsAgent>(session, m_backendDispatcher))
    , m_emulationAgent(makeUniqueRef<BidiEmulationAgent>(session, m_backendDispatcher))
    , m_inputAgent(makeUniqueRef<BidiInputAgent>(session, m_backendDispatcher))
    , m_networkAgent(makeUniqueRef<BidiNetworkAgent>(session, m_backendDispatcher))
    , m_permissionsAgent(makeUniqueRef<BidiPermissionsAgent>(session, m_backendDispatcher))
    , m_scriptAgent(makeUniqueRef<BidiScriptAgent>(session, m_backendDispatcher))
    , m_sessionAgent(makeUniqueRef<BidiSessionAgent>(session, m_backendDispatcher))
    , m_storageAgent(makeUniqueRef<BidiStorageAgent>(session, m_backendDispatcher))
    , m_browsingContextDomainNotifier(makeUniqueRef<BidiBrowsingContextFrontendDispatcher>(m_frontendRouter))
    , m_inputDomainNotifier(makeUniqueRef<BidiInputFrontendDispatcher>(m_frontendRouter))
    , m_logDomainNotifier(makeUniqueRef<BidiLogFrontendDispatcher>(m_frontendRouter))
    , m_scriptDomainNotifier(makeUniqueRef<BidiScriptFrontendDispatcher>(m_frontendRouter))
{
    m_frontendRouter->connectFrontend(*this);
}

WebDriverBidiProcessor::~WebDriverBidiProcessor()
{
    m_frontendRouter->disconnectFrontend(*this);
}

void WebDriverBidiProcessor::sessionWillEnd()
{
    // https://w3c.github.io/webdriver-bidi/#cleanup-the-session
    m_networkAgent->sessionWillEnd();
}

void WebDriverBidiProcessor::processBidiMessage(const String& message)
{
    RefPtr session = m_session.get();
    if (!session) {
        LOG(Automation, "processBidiMessage of length %d not delivered, session is gone!", message.length());
        return;
    }

    LOG_WITH_STREAM(Automation, stream << "[s:"_s << session->sessionIdentifier() << "] processBidiMessage of length "_s << message.length());
    LOG_WITH_STREAM(Automation, stream << message);

    m_backendDispatcher->dispatch(message);
}

std::optional<double> WebDriverBidiProcessor::integerValue(const JSON::Value& value, double minimum, double maximum)
{
    if (value.type() != JSON::Value::Type::Double && value.type() != JSON::Value::Type::Integer)
        return std::nullopt;

    auto number = value.asDouble();
    if (!number || std::trunc(*number) != *number || *number < minimum || *number > maximum)
        return std::nullopt;

    return number;
}

std::optional<WebDriverBidiProcessor::RemoteReference> WebDriverBidiProcessor::parseRemoteReference(const JSON::Object& object)
{
    RemoteReference remoteReference;
    if (auto sharedId = object.getValue("sharedId"_s); sharedId && !sharedId->asString(remoteReference.sharedId))
        return std::nullopt;
    if (auto handle = object.getValue("handle"_s); handle && !handle->asString(remoteReference.handle))
        return std::nullopt;
    if (remoteReference.sharedId.isNull() && remoteReference.handle.isNull())
        return std::nullopt;
    return remoteReference;
}

Inspector::CommandResult<void> WebDriverBidiProcessor::validateSerializationOptions(const JSON::Object& serializationOptions)
{
    for (auto key : { "maxDomDepth"_s, "maxObjectDepth"_s }) {
        if (auto value = serializationOptions.getValue(key); value && !value->isNull() && !integerValue(*value, 0, JSC::maxSafeInteger()))
            return makeUnexpected(makeString("serializationOptions."_s, key, " must be null or an integer between 0 and 2^53-1"_s));
    }

    RefPtr<JSON::Value> includeShadowTreeValue;
    if (serializationOptions.getValue("includeShadowTree"_s, includeShadowTreeValue)) {
        String includeShadowTree;
        if (!includeShadowTreeValue->asString(includeShadowTree) || (includeShadowTree != "none"_s && includeShadowTree != "open"_s && includeShadowTree != "all"_s))
            return makeUnexpected("serializationOptions.includeShadowTree must be none, open, or all"_s);
    }

    return { };
}

// Translate internal error messages that come from the inspector protocol payload.
// See the list of allowed bidi errors in https://w3c.github.io/webdriver-bidi/#errors
static String toBidiErrorCode(int errorCode, const String& inspectorInternalMsg)
{
    // These error codes are specified in JSON-RPC 2.0, Section 5.1.
    switch (errorCode) {
    case -32000: // Server error
        break;
    case -32700: // Parse error
    case -32600: // Invalid request
    case -32603: // Internal error
        return "unknown error"_s;
    case -32601: // Method not found
        return "unknown command"_s;
    case -32602: // Invalid params
        return "invalid argument"_s;
    }

    auto errorMessage = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::ErrorMessage>(inspectorInternalMsg);
    if (!errorMessage)
        return "unknown error"_s;

    switch (*errorMessage) {
    case Inspector::Protocol::Automation::ErrorMessage::InternalError:
        return "unknown error"_s;
    case Inspector::Protocol::Automation::ErrorMessage::Timeout:
        return "timeout"_s;
    case Inspector::Protocol::Automation::ErrorMessage::JavaScriptError:
        return "javascript error"_s;
    case Inspector::Protocol::Automation::ErrorMessage::JavaScriptTimeout:
        return "script timeout"_s;
    case Inspector::Protocol::Automation::ErrorMessage::WindowNotFound:
        return "no such frame"_s;
    case Inspector::Protocol::Automation::ErrorMessage::FrameNotFound:
        return "no such frame"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NodeNotFound:
        return "no such node"_s;
    case Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier:
        return "no such element"_s;
    case Inspector::Protocol::Automation::ErrorMessage::InvalidElementState:
        return "invalid element state"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NoJavaScriptDialog:
        return "no such alert"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NotImplemented:
        return "unsupported operation"_s;
    case Inspector::Protocol::Automation::ErrorMessage::MissingParameter:
    case Inspector::Protocol::Automation::ErrorMessage::InvalidParameter:
        return "invalid argument"_s;
    case Inspector::Protocol::Automation::ErrorMessage::InvalidSelector:
        return "invalid selector"_s;
    case Inspector::Protocol::Automation::ErrorMessage::ElementNotInteractable:
        return "element not interactable"_s;
    case Inspector::Protocol::Automation::ErrorMessage::ElementNotSelectable:
        return "element not selectable"_s;
    case Inspector::Protocol::Automation::ErrorMessage::ScreenshotError:
        return "unable to capture screen"_s;
    case Inspector::Protocol::Automation::ErrorMessage::UnexpectedAlertOpen:
        return "unexpected alert open"_s;
    case Inspector::Protocol::Automation::ErrorMessage::TargetOutOfBounds:
        return "move target out of bounds"_s;
    case Inspector::Protocol::Automation::ErrorMessage::UnableToLoadExtension:
        return "unable to load extension"_s;
    case Inspector::Protocol::Automation::ErrorMessage::UnableToUnloadExtension:
        return "unable to unload extension"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NoSuchExtension:
        return "no such web extension"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NoSuchUserContext:
        return "no such user context"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NoSuchScript:
        return "no such script"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NoSuchHistoryEntry:
        return "no such history entry"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NodeIsNotAnElement:
        return "no such element"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NoSuchStoragePartition:
        return "no such storage partition"_s;
    case Inspector::Protocol::Automation::ErrorMessage::UnderspecifiedStoragePartition:
        return "underspecified storage partition"_s;
    case Inspector::Protocol::Automation::ErrorMessage::UnableToSetCookie:
        return "unable to set cookie"_s;
    case Inspector::Protocol::Automation::ErrorMessage::UnableToSetFileInput:
        return "unable to set file input"_s;
    case Inspector::Protocol::Automation::ErrorMessage::NoSuchHandle:
        return "no such handle"_s;
    default:
        return "unknown error"_s;
    }
}

// BackendDispatcher writes a response's "id" member last, so it can be found even when the rest
// of the response can't be parsed.
static std::optional<int> commandIdForUnparsableResponse(StringView message)
{
    static constexpr auto idMemberPrefix = ",\"id\":"_s;
    if (!message.endsWith('}'))
        return std::nullopt;

    auto idMemberStart = message.reverseFind(idMemberPrefix);
    if (idMemberStart == notFound)
        return std::nullopt;

    auto idStart = idMemberStart + idMemberPrefix.length();
    return parseInteger<int>(message.substring(idStart, message.length() - 1 - idStart));
}

void WebDriverBidiProcessor::sendBidiMessage(const String& message)
{
    RefPtr session = m_session.get();
    if (!session) {
        LOG(Automation, "sendBidiMessage of length %d not delivered, session is gone!", message.length());
        return;
    }

    LOG_WITH_STREAM(Automation, stream << "[s:"_s << session->sessionIdentifier() << "] sendBidiMessage of length "_s << message.length());
    LOG_WITH_STREAM(Automation, stream << message);

    auto msgValue = JSON::Object::parseJSON(message);
    if (!msgValue) {
        RELEASE_LOG_ERROR(Automation, "[s:%s] sendBidiMessage failed to parse message as JSON: %s", makeUTF8CString(session->sessionIdentifier()), makeUTF8CString(message));

        // The JSON parser limits nesting depth, and the serializer that produced the message doesn't.
        // Answer the command so that the client isn't left waiting.
        if (auto commandId = commandIdForUnparsableResponse(message)) {
            auto bidiErrorObj = JSON::Object::create();
            bidiErrorObj->setString("type"_s, "error"_s);
            bidiErrorObj->setString("error"_s, "unknown error"_s);
            bidiErrorObj->setString("message"_s, "The command result could not be encoded."_s);
            bidiErrorObj->setInteger("id"_s, *commandId);
            session->sendBidiMessage(bidiErrorObj->toJSONString());
        }
        return;
    }
    auto msgObj = msgValue->asObject();
    if (!msgObj) {
        RELEASE_LOG_ERROR(Automation, "[s:%s] sendBidiMessage failed to parse message as JSON object: %s", makeUTF8CString(session->sessionIdentifier()), makeUTF8CString(message));
        return;
    }

    if (auto internalErrorObj = msgObj->getObject("error"_s)) {
        if (auto codeField = internalErrorObj->getInteger("code"_s)) {
            RELEASE_LOG(Automation, "[s:%s] sendBidiMessage converting internal error into BiDi error: %s", makeUTF8CString(session->sessionIdentifier()), makeUTF8CString(message));

            auto bidiErrorObj = JSON::Object::create();
            bidiErrorObj->setString("type"_s, "error"_s);
            auto internalMsg = internalErrorObj->getString("message"_s);
            auto divot = internalMsg.find(';');
            if (divot != notFound) {
                auto errorName = internalMsg.substring(0, divot);
                auto errorDetail = internalMsg.substring(divot + 1);
                if (errorDetail.isEmpty())
                    errorDetail = "An error occurred."_s;
                bidiErrorObj->setString("message"_s, errorDetail);
                bidiErrorObj->setString("error"_s, toBidiErrorCode(*codeField, errorName));
            } else {
                bidiErrorObj->setString("message"_s, internalMsg);
                bidiErrorObj->setString("error"_s, toBidiErrorCode(*codeField, internalMsg));
            }
            if (auto commandId = msgObj->getInteger("id"_s))
                bidiErrorObj->setInteger("id"_s, *commandId);

            session->sendBidiMessage(bidiErrorObj->toJSONString());
            return;
        }
        // FIXME should we forward some unknown error?
        RELEASE_LOG_ERROR(Automation, "[s:%s] sendBidiMessage failed to parse error code: %s", makeUTF8CString(session->sessionIdentifier()), makeUTF8CString(message));
    } else if (msgObj->getInteger("id"_s))
        msgObj->setString("type"_s, "success"_s);
    else
        msgObj->setString("type"_s, "event"_s);

    if (m_scriptMessageDelivery) {
        m_scriptMessageDelivery->forwarded = true;
        session->sendBidiMessage(msgObj->toJSONString(), WTF::move(m_scriptMessageDelivery->discardHandlesOnFailure));
        return;
    }

    session->sendBidiMessage(msgObj->toJSONString());
}

bool WebDriverBidiProcessor::emitScriptMessage(const String& channel, Ref<Inspector::Protocol::BidiScript::RemoteValue>&& data, Ref<Inspector::Protocol::BidiScript::Source>&& source, RefPtr<JSON::Object>&& discardHandlesOnFailure)
{
    ScriptMessageDelivery delivery { WTF::move(discardHandlesOnFailure) };
    SetForScope scriptMessageDelivery(m_scriptMessageDelivery, &delivery);
    m_scriptDomainNotifier->message(channel, WTF::move(data), WTF::move(source));
    return delivery.forwarded;
}

bool WebDriverBidiProcessor::eventIsEnabled(const String& eventName, const HashSet<String>& contexts)
{
    return m_sessionAgent->eventIsEnabled(eventName, contexts);
}

bool WebDriverBidiProcessor::hasSubscriptionToEvent(const String& eventName) const
{
    return m_sessionAgent->hasSubscriptionToEvent(eventName);
}

void WebDriverBidiProcessor::emitEventIfEnabled(const String& eventName, const HashSet<String>& browsingContexts, NOESCAPE const Function<void()>& callback)
{
    if (m_sessionAgent->eventIsEnabled(eventName, browsingContexts)) [[unlikely]]
        callback();
}

// MARK: Inspector::FrontendChannel methods.

void WebDriverBidiProcessor::sendMessageToFrontend(const String& message)
{
    sendBidiMessage(message);
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
