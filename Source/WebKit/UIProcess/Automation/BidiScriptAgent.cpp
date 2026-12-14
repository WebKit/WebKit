/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Microsoft Corporation. All rights reserved.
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
#include "BidiScriptAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "AutomationProtocolObjects.h"
#include "BidiBrowserAgent.h"
#include "BidiEventNames.h"
#include "FrameTreeNodeData.h"
#include "PageLoadState.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProcessor.h"
#include "WebDriverBidiProtocolObjects.h"
#include "WebFrameMetrics.h"
#include "WebFrameProxy.h"
#include "WebPageProxy.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include <JavaScriptCore/MathCommon.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/SecurityOriginData.h>
#include <algorithm>
#include <wtf/Borrow.h>
#include <wtf/Box.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicObjectIdentifier.h>
#include <wtf/ProcessID.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/text/StringToIntegerConversion.h>

namespace WebKit {

using namespace Inspector;
using BrowsingContext = Inspector::Protocol::BidiBrowsingContext::BrowsingContext;
using EvaluateResultType = Inspector::Protocol::BidiScript::EvaluateResultType;

static RefPtr<Inspector::Protocol::BidiScript::RemoteValue> deserializeRemoteValue(const JSON::Value*);

static constexpr auto preloadScriptPrefix = "preload-"_s;

static Inspector::CommandResult<void> updateValidatedDepthParameter(const JSON::Object& options, ASCIILiteral key, std::optional<double>& depth)
{
    if (auto json = options.getValue(key)) {
        if (json->isNull()) {
            depth = std::nullopt;
            return { };
        }

        auto value = WebDriverBidiProcessor::integerValue(*json, 0, JSC::maxSafeInteger());
        if (!value)
            return makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InvalidParameter));
        depth = *value;
    }

    return { };
}

static String protocolRealmIdentifierString(RealmIdentifier realmIdentifier)
{
    return makeString("realm-"_s, realmIdentifier.loggingString());
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiScriptAgent);

BidiScriptAgent::BidiScriptAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_scriptDomainDispatcher(BidiScriptBackendDispatcher::create(backendDispatcher, this))
{
}

BidiScriptAgent::~BidiScriptAgent() = default;

// The WebProcess identifies a window by the identifier of its frame, which only the UI process can
// map to a browsing context id. This visits every place where a remote value can hold another, so a
// WebProcess can't put a window where a client would read it without the window being checked.
// FIXME: A window whose frame is gone gets no value, so clients that read value.context can fail. The
// spec's format requires a context id for every window, but its steps don't say what it is for such a window.
static void resolveWindowContexts(JSON::Value& value, WebAutomationSession& session)
{
    // A list holds remote values, and a mapping holds [key, remote value] pairs whose key can
    // also be a remote value.
    if (auto array = value.asArray()) {
        for (auto& item : *array)
            resolveWindowContexts(item, session);
        return;
    }

    auto remoteValue = value.asObject();
    if (!remoteValue)
        return;

    auto type = remoteValue->getString("type"_s);
    auto contents = remoteValue->getValue("value"_s);
    if (!contents)
        return;

    // A node's value holds remote values only as its children and shadow root. Its attributes aren't
    // remote values, even when they are named type and value.
    if (type == "node"_s) {
        if (auto properties = contents->asObject()) {
            if (auto children = properties->getValue("children"_s))
                resolveWindowContexts(*children, session);
            if (auto shadowRoot = properties->getValue("shadowRoot"_s))
                resolveWindowContexts(*shadowRoot, session);
        }
        return;
    }

    if (type != "window"_s) {
        resolveWindowContexts(*contents, session);
        return;
    }

    auto properties = contents->asObject();
    auto rawFrameID = properties ? parseInteger<uint64_t>(properties->getString("context"_s)) : std::nullopt;
    // FIXME: A frame removed after the window was serialized, but whose WebFrameProxy is still alive, gets a
    // new handle that no event announced and that is never removed.
    RefPtr frame = rawFrameID && WebCore::FrameIdentifier::isValidIdentifier(*rawFrameID) ? WebFrameProxy::webFrame(WebCore::FrameIdentifier(*rawFrameID)) : nullptr;
    RefPtr page = frame ? frame->page() : nullptr;
    // Unlike frameControlledBySession(), this accepts a frame in any process, because a window can be in a
    // process other than the one that serialized it.
    if (!page || page->activeAutomationSession().get() != &session) {
        remoteValue->remove("value"_s);
        return;
    }

    properties->setString("context"_s, session.effectiveHandleForWebFrameProxy(*frame));
}

static RefPtr<Inspector::Protocol::BidiScript::RemoteValue> deserializeRemoteValue(const JSON::Value* jsonValue)
{
    using RemoteValue = Inspector::Protocol::BidiScript::RemoteValue;
    using RemoteValueType = Inspector::Protocol::BidiScript::RemoteValueType;

    auto resultValue = RemoteValue::create();
    auto object = jsonValue ? jsonValue->asObject() : nullptr;
    if (!object)
        return resultValue.setType(RemoteValueType::Undefined).release();

    String typeString = object->getString("type"_s);
    auto parsedType = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<RemoteValueType>(typeString);
    if (!parsedType)
        return resultValue.setType(RemoteValueType::Undefined).release();

    auto remoteValue = resultValue.setType(*parsedType).release();
    if (auto value = object->getValue("value"_s))
        remoteValue->setValue(value.releaseNonNull());
    if (auto sharedId = object->getString("sharedId"_s); !sharedId.isNull())
        remoteValue->setSharedId(sharedId);
    if (auto handle = object->getString("handle"_s); !handle.isNull())
        remoteValue->setHandle(handle);
    if (auto internalId = object->getString("internalId"_s); !internalId.isNull())
        remoteValue->setInternalId(internalId);

    return remoteValue;
}

static String validatedChannelName(const JSON::Object& object)
{
    if (object.getString("type"_s) != "channel"_s)
        return { };

    auto value = object.getObject("value"_s);
    if (!value)
        return { };

    auto name = value->getString("channel"_s);
    if (name.isNull())
        return { };

    if (auto ownershipField = value->getValue("ownership"_s)) {
        auto ownership = ownershipField->asString();
        if (ownership != "root"_s && ownership != "none"_s)
            return { };
    }

    if (auto serializationOptionsField = value->getValue("serializationOptions"_s)) {
        auto serializationOptions = serializationOptionsField->asObject();
        if (!serializationOptions || !WebDriverBidiProcessor::validateSerializationOptions(*serializationOptions))
            return { };
    }

    return name;
}

static bool validateLocalValue(const JSON::Value& jsonValue, HashSet<String>& channelNames)
{
    auto object = jsonValue.asObject();
    if (!object)
        return false;

    // RemoteReference alternatives take precedence over the other union members.
    if (object->getValue("sharedId"_s) || object->getValue("handle"_s))
        return !!WebDriverBidiProcessor::parseRemoteReference(*object);

    auto type = object->getString("type"_s);
    if (type == "channel"_s) {
        auto name = validatedChannelName(*object);
        if (name.isNull())
            return false;
        channelNames.add(WTF::move(name));
        return true;
    }

    if (type == "string"_s || type == "bigint"_s || type == "date"_s)
        return !object->getString("value"_s).isNull();

    if (type == "number"_s) {
        auto value = object->getValue("value"_s);
        if (!value)
            return false;

        if (value->asDouble())
            return true;

        auto specialValue = value->asString();
        return specialValue == "NaN"_s || specialValue == "Infinity"_s || specialValue == "-Infinity"_s || specialValue == "-0"_s;
    }

    if (type == "boolean"_s) {
        auto value = object->getValue("value"_s);
        return value && value->asBoolean().has_value();
    }

    if (type == "undefined"_s || type == "null"_s)
        return true;

    if (type == "regexp"_s) {
        auto value = object->getObject("value"_s);
        if (!value || value->getString("pattern"_s).isNull())
            return false;

        auto flags = value->getValue("flags"_s);
        return !flags || !flags->asString().isNull();
    }

    if (type == "array"_s || type == "set"_s) {
        auto values = object->getArray("value"_s);
        if (!values)
            return false;

        for (auto& value : *values) {
            if (!validateLocalValue(value.get(), channelNames))
                return false;
        }
        return true;
    }

    if (type == "object"_s || type == "map"_s) {
        auto values = object->getArray("value"_s);
        if (!values)
            return false;

        for (auto& value : *values) {
            auto pair = value->asArray();
            if (!pair || pair->length() != 2)
                return false;

            Ref key = pair->get(0);
            if (key->asString().isNull() && !validateLocalValue(key, channelNames))
                return false;
            if (!validateLocalValue(pair->get(1), channelNames))
                return false;
        }
        return true;
    }

    return false;
}

void BidiScriptAgent::callFunction(const String& functionDeclaration, bool awaitPromise, Ref<JSON::Object>&& targetMoveIn, RefPtr<JSON::Array>&& arguments, std::optional<Inspector::Protocol::BidiScript::ResultOwnership>&& resultOwnership, RefPtr<JSON::Object>&& optionalSerializationOptionsMoveIn, RefPtr<JSON::Object>&& optionalThisMoveIn, std::optional<bool>&& optionalUserActivation, CommandCallbackOf<Inspector::Protocol::BidiScript::EvaluateResultType, String, RefPtr<Inspector::Protocol::BidiScript::RemoteValue>, RefPtr<Inspector::Protocol::BidiScript::ExceptionDetails>>&& callback)
{
    const Ref target = WTF::move(targetMoveIn);
    const RefPtr optionalSerializationOptions = WTF::move(optionalSerializationOptionsMoveIn);
    RefPtr optionalThis = WTF::move(optionalThisMoveIn);
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // Validate the complete request before resolving its target so malformed parameters take
    // precedence over missing contexts or realms.
    BrowsingContext contextTarget;
    String realmTarget;
    String sandbox;

    if (auto contextJSON = target->getValue("context"_s)) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!contextJSON->asString(contextTarget), InvalidParameter);

        if (auto sandboxValue = target->getValue("sandbox"_s))
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!sandboxValue->asString(sandbox), InvalidParameter);
    } else if (auto realmJSON = target->getValue("realm"_s))
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!realmJSON->asString(realmTarget), InvalidParameter);
    else
        ASYNC_FAIL_WITH_PREDEFINED_ERROR(InvalidParameter);

    HashSet<String> channelNames;
    auto argumentsArray = JSON::Array::create();
    if (arguments) {
        for (size_t i = 0; i < arguments->length(); ++i) {
            Ref argument = arguments->get(i);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!validateLocalValue(argument.get(), channelNames), InvalidParameter);
            argumentsArray->pushValue(WTF::move(argument));
        }
    }

    if (optionalThis)
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!validateLocalValue(*optionalThis, channelNames), InvalidParameter);

    if (optionalSerializationOptions) {
        auto result = WebDriverBidiProcessor::validateSerializationOptions(*optionalSerializationOptions);
        if (!result)
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, result.error());
    }

    BrowsingContext browsingContext;
    std::optional<RealmIdentifier> targetRealmIdentifier;
    if (!contextTarget.isNull()) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(contextTarget.isEmpty(), FrameNotFound);
        browsingContext = contextTarget;
    } else {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(realmTarget.isEmpty(), FrameNotFound);
        targetRealmIdentifier = parseRealmIdentifier(realmTarget);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!targetRealmIdentifier, FrameNotFound);
        auto realmBrowsingContext = browsingContextForRealm(*targetRealmIdentifier);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!realmBrowsingContext, FrameNotFound);
        browsingContext = *realmBrowsingContext;
    }

    auto pageAndFrameHandles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(pageAndFrameHandles);
    auto& [topLevelContextHandle, frameHandle] = pageAndFrameHandles.value();

    // SerializationOptions defaults: DOM depth 0, object depth unlimited, and no shadow-tree children.
    // validateSerializationOptions() has already checked the values.
    std::optional<double> maxObjectDepth;
    std::optional<double> maxDomDepth { 0 };
    String includeShadowTree = "none"_s;
    if (optionalSerializationOptions) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!updateValidatedDepthParameter(*optionalSerializationOptions, "maxObjectDepth"_s, maxObjectDepth), InvalidParameter);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!updateValidatedDepthParameter(*optionalSerializationOptions, "maxDomDepth"_s, maxDomDepth), InvalidParameter);
        if (auto value = optionalSerializationOptions->getString("includeShadowTree"_s); !value.isNull())
            includeShadowTree = value;
    }

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!sandbox.isEmpty(), NotImplemented, "Sandbox targets are not supported yet."_s);

    // FIXME: Handle the `resultOwnership` option.
    // https://bugs.webkit.org/show_bug.cgi?id=328254

    session->evaluateBidiCallFunction(topLevelContextHandle, frameHandle, targetRealmIdentifier, functionDeclaration, WTF::move(argumentsArray), WTF::move(optionalThis), WTF::move(channelNames), awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, optionalUserActivation.value_or(false), std::nullopt,
        [weakThis = WeakPtr { *this }, callback = WTF::move(callback)](Inspector::CommandResultOf<String, RealmIdentifier>&& result) mutable {
            CheckedPtr protectedThis = weakThis;
            if (!protectedThis) {
                callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
                return;
            }
            if (!result) {
                callback(makeUnexpected(result.error()));
                return;
            }

            auto [serializedResult, executionRealmIdentifier] = WTF::move(result.value());
            protectedThis->finishEvaluateBidiScriptResult(protocolRealmIdentifierString(executionRealmIdentifier), WTF::move(serializedResult), WTF::move(callback));
        });
}

void BidiScriptAgent::disown(Ref<JSON::Array>&& handles, Ref<JSON::Object>&& targetMoveIn, CommandCallback<void>&& callback)
{
    const Ref target = WTF::move(targetMoveIn);
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    BrowsingContext browsingContext;
    String realmID;
    String sandbox;
    bool hasBrowsingContext = target->find("context"_s) != target->end();
    bool hasRealm = target->find("realm"_s) != target->end();
    bool hasSandbox = target->find("sandbox"_s) != target->end();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(hasBrowsingContext && !target->getString("context"_s, browsingContext), InvalidParameter);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(hasRealm && !target->getString("realm"_s, realmID), InvalidParameter);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(hasSandbox && !target->getString("sandbox"_s, sandbox), InvalidParameter);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!hasRealm && !hasBrowsingContext, InvalidParameter);

    // Validate realm identifier early, even when context is also provided.
    std::optional<RealmIdentifier> realmIdentifier;
    if (hasRealm) {
        realmIdentifier = parseRealmIdentifier(realmID);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!realmIdentifier, FrameNotFound);
    }

    // Resolve target to a valid browsing context.
    if (!hasBrowsingContext) {
        auto resolvedBrowsingContext = browsingContextForRealm(*realmIdentifier);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!resolvedBrowsingContext, FrameNotFound);
        browsingContext = *resolvedBrowsingContext;
    }

    auto pageAndFrameHandles = session->extractBrowsingContextHandles(browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(pageAndFrameHandles);

    Vector<String> handleStrings;
    handleStrings.reserveInitialCapacity(handles->length());
    for (size_t i = 0; i < handles->length(); ++i) {
        String handleString;
        if (!handles->get(i)->asString(handleString))
            ASYNC_FAIL_WITH_PREDEFINED_ERROR(InvalidParameter);
        handleStrings.append(WTF::move(handleString));
    }

    // FIXME: <https://webkit.org/b/314152> The command should use the named sandbox realm's handle table.
    // Named sandboxes currently have no handles to release.
    if ((hasBrowsingContext && !sandbox.isEmpty()) || handleStrings.isEmpty())
        return callback({ });

    auto& [topLevelContextHandle, frameHandle] = pageAndFrameHandles.value();
    session->releaseBidiHandles(topLevelContextHandle, frameHandle, hasBrowsingContext ? std::nullopt : realmIdentifier, WTF::move(handleStrings), [callback = WTF::move(callback)](Inspector::CommandResult<void>&& result) mutable {
        if (!result)
            return callback(makeUnexpected(result.error()));
        callback({ });
    });
}

void BidiScriptAgent::evaluate(const String& expression, bool awaitPromise, Ref<JSON::Object>&& targetMoveIn, std::optional<Inspector::Protocol::BidiScript::ResultOwnership>&& resultOwnership, RefPtr<JSON::Object>&& optionalSerializationOptionsMoveIn, std::optional<bool>&& optionalUserActivation, CommandCallbackOf<Inspector::Protocol::BidiScript::EvaluateResultType, String, RefPtr<Inspector::Protocol::BidiScript::RemoteValue>, RefPtr<Inspector::Protocol::BidiScript::ExceptionDetails>>&& callback)
{
    const Ref target = WTF::move(targetMoveIn);
    const RefPtr optionalSerializationOptions = WTF::move(optionalSerializationOptionsMoveIn);
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // FIXME: Add full parameter validation (sandbox, realm targets, etc.)
    // https://bugs.webkit.org/show_bug.cgi?id=288060
    std::optional<BrowsingContext> browsingContext = target->getString("context"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!browsingContext, InvalidParameter);

    auto ownership = resultOwnership == Inspector::Protocol::BidiScript::ResultOwnership::Root ? BidiScriptResultOwnership::Root : BidiScriptResultOwnership::None;
    String sandbox;
    if (auto sandboxValue = target->getValue("sandbox"_s))
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!sandboxValue->asString(sandbox), InvalidParameter);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(ownership == BidiScriptResultOwnership::Root && !sandbox.isEmpty(), NotImplemented, "Sandbox targets are not supported yet."_s);

    auto pageAndFrameHandles = session->extractBrowsingContextHandles(*browsingContext);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(pageAndFrameHandles);
    auto& [topLevelContextHandle, frameHandle] = pageAndFrameHandles.value();

    // SerializationOptions defaults: DOM depth 0, object depth unlimited, and
    // no shadow-tree children.
    std::optional<double> maxObjectDepth;
    std::optional<double> maxDomDepth { 0 };
    String includeShadowTree = "none"_s;
    if (optionalSerializationOptions) {
        auto& serializationOptions = *optionalSerializationOptions;

        auto maxDomDepthValidationResult = updateValidatedDepthParameter(serializationOptions, "maxDomDepth"_s, maxDomDepth);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!maxDomDepthValidationResult, InvalidParameter);
        auto maxObjectDepthValidationResult = updateValidatedDepthParameter(serializationOptions, "maxObjectDepth"_s, maxObjectDepth);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!maxObjectDepthValidationResult, InvalidParameter);

        if (auto includeShadowTreeJSON = serializationOptions.getValue("includeShadowTree"_s)) {
            String includeShadowTreeValue;
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!includeShadowTreeJSON->asString(includeShadowTreeValue), InvalidParameter);
            auto parsedIncludeShadowTree = Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<Inspector::Protocol::BidiScript::SerializationOptions::IncludeShadowTree>(includeShadowTreeValue);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!parsedIncludeShadowTree, InvalidParameter);
            includeShadowTree = includeShadowTreeValue;
        }
    }

    session->evaluateBidiScript(topLevelContextHandle, frameHandle, expression, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, ownership, optionalUserActivation.value_or(false), std::nullopt,
        [weakThis = WeakPtr { *this }, callback = WTF::move(callback)](Inspector::CommandResultOf<String, RealmIdentifier>&& result) mutable {
            CheckedPtr protectedThis = weakThis;
            if (!protectedThis) {
                callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
                return;
            }
            if (!result) {
                callback(makeUnexpected(result.error()));
                return;
            }
            auto [serializedResult, executionRealmIdentifier] = WTF::move(result.value());
            protectedThis->finishEvaluateBidiScriptResult(protocolRealmIdentifierString(executionRealmIdentifier), WTF::move(serializedResult), WTF::move(callback));
        });
}

void BidiScriptAgent::finishEvaluateBidiScriptResult(const String& realmID, Inspector::CommandResult<String>&& result, Inspector::CommandCallbackOf<Inspector::Protocol::BidiScript::EvaluateResultType, String, RefPtr<Inspector::Protocol::BidiScript::RemoteValue>, RefPtr<Inspector::Protocol::BidiScript::ExceptionDetails>>&& callback)
{
    using namespace Inspector::Protocol;

    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // JavaScript exceptions arrive on the value channel below; CommandResult failures remain BiDi command errors.
    if (!result) {
        if (result.error().isEmpty()) {
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
            return;
        }
        callback(makeUnexpected(result.error()));
        return;
    }

    auto parsedResult = JSON::Value::parseJSON(result.value());
    auto resultObject = parsedResult ? parsedResult->asObject() : nullptr;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!resultObject, InternalError, "Malformed script result"_s);

    auto success = resultObject->getBoolean("success"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!success, InternalError, "Malformed script result"_s);

    if (!*success) {
        auto exceptionObject = resultObject->getObject("error"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!exceptionObject, InternalError, "Malformed script result"_s);
        if (auto exception = exceptionObject->getValue("exception"_s))
            resolveWindowContexts(*exception, *session);
        auto exceptionDetails = buildExceptionDetailsFromExceptionObject(*exceptionObject);
        callback({ { BidiScript::EvaluateResultType::Exception, realmID, nullptr, WTF::move(exceptionDetails) } });
        return;
    }

    auto resultValue = resultObject->getValue("result"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!resultValue || !resultValue->asObject(), InternalError, "Malformed script result"_s);
    resolveWindowContexts(*resultValue, *session);
    auto remote = deserializeRemoteValue(resultValue.get());
    callback({ { BidiScript::EvaluateResultType::Success, realmID, WTF::move(remote), nullptr } });
}

void BidiScriptAgent::getRealms(const BrowsingContext& optionalBrowsingContext, std::optional<Inspector::Protocol::BidiScript::RealmType>&& optionalRealmType, Inspector::CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::BidiScript::RealmInfo>>>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-script-getRealms

    // FIXME: Implement worker realm support (dedicated-worker, shared-worker, service-worker, worker).
    // https://bugs.webkit.org/show_bug.cgi?id=304300
    // Currently only window realms (main frames and iframes) are supported.
    // Worker realm types require tracking worker global scopes and their owner sets.

    // FIXME: Implement worklet realm support (paint-worklet, audio-worklet, worklet).
    // https://bugs.webkit.org/show_bug.cgi?id=304301

    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // Validate browsingContext parameter if provided and resolve its owning page.
    // Per W3C BiDi spec: the optional 'context' parameter is a browsingContext.BrowsingContext
    // that filters realms to those associated with the specified navigable (top-level or nested/iframe).
    std::optional<String> contextHandleFilter;
    RefPtr<WebPageProxy> resolvedPageForContext;
    if (!optionalBrowsingContext.isEmpty()) {
        contextHandleFilter = optionalBrowsingContext;

        auto pageAndFrameHandles = session->extractBrowsingContextHandles(optionalBrowsingContext);
        ASYNC_FAIL_IF_UNEXPECTED_RESULT(pageAndFrameHandles);
        resolvedPageForContext = session->webPageProxyForHandle(pageAndFrameHandles.value().first);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!resolvedPageForContext, FrameNotFound);
    }

    // Early short-circuit: if a non-window realm type is requested, return empty (we currently only support window realms).
    if (optionalRealmType && *optionalRealmType != Inspector::Protocol::BidiScript::RealmType::Window) {
        auto realmsArray = JSON::ArrayOf<Inspector::Protocol::BidiScript::RealmInfo>::create();
        callback(WTF::move(realmsArray));
        return;
    }

    // Collect pages to process based on context filter.
    Deque<Ref<WebPageProxy>> pagesToProcess;

    if (contextHandleFilter && resolvedPageForContext)
        pagesToProcess.append(*resolvedPageForContext);
    else {
        // Enumerate all controlled pages; filtering by context happens during collection.
        for (Ref page : session->pagesControlledByAutomation())
            pagesToProcess.append(WTF::move(page));
    }

    if (pagesToProcess.isEmpty()) {
        auto realmsArray = JSON::ArrayOf<Inspector::Protocol::BidiScript::RealmInfo>::create();
        callback(WTF::move(realmsArray));
        return;
    }

    // Process pages asynchronously using getAllFrames.
    processRealmsForPagesAsync(WTF::move(pagesToProcess), WTF::move(optionalRealmType), WTF::move(contextHandleFilter), { }, WTF::move(callback));
}

bool BidiScriptAgent::PreloadScriptInfo::matches(WebPageProxyIdentifier pageIdentifier, const String& userContext) const
{
    return (!contexts || contexts->contains(pageIdentifier)) && (!userContexts || userContexts->contains(userContext));
}

BidiPreloadScripts BidiScriptAgent::preloadScriptsForPage(const WebPageProxy& page) const
{
    ASSERT(isMainRunLoop());

    RefPtr session = m_session;
    if (!session)
        return { };

    // Lists are built and sent on the main run loop. The revision records build order.
    static MonotonicObjectIdentifier<struct BidiPreloadScriptRevisionType> revision;
    BidiPreloadScripts scripts { session->sessionIdentifier(), revision.increment().toUInt64(), { } };
    if (!page.isControlledByAutomation())
        return scripts;

    auto userContext = session->bidiProcessor().browserAgent().userContextForPage(page);
    for (const auto& script : borrow(m_preloadScripts)) {
        if (script.matches(page.identifier(), userContext))
            scripts.functionDeclarations.append(script.functionDeclaration);
    }
    return scripts;
}

void BidiScriptAgent::updatePreloadScriptsForPages(const PreloadScriptInfo& changedScript, CompletionHandler<void()>&& completionHandler)
{
    Ref callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));
    RefPtr session = m_session;
    if (!session)
        return;

    RefPtr processPool = session->processPool();
    if (!processPool)
        return;

    for (Ref process : borrow(processPool->processes()).get()) {
        process->forEachWebPage([&](WebPageProxy& page, WebCore::PageIdentifier pageID) {
            if (!page.isControlledByAutomation() || page.isClosed())
                return;
            auto userContext = session->bidiProcessor().browserAgent().userContextForPage(page);
            if (changedScript.matches(page.identifier(), userContext))
                process->setBidiPreloadScripts(pageID, preloadScriptsForPage(page), [callbackAggregator] { });
        });
    }
}

void BidiScriptAgent::addPreloadScript(const String& functionDeclaration, RefPtr<JSON::Array>&& optionalArguments, RefPtr<JSON::Array>&& optionalContextsMoveIn, const String& optionalSandbox, RefPtr<JSON::Array>&& optionalUserContexts, Inspector::CommandCallback<String>&& callback)
{
    const RefPtr optionalContexts = WTF::move(optionalContextsMoveIn);
    // FIXME: Limit the number and total source size of preload scripts per session.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(functionDeclaration.isEmpty(), InvalidParameter, "functionDeclaration cannot be empty"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(optionalContexts && optionalUserContexts, InvalidParameter, "contexts and userContexts are mutually exclusive"_s);

    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    if (optionalArguments) {
        for (auto& argument : *optionalArguments) {
            auto channel = argument->asObject();
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!channel || validatedChannelName(*channel).isNull(), InvalidParameter, "arguments must contain valid channel values"_s);
        }
    }

    std::optional<Vector<WebPageProxyIdentifier>> contexts;
    if (optionalContexts) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!optionalContexts->length(), InvalidParameter, "contexts array cannot be empty"_s);

        contexts.emplace();
        for (auto& value : *optionalContexts) {
            String context;
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!value->asString(context), InvalidParameter, "contexts array must contain only strings"_s);

            RefPtr page = session->webPageProxyForHandle(context);
            if (!page) {
                bool frameNotFound = false;
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(session->webFrameIDForHandle(context, frameNotFound), InvalidParameter, "contexts must be top-level browsing contexts"_s);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR(FrameNotFound);
            }

            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page->isControlledByAutomation(), FrameNotFound);
            contexts->append(page->identifier());
        }
    }

    std::optional<Vector<String>> userContexts;
    if (optionalUserContexts) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!optionalUserContexts->length(), InvalidParameter, "userContexts array cannot be empty"_s);

        userContexts.emplace();
        for (auto& value : *optionalUserContexts) {
            String userContext;
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!value->asString(userContext), InvalidParameter, "userContexts array must contain only strings"_s);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session->isValidUserContext(userContext), NoSuchUserContext);
            userContexts->append(WTF::move(userContext));
        }
    }

    // FIXME: Create channels in the target realm. <https://webkit.org/b/335949>
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(optionalArguments && optionalArguments->length(), NotImplemented, "Preload script channels are not supported"_s);

    // FIXME: Execute preload scripts in the requested sandbox realm. <https://webkit.org/b/305819>
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!optionalSandbox.isNull(), NotImplemented, "Preload scripts in sandbox realms are not supported"_s);

    auto scriptID = PreloadScriptIdentifier::generate();
    m_preloadScripts.append(PreloadScriptInfo {
        scriptID,
        functionDeclaration,
        WTF::move(contexts),
        WTF::move(userContexts)
    });

    updatePreloadScriptsForPages(borrow(m_preloadScripts)->last(), [callback = WTF::move(callback), scriptID] {
        callback(makeString(preloadScriptPrefix, scriptID.toUInt64()));
    });
}

void BidiScriptAgent::removePreloadScript(const String& script, Inspector::CommandCallback<void>&& callback)
{
    if (!script.startsWith(preloadScriptPrefix))
        ASYNC_FAIL_WITH_PREDEFINED_ERROR(NoSuchScript);

    auto idValue = parseInteger<uint64_t>(script.substring(preloadScriptPrefix.length()));
    if (!idValue || !PreloadScriptIdentifier::isValidIdentifier(*idValue))
        ASYNC_FAIL_WITH_PREDEFINED_ERROR(NoSuchScript);

    auto scriptID = PreloadScriptIdentifier(*idValue);
    auto index = m_preloadScripts.findIf([scriptID](const auto& registration) {
        return registration.identifier == scriptID;
    });
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(index == notFound, NoSuchScript);

    auto removedScript = WTF::move(borrow(m_preloadScripts)[index]);
    m_preloadScripts.removeAt(index);
    updatePreloadScriptsForPages(removedScript, [callback = WTF::move(callback)] {
        callback({ });
    });
}

Ref<Inspector::Protocol::BidiScript::RealmInfo> BidiScriptAgent::createProtocolRealmInfo(RealmIdentifier realmIdentifier, const RealmInfo& activeRealm)
{
    auto realmInfo = Inspector::Protocol::BidiScript::RealmInfo::create()
        .setRealm(protocolRealmIdentifierString(realmIdentifier))
        .setOrigin(originStringFromSecurityOriginData(activeRealm.origin))
        .setType(activeRealm.type)
        .release();

    if (activeRealm.context)
        realmInfo->setContext(*activeRealm.context);

    if (!activeRealm.userContext.isNull())
        realmInfo->setUserContext(activeRealm.userContext);

    if (!activeRealm.owners.isEmpty()) {
        auto owners = JSON::ArrayOf<String>::create();
        for (auto owner : borrow(activeRealm.owners))
            owners->addItem(protocolRealmIdentifierString(owner));
        realmInfo->setOwners(WTF::move(owners));
    }

    return realmInfo;
}

String BidiScriptAgent::originStringFromSecurityOriginData(const WebCore::SecurityOriginData& originData)
{
    if (originData.isOpaque())
        return "null"_s;

    return originData.toString();
}

std::optional<RealmIdentifier> BidiScriptAgent::registerDedicatedWorkerRealm(const WorkerIdentifier& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier realmIdentifier, RealmIdentifier ownerRealmIdentifier, const BrowsingContext& ownerBrowsingContext, const WebCore::SecurityOriginData& origin, bool emitCreatedEvent)
{
    if (m_browsingContextToRealmId.getOptional(ownerBrowsingContext) != ownerRealmIdentifier)
        return std::nullopt;

    auto workerRealmMatches = [&](const DedicatedWorkerRealmInfo& workerRealm) {
        return workerRealm.workerIdentifier == workerIdentifier
            && workerRealm.ownerFrameIdentifier == ownerFrameIdentifier
            && workerRealm.ownerRealmIdentifier == ownerRealmIdentifier
            && workerRealm.ownerBrowsingContext == ownerBrowsingContext;
    };

    HashSet<BrowsingContext> associatedTopLevelContexts;
    {
        Borrow activeRealms { m_activeRealms };
        auto ownerRealmIterator = activeRealms->find(ownerRealmIdentifier);
        if (ownerRealmIterator == activeRealms->end()
            || ownerRealmIterator->value.type != Inspector::Protocol::BidiScript::RealmType::Window
            || ownerRealmIterator->value.context != ownerBrowsingContext
            || ownerRealmIterator->value.frameIdentifier != ownerFrameIdentifier)
            return std::nullopt;

        if (!workerRealmMatches(m_dedicatedWorkerRealms.ensure(realmIdentifier, [&] {
            return DedicatedWorkerRealmInfo { workerIdentifier.isolatedCopy(), ownerFrameIdentifier, ownerRealmIdentifier, ownerBrowsingContext.isolatedCopy() };
        }).iterator->value))
            return std::nullopt;

        auto activeRealmIterator = activeRealms->find(realmIdentifier);
        if (activeRealmIterator != activeRealms->end()) {
            if (emitCreatedEvent && !activeRealmIterator->value.creationNotified) {
                activeRealmIterator->value.creationNotified = true;
                sendRealmCreatedEvent(realmIdentifier, activeRealmIterator->value);
            }
            return realmIdentifier;
        }

        associatedTopLevelContexts = ownerRealmIterator->value.associatedTopLevelContexts;
    }

    RealmInfo realmInfo {
        origin.isolatedCopy(),
        Inspector::Protocol::BidiScript::RealmType::DedicatedWorker,
        std::nullopt,
        { },
        WTF::move(associatedTopLevelContexts),
        emitCreatedEvent,
        std::nullopt,
        { }
    };
    realmInfo.owners.append(ownerRealmIdentifier);
    m_activeRealms.set(realmIdentifier, WTF::move(realmInfo));

    if (emitCreatedEvent) {
        Borrow activeRealms { m_activeRealms };
        auto activeRealmIterator = activeRealms->find(realmIdentifier);
        ASSERT(activeRealmIterator != activeRealms->end());
        sendRealmCreatedEvent(realmIdentifier, activeRealmIterator->value);
    }

    return realmIdentifier;
}

void BidiScriptAgent::processRealmsForPagesAsync(Deque<Ref<WebPageProxy>>&& pagesToProcess, std::optional<Inspector::Protocol::BidiScript::RealmType>&& optionalRealmType, std::optional<String>&& contextHandleFilter, Vector<RefPtr<Inspector::Protocol::BidiScript::RealmInfo>>&& accumulated, Inspector::CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::BidiScript::RealmInfo>>>&& callback)
{
    if (pagesToProcess.isEmpty()) {
        // Assemble final array with window realms only.
        auto realmsArray = JSON::ArrayOf<Inspector::Protocol::BidiScript::RealmInfo>::create();
        for (auto& realmInfo : borrow(accumulated)) {
            if (!realmInfo)
                continue;
            if (optionalRealmType && *optionalRealmType != Inspector::Protocol::BidiScript::RealmType::Window)
                continue; // Only window realms supported currently.

            realmsArray->addItem(realmInfo.releaseNonNull());
        }

        callback(WTF::move(realmsArray));
        return;
    }

    Ref<WebPageProxy> currentPage = pagesToProcess.first();
    pagesToProcess.removeFirst();

    currentPage->getAllFrames([weakThis = WeakPtr { *this }, pagesToProcess = WTF::move(pagesToProcess), optionalRealmType = WTF::move(optionalRealmType), contextHandleFilter = WTF::move(contextHandleFilter), accumulated = WTF::move(accumulated), callback = WTF::move(callback)](std::optional<FrameTreeNodeData>&& frameTree) mutable {
        CheckedPtr protectedThis = weakThis;
        if (!protectedThis) {
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
            return;
        }
        Vector<FrameInfoData> candidateFrames;
        if (frameTree)
            protectedThis->collectExecutionReadyFrames(WTF::move(*frameTree), candidateFrames, contextHandleFilter);

        RefPtr session = protectedThis->m_session;
        if (!session) {
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
            return;
        }

        auto candidateRealms = Box<Vector<RefPtr<Inspector::Protocol::BidiScript::RealmInfo>>>::create();
        candidateRealms->grow(candidateFrames.size());
        Ref aggregator = CallbackAggregator::create([weakThis, pagesToProcess = WTF::move(pagesToProcess), optionalRealmType = WTF::move(optionalRealmType), contextHandleFilter = WTF::move(contextHandleFilter), accumulated = WTF::move(accumulated), callback = WTF::move(callback), candidateRealms] mutable {
            CheckedPtr protectedThis = weakThis;
            if (!protectedThis) {
                callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
                return;
            }

            for (auto& realmInfo : *candidateRealms)
                accumulated.append(WTF::move(realmInfo));

            protectedThis->processRealmsForPagesAsync(WTF::move(pagesToProcess), WTF::move(optionalRealmType), WTF::move(contextHandleFilter), WTF::move(accumulated), WTF::move(callback));
        });

        size_t index = 0;
        for (auto& frameInfo : borrow(candidateFrames)) {
            auto contextHandle = protectedThis->contextHandleForFrame(frameInfo);
            if (!contextHandle) {
                ++index;
                continue;
            }

            auto pageAndFrameHandles = session->extractBrowsingContextHandles(*contextHandle);
            if (!pageAndFrameHandles) {
                ++index;
                continue;
            }

            session->getBidiRealmInfo(pageAndFrameHandles.value().first, pageAndFrameHandles.value().second, [weakThis, aggregator, candidateRealms, index, frameIdentifier = frameInfo.frameID](std::optional<RealmIdentifier>&& realmIdentifier) mutable {
                CheckedPtr protectedThis = weakThis;
                if (!protectedThis || !realmIdentifier)
                    return;

                Borrow activeRealms { protectedThis->m_activeRealms };
                auto activeRealm = activeRealms->find(*realmIdentifier);
                if (activeRealm == activeRealms->end()
                    || activeRealm->value.type != Inspector::Protocol::BidiScript::RealmType::Window
                    || !activeRealm->value.context
                    || activeRealm->value.frameIdentifier != frameIdentifier)
                    return;

                (*candidateRealms)[index] = protectedThis->createProtocolRealmInfo(*realmIdentifier, activeRealm->value);
            });
            ++index;
        }
    });
}

bool BidiScriptAgent::isFrameExecutionReady(const FrameInfoData& frameInfo)
{
    // Per W3C BiDi spec step 1: environment settings with execution ready flag set.
    // For enumerating realms (getRealms), we only require a committed document (documentID).
    // Remote frames (out-of-process) must still be considered: they have realms even if we
    // cannot execute scripts directly from the UI process.
    if (!frameInfo.documentID)
        return false;

    // We intentionally do not check errorOccurred. Per spec, iframe realms may exist despite
    // loading errors, and tests expect realms to be present.

    return true;
}

std::optional<String> BidiScriptAgent::contextHandleForFrame(const FrameInfoData& frameInfo)
{
    RefPtr session = m_session;
    if (!session)
        return std::nullopt;

    RefPtr frame = WebFrameProxy::webFrame(frameInfo.frameID);
    if (!frame)
        return std::nullopt;

    RefPtr page = frame->page();
    if (!page || !page->isControlledByAutomation())
        return std::nullopt;

    return session->effectiveHandleForWebFrameProxy(*frame);
}

void BidiScriptAgent::collectExecutionReadyFrames(FrameTreeNodeData&& frameTree, Vector<FrameInfoData>& frames, const std::optional<String>& contextHandleFilter)
{
    // FIXME: Per W3C BiDi spec, when contextHandleFilter is present, we should also include
    // worker realms whose owner set includes the active document of that context.
    // Currently only collecting window realms (frames).

    // Check if frame is execution ready per W3C BiDi spec step 1:
    // "Let environment settings be a list of all the environment settings objects that have their execution ready flag set."
    if (isFrameExecutionReady(frameTree.info)) {
        auto handle = contextHandleForFrame(frameTree.info);
        bool shouldInclude = !contextHandleFilter || (handle && *handle == *contextHandleFilter);
        if (shouldInclude)
            frames.append(WTF::move(frameTree.info));
    }

    for (auto& child : borrow(frameTree.children))
        collectExecutionReadyFrames(WTF::move(child), frames, contextHandleFilter);
}

void BidiScriptAgent::sendRealmCreatedEvent(RealmIdentifier realmIdentifier, const RealmInfo& realmInfo)
{
    RefPtr session = m_session.get();
    if (!session)
        return;

    session->bidiProcessor().emitEventIfEnabled(BidiEventNames::Script::RealmCreated, realmInfo.associatedTopLevelContexts, [&] {
        RefPtr<JSON::ArrayOf<String>> ownerRealms;
        if (!realmInfo.owners.isEmpty()) {
            ownerRealms = JSON::ArrayOf<String>::create();
            for (auto ownerRealm : borrow(realmInfo.owners))
                ownerRealms->addItem(protocolRealmIdentifierString(ownerRealm));
        }

        session->bidiProcessor().scriptDomainNotifier().realmCreated(
            protocolRealmIdentifierString(realmIdentifier),
            originStringFromSecurityOriginData(realmInfo.origin),
            realmInfo.type,
            realmInfo.context.value_or(nullString()),
            WTF::move(ownerRealms),
            realmInfo.userContext
        );
    });
}

void BidiScriptAgent::sendRealmDestroyedEvent(RealmIdentifier realmIdentifier, const RealmInfo& realmInfo)
{
    RefPtr session = m_session;
    if (!session)
        return;

    session->bidiProcessor().emitEventIfEnabled(BidiEventNames::Script::RealmDestroyed, realmInfo.associatedTopLevelContexts, [&] {
        session->bidiProcessor().scriptDomainNotifier().realmDestroyed(protocolRealmIdentifierString(realmIdentifier));
    });
}

void BidiScriptAgent::notifyRealmCreatedFromBrowsingContext(RealmIdentifier realmIdentifier, WebCore::FrameIdentifier frameIdentifier, BrowsingContext browsingContext, BrowsingContext topLevelContext, const String& userContext, const WebCore::SecurityOriginData& origin)
{
    if (auto previousRealmIdentifier = m_browsingContextToRealmId.getOptional(browsingContext); previousRealmIdentifier && *previousRealmIdentifier != realmIdentifier)
        notifyRealmDestroyedFromBrowsingContext(*previousRealmIdentifier, browsingContext);

    m_browsingContextToRealmId.set(browsingContext, realmIdentifier);

    RealmInfo realmInfo {
        origin.isolatedCopy(),
        Inspector::Protocol::BidiScript::RealmType::Window,
        browsingContext,
        { },
        { },
        true,
        frameIdentifier,
        userContext
    };
    realmInfo.associatedTopLevelContexts.add(topLevelContext);
    auto addResult = m_activeRealms.set(realmIdentifier, WTF::move(realmInfo));
    sendRealmCreatedEvent(realmIdentifier, addResult.iterator->value);
}

void BidiScriptAgent::notifyRealmDestroyedFromBrowsingContext(RealmIdentifier realmIdentifier, Inspector::Protocol::BidiBrowsingContext::BrowsingContext browsingContext)
{
    std::optional<RealmInfo> realmInfo;
    {
        Borrow activeRealms { m_activeRealms };
        auto activeRealmIterator = activeRealms->find(realmIdentifier);
        if (activeRealmIterator == activeRealms->end())
            return;
        if (activeRealmIterator->value.type != Inspector::Protocol::BidiScript::RealmType::Window
            || activeRealmIterator->value.context != browsingContext)
            return;

        realmInfo = WTF::move(activeRealmIterator->value);
    }
    removeDedicatedWorkerRealmsForOwnerRealm(realmIdentifier);
    m_activeRealms.remove(realmIdentifier);

    auto browsingContextIterator = m_browsingContextToRealmId.find(browsingContext);
    if (browsingContextIterator != m_browsingContextToRealmId.end() && browsingContextIterator->value == realmIdentifier)
        m_browsingContextToRealmId.remove(browsingContextIterator);

    sendRealmDestroyedEvent(realmIdentifier, *realmInfo);
}

void BidiScriptAgent::notifyRealmCreatedFromWorker(const WorkerIdentifier& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier realmIdentifier, RealmIdentifier ownerRealmIdentifier, BrowsingContext ownerBrowsingContext, const WebCore::SecurityOriginData& origin)
{
    registerDedicatedWorkerRealm(workerIdentifier, ownerFrameIdentifier, realmIdentifier, ownerRealmIdentifier, ownerBrowsingContext, origin, true);
}

void BidiScriptAgent::notifyRealmDestroyedFromWorker(const WorkerIdentifier& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier realmIdentifier, RealmIdentifier ownerRealmIdentifier)
{
    auto matches = dedicatedWorkerRealmMatches(realmIdentifier, workerIdentifier, ownerFrameIdentifier, ownerRealmIdentifier);
    if (!matches || !*matches)
        return;

    removeDedicatedWorkerRealm(realmIdentifier);
}

std::optional<bool> BidiScriptAgent::dedicatedWorkerRealmMatches(RealmIdentifier realmIdentifier, const WorkerIdentifier& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier ownerRealmIdentifier) const
{
    auto workerRealmIterator = m_dedicatedWorkerRealms.find(realmIdentifier);
    if (workerRealmIterator == m_dedicatedWorkerRealms.end())
        return std::nullopt;

    return workerRealmIterator->value.workerIdentifier == workerIdentifier
        && workerRealmIterator->value.ownerFrameIdentifier == ownerFrameIdentifier
        && workerRealmIterator->value.ownerRealmIdentifier == ownerRealmIdentifier;
}

void BidiScriptAgent::removeDedicatedWorkerRealm(RealmIdentifier realmIdentifier)
{
    if (!m_dedicatedWorkerRealms.remove(realmIdentifier))
        return;

    auto realmInfo = m_activeRealms.takeOptional(realmIdentifier);
    if (!realmInfo)
        return;

    sendRealmDestroyedEvent(realmIdentifier, *realmInfo);
}

void BidiScriptAgent::removeDedicatedWorkerRealmsForOwnerRealm(RealmIdentifier ownerRealmIdentifier)
{
    Vector<RealmIdentifier> realmIdentifiers;
    for (const auto& entry : borrow(m_dedicatedWorkerRealms)) {
        if (entry.value.ownerRealmIdentifier == ownerRealmIdentifier)
            realmIdentifiers.append(entry.key);
    }

    for (auto realmIdentifier : realmIdentifiers)
        removeDedicatedWorkerRealm(realmIdentifier);
}

void BidiScriptAgent::removeDedicatedWorkerRealmsForBrowsingContext(const BrowsingContext& browsingContext)
{
    Vector<RealmIdentifier> realmIdentifiers;
    for (const auto& entry : borrow(m_dedicatedWorkerRealms)) {
        if (entry.value.ownerBrowsingContext == browsingContext)
            realmIdentifiers.append(entry.key);
    }

    for (auto realmIdentifier : realmIdentifiers)
        removeDedicatedWorkerRealm(realmIdentifier);
}

void BidiScriptAgent::notifyRealmsDestroyedForProcess(WebCore::ProcessIdentifier processIdentifier)
{
    Vector<RealmIdentifier> realmIdentifiers;
    for (const auto& realmIdentifier : borrow(m_activeRealms).keys()) {
        if (realmIdentifier.processIdentifier() == processIdentifier)
            realmIdentifiers.append(realmIdentifier);
    }

    for (auto realmIdentifier : realmIdentifiers) {
        auto activeRealmIterator = m_activeRealms.find(realmIdentifier);
        if (activeRealmIterator == m_activeRealms.end())
            continue;

        if (activeRealmIterator->value.type == Inspector::Protocol::BidiScript::RealmType::DedicatedWorker) {
            removeDedicatedWorkerRealm(realmIdentifier);
            continue;
        }

        if (activeRealmIterator->value.type == Inspector::Protocol::BidiScript::RealmType::Window && activeRealmIterator->value.context) {
            notifyRealmDestroyedFromBrowsingContext(realmIdentifier, *activeRealmIterator->value.context);
            continue;
        }

        RealmInfo realmInfo = WTF::move(activeRealmIterator->value);
        m_activeRealms.remove(activeRealmIterator);
        sendRealmDestroyedEvent(realmIdentifier, realmInfo);
    }
}

std::optional<RealmIdentifier> BidiScriptAgent::realmIdentifierForBrowsingContext(const String& browsingContext) const
{
    return m_browsingContextToRealmId.getOptional(browsingContext);
}

RefPtr<Inspector::Protocol::BidiScript::Source> BidiScriptAgent::sourceForFrame(const WebFrameProxy& frame, RealmIdentifier realmIdentifier) const
{
    RefPtr session = m_session;
    RefPtr page = frame.page();
    if (!session || !page)
        return nullptr;

    // A message can arrive after the frame got a new realm, for example from the process of the previous document.
    // Registering the new realm destroyed the old one, so such a message isn't attributed to the new document.
    auto browsingContext = session->effectiveHandleForWebFrameProxy(frame);
    {
        Borrow activeRealms { m_activeRealms };
        auto realmIterator = activeRealms->find(realmIdentifier);
        if (realmIterator == activeRealms->end() || realmIterator->value.type != Inspector::Protocol::BidiScript::RealmType::Window || realmIterator->value.context != browsingContext)
            return nullptr;
    }

    auto source = Inspector::Protocol::BidiScript::Source::create()
        .setRealm(protocolRealmIdentifierString(realmIdentifier))
        .release();
    source->setContext(browsingContext);
    source->setUserContext(session->bidiProcessor().browserAgent().userContextForPage(*page));
    return source;
}

Ref<Inspector::Protocol::BidiScript::RemoteValue> BidiScriptAgent::remoteValueFromSerializedValue(JSON::Value& serializedValue) const
{
    RefPtr session = m_session;
    if (!session) {
        return Inspector::Protocol::BidiScript::RemoteValue::create()
            .setType(Inspector::Protocol::BidiScript::RemoteValueType::Undefined)
            .release();
    }

    resolveWindowContexts(serializedValue, *session);
    return deserializeRemoteValue(&serializedValue).releaseNonNull();
}

void BidiScriptAgent::emitEventsForActiveRealms(const HashSet<String>& contextFilter)
{
    // Per W3C BiDi spec: when subscribing to script.realmCreated with subscribe priority 2,
    // emit events for all currently active realms.
    for (auto& entry : borrow(m_activeRealms)) {
        RealmIdentifier realmIdentifier = entry.key;
        RealmInfo& realmInfo = entry.value;

        if (!contextFilter.isEmpty()) {
            bool matchesContextFilter = false;
            for (const auto& browsingContext : realmInfo.associatedTopLevelContexts) {
                if (contextFilter.contains(browsingContext)) {
                    matchesContextFilter = true;
                    break;
                }
            }
            if (!matchesContextFilter)
                continue;
        }

        sendRealmCreatedEvent(realmIdentifier, realmInfo);
        realmInfo.creationNotified = true;
    }
}

std::optional<RealmIdentifier> BidiScriptAgent::parseRealmIdentifier(const String& realmID)
{
    if (!realmID.startsWith("realm-"_s))
        return std::nullopt;

    auto serializedIdentifier = realmID.substring(6);
    auto separatorPosition = serializedIdentifier.find('-');
    if (separatorPosition == notFound || !separatorPosition || separatorPosition == serializedIdentifier.length() - 1
        || serializedIdentifier.find('-', separatorPosition + 1) != notFound)
        return std::nullopt;

    auto processIdentifierValue = parseInteger<uint64_t>(serializedIdentifier.left(separatorPosition));
    auto objectIdentifierValue = parseInteger<uint64_t>(serializedIdentifier.substring(separatorPosition + 1));
    if (!processIdentifierValue || !WebCore::ProcessIdentifier::isValidIdentifier(*processIdentifierValue)
        || !objectIdentifierValue || !NonProcessQualifiedRealmIdentifier::isValidIdentifier(*objectIdentifierValue))
        return std::nullopt;

    return RealmIdentifier { NonProcessQualifiedRealmIdentifier { *objectIdentifierValue }, WebCore::ProcessIdentifier { *processIdentifierValue } };
}

std::optional<String> BidiScriptAgent::browsingContextForRealm(RealmIdentifier realmIdentifier) const
{
    auto it = m_activeRealms.find(realmIdentifier);
    if (it == m_activeRealms.end())
        return std::nullopt;

    return it->value.context;
}

BidiScriptAgent::ParsedStackTrace BidiScriptAgent::parseStackTrace(const String& stackTraceString)
{
    using namespace Inspector::Protocol;

    auto callFrames = JSON::ArrayOf<BidiScript::StackFrame>::create();
    ParsedStackTrace result { .callFrames = callFrames };
    bool hasTopFrame = false;

    struct ParsedLocation {
        String url;
        unsigned lineNumber;
        unsigned columnNumber;
    };

    auto parseLocation = [](const String& location) -> std::optional<ParsedLocation> {
        auto lastColon = location.reverseFind(':');
        if (lastColon == notFound || !lastColon)
            return std::nullopt;
        auto secondLastColon = location.reverseFind(':', lastColon - 1);
        if (secondLastColon == notFound)
            return std::nullopt;
        auto parsedLine = parseInteger<unsigned>(location.substring(secondLastColon + 1, lastColon - secondLastColon - 1));
        auto parsedCol = parseInteger<unsigned>(location.substring(lastColon + 1));
        if (!parsedLine || !parsedCol || !*parsedLine || !*parsedCol)
            return std::nullopt;
        return ParsedLocation { location.left(secondLastColon), *parsedLine - 1, *parsedCol - 1 };
    };

    auto lines = stackTraceString.split(u'\n');
    for (auto& line : borrow(lines).get()) {
        String trimmed = line.trim(deprecatedIsSpaceOrNewline);
        if (trimmed.isEmpty())
            continue;

        // JSC stack-frame format: "functionName@url:line:column"
        auto atSign = trimmed.find('@');
        if (atSign == notFound)
            continue;

        String functionName = trimmed.left(atSign).trim(deprecatedIsSpaceOrNewline);
        auto parsedLocation = parseLocation(trimmed.substring(atSign + 1));
        if (!parsedLocation)
            continue;

        auto stackFrame = BidiScript::StackFrame::create()
            .setLineNumber(parsedLocation->lineNumber)
            .setColumnNumber(parsedLocation->columnNumber)
            .setFunctionName(functionName.isEmpty() ? emptyString() : functionName)
            .setUrl(parsedLocation->url)
            .release();
        callFrames->addItem(WTF::move(stackFrame));

        if (!hasTopFrame) {
            result.topLineNumber = parsedLocation->lineNumber;
            result.topColumnNumber = parsedLocation->columnNumber;
            hasTopFrame = true;
        }
    }

    return result;
}

Ref<Inspector::Protocol::BidiScript::ExceptionDetails> BidiScriptAgent::buildExceptionDetailsFromExceptionObject(const JSON::Object& exceptionObject)
{
    using namespace Inspector::Protocol;

    String exceptionMessage = "JavaScript exception occurred"_s;
    ParsedStackTrace parsedStack { .callFrames = JSON::ArrayOf<BidiScript::StackFrame>::create() };

    RefPtr<BidiScript::RemoteValue> exceptionValue;

    String message = exceptionObject.getString("message"_s);
    if (!message.isNull())
        exceptionMessage = message;

    String stack = exceptionObject.getString("stack"_s);
    if (!stack.isNull())
        parsedStack = parseStackTrace(stack);

    if (auto serializedException = exceptionObject.getValue("exception"_s)) {
        if (auto remoteValue = deserializeRemoteValue(serializedException.get()))
            exceptionValue = WTF::move(remoteValue);
    }

    if (!exceptionValue) {
        auto errorObject = JSON::Object::create();
        String name = exceptionObject.getString("name"_s);
        errorObject->setString("name"_s, name.isNull() ? "Error"_s : name);
        errorObject->setString("message"_s, exceptionMessage);
        if (!stack.isNull())
            errorObject->setString("stack"_s, stack);

        exceptionValue = BidiScript::RemoteValue::create()
            .setType(BidiScript::RemoteValueType::Error)
            .release();
        exceptionValue->setValue(WTF::move(errorObject));
    }

    return BidiScript::ExceptionDetails::create()
        .setLineNumber(parsedStack.topLineNumber)
        .setColumnNumber(parsedStack.topColumnNumber)
        .setText(exceptionMessage)
        .setException(exceptionValue.releaseNonNull())
        .setStackTrace(BidiScript::StackTrace::create()
            .setCallFrames(WTF::move(parsedStack.callFrames))
            .release())
        .release();
}

Ref<Inspector::Protocol::BidiScript::StackTrace> BidiScriptAgent::createEmptyStackTrace()
{
    return Inspector::Protocol::BidiScript::StackTrace::create()
        .setCallFrames(JSON::ArrayOf<Inspector::Protocol::BidiScript::StackFrame>::create())
        .release();
}

Ref<Inspector::Protocol::BidiScript::ExceptionDetails> BidiScriptAgent::createExceptionDetails(const String& text, Ref<Inspector::Protocol::BidiScript::RemoteValue>&& exceptionValue, unsigned lineNumber, unsigned columnNumber)
{
    return Inspector::Protocol::BidiScript::ExceptionDetails::create()
        .setLineNumber(lineNumber)
        .setColumnNumber(columnNumber)
        .setText(text)
        .setException(WTF::move(exceptionValue))
        .setStackTrace(createEmptyStackTrace())
        .release();
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
