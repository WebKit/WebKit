/*
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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
#include "WebAutomationSessionProxy.h"

#include "AutomationProtocolObjects.h"
#include "CoordinateSystem.h"
#include "WebAutomationDOMWindowObserver.h"
#include "WebAutomationSessionMacros.h"
#include "WebAutomationSessionMessages.h"
#include "WebAutomationSessionProxyMessages.h"
#include "WebAutomationSessionProxyScriptSource.h"
#include "WebFrame.h"
#include "WebImage.h"
#include "WebOpenPanelResultListener.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/Completion.h>
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/JSArray.h>
#include <JavaScriptCore/JSCJSValuePropertyInlines.h>
#include <JavaScriptCore/JSObject.h>
#include <JavaScriptCore/JSObjectInlines.h>
#include <JavaScriptCore/JSObjectRef.h>
#include <JavaScriptCore/JSStringRefPrivate.h>
#include <JavaScriptCore/OpaqueJSString.h>
#include <JavaScriptCore/SourceCode.h>
#include <JavaScriptCore/SourceTaintedness.h>
#include <WebCore/AXObjectCache.h>
#include <WebCore/AccessibilityObject.h>
#include <WebCore/CanvasBase.h>
#include <WebCore/ContainerNodeInlines.h>
#include <WebCore/Cookie.h>
#include <WebCore/CookieJar.h>
#include <WebCore/DOMRect.h>
#include <WebCore/DOMRectList.h>
#include <WebCore/Document.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/DocumentView.h>
#include <WebCore/ElementAncestorIteratorInlines.h>
#include <WebCore/File.h>
#include <WebCore/FileChooser.h>
#include <WebCore/FileList.h>
#include <WebCore/FocusController.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameInlines.h>
#include <WebCore/FrameLoader.h>
#include <WebCore/FrameTree.h>
#include <WebCore/HTMLDataListElement.h>
#include <WebCore/HTMLFrameElement.h>
#include <WebCore/HTMLIFrameElement.h>
#include <WebCore/HTMLInputElement.h>
#include <WebCore/HTMLOptGroupElement.h>
#include <WebCore/HTMLOptionElement.h>
#include <WebCore/HTMLSelectElement.h>
#include <WebCore/HitTestSource.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/JSDOMWrapperCache.h>
#include <WebCore/JSElement.h>
#include <WebCore/JSHTMLCollection.h>
#include <WebCore/JSNode.h>
#include <WebCore/JSNodeList.h>
#include <WebCore/JSWindowProxy.h>
#include <WebCore/LocalDOMWindow.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/RenderElement.h>
#include <WebCore/RenderView.h>
#include <WebCore/ScriptController.h>
#include <WebCore/ScriptDisallowedScope.h>
#include <WebCore/ShadowRoot.h>
#include <WebCore/WindowProxy.h>
#include <wtf/Borrow.h>
#include <wtf/MainThread.h>
#include <wtf/SetForScope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UUID.h>
#include <wtf/text/Base64.h>
#include <wtf/text/MakeString.h>

#if ENABLE(WEBDRIVER_BIDI)
#include "InjectedBundle.h"
#include <JavaScriptCore/CallData.h>
#include <JavaScriptCore/CallFrameInlines.h>
#include <JavaScriptCore/Error.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/JSNativeStdFunction.h>
#include <JavaScriptCore/JSPromise.h>
#include <JavaScriptCore/MarkedVector.h>
#include <JavaScriptCore/ScriptArguments.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ThrowScope.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <JavaScriptCore/WeakInlines.h>
#include <WebCore/AutomationInstrumentation.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/GraphicsContext.h>
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/JSDOMExceptionHandling.h>
#include <WebCore/Page.h>
#include <WebCore/PrintContext.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/Settings.h>
#include <WebCore/SharedBuffer.h>
#include <wtf/Scope.h>

#if USE(CG)
#include <WebCore/PDFDocumentBuffer.h>
#elif USE(SKIA)
#include <WebCore/GraphicsContextSkia.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkStream.h>
#include <skia/docs/SkPDFDocument.h>
#include <skia/docs/SkPDFJpegHelpers.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#endif
#endif

namespace WebKit {

using namespace WebCore;

template <typename T>
static JSObjectRef toJSArray(JSContextRef context, const Vector<T>& data, JSValueRef (*converter)(JSContextRef, const T&), JSValueRef* exception)
{
    ASSERT_ARG(converter, converter);

    if (data.isEmpty())
        return JSObjectMakeArray(context, 0, nullptr, exception);

    const Vector convertedData = WTF::map<8>(data, [&](auto& originalValue) {
        JSValueRef convertedValue = converter(context, originalValue);
        JSValueProtect(context, convertedValue);
        return convertedValue;
    });

    JSObjectRef array = JSObjectMakeArray(context, convertedData.size(), convertedData.span().data(), exception);

    for (auto& convertedValue : convertedData)
        JSValueUnprotect(context, convertedValue);

    return array;
}

static inline JSValueRef toJSValue(JSContextRef context, const String& string)
{
    return JSValueMakeString(context, OpaqueJSString::tryCreate(string).get());
}

static inline JSValueRef callPropertyFunction(JSContextRef context, JSObjectRef object, const String& propertyName, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    ASSERT_ARG(object, object);
    ASSERT_ARG(object, JSValueIsObject(context, object));

    JSObjectRef function = const_cast<JSObjectRef>(JSObjectGetProperty(context, object, OpaqueJSString::tryCreate(propertyName).get(), exception));
    ASSERT(JSObjectIsFunction(context, function));

    return JSObjectCallAsFunction(context, function, object, argumentCount, arguments, exception);
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebAutomationSessionProxy);

Ref<WebAutomationSessionProxy> WebAutomationSessionProxy::create(const String& sessionIdentifier)
{
    return adoptRef(*new WebAutomationSessionProxy(sessionIdentifier));
}

WebAutomationSessionProxy::WebAutomationSessionProxy(const String& sessionIdentifier)
    : m_sessionIdentifier(sessionIdentifier)
    , m_scriptObjectIdentifier(JSC::PrivateName::Description, "automationSessionProxy"_s)
{
    WebProcess::singleton().addMessageReceiver(Messages::WebAutomationSessionProxy::messageReceiverName(), *this);
#if ENABLE(WEBDRIVER_BIDI)
    AutomationInstrumentation::setClient(*this);
#endif
}

WebAutomationSessionProxy::~WebAutomationSessionProxy() = default;

NODELETE static bool isValidNodeHandle(const String& nodeHandle)
{
    // Node identifier has the following format:
    // node-XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX
    // 01234567890123456789012345678901234567890
    // where X is a valid hexadecimal value in upper case.
    if (nodeHandle.length() != 41)
        return false;

    if (nodeHandle[0] != 'n' || nodeHandle[1] != 'o' || nodeHandle[2] != 'd' || nodeHandle[3] != 'e')
        return false;

    for (unsigned i = 4; i < 41; ++i) {
        switch (i) {
        case 4:
        case 13:
        case 18:
        case 23:
        case 28:
            if (nodeHandle[i] != '-')
                return false;
            break;
        default:
            if (!(nodeHandle[i] >= '0' && nodeHandle[i] <= '9') && !(nodeHandle[i] >= 'A' && nodeHandle[i] <= 'F'))
                return false;
            break;
        }
    }

    return true;
}

static JSValueRef isValidNodeIdentifier(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    ASSERT_ARG(argumentCount, argumentCount == 1);
    ASSERT_ARG(arguments, JSValueIsString(context, arguments[0]));

    if (argumentCount != 1)
        return JSValueMakeUndefined(context);

    RefPtr nodeIdentifier = adoptRef(JSValueToStringCopy(context, arguments[0], exception));
    return JSValueMakeBoolean(context, isValidNodeHandle(nodeIdentifier->string()));
}

static std::optional<std::pair<WebCore::FrameIdentifier, String>> frameAndNodeIdentifierArguments(JSContextRef context, size_t rawArgumentCount, const JSValueRef rawArguments[], JSValueRef* exception)
{
    // This is using the JSC C API so we cannot take a std::span in argument directly.
    auto arguments = unsafeMakeSpan(rawArguments, rawArgumentCount);

    ASSERT(arguments.size() == 2);
    ASSERT(JSValueIsNumber(context, arguments[0]));
    ASSERT(JSValueIsString(context, arguments[1]));

    if (arguments.size() != 2)
        return std::nullopt;

    auto rawFrameID = JSValueToNumber(context, arguments[0], exception);
    if (!ObjectIdentifier<WebCore::FrameIdentifierType>::isValidIdentifier(rawFrameID))
        return std::nullopt;

    RefPtr nodeIdentifier = adoptRef(JSValueToStringCopy(context, arguments[1], exception));
    return std::make_pair(WebCore::FrameIdentifier(rawFrameID), nodeIdentifier->string());
}

static JSValueRef isKnownReferenceCallback(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t rawArgumentCount, const JSValueRef rawArguments[], JSValueRef* exception)
{
    auto frameAndNode = frameAndNodeIdentifierArguments(context, rawArgumentCount, rawArguments, exception);
    if (!frameAndNode)
        return JSValueMakeUndefined(context);

    RefPtr automationSessionProxy = WebProcess::singleton().automationSessionProxy();
    if (!automationSessionProxy)
        return JSValueMakeUndefined(context);

    return JSValueMakeBoolean(context, automationSessionProxy->isKnownReference(frameAndNode->first, frameAndNode->second));
}

static JSValueRef addKnownReferenceCallback(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t rawArgumentCount, const JSValueRef rawArguments[], JSValueRef* exception)
{
    auto frameAndNode = frameAndNodeIdentifierArguments(context, rawArgumentCount, rawArguments, exception);
    if (!frameAndNode)
        return JSValueMakeUndefined(context);

    RefPtr automationSessionProxy = WebProcess::singleton().automationSessionProxy();
    if (!automationSessionProxy)
        return JSValueMakeUndefined(context);

    automationSessionProxy->addKnownReference(frameAndNode->first, frameAndNode->second);
    return JSValueMakeUndefined(context);
}

// Small because a miss is cheap and never wrong: WebAutomationSession holds the
// authoritative record, so an evicted entry costs one synchronous lookup.
static constexpr unsigned maxCachedReferencesPerFrame = 1000;

bool WebAutomationSessionProxy::isKnownReference(WebCore::FrameIdentifier frameID, const String& nodeHandle)
{
    {
        Borrow knownReferences { m_knownReferences };
        auto findResult = knownReferences->find(frameID);
        if (findResult != knownReferences->end() && findResult->value.contains(nodeHandle))
            return true;
    }

    // This process has no record of the handle, which is also what a process that
    // replaced the previous one after a browsing-context-group swap would see. Only
    // the UI process can tell those apart. Reached solely on the resolution-failure
    // path, so the synchronous round trip does not sit in front of normal traffic.
    auto sendResult = protect(WebProcess::singleton().parentProcessConnection())->sendSync(Messages::WebAutomationSession::IsKnownNodeReference(frameID, nodeHandle), 0);
    auto [isKnown] = sendResult.takeReplyOr(false);
    return isKnown;
}

void WebAutomationSessionProxy::addKnownReference(WebCore::FrameIdentifier frameID, const String& nodeHandle)
{
    auto& references = m_knownReferences.add(frameID, ListHashSet<String>()).iterator->value;
    references.add(nodeHandle);
    if (references.size() > maxCachedReferencesPerFrame)
        references.removeFirst();

    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebAutomationSession::AddKnownNodeReference(frameID, nodeHandle), 0);
}

static JSValueRef evaluate(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    ASSERT_ARG(argumentCount, argumentCount == 1);
    ASSERT_ARG(arguments, JSValueIsString(context, arguments[0]));

    if (argumentCount != 1)
        return JSValueMakeUndefined(context);

    RefPtr script = adoptRef(JSValueToStringCopy(context, arguments[0], exception));
    if (!script)
        return JSValueMakeUndefined(context);

    auto* globalObject = toJS(context);
    JSC::JSLockHolder locker(globalObject);
    NakedPtr<JSC::Exception> evaluationException;
    auto result = JSC::profiledEvaluate(globalObject, JSC::ProfilingReason::API, JSC::makeSource(script->string(), JSC::SourceOrigin { }, JSC::SourceTaintedOrigin::Untainted), JSC::JSValue(), evaluationException);
    if (evaluationException) {
        if (exception)
            *exception = toRef(globalObject, evaluationException->value());
        return JSValueMakeUndefined(context);
    }
    return toRef(globalObject, result);
}

#if ENABLE(WEBDRIVER_BIDI)
static JSValueRef callFunctionWithUserActivation(JSContextRef context, JSObjectRef, JSObjectRef, size_t rawArgumentCount, const JSValueRef rawArguments[], JSValueRef* exception)
{
    auto arguments = unsafeMakeSpan(rawArguments, rawArgumentCount);
    if (arguments.size() < 3) {
        auto* globalObject = toJS(context);
        JSC::JSLockHolder locker(globalObject);
        if (exception)
            *exception = toRef(JSC::createTypeError(globalObject, "Invalid arguments for function invocation."_s));
        ASSERT_NOT_REACHED();
        return JSValueMakeUndefined(context);
    }

    auto userActivation = arguments[0];
    auto function = arguments[1];
    auto thisValue = arguments[2];
    auto argumentValues = arguments.subspan(3);

    ASSERT(JSValueIsBoolean(context, userActivation));
    ASSERT(JSValueIsObject(context, function));

    auto* globalObject = toJS(context);
    JSC::JSLockHolder locker(globalObject);
    if (!JSValueIsBoolean(context, userActivation) || !JSValueIsObject(context, function)) {
        if (exception)
            *exception = toRef(JSC::createTypeError(globalObject, "Invalid arguments for function invocation."_s));
        return JSValueMakeUndefined(context);
    }

    auto functionValue = toJS(globalObject, function);
    auto callData = JSC::getCallData(functionValue);
    if (callData.type == JSC::CallData::Type::None) {
        if (exception)
            *exception = toRef(JSC::createTypeError(globalObject, "Function declaration did not evaluate to a callable value."_s));
        return JSValueMakeUndefined(context);
    }

    JSC::MarkedArgumentBuffer functionArguments;
    functionArguments.ensureCapacity(argumentValues.size());
    for (auto argument : argumentValues)
        functionArguments.append(toJS(globalObject, argument));
    if (functionArguments.hasOverflowed()) {
        if (exception)
            *exception = toRef(JSC::createOutOfMemoryError(globalObject));
        return JSValueMakeUndefined(context);
    }

    auto invokeFunction = [&] {
        NakedPtr<JSC::Exception> functionException;
        auto result = JSC::profiledCall(globalObject, JSC::ProfilingReason::API, functionValue, callData, toJS(globalObject, thisValue), functionArguments, functionException);
        if (functionException) {
            if (exception)
                *exception = toRef(globalObject, functionException->value());
            return JSValueMakeUndefined(context);
        }
        return toRef(globalObject, result);
    };

    if (!JSValueToBoolean(context, userActivation))
        return invokeFunction();

    auto* domGlobalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(globalObject);
    RefPtr document = domGlobalObject ? dynamicDowncast<WebCore::Document>(domGlobalObject->scriptExecutionContext()) : nullptr;
    if (!document) {
        if (exception)
            *exception = toRef(JSC::createTypeError(globalObject, "Function target does not have a document."_s));
        return JSValueMakeUndefined(context);
    }

    WebCore::UserGestureIndicator gestureIndicator { WebCore::IsProcessingUserGesture::Yes, document.get() };
    return invokeFunction();
}

static JSValueRef isPromise(JSContextRef context, JSObjectRef, JSObjectRef, size_t rawArgumentCount, const JSValueRef rawArguments[], JSValueRef*)
{
    auto arguments = unsafeMakeSpan(rawArguments, rawArgumentCount);
    if (arguments.size() != 1) {
        ASSERT_NOT_REACHED();
        return JSValueMakeBoolean(context, false);
    }

    auto* globalObject = toJS(context);
    JSC::JSLockHolder locker(globalObject);
    return JSValueMakeBoolean(context, dynamicDowncast<JSC::JSPromise>(toJS(globalObject, arguments[0])));
}

// Returns the text that an uncaught exception gets for an error or a DOMException, which doesn't run page script, or
// null if there's none.
static JSValueRef textForError(JSContextRef context, JSObjectRef, JSObjectRef, size_t argumentCount, const JSValueRef arguments[], JSValueRef*)
{
    if (argumentCount != 1 || !JSValueIsObject(context, arguments[0]))
        return JSValueMakeNull(context);

    auto* globalObject = toJS(context);
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject->vm();
    JSC::JSLockHolder locker(vm);
    auto value = toJS(globalObject, arguments[0]);
    // retrieveErrorMessage() calls toString() on other objects.
    if (JSC::asObject(value)->type() != JSC::ErrorInstanceType)
        return JSValueMakeNull(context);

    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    // The text is empty if converting the message threw, for example because it's a symbol.
    auto text = WebCore::retrieveErrorMessage(*globalObject, vm, value, scope);
    if (text.isEmpty())
        return JSValueMakeNull(context);
    return toJSValue(context, text);
}
#endif

static JSValueRef createUUID(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    return toJSValue(context, String { convertToASCIIUppercase(createVersion4UUIDString()) });
}

String WebAutomationSessionProxy::errorTypeFromJavaScriptExceptionName(const String& exceptionName)
{
    auto errorType = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::ErrorMessage>(exceptionName)
        .value_or(Inspector::Protocol::Automation::ErrorMessage::JavaScriptError);
    return Inspector::Protocol::AutomationHelpers::getEnumConstantValue(errorType);
}

// Creating the first wrapper of a DOM class in a realm caches the class's structure there, so an object
// whose class has a cached structure in its own realm is a platform object.
// FIXME: DOM iterators also have cached structures but aren't platform objects, so they're serialized
// without their properties.
static bool isPlatformObject(JSC::JSObject& object)
{
    auto* globalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(object.realmMayBeNull());
    return globalObject && WebCore::getCachedDOMStructure(*globalObject, object.classInfo());
}

// Returns the type that https://w3c.github.io/webdriver-bidi/#serialize-as-a-remote-value gives an object, or null for an
// ordinary object, which is serialized as a mapping. The checks look at internal slots and wrapper classes, so the result
// doesn't depend on the object's realm or on anything page script can override.
static ASCIILiteral bidiRemoteValueTypeForObject(JSC::JSObject& object)
{
    // The spec checks IsArray() first, which looks through a proxy to its target. This reports
    // a proxy of an array as a proxy instead.
    if (object.type() == JSC::ProxyObjectType)
        return "proxy"_s;
    // This includes Array.prototype and WebIDL observable arrays.
    if (object.inherits<JSC::JSArray>())
        return "array"_s;

    switch (object.type()) {
    case JSC::RegExpObjectType:
        // Unlike the spec's IsRegExp(), this ignores Symbol.match, which page script controls.
        return "regexp"_s;
    case JSC::JSDateType:
        return "date"_s;
    case JSC::JSMapType:
        return "map"_s;
    case JSC::JSSetType:
        return "set"_s;
    case JSC::JSWeakMapType:
        return "weakmap"_s;
    case JSC::JSWeakSetType:
        return "weakset"_s;
    case JSC::JSGeneratorType:
    case JSC::JSAsyncGeneratorType:
        return "generator"_s;
    case JSC::ErrorInstanceType:
        // This includes DOMException.
        return "error"_s;
    case JSC::JSPromiseType:
        return "promise"_s;
    case JSC::ArrayBufferType:
        return "arraybuffer"_s;
    default:
        break;
    }

    if (JSC::isTypedArrayType(object.type()))
        return "typedarray"_s;

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = object.vm();
    if (WebCore::JSNodeList::toWrapped(vm, &object))
        return "nodelist"_s;
    if (WebCore::JSHTMLCollection::toWrapped(vm, &object))
        return "htmlcollection"_s;
    if (object.inherits<WebCore::JSNode>())
        return "node"_s;
    if (object.inherits<WebCore::JSWindowProxy>())
        return "window"_s;
    if (isPlatformObject(object))
        return "object"_s;
    if (object.isCallable())
        return "function"_s;

    return { };
}

static JSValueRef bidiRemoteValueType(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    if (argumentCount != 1 || !JSValueIsObject(context, arguments[0]))
        return JSValueMakeNull(context);

    auto type = bidiRemoteValueTypeForObject(*JSC::asObject(toJS(toJS(context), arguments[0])));
    if (type.isNull())
        return JSValueMakeNull(context);
    return toJSValue(context, type);
}

static JSValueRef frameIdentifierForWindowProxy(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    if (argumentCount != 1 || !JSValueIsObject(context, arguments[0]))
        return JSValueMakeNull(context);

    auto* windowProxyWrapper = dynamicDowncast<WebCore::JSWindowProxy>(JSC::asObject(toJS(toJS(context), arguments[0])));
    RefPtr windowProxy = windowProxyWrapper ? windowProxyWrapper->windowProxy() : nullptr;
    RefPtr frame = windowProxy ? windowProxy->frame() : nullptr;
    if (!frame)
        return JSValueMakeNull(context);

    // A string, because a frame identifier doesn't always fit in a double.
    return toJSValue(context, String::number(frame->frameID().toUInt64()));
}

static JSValueRef shadowRootMode(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    if (argumentCount != 1 || !JSValueIsObject(context, arguments[0]))
        return JSValueMakeNull(context);

    auto* nodeWrapper = dynamicDowncast<WebCore::JSNode>(JSC::asObject(toJS(toJS(context), arguments[0])));
    RefPtr shadowRoot = nodeWrapper ? dynamicDowncast<WebCore::ShadowRoot>(nodeWrapper->wrapped()) : nullptr;
    if (!shadowRoot)
        return JSValueMakeNull(context);

    switch (shadowRoot->mode()) {
    case WebCore::ShadowRootMode::Open:
        return toJSValue(context, "open"_s);
    case WebCore::ShadowRootMode::Closed:
    case WebCore::ShadowRootMode::UserAgent:
        // Page script can't reach a user agent shadow root, so it is at least as private as a closed one.
        return toJSValue(context, "closed"_s);
    }

    ASSERT_NOT_REACHED();
    return JSValueMakeNull(context);
}

static JSValueRef shadowRootForElement(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    if (argumentCount != 1 || !JSValueIsObject(context, arguments[0]))
        return JSValueMakeNull(context);

    JSObjectRef object = JSValueToObject(context, arguments[0], exception);
    auto elementWrapper = object ? dynamicDowncast<WebCore::JSElement>(toJS(object)) : nullptr;
    if (!elementWrapper)
        return JSValueMakeNull(context);

    RefPtr shadowRoot = elementWrapper->wrapped().shadowRoot();
    if (!shadowRoot || shadowRoot->mode() == WebCore::ShadowRootMode::UserAgent)
        return JSValueMakeNull(context);

    // A new wrapper for the shadow root belongs in the element's realm, which may not be the caller's.
    auto* globalObject = toJS(context);
    auto* elementGlobalObject = elementWrapper->realm();

    // C API callbacks run with the JSC lock dropped, and toJS() may need to create the shadow root's wrapper.
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject->vm();
    JSC::JSLockHolder locker(vm);
    return toRef(globalObject, WebCore::toJS(globalObject, elementGlobalObject, static_cast<WebCore::Node&>(*shadowRoot)));
}

// accessibilityPropertiesForElement(element, includeRole, includeName, updateCache) returns [role, name] for an element, with
// null for a property that wasn't asked for, or null when the element has no accessibility object. An array is returned
// rather than an object, so that page script can't change what the caller reads through accessors on Object.prototype.
// The caller asks for a cache update once per command, since updating it lays out the page.
static JSValueRef accessibilityPropertiesForElement(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t rawArgumentCount, const JSValueRef rawArguments[], JSValueRef* exception)
{
    // This is using the JSC C API so we cannot take a std::span in argument directly.
    auto arguments = unsafeMakeSpan(rawArguments, rawArgumentCount);
    if (arguments.size() != 4 || !JSValueIsObject(context, arguments[0]))
        return JSValueMakeNull(context);

    JSObjectRef object = JSValueToObject(context, arguments[0], exception);
    auto elementWrapper = object ? dynamicDowncast<WebCore::JSElement>(toJS(object)) : nullptr;
    if (!elementWrapper)
        return JSValueMakeNull(context);

    bool includeRole = JSValueToBoolean(context, arguments[1]);
    bool includeName = JSValueToBoolean(context, arguments[2]);
    bool updateCache = JSValueToBoolean(context, arguments[3]);

    Ref element = elementWrapper->wrapped();
    WebCore::AXObjectCache::enableAccessibility();
    CheckedPtr axObjectCache = protect(element->document())->axObjectCache();
    if (!axObjectCache)
        return JSValueMakeNull(context);

    // Without a layout and cache update, an element whose renderer was just created has no accessibility object.
    if (updateCache)
        axObjectCache->performDeferredCacheUpdate(ForceLayout::Yes);
    RefPtr axObject = axObjectCache->exportedGetOrCreate(element.get());
    if (!axObject)
        return JSValueMakeNull(context);

    JSValueRef properties[] = {
        includeRole ? toJSValue(context, axObject->computedRoleString()) : JSValueMakeNull(context),
        includeName ? toJSValue(context, axObject->computedLabel()) : JSValueMakeNull(context),
    };
    return JSObjectMakeArray(context, std::size(properties), properties, exception);
}

// A script can throw an object whose name or message can't be converted to a string, such as a symbol.
static String toStringIgnoringExceptions(JSContextRef context, JSValueRef value)
{
    RefPtr string = adoptRef(JSValueToStringCopy(context, value, nullptr));
    return string ? string->string() : String();
}

template<bool isBidi>
static JSValueRef evaluateJavaScriptCallback(JSContextRef context, JSObjectRef function, JSObjectRef thisObject, size_t rawArgumentCount, const JSValueRef rawArguments[], JSValueRef* exception)
{
    // This is using the JSC C API so we cannot take a std::span in argument directly.
    auto arguments = unsafeMakeSpan(rawArguments, rawArgumentCount);

    ASSERT(arguments.size() == 3);
    ASSERT(JSValueIsNumber(context, arguments[0]));
    ASSERT(JSValueIsNumber(context, arguments[1]));

    RefPtr automationSessionProxy = WebProcess::singleton().automationSessionProxy();
    if (!automationSessionProxy)
        return JSValueMakeUndefined(context);

    auto rawFrameID = JSValueToNumber(context, arguments[0], exception);
    if (!ObjectIdentifier<WebCore::FrameIdentifierType>::isValidIdentifier(rawFrameID))
        return JSValueMakeUndefined(context);

    WebCore::FrameIdentifier frameID(rawFrameID);
    uint64_t rawCallbackID = JSValueToNumber(context, arguments[1], exception);
    if (!WebAutomationSessionProxy::JSCallbackIdentifier::isValidIdentifier(rawCallbackID))
        return JSValueMakeUndefined(context);
    WebAutomationSessionProxy::JSCallbackIdentifier callbackID(rawCallbackID);

    if (JSValueIsString(context, arguments[2])) {
        RefPtr result = adoptRef(JSValueToStringCopy(context, arguments[2], exception));
        automationSessionProxy->didEvaluateJavaScriptFunction(frameID, callbackID, result->string(), { });
    } else if (JSValueIsObject(context, arguments[2])) {
        JSObjectRef error = JSValueToObject(context, arguments[2], exception);
        JSValueRef nameValue = JSObjectGetProperty(context, error, OpaqueJSString::tryCreate("name"_s).get(), exception);
        String exceptionName = toStringIgnoringExceptions(context, nameValue);
        String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::JavaScriptError);
        if (exceptionName == "JavaScriptTimeout"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::JavaScriptTimeout);
        else if (exceptionName == "InternalError"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError);
        else if (exceptionName == "NodeNotFound"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeNotFound);
        else if (exceptionName == "StaleNode"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::StaleNode);
        else if (exceptionName == "InvalidNodeIdentifier"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier);
        else if (exceptionName == "InvalidElementState"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidElementState);
        else if (exceptionName == "InvalidParameter"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidParameter);
        else if (isBidi && exceptionName == "NoSuchHandle"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NoSuchHandle);
        else if (isBidi && exceptionName == "FrameNotFound"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound);
        else if (exceptionName == "InvalidSelector"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidSelector);
        else if (exceptionName == "ElementNotInteractable"_s)
            errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::ElementNotInteractable);

        JSValueRef messageValue = JSObjectGetProperty(context, error, OpaqueJSString::tryCreate("message"_s).get(), exception);
        auto exceptionMessage = toStringIgnoringExceptions(context, messageValue);
        automationSessionProxy->didEvaluateJavaScriptFunction(frameID, callbackID, exceptionMessage, errorType);
    } else {
        String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError);
        automationSessionProxy->didEvaluateJavaScriptFunction(frameID, callbackID, { }, errorType);
    }

    return JSValueMakeUndefined(context);
}

JSObjectRef WebAutomationSessionProxy::scriptObject(JSGlobalContextRef context)
{
    JSC::JSGlobalObject* globalObject = toJS(context);
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject->vm();
    JSC::JSLockHolder locker(vm);
    auto scriptObjectID = JSC::Identifier::fromUid(m_scriptObjectIdentifier);
    if (!globalObject->hasProperty(globalObject, scriptObjectID))
        return nullptr;

    return const_cast<JSObjectRef>(toRef(globalObject, globalObject->get(globalObject, scriptObjectID)));
}

void WebAutomationSessionProxy::setScriptObject(JSGlobalContextRef context, JSObjectRef object)
{
    JSC::JSGlobalObject* globalObject = toJS(context);
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject->vm();
    JSC::JSLockHolder locker(vm);
    auto scriptObjectID = JSC::Identifier::fromUid(m_scriptObjectIdentifier);
    JSC::PutPropertySlot slot(globalObject);
    globalObject->methodTable()->put(globalObject, globalObject, scriptObjectID, toJS(globalObject, object), slot);
}

JSObjectRef WebAutomationSessionProxy::scriptObjectForFrame(WebFrame& frame)
{
    JSGlobalContextRef context = frame.jsContext();
    if (auto* scriptObject = this->scriptObject(context))
        return scriptObject;

    JSValueRef exception = nullptr;
    String script = StringImpl::createWithoutCopying(byteCast<Latin1Character>(std::span { WebAutomationSessionProxyScriptSource }));
    // Page script can make this fail, for example by calling console.log() near the stack limit. A failure isn't
    // cached, so the next call tries again.
    JSObjectRef scriptObjectFunction = const_cast<JSObjectRef>(JSEvaluateScript(context, OpaqueJSString::tryCreate(script).get(), nullptr, nullptr, 0, &exception));
    if (exception || !scriptObjectFunction || !JSValueIsObject(context, scriptObjectFunction))
        return nullptr;

    JSValueRef sessionIdentifier = toJSValue(context, m_sessionIdentifier);
    JSValueRef currentFrameIdentifier = JSValueMakeNumber(context, frame.frameID().toUInt64());
    JSObjectRef evaluateFunction = JSObjectMakeFunctionWithCallback(context, nullptr, evaluate);
    JSObjectRef createUUIDFunction = JSObjectMakeFunctionWithCallback(context, nullptr, createUUID);
    JSObjectRef isValidNodeIdentifierFunction = JSObjectMakeFunctionWithCallback(context, nullptr, isValidNodeIdentifier);
    JSObjectRef isKnownReferenceFunction = JSObjectMakeFunctionWithCallback(context, nullptr, isKnownReferenceCallback);
    JSObjectRef addKnownReferenceFunction = JSObjectMakeFunctionWithCallback(context, nullptr, addKnownReferenceCallback);
    JSObjectRef shadowRootForElementFunction = JSObjectMakeFunctionWithCallback(context, nullptr, shadowRootForElement);
    JSObjectRef bidiRemoteValueTypeFunction = JSObjectMakeFunctionWithCallback(context, nullptr, bidiRemoteValueType);
    JSObjectRef frameIdentifierForWindowProxyFunction = JSObjectMakeFunctionWithCallback(context, nullptr, frameIdentifierForWindowProxy);
    JSObjectRef shadowRootModeFunction = JSObjectMakeFunctionWithCallback(context, nullptr, shadowRootMode);
    JSObjectRef accessibilityPropertiesForElementFunction = JSObjectMakeFunctionWithCallback(context, nullptr, accessibilityPropertiesForElement);
    JSValueRef callFunctionWithUserActivationFunction = JSValueMakeUndefined(context);
    JSValueRef isPromiseFunction = JSValueMakeUndefined(context);
    JSValueRef textForErrorFunction = JSValueMakeUndefined(context);
    JSValueRef createBidiChannelFunction = JSValueMakeUndefined(context);
#if ENABLE(WEBDRIVER_BIDI)
    callFunctionWithUserActivationFunction = JSObjectMakeFunctionWithCallback(context, nullptr, callFunctionWithUserActivation);
    isPromiseFunction = JSObjectMakeFunctionWithCallback(context, nullptr, isPromise);
    textForErrorFunction = JSObjectMakeFunctionWithCallback(context, nullptr, textForError);
    createBidiChannelFunction = JSObjectMakeFunctionWithCallback(context, nullptr, createBidiChannel);
#endif
    JSValueRef arguments[] = { sessionIdentifier, currentFrameIdentifier, evaluateFunction, createUUIDFunction, isValidNodeIdentifierFunction, isKnownReferenceFunction, addKnownReferenceFunction, shadowRootForElementFunction, bidiRemoteValueTypeFunction, frameIdentifierForWindowProxyFunction, shadowRootModeFunction, accessibilityPropertiesForElementFunction, callFunctionWithUserActivationFunction, isPromiseFunction, textForErrorFunction, createBidiChannelFunction };
    JSObjectRef scriptObject = const_cast<JSObjectRef>(JSObjectCallAsFunction(context, scriptObjectFunction, nullptr, std::size(arguments), arguments, &exception));
    if (exception || !scriptObject || !JSValueIsObject(context, scriptObject))
        return nullptr;

    setScriptObject(context, scriptObject);
    return scriptObject;
}

std::expected<Ref<WebCore::Element>, String> WebAutomationSessionProxy::elementForNodeHandle(WebFrame& frame, const String& nodeHandle)
{
    // Don't use scriptObjectForFrame() since a missing script object means every
    // reference this frame issued belongs to a previous document. Using
    // scriptObjectForFrame() would make a new script object if it can't find one,
    // preventing us from returning fast.
    JSGlobalContextRef context = frame.jsContext();
    auto* scriptObject = this->scriptObject(context);
    if (!scriptObject) {
        if (isKnownReference(frame.frameID(), nodeHandle))
            return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::StaleNode));
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeNotFound));
    }

    JSValueRef functionArguments[] = {
        toJSValue(context, nodeHandle)
    };
    JSValueRef exception = nullptr;

    JSValueRef result = callPropertyFunction(context, scriptObject, "nodeForIdentifier"_s, std::size(functionArguments), functionArguments, &exception);

    if (exception) {
        String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::JavaScriptError);
        if (JSValueIsObject(context, exception)) {
            JSObjectRef exceptionObject = JSValueToObject(context, exception, nullptr);
            JSValueRef nameValue = JSObjectGetProperty(context, exceptionObject, OpaqueJSString::tryCreate("name"_s).get(), nullptr);
            String exceptionName;
            if (RefPtr nameString = adoptRef(JSValueToStringCopy(context, nameValue, nullptr)))
                exceptionName = nameString->string();
            errorType = errorTypeFromJavaScriptExceptionName(exceptionName);
        }
        return makeUnexpected(WTF::move(errorType));
    }

    JSObjectRef element = JSValueToObject(context, result, nullptr);
    if (!element)
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError));

    auto elementWrapper = dynamicDowncast<WebCore::JSElement>(toJS(element));
    if (!elementWrapper)
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier));

    return Ref { elementWrapper->wrapped() };
}

RefPtr<WebCore::Node> WebAutomationSessionProxy::nodeForNodeHandle(WebFrame& frame, const String& nodeHandle)
{
    JSGlobalContextRef context = frame.jsContext();
    auto* scriptObject = this->scriptObject(context);
    if (!scriptObject)
        return nullptr;

    JSValueRef functionArguments[] = {
        toJSValue(context, nodeHandle)
    };
    JSValueRef exception = nullptr;

    JSValueRef result = callPropertyFunction(context, scriptObject, "nodeForSharedId"_s, std::size(functionArguments), functionArguments, &exception);
    if (exception)
        return nullptr;

    JSObjectRef object = JSValueToObject(context, result, nullptr);
    if (!object)
        return nullptr;

    auto nodeWrapper = dynamicDowncast<WebCore::JSNode>(toJS(object));
    if (!nodeWrapper)
        return nullptr;

    return &nodeWrapper->wrapped();
}

String WebAutomationSessionProxy::nodeHandleForNode(WebFrame& frame, WebCore::Node& node)
{
    JSGlobalContextRef context = frame.jsContext();
    if (!context)
        return { };

    // No need to track the main frame, this is handled by didClearWindowObjectForFrame.
    if (RefPtr coreLocalFrame = frame.coreLocalFrame(); coreLocalFrame && !coreLocalFrame->isMainFrame())
        ensureObserverForFrame(frame);

    // The node may not have a handle yet, so this makes a script object if the frame has none.
    JSObjectRef scriptObject = scriptObjectForFrame(frame);
    if (!scriptObject)
        return { };

    auto* globalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(toJS(context));
    if (!globalObject)
        return { };

    JSValueRef nodeValue;
    {
        SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject->vm();
        JSC::JSLockHolder locker(vm);
        nodeValue = toRef(globalObject, WebCore::toJS(globalObject, globalObject, node));
    }

    JSValueRef functionArguments[] = { nodeValue };
    JSValueRef exception = nullptr;
    JSValueRef result = callPropertyFunction(context, scriptObject, "sharedIdForNode"_s, std::size(functionArguments), functionArguments, &exception);
    if (exception || !result || !JSValueIsString(context, result))
        return { };

    RefPtr handle = adoptRef(JSValueToStringCopy(context, result, nullptr));
    return handle ? handle->string() : String();
}

WebCore::AccessibilityObject* WebAutomationSessionProxy::getAccessibilityObjectForNode(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, String& errorType)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        return nullptr;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    if (!frame || !frame->coreLocalFrame() || !frame->coreLocalFrame()->view()) {
        errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        return nullptr;
    }

    if (!isValidNodeHandle(nodeHandle)) {
        errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier);
        return nullptr;
    }

    auto coreElementOrError = elementForNodeHandle(*frame, nodeHandle);
    if (!coreElementOrError) {
        errorType = coreElementOrError.error();
        return nullptr;
    }
    Ref coreElement = WTF::move(*coreElementOrError);

    WebCore::AXObjectCache::enableAccessibility();

    if (CheckedPtr axObjectCache = protect(coreElement->document())->axObjectCache()) {
        // Force a layout and cache update. If we don't, and this request has come in before the render tree was built,
        // the accessibility object for this element will not be created (because it doesn't yet have its renderer).
        axObjectCache->performDeferredCacheUpdate(ForceLayout::Yes);

        if (auto* axObject = axObjectCache->exportedGetOrCreate(coreElement.get()))
            return axObject;
    }

    errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError);
    return nullptr;
}

void WebAutomationSessionProxy::ensureObserverForFrame(WebFrame& frame)
{
    // If the frame and LocalDOMWindow have become disconnected, then frame is already being destroyed
    // and there is no way to get access to the frame from the observer's LocalDOMWindow reference.
    RefPtr coreLocalFrame = frame.coreLocalFrame();
    RefPtr window = coreLocalFrame ? coreLocalFrame->window() : nullptr;
    if (!window || !window->frame())
        return;

    if (m_frameObservers.contains(frame.frameID()))
        return;

    auto frameID = frame.frameID();
    m_frameObservers.set(frameID, WebAutomationDOMWindowObserver::create(*window, [this, protectedThis = Ref { *this }, frameID] (WebAutomationDOMWindowObserver&) {
        willDestroyGlobalObjectForFrame(frameID);
    }));
}

void WebAutomationSessionProxy::didClearWindowObjectForFrame(WebFrame& frame)
{
    willDestroyGlobalObjectForFrame(frame.frameID());
}

#if ENABLE(WEBDRIVER_BIDI)
static void discardBidiHandleState(JSC::JSObject* scriptObject)
{
    if (!scriptObject)
        return;

    // The back-forward cache can restore the same global. A direct property write
    // drops its old handle table and is safe when WebCore disallows script.
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = scriptObject->realm()->vm();
    JSC::JSLockHolder locker(vm);
    scriptObject->putDirect(vm, JSC::Identifiers::_bidiHandleStateAtom(), JSC::jsUndefined());
}
#endif

void WebAutomationSessionProxy::willDestroyGlobalObjectForFrame(WebCore::FrameIdentifier frameID)
{
#if ENABLE(WEBDRIVER_BIDI)
    discardBidiHandleState(m_bidiHandleOwners.take(frameID).get());
#endif

    // The observer is no longer needed, let it become GC'd and unregister itself from LocalDOMWindow.
    if (m_frameObservers.contains(frameID))
        m_frameObservers.remove(frameID);

    String errorMessage = "Callback was not called before the unload event."_s;
    String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);

    auto map = m_webFramePendingEvaluateJavaScriptCallbacksMap.take(frameID);
    for (auto& callback : borrow(map).values())
        callback(String(errorMessage), String(errorType));
}

void WebAutomationSessionProxy::endAutomationSession()
{
    WebProcess::singleton().removeMessageReceiver(Messages::WebAutomationSessionProxy::messageReceiverName());
#if ENABLE(WEBDRIVER_BIDI)
    AutomationInstrumentation::clearClient();
    WebProcess::singleton().clearBidiPreloadScripts(m_sessionIdentifier);

    // Invalidate outstanding evaluations before completing them.
    auto bidiHandleOwners = std::exchange(m_bidiHandleOwners, { });
    for (auto& scriptObject : borrow(bidiHandleOwners).values())
        discardBidiHandleState(scriptObject.get());
#endif

    // A script can still be pending at session teardown (e.g. one blocked on an open user prompt). Each
    // completion handler is the evaluate message's async reply and must be called exactly once, so invoke
    // any remaining ones with an error before they are destroyed.
    String errorMessage = "Callback was not called before the automation session was destroyed."_s;
    String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError);

    auto pendingCallbacksMap = std::exchange(m_webFramePendingEvaluateJavaScriptCallbacksMap, { });
    for (auto& frameCallbacks : borrow(pendingCallbacksMap).values()) {
        for (auto& callback : borrow(frameCallbacks).values())
            callback(String(errorMessage), String(errorType));
    }

    m_frameObservers.clear();
}

void WebAutomationSessionProxy::evaluateJavaScriptFunction(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, const String& function, const Vector<String>& arguments, bool expectsImplicitCallbackArgument, bool forceUserGesture, std::optional<double> callbackTimeout, CompletionHandler<void(String&&, String&&)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler({ }, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound));
    RefPtr frame = optionalFrameID ? WebProcess::singleton().webFrame(*optionalFrameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr window = coreLocalFrame ? coreLocalFrame->window() : nullptr;
    if (!window || !window->frame())
        return completionHandler({ }, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound));

    // No need to track the main frame, this is handled by didClearWindowObjectForFrame.
    if (!coreLocalFrame->isMainFrame())
        ensureObserverForFrame(*frame);

    JSObjectRef scriptObject = scriptObjectForFrame(*frame);
    if (!scriptObject)
        return completionHandler({ }, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError));

    auto frameID = frame->frameID();
    JSValueRef exception = nullptr;
    JSGlobalContextRef context = frame->jsContext();
    auto callbackID = JSCallbackIdentifier::generate();

    auto result = m_webFramePendingEvaluateJavaScriptCallbacksMap.add(frameID, HashMap<JSCallbackIdentifier, CompletionHandler<void(String&&, String&&)>>());
    result.iterator->value.set(callbackID, WTF::move(completionHandler));

    JSValueRef functionArguments[] = {
        toJSValue(context, function),
        toJSArray(context, arguments, toJSValue, &exception),
        JSValueMakeBoolean(context, expectsImplicitCallbackArgument),
        JSValueMakeBoolean(context, forceUserGesture),
        JSValueMakeNumber(context, frameID.toUInt64()),
        JSValueMakeNumber(context, callbackID.toUInt64()),
        JSObjectMakeFunctionWithCallback(context, nullptr, evaluateJavaScriptCallback<false>),
        JSValueMakeNumber(context, callbackTimeout.value_or(-1))
    };

    auto isProcessingUserGesture = forceUserGesture ? std::optional { WebCore::IsProcessingUserGesture::Yes } : std::nullopt;
    WebCore::UserGestureIndicator gestureIndicator { isProcessingUserGesture, protect(frame->coreLocalFrame()->document()) };
    callPropertyFunction(context, scriptObject, "evaluateJavaScriptFunction"_s, std::size(functionArguments), functionArguments, &exception);

    if (!exception)
        return;

    String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError);

    String exceptionMessage;
    if (JSValueIsObject(context, exception)) {
        JSValueRef messageValue = JSObjectGetProperty(context, const_cast<JSObjectRef>(exception), OpaqueJSString::tryCreate("message"_s).get(), nullptr);
        exceptionMessage = adoptRef(JSValueToStringCopy(context, messageValue, nullptr))->string();
    } else
        exceptionMessage = adoptRef(JSValueToStringCopy(context, exception, nullptr))->string();

    didEvaluateJavaScriptFunction(frameID, callbackID, exceptionMessage, errorType);
}

void WebAutomationSessionProxy::didEvaluateJavaScriptFunction(WebCore::FrameIdentifier frameID, JSCallbackIdentifier callbackID, const String& result, const String& errorType)
{
    CompletionHandler<void(String&&, String&&)> callback;

    auto findResult = m_webFramePendingEvaluateJavaScriptCallbacksMap.find(frameID);
    if (findResult != m_webFramePendingEvaluateJavaScriptCallbacksMap.end()) {
        callback = findResult->value.take(callbackID);
        if (findResult->value.isEmpty())
            m_webFramePendingEvaluateJavaScriptCallbacksMap.remove(findResult);
    }

    if (callback)
        callback(String(result), String(errorType));
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSessionProxy::evaluateBidiScript(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, const String& expression, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, BidiScriptResultOwnership resultOwnership, bool userActivation, std::optional<double> callbackTimeout, CompletionHandler<void(String&&, std::optional<RealmIdentifier>, String&&)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound));

    RefPtr frame = optionalFrameID ? WebProcess::singleton().webFrame(*optionalFrameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr window = coreLocalFrame ? coreLocalFrame->window() : nullptr;
    if (!window || !window->frame())
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    // No need to track the main frame, this is handled by didClearWindowObjectForFrame.
    if (!coreLocalFrame->isMainFrame())
        ensureObserverForFrame(*frame);

    JSObjectRef scriptObject = scriptObjectForFrame(*frame);
    if (!scriptObject)
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError));

    auto frameID = frame->frameID();
    auto executionRealmIdentifier = ensureRealmForFrame(*coreLocalFrame);
    if (!executionRealmIdentifier)
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    JSValueRef exception = nullptr;
    JSGlobalContextRef context = frame->jsContext();
    bool resultOwnershipRoot = resultOwnership == BidiScriptResultOwnership::Root;
    if (resultOwnershipRoot) {
        JSC::JSLockHolder locker(toJS(context));
        m_bidiHandleOwners.set(frameID, JSC::Weak<JSC::JSObject> { toJS(scriptObject) });
    }
    auto callbackID = JSCallbackIdentifier::generate();

    auto result = m_webFramePendingEvaluateJavaScriptCallbacksMap.add(frameID, HashMap<JSCallbackIdentifier, CompletionHandler<void(String&&, String&&)>>());
    result.iterator->value.set(callbackID, [completionHandler = WTF::move(completionHandler), executionRealmIdentifier](String&& result, String&& errorType) mutable {
        completionHandler(WTF::move(result), executionRealmIdentifier, WTF::move(errorType));
    });

    JSValueRef functionArguments[] = {
        toJSValue(context, expression),
        JSValueMakeBoolean(context, awaitPromise),
        maxObjectDepth ? JSValueMakeNumber(context, *maxObjectDepth) : JSValueMakeNull(context),
        maxDomDepth ? JSValueMakeNumber(context, *maxDomDepth) : JSValueMakeNull(context),
        toJSValue(context, includeShadowTree),
        JSValueMakeBoolean(context, resultOwnershipRoot),
        JSValueMakeBoolean(context, userActivation),
        JSValueMakeNumber(context, frameID.toUInt64()),
        JSValueMakeNumber(context, callbackID.toUInt64()),
        JSObjectMakeFunctionWithCallback(context, nullptr, evaluateJavaScriptCallback<true>),
        JSValueMakeNumber(context, callbackTimeout.value_or(-1))
    };

    WebCore::UserGestureIndicator gestureIndicator { std::nullopt, protect(frame->coreLocalFrame()->document()) };
    callPropertyFunction(context, scriptObject, "evaluateBidiScript"_s, std::size(functionArguments), functionArguments, &exception);

    if (!exception)
        return;

    String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError);
    String exceptionMessage;
    if (JSValueIsObject(context, exception)) {
        JSValueRef messageValue = JSObjectGetProperty(context, const_cast<JSObjectRef>(exception), OpaqueJSString::tryCreate("message"_s).get(), nullptr);
        exceptionMessage = adoptRef(JSValueToStringCopy(context, messageValue, nullptr))->string();
    } else
        exceptionMessage = adoptRef(JSValueToStringCopy(context, exception, nullptr))->string();

    didEvaluateJavaScriptFunction(frameID, callbackID, exceptionMessage, errorType);
}

void WebAutomationSessionProxy::releaseBidiHandles(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, std::optional<RealmIdentifier> expectedRealmIdentifier, Vector<String>&& handles, CompletionHandler<void(std::expected<void, String>&&)>&& completionHandler)
{
    using ErrorMessage = Inspector::Protocol::Automation::ErrorMessage;
    using Inspector::Protocol::AutomationHelpers::getEnumConstantValue;

    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler(makeUnexpected(getEnumConstantValue(ErrorMessage::WindowNotFound)));

    RefPtr frame = optionalFrameID ? WebProcess::singleton().webFrame(*optionalFrameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr window = coreLocalFrame ? coreLocalFrame->window() : nullptr;
    if (!window || !window->frame())
        return completionHandler(makeUnexpected(getEnumConstantValue(ErrorMessage::FrameNotFound)));
    if (expectedRealmIdentifier && realmIdentifierForFrame(*coreLocalFrame) != expectedRealmIdentifier)
        return completionHandler(makeUnexpected(getEnumConstantValue(ErrorMessage::FrameNotFound)));

    // Every path that issues handles must register its script object in m_bidiHandleOwners for disown and session teardown.
    if (!m_bidiHandleOwners.contains(frame->frameID()))
        return completionHandler({ });

    JSGlobalContextRef context = frame->jsContext();
    JSObjectRef scriptObject = this->scriptObject(context);
    if (!scriptObject)
        return completionHandler({ });

    JSValueRef exception = nullptr;
    JSValueRef functionArguments[] = { toJSArray(context, handles, toJSValue, &exception) };
    if (!exception)
        callPropertyFunction(context, scriptObject, "releaseBidiHandles"_s, std::size(functionArguments), functionArguments, &exception);
    if (exception)
        return completionHandler(makeUnexpected(getEnumConstantValue(ErrorMessage::InternalError)));
    completionHandler({ });
}
#endif

void WebAutomationSessionProxy::locateNodesForBidi(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, const String& locator, std::optional<Vector<String>>&& startNodeIdentifiers, std::optional<uint64_t> maxNodeCount, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, std::optional<WebCore::FrameIdentifier> containerFrameID, CompletionHandler<void(String&&, String&&)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler({ }, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound));

    RefPtr frame = optionalFrameID ? WebProcess::singleton().webFrame(*optionalFrameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr window = coreLocalFrame ? coreLocalFrame->window() : nullptr;
    if (!window || !window->frame())
        return completionHandler({ }, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    // No need to track the main frame, this is handled by didClearWindowObjectForFrame.
    if (!coreLocalFrame->isMainFrame())
        ensureObserverForFrame(*frame);

    JSObjectRef scriptObject = scriptObjectForFrame(*frame);
    if (!scriptObject)
        return completionHandler({ }, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError));

    JSGlobalContextRef context = frame->jsContext();
    JSValueRef exception = nullptr;
    JSValueRef startNodes = startNodeIdentifiers ? toJSArray(context, *startNodeIdentifiers, toJSValue, &exception) : JSValueMakeNull(context);

    // https://w3c.github.io/webdriver-bidi/#locate-the-container-element
    // The context locator names a child frame, which may be in another process. Its owner element is in this frame's
    // document, possibly in a closed shadow tree that script can't reach.
    JSValueRef containerElement = JSValueMakeNull(context);
    if (containerFrameID) {
        RefPtr childFrame = WebProcess::singleton().webFrame(*containerFrameID);
        RefPtr coreChildFrame = childFrame ? childFrame->coreFrame() : nullptr;
        RefPtr ownerElement = coreChildFrame ? coreChildFrame->ownerElement() : nullptr;
        if (ownerElement && ownerElement->document().frame() == coreLocalFrame.get()) {
            if (auto* globalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(toJS(context))) {
                SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject->vm();
                JSC::JSLockHolder locker(vm);
                containerElement = toRef(globalObject, WebCore::toJS(globalObject, globalObject, static_cast<WebCore::Node&>(*ownerElement)));
            }
        }
    }

    JSValueRef functionArguments[] = {
        toJSValue(context, locator),
        startNodes,
        maxNodeCount ? JSValueMakeNumber(context, *maxNodeCount) : JSValueMakeNull(context),
        maxObjectDepth ? JSValueMakeNumber(context, *maxObjectDepth) : JSValueMakeNull(context),
        maxDomDepth ? JSValueMakeNumber(context, *maxDomDepth) : JSValueMakeNull(context),
        toJSValue(context, includeShadowTree),
        containerElement
    };

    JSValueRef result = callPropertyFunction(context, scriptObject, "locateNodesForBidi"_s, std::size(functionArguments), functionArguments, &exception);
    if (exception || !JSValueIsString(context, result))
        return completionHandler({ }, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError));

    completionHandler(String { adoptRef(JSValueToStringCopy(context, result, nullptr))->string() }, { });
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSessionProxy::evaluateBidiCallFunction(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, std::optional<RealmIdentifier> expectedRealmIdentifier, const String& functionDeclaration, const Vector<String>& arguments, std::optional<String> thisValue, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, bool userActivation, std::optional<double> callbackTimeout, CompletionHandler<void(String&&, std::optional<RealmIdentifier>, String&&)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound));

    RefPtr frame = optionalFrameID ? WebProcess::singleton().webFrame(*optionalFrameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr window = coreLocalFrame ? coreLocalFrame->window() : nullptr;
    if (!window || !window->frame())
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    auto frameID = frame->frameID();
    if (expectedRealmIdentifier && realmIdentifierForFrame(*coreLocalFrame) != expectedRealmIdentifier)
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    if (!coreLocalFrame->isMainFrame())
        ensureObserverForFrame(*frame);

    JSObjectRef scriptObject = scriptObjectForFrame(*frame);
    if (!scriptObject)
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError));

    auto executionRealmIdentifier = ensureRealmForFrame(*coreLocalFrame);
    if (!executionRealmIdentifier || (expectedRealmIdentifier && *executionRealmIdentifier != *expectedRealmIdentifier))
        return completionHandler({ }, std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    JSValueRef exception = nullptr;
    JSGlobalContextRef context = frame->jsContext();
    auto callbackID = JSCallbackIdentifier::generate();

    auto result = m_webFramePendingEvaluateJavaScriptCallbacksMap.add(frameID, HashMap<JSCallbackIdentifier, CompletionHandler<void(String&&, String&&)>>());
    result.iterator->value.set(callbackID, [completionHandler = WTF::move(completionHandler), executionRealmIdentifier](String&& result, String&& errorType) mutable {
        completionHandler(WTF::move(result), executionRealmIdentifier, WTF::move(errorType));
    });

    JSValueRef functionArguments[] = {
        toJSValue(context, functionDeclaration),
        toJSArray(context, arguments, toJSValue, &exception),
        thisValue ? toJSValue(context, *thisValue) : JSValueMakeNull(context),
        JSValueMakeBoolean(context, awaitPromise),
        maxObjectDepth ? JSValueMakeNumber(context, *maxObjectDepth) : JSValueMakeNull(context),
        maxDomDepth ? JSValueMakeNumber(context, *maxDomDepth) : JSValueMakeNull(context),
        toJSValue(context, includeShadowTree),
        JSValueMakeBoolean(context, userActivation),
        JSValueMakeNumber(context, frameID.toUInt64()),
        JSValueMakeNumber(context, callbackID.toUInt64()),
        JSObjectMakeFunctionWithCallback(context, nullptr, evaluateJavaScriptCallback<true>),
        JSValueMakeNumber(context, callbackTimeout.value_or(-1))
    };

    callPropertyFunction(context, scriptObject, "evaluateBidiCallFunction"_s, std::size(functionArguments), functionArguments, &exception);

    if (!exception)
        return;

    // The injected script uses page-replaceable globals, so page script can make it throw any value synchronously.
    String errorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError);
    String exceptionMessage;
    if (JSValueIsObject(context, exception)) {
        JSValueRef messageValue = JSObjectGetProperty(context, const_cast<JSObjectRef>(exception), OpaqueJSString::tryCreate("message"_s).get(), nullptr);
        exceptionMessage = toStringIgnoringExceptions(context, messageValue);
    } else
        exceptionMessage = toStringIgnoringExceptions(context, exception);

    didEvaluateJavaScriptFunction(frameID, callbackID, exceptionMessage, errorType);
}
#endif

void WebAutomationSessionProxy::resolveChildFrameWithOrdinal(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, uint32_t ordinal, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&& completionHandler)
{
    String frameNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound);
    String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);

    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    if (!frame) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr coreChildFrame = coreFrame->tree().scopedChild(ordinal);
    if (!coreChildFrame) {
        completionHandler(frameNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr childFrame = WebFrame::fromCoreFrame(*coreChildFrame);
    if (!childFrame) {
        completionHandler(frameNotFoundErrorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, childFrame->frameID());
}

void WebAutomationSessionProxy::resolveChildFrameWithNodeHandle(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&& completionHandler)
{
    String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
    String frameNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound);

    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    if (!frame) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    if (!isValidNodeHandle(nodeHandle)) {
        String invalidNodeIdentifierErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier);
        completionHandler(invalidNodeIdentifierErrorType, std::nullopt);
        return;
    }

    auto coreElementOrError = elementForNodeHandle(*frame, nodeHandle);
    if (!coreElementOrError) {
        completionHandler(coreElementOrError.error(), std::nullopt);
        return;
    }
    Ref coreElement = WTF::move(*coreElementOrError);

    RefPtr frameElementBase = dynamicDowncast<WebCore::HTMLFrameElementBase>(coreElement.get());
    if (!frameElementBase) {
        completionHandler(frameNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr coreFrameFromElement = frameElementBase->contentFrame();
    if (!coreFrameFromElement) {
        completionHandler(frameNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr frameFromElement = WebFrame::fromCoreFrame(*coreFrameFromElement);
    if (!frameFromElement) {
        completionHandler(frameNotFoundErrorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, frameFromElement->frameID());
}

void WebAutomationSessionProxy::resolveChildFrameWithName(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& name, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&& completionHandler)
{
    String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
    String frameNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound);

    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    if (!frame) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr coreChildFrame = coreFrame->tree().scopedChildByUniqueName(AtomString { name });
    if (!coreChildFrame) {
        completionHandler(frameNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr childFrame = WebFrame::fromCoreFrame(*coreChildFrame);
    if (!childFrame) {
        completionHandler(frameNotFoundErrorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, childFrame->frameID());
}

void WebAutomationSessionProxy::resolveParentFrame(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&& completionHandler)
{
    String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);

    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    if (!frame) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    auto parentFrame = frame->parentFrame();
    if (!parentFrame) {
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, parentFrame->frameID());
}

void WebAutomationSessionProxy::focusFrame(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, CompletionHandler<void(Inspector::CommandResult<void>)>&& callback)
{
    RefPtr<WebCore::Frame> coreFrame;
    if (frameID) {
        RefPtr frame = WebProcess::singleton().webFrame(*frameID);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!frame, WindowNotFound);
        coreFrame = frame->coreFrame();
    } else {
        RefPtr page = WebProcess::singleton().webPage(pageID);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page || !page->corePage(), WindowNotFound);
        coreFrame = page->mainFrame();
    }

    // If frame is no longer connected to the page, then it is
    // closing and it's not possible to focus the frame.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!coreFrame || !coreFrame->page(), WindowNotFound);

    protect(coreFrame->page()->focusController())->setFocusedFrame(coreFrame.get());

    callback({ });
}

static WebCore::Element* containerElementForElement(WebCore::Element& element)
{
    // §13. Element State.
    // https://w3c.github.io/webdriver/webdriver-spec.html#dfn-container.
    if (is<WebCore::HTMLOptionElement>(element)) {
        if (auto* parentElement = WebCore::ancestorsOfType<WebCore::HTMLDataListElement>(element).first())
            return parentElement;
        if (auto* parentElement = downcast<WebCore::HTMLOptionElement>(element).ownerSelectElement())
            return parentElement;
        return nullptr;
    }

    if (auto* optgroup = dynamicDowncast<WebCore::HTMLOptGroupElement>(element)) {
        if (auto* parentElement = optgroup->ownerSelectElement())
            return parentElement;
        return nullptr;
    }

    return &element;
}

static WebCore::FloatRect convertRectFromFrameClientToMainFrameView(WebCore::LocalFrameView* frameView, WebCore::FloatRect clientRect)
{
    if (!frameView->delegatesScrollingToNativeView())
        return frameView->contentsToMainFrameView(frameView->clientToDocumentRect(clientRect));

    // If the frame delegates scrolling, contentsToMainFrameView doesn't take into account scroll/zoom/scale.
    Ref frame = frameView->frame();
    clientRect.scale(frame->pageZoomFactor() * frame->frameScaleFactor());
    clientRect.moveBy(frameView->contentsScrollPosition());
    return frameView->convertToRootViewAcrossIsolatedFrames(clientRect);
}

static WebCore::FloatPoint convertPointFromFrameClientToMainFrameView(WebCore::LocalFrameView* frameView, WebCore::FloatPoint clientPoint)
{
    if (!frameView->delegatesScrollingToNativeView())
        return frameView->contentsToMainFrameView(frameView->clientToDocumentPoint(clientPoint));

    // If the frame delegates scrolling, contentsToMainFrameView doesn't take into account scroll/zoom/scale.
    Ref frame = frameView->frame();
    clientPoint.scale(frame->pageZoomFactor() * frame->frameScaleFactor());
    clientPoint.moveBy(frameView->contentsScrollPosition());
    return frameView->convertToRootViewAcrossIsolatedFrames(clientPoint);
}

void WebAutomationSessionProxy::computeElementLayout(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, bool scrollIntoViewIfNeeded, CoordinateSystem coordinateSystem, bool isSharedReference, CompletionHandler<void(std::optional<String>, WebCore::FloatRect, std::optional<WebCore::IntPoint>, bool)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, { }, std::nullopt, false);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr frameView = coreLocalFrame ? coreLocalFrame->view() : nullptr;
    if (!frameView) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, { }, std::nullopt, false);
        return;
    }

    RefPtr<WebCore::Element> resolvedElement;
    if (isSharedReference) {
        RefPtr node = nodeForNodeHandle(*frame, nodeHandle);
        if (!node) {
            completionHandler(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeNotFound), { }, std::nullopt, false);
            return;
        }
        resolvedElement = dynamicDowncast<WebCore::Element>(*node);
        if (!resolvedElement) {
            completionHandler(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeIsNotAnElement), { }, std::nullopt, false);
            return;
        }
    } else {
        if (!isValidNodeHandle(nodeHandle)) {
            String invalidNodeIdentifierErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier);
            completionHandler(invalidNodeIdentifierErrorType, { }, std::nullopt, false);
            return;
        }

        auto coreElementOrError = elementForNodeHandle(*frame, nodeHandle);
        if (!coreElementOrError) {
            completionHandler(coreElementOrError.error(), { }, std::nullopt, false);
            return;
        }
        resolvedElement = WTF::move(*coreElementOrError);
    }
    Ref coreElement = resolvedElement.releaseNonNull();

    RefPtr containerElement = containerElementForElement(coreElement.get());
    if (scrollIntoViewIfNeeded && containerElement) {
        // §14.1 Element Click. Step 4. Scroll into view the element’s container.
        // https://w3c.github.io/webdriver/webdriver-spec.html#element-click
        containerElement->scrollIntoViewIfNotVisible(false);
        // FIXME: Wait in an implementation-specific way up to the session implicit wait timeout for the element to become in view.
    }

    Ref mainFrame = coreLocalFrame->mainFrame();
    RefPtr mainFrameView = mainFrame->virtualView();
    if (!mainFrameView) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, { }, std::nullopt, false);
        return;
    }

    WebCore::FloatRect resultElementBounds;
    std::optional<WebCore::IntPoint> resultInViewCenterPoint;
    bool isObscured = false;

    switch (coordinateSystem) {
    case CoordinateSystem::Page:
        resultElementBounds = coreElement->boundingClientRect();
        break;
    case CoordinateSystem::LayoutViewport: {
        auto elementBoundsInMainFrameView = convertRectFromFrameClientToMainFrameView(frameView.get(), coreElement->boundingClientRect());
        resultElementBounds = mainFrameView->absoluteToLayoutViewportRect(mainFrameView->rootViewToContents(elementBoundsInMainFrameView));
        break;
    }
    }

    // If an <option> or <optgroup> does not have an associated <select> or <datalist> element, then give up.
    if (!containerElement) {
        String elementNotInteractableErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::ElementNotInteractable);
        completionHandler(elementNotInteractableErrorType, resultElementBounds, resultInViewCenterPoint, isObscured);
        return;
    }

    // §12.1 Element Interactability.
    // https://www.w3.org/TR/webdriver/#dfn-in-view-center-point
    RefPtr firstElementRect = containerElement->getClientRects()->item(0);
    if (!firstElementRect) {
        String elementNotInteractableErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::ElementNotInteractable);
        completionHandler(elementNotInteractableErrorType, resultElementBounds, resultInViewCenterPoint, isObscured);
        return;
    }

    // The W3C WebDriver specification does not explicitly intersect the element with the visual viewport.
    // Do that here so that the IVCP for an element larger than the viewport is within the viewport.
    // See spec bug here: https://github.com/w3c/webdriver/issues/1402
    auto viewportRect = frameView->documentToClientRect(frameView->visualViewportRect());
    auto elementRect = WebCore::FloatRect(firstElementRect->x(), firstElementRect->y(), firstElementRect->width(), firstElementRect->height());
    auto visiblePortionOfElementRect = intersection(viewportRect, elementRect);

    // If the element is entirely outside the viewport, still calculate it's bounds.
    if (visiblePortionOfElementRect.isEmpty()) {
        completionHandler(std::nullopt, resultElementBounds, resultInViewCenterPoint, isObscured);
        return;
    }

    auto elementInViewCenterPoint = visiblePortionOfElementRect.center();
    auto elementList = protect(containerElement->treeScope())->elementsFromPoint(elementInViewCenterPoint.x(), elementInViewCenterPoint.y(), WebCore::HitTestSource::User);
    auto index = elementList.findIf([containerElement](auto& item) {
        return item.ptr() == containerElement;
    });
    if (elementList.isEmpty() || index == notFound) {
        // We hit this case if the element is visibility:hidden or opacity:0, in which case it will not hit test
        // at the calculated IVCP. An element is technically not "in view" if it is not within its own paint/hit test tree,
        // so it cannot have an in-view center point either. And without an IVCP, the definition of 'obscured' makes no sense.
        // See <https://w3c.github.io/webdriver/webdriver-spec.html#dfn-in-view>.
        String elementNotInteractableErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::ElementNotInteractable);
        completionHandler(elementNotInteractableErrorType, resultElementBounds, resultInViewCenterPoint, isObscured);
        return;
    }

    // Check the case where a non-descendant element hit tests before the target element. For example, a child <option>
    // of a <select> does not obscure the <select>, but two sibling <div> that overlap at the IVCP will obscure each other.
    // Node::isDescendantOf() is not self-inclusive, so that is explicitly checked here.
    isObscured = elementList[0].ptr() != containerElement && !elementList[0]->isShadowIncludingDescendantOf(containerElement.get());

    switch (coordinateSystem) {
    case CoordinateSystem::Page:
        resultInViewCenterPoint = flooredIntPoint(elementInViewCenterPoint);
        break;
    case CoordinateSystem::LayoutViewport: {
        auto inViewCenterPointInMainFrameView = convertPointFromFrameClientToMainFrameView(frameView.get(), elementInViewCenterPoint);
        resultInViewCenterPoint = flooredIntPoint(mainFrameView->absoluteToLayoutViewportPoint(mainFrameView->rootViewToContents(inViewCenterPointInMainFrameView)));
        break;
    }
    }

    completionHandler(std::nullopt, resultElementBounds, resultInViewCenterPoint, isObscured);
}

void WebAutomationSessionProxy::frameViewportInLayoutViewport(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FloatRect>)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr frameView = coreLocalFrame ? coreLocalFrame->view() : nullptr;
    if (!frameView) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    Ref mainFrame = coreLocalFrame->mainFrame();
    RefPtr mainFrameView = mainFrame->virtualView();
    if (!mainFrameView) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, std::nullopt);
        return;
    }

    auto originInMainFrameView = convertPointFromFrameClientToMainFrameView(frameView.get(), { });
    auto origin = mainFrameView->absoluteToLayoutViewportPoint(mainFrameView->rootViewToContents(originInMainFrameView));

    completionHandler(std::nullopt, WebCore::FloatRect { origin, frameView->visibleContentRect().size() });
}

void WebAutomationSessionProxy::getComputedRole(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<String>)>&& completionHandler)
{
    String errorType;
    RefPtr axObject = getAccessibilityObjectForNode(pageID, frameID, nodeHandle, errorType);

    if (!errorType.isNull()) {
        completionHandler(errorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, axObject->computedRoleString());
}

void WebAutomationSessionProxy::getComputedLabel(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<String>)>&& completionHandler)
{
    String errorType;
    RefPtr axObject = getAccessibilityObjectForNode(pageID, frameID, nodeHandle, errorType);

    if (!errorType.isNull()) {
        completionHandler(errorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, axObject->computedLabel());
}

void WebAutomationSessionProxy::consumeUserActivation(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, CompletionHandler<void(std::optional<String>, bool)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : (page ? &page->mainWebFrame() : nullptr);
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr window = coreLocalFrame ? coreLocalFrame->window() : nullptr;
    if (!window) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, false);
        return;
    }

    completionHandler(std::nullopt, window->consumeTransientActivation());
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSessionProxy::nodeHandleForActiveFileChooser(WebCore::PageIdentifier pageID, WebCore::FrameIdentifier frameID, CompletionHandler<void(std::optional<String>&&)>&& completionHandler)
{
    // Always reply with a value, so that no value only ever means that the message was cancelled.
    // An empty handle tells the UI process that there is no element to report.
    RefPtr page = WebProcess::singleton().webPage(pageID);
    RefPtr listener = page ? page->activeOpenPanelResultListener() : nullptr;
    RefPtr element = listener ? protect(listener->fileChooser())->element() : nullptr;
    RefPtr coreFrame = element ? element->document().frame() : nullptr;

    // A document in the back/forward cache keeps its frame, so also check that the frame still shows the element's document.
    if (!coreFrame || coreFrame->frameID() != frameID || coreFrame->document() != &element->document())
        return completionHandler(emptyString());

    RefPtr frame = WebFrame::fromCoreFrame(*coreFrame);
    if (!frame)
        return completionHandler(emptyString());

    auto nodeHandle = nodeHandleForNode(*frame, *element);
    completionHandler(nodeHandle.isNull() ? emptyString() : WTF::move(nodeHandle));
}
#endif

void WebAutomationSessionProxy::selectOptionElement(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, CompletionHandler<void(std::optional<String>)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!coreLocalFrame || !coreLocalFrame->view()) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType);
        return;
    }

    if (!isValidNodeHandle(nodeHandle)) {
        String invalidNodeIdentifierErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier);
        completionHandler(invalidNodeIdentifierErrorType);
        return;
    }

    auto coreElementOrError = elementForNodeHandle(*frame, nodeHandle);
    if (!coreElementOrError) {
        completionHandler(coreElementOrError.error());
        return;
    }
    Ref coreElement = WTF::move(*coreElementOrError);
    if (!is<WebCore::HTMLOptionElement>(coreElement.get()) && !is<WebCore::HTMLOptGroupElement>(coreElement.get())) {
        String nodeNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeNotFound);
        completionHandler(nodeNotFoundErrorType);
        return;
    }

    String elementNotInteractableErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::ElementNotInteractable);
    if (is<WebCore::HTMLOptGroupElement>(coreElement.get())) {
        completionHandler(elementNotInteractableErrorType);
        return;
    }

    Ref optionElement = downcast<WebCore::HTMLOptionElement>(coreElement.get());
    RefPtr selectElement = optionElement->ownerSelectElement();
    if (!selectElement) {
        completionHandler(elementNotInteractableErrorType);
        return;
    }

    if (!selectElement->isDisabledFormControl() && !optionElement->isDisabledFormControl()) {
        // FIXME: According to the spec we should fire mouse over, move and down events, then input and change, and finally mouse up and click.
        // optionSelectedByUser() will fire input and change events if needed, but all other events should be fired manually here.
        selectElement->optionSelectedByUser(optionElement->index(), true, selectElement->multiple());
    }
    completionHandler(std::nullopt);
}

void WebAutomationSessionProxy::setFilesForInputFileUpload(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, Vector<String>&& filenames, CompletionHandler<void(std::optional<String>)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!coreLocalFrame || !coreLocalFrame->view()) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType);
        return;
    }

    auto coreElementOrError = elementForNodeHandle(*frame, nodeHandle);
    if (!coreElementOrError) {
        completionHandler(coreElementOrError.error());
        return;
    }
    RefPtr inputElement = dynamicDowncast<WebCore::HTMLInputElement>(coreElementOrError->get());
    if (!inputElement || !inputElement->isFileUpload()) {
        String nodeNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeNotFound);
        completionHandler(nodeNotFoundErrorType);
        return;
    }

    Vector<Ref<WebCore::File>> fileObjects;
    if (inputElement->multiple()) {
        if (RefPtr files = inputElement->files())
            fileObjects.appendVector(files->files());
    }
    fileObjects.appendContainerWithMapping(filenames, [&](auto& path) {
        return WebCore::File::create(protect(inputElement->document()).ptr(), path);
    });
    inputElement->setFiles(WebCore::FileList::create(WTF::move(fileObjects)));

    completionHandler(std::nullopt);
}

// https://w3c.github.io/webdriver-bidi/#command-input-setFiles
std::expected<Ref<WebCore::HTMLInputElement>, String> WebAutomationSessionProxy::fileInputForBidi(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, uint64_t fileCount)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!coreLocalFrame || !coreLocalFrame->view())
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    RefPtr node = nodeForNodeHandle(*frame, nodeHandle);
    if (!node)
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeNotFound));
    if (!is<WebCore::Element>(*node))
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::NodeIsNotAnElement));
    RefPtr inputElement = dynamicDowncast<WebCore::HTMLInputElement>(*node);
    if (!inputElement || !inputElement->isFileUpload() || inputElement->isDisabledFormControl() || (fileCount > 1 && !inputElement->multiple()))
        return makeUnexpected(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::UnableToSetFileInput));

    return inputElement.releaseNonNull();
}

void WebAutomationSessionProxy::validateFileInputForBidi(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, uint64_t fileCount, CompletionHandler<void(std::expected<void, String>)>&& completionHandler)
{
    auto inputElementOrError = fileInputForBidi(pageID, frameID, nodeHandle, fileCount);
    if (!inputElementOrError) {
        completionHandler(makeUnexpected(inputElementOrError.error()));
        return;
    }

    completionHandler({ });
}

void WebAutomationSessionProxy::setFilesForBidi(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, Vector<String>&& paths, CompletionHandler<void(std::expected<void, String>)>&& completionHandler)
{
    auto inputElementOrError = fileInputForBidi(pageID, frameID, nodeHandle, paths.size());
    if (!inputElementOrError) {
        completionHandler(makeUnexpected(inputElementOrError.error()));
        return;
    }

    Ref inputElement = WTF::move(*inputElementOrError);
    Vector<Ref<WebCore::File>> fileObjects = paths.map([&](auto& path) {
        return WebCore::File::create(protect(inputElement->document()).ptr(), path);
    });
    inputElement->setFiles(WebCore::FileList::create(WTF::move(fileObjects)));

    completionHandler({ });
}

// In the main frame's document coordinates, even for an element in a subframe, including one hosted by another process.
static WebCore::IntRect snapshotElementRectForScreenshot(WebPage& page, WebCore::Element* element, bool clipToViewport)
{
    if (element) {
        CheckedPtr renderer = element->renderer();
        RefPtr frameView = element->document().view();
        RefPtr mainFrameView = frameView ? protect(frameView->frame().mainFrame())->virtualView() : nullptr;
        if (!renderer || !mainFrameView)
            return { };

        WebCore::LayoutRect topLevelRect;
        WebCore::IntRect elementRect = mainFrameView->rootViewToContents(frameView->contentsToMainFrameView(WebCore::snappedIntRect(renderer->subtreePaintRootRect(topLevelRect))));
        if (clipToViewport) {
            // For a main frame in another process, use the layout viewport synced from it, as computeElementLayout() does.
            if (RefPtr localMainFrameView = dynamicDowncast<WebCore::LocalFrameView>(*mainFrameView))
                elementRect.intersect(localMainFrameView->visibleContentRect());
            else
                elementRect.intersect(WebCore::snappedIntRect(mainFrameView->layoutViewportRect()));
        }

        return elementRect;
    }

    if (RefPtr frameView = page.localMainFrameView())
        return clipToViewport ? frameView->visibleContentRect() : WebCore::IntRect(WebCore::IntPoint(0, 0), frameView->contentsSize());

    return { };
}

void WebAutomationSessionProxy::takeScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&, String&&)>&& completionHandler)
{
    documentRectForScreenshot(pageID, frameID, nodeHandle, scrollIntoViewIfNeeded, clipToViewport, [pageID, completionHandler = WTF::move(completionHandler)](std::optional<String> errorString, WebCore::IntRect&& snapshotRect) mutable {
        if (errorString)
            return completionHandler(std::nullopt, WTF::move(*errorString));

        RefPtr page = WebProcess::singleton().webPage(pageID);
        ASSERT(page);
        RefPtr<WebImage> image = page->scaledSnapshotWithOptions(snapshotRect, 1, SnapshotOption::Shareable);
        if (!image)
            return completionHandler(std::nullopt, Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::ScreenshotError));

        completionHandler(image->createHandle(SharedMemory::Protection::ReadOnly), { });
    });
}

void WebAutomationSessionProxy::snapshotRectForScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&)>&& completionHandler)
{
    documentRectForScreenshot(pageID, frameID, nodeHandle, scrollIntoViewIfNeeded, clipToViewport, [pageID, completionHandler = WTF::move(completionHandler)](std::optional<String> errorString, WebCore::IntRect&& rect) mutable {
        if (errorString)
            return completionHandler(WTF::move(errorString), { });

        RefPtr page = WebProcess::singleton().webPage(pageID);
        ASSERT(page);
        RefPtr mainFrameView = page->localMainFrameView();
        if (!mainFrameView)
            return completionHandler(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError), { });

        completionHandler(std::nullopt, WebCore::IntRect(mainFrameView->documentToClientRect(rect)));
    });
}

void WebAutomationSessionProxy::documentRectForScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, { });
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    if (!frame || !frame->coreLocalFrame()) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, { });
        return;
    }

    RefPtr<WebCore::Element> coreElement;
    if (!nodeHandle.isEmpty()) {
        if (!isValidNodeHandle(nodeHandle)) {
            String invalidNodeIdentifierrrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InvalidNodeIdentifier);
            completionHandler(invalidNodeIdentifierrrorType, { });
            return;
        }

        auto coreElementOrError = elementForNodeHandle(*frame, nodeHandle);
        if (!coreElementOrError) {
            completionHandler(coreElementOrError.error(), { });
            return;
        }
        coreElement = coreElementOrError->ptr();
    }

    if (coreElement && scrollIntoViewIfNeeded)
        coreElement->scrollIntoViewIfNotVisible(false);

    String screenshotErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::ScreenshotError);
    WebCore::IntRect snapshotRect = snapshotElementRectForScreenshot(*page, coreElement.get(), clipToViewport);
    if (snapshotRect.isEmpty()) {
        completionHandler(screenshotErrorType, { });
        return;
    }

    completionHandler(std::nullopt, WTF::move(snapshotRect));
}

void WebAutomationSessionProxy::getCookiesForFrame(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, CompletionHandler<void(std::optional<String>, Vector<WebCore::Cookie>)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, Vector<WebCore::Cookie>());
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr document = coreLocalFrame ? coreLocalFrame->document() : nullptr;
    if (!document) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType, Vector<WebCore::Cookie>());
        return;
    }

    // This returns the same list of cookies as when evaluating `document.cookies` in JavaScript.
    Vector<WebCore::Cookie> foundCookies;
    if (!document->cookieURL().isEmpty())
        protect(page->corePage()->cookieJar())->getRawCookies(*document, document->cookieURL(), foundCookies);

    completionHandler(std::nullopt, foundCookies);
}

void WebAutomationSessionProxy::deleteCookie(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, const String& cookieName, CompletionHandler<void(std::optional<String>)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType);
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr document = coreLocalFrame ? coreLocalFrame->document() : nullptr;
    if (!document) {
        String windowNotFoundErrorType = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound);
        completionHandler(windowNotFoundErrorType);
        return;
    }

    protect(page->corePage()->cookieJar())->deleteCookie(*document, document->cookieURL(), cookieName, [completionHandler = WTF::move(completionHandler)] () mutable {
        completionHandler(std::nullopt);
    });
}

#if ENABLE(WEBDRIVER_BIDI)
JSValueRef WebAutomationSessionProxy::createBidiChannel(JSContextRef context, JSObjectRef, JSObjectRef, size_t argumentCount, const JSValueRef rawArguments[], JSValueRef* exception)
{
    auto arguments = unsafeMakeSpan(rawArguments, argumentCount);
    if (arguments.size() != 5)
        return JSValueMakeUndefined(context);

    RefPtr proxy = WebProcess::singleton().automationSessionProxy();
    auto sessionIdentifier = toStringIgnoringExceptions(context, arguments[0]);
    if (!proxy || proxy->sessionIdentifier() != sessionIdentifier)
        return JSValueMakeUndefined(context);

    auto rawFrameID = JSValueToNumber(context, arguments[1], exception);
    if (!WebCore::FrameIdentifier::isValidIdentifier(rawFrameID))
        return JSValueMakeUndefined(context);

    WebCore::FrameIdentifier frameID(rawFrameID);
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr localFrame = frame ? frame->coreLocalFrame() : nullptr;
    auto realm = localFrame ? proxy->realmIdentifierForFrame(*localFrame) : std::nullopt;
    if (!realm || frame->jsContext() != context)
        return JSValueMakeUndefined(context);

    auto* globalObject = toJS(context);
    JSC::JSLockHolder locker(globalObject);
    bool rootOwnership = JSValueToBoolean(context, arguments[3]);
    auto channel = toStringIgnoringExceptions(context, arguments[2]);
    JSC::JSValue serializer = toJS(globalObject, arguments[4]);
    auto* function = JSC::JSNativeStdFunction::create(globalObject->vm(), globalObject, 1, emptyString(), [sessionIdentifier = WTF::move(sessionIdentifier), frameID, realm = *realm, channel = WTF::move(channel), rootOwnership, serializer](JSC::JSGlobalObject*, JSC::CallFrame* callFrame) -> JSC::EncodedJSValue {
        RefPtr proxy = WebProcess::singleton().automationSessionProxy();
        if (proxy && proxy->sessionIdentifier() == sessionIdentifier) {
            auto* globalObject = callFrame->jsCallee()->realm();
            JSValueRef exception = nullptr;
            proxy->sendBidiScriptMessage(toGlobalRef(globalObject), frameID, realm, channel, rootOwnership, const_cast<JSObjectRef>(toRef(globalObject, serializer)), toRef(globalObject, callFrame->argument(0)), &exception);
            if (exception) {
                auto scope = DECLARE_THROW_SCOPE(globalObject->vm());
                JSC::throwException(globalObject, scope, toJS(globalObject, exception));
            }
        }
        return JSC::JSValue::encode(JSC::jsUndefined());
    }, serializer);
    return toRef(globalObject, function);
}

void WebAutomationSessionProxy::sendBidiScriptMessage(JSGlobalContextRef context, WebCore::FrameIdentifier frameID, RealmIdentifier realm, const String& channel, bool rootOwnership, JSObjectRef serializer, JSValueRef message, JSValueRef* exception)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr localFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr page = frame ? frame->page() : nullptr;
    if (!page || !page->isControlledByAutomation() || !localFrame || realmIdentifierForFrame(*localFrame) != realm)
        return;

    RefPtr connection = WebProcess::singleton().parentProcessConnection();
    if (!connection)
        return;
    // Serialization can invoke page code before the channel returns. Check the
    // live subscription first, after earlier realm notifications reach the UI process.
    auto reply = connection->sendSync(Messages::WebAutomationSession::CanSendBidiScriptMessage(m_sessionIdentifier, frameID, realm), 0, IPC::Timeout::infinity(), IPC::SendSyncOption::MaintainOrderingWithAsyncMessages);
    auto [enabled] = reply.takeReplyOr(false);
    if (!enabled || realmIdentifierForFrame(*localFrame) != realm || WebProcess::singleton().automationSessionProxy() != this)
        return;

    // A Window can survive navigation after the previous handle table was
    // cleared. Register its owner before serialization can reenter page code.
    if (rootOwnership) {
        auto* owner = scriptObject(context);
        if (!owner)
            return;
        JSC::JSLockHolder locker(toJS(context));
        m_bidiHandleOwners.set(frameID, JSC::Weak<JSC::JSObject> { toJS(owner) });
    }

    // The serializer belongs to the channel's realm and keeps the channel's own options.
    auto result = JSObjectCallAsFunction(context, serializer, nullptr, 1, &message, exception);
    if (!result || *exception || !JSValueIsArray(context, result))
        return;

    auto resultArray = const_cast<JSObjectRef>(result);
    auto serialized = toStringIgnoringExceptions(context, JSObjectGetPropertyAtIndex(context, resultArray, 0, nullptr));
    auto handle = toStringIgnoringExceptions(context, JSObjectGetPropertyAtIndex(context, resultArray, 1, nullptr));
    connection->sendWithAsyncReply(Messages::WebAutomationSession::BidiScriptMessageSent(m_sessionIdentifier, frameID, realm, channel, serialized, handle), [sessionIdentifier = m_sessionIdentifier, pageID = page->identifier(), frameID, realm, handle](bool forwarded) {
        if (forwarded || handle.isEmpty())
            return;
        RefPtr proxy = WebProcess::singleton().automationSessionProxy();
        if (proxy && proxy->sessionIdentifier() == sessionIdentifier)
            proxy->releaseBidiHandles(pageID, frameID, realm, { handle }, [](auto&&) { });
    }, 0);
}

std::optional<RealmIdentifier> WebAutomationSessionProxy::realmIdentifierForFrame(WebCore::LocalFrame& frame) const
{
    RefPtr window = frame.window();
    auto realm = m_frameRealms.getOptional(frame.frameID());
    if (!window || !realm || realm->windowIdentifier != window->identifier())
        return std::nullopt;

    return realm->realmIdentifier;
}

std::optional<RealmIdentifier> WebAutomationSessionProxy::ensureRealmForFrame(WebCore::LocalFrame& frame)
{
    // A document's realm is reported when it commits, but an initial empty document never commits.
    if (RefPtr window = frame.window())
        AutomationInstrumentation::scriptRealmCreated(frame, *window, mainThreadNormalWorldSingleton());

    return realmIdentifierForFrame(frame);
}

void WebAutomationSessionProxy::getBidiRealmInfo(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, CompletionHandler<void(std::optional<RealmIdentifier>&&)>&& completionHandler)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler(std::nullopt);

    RefPtr frame = optionalFrameID ? WebProcess::singleton().webFrame(*optionalFrameID) : &page->mainWebFrame();
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!coreLocalFrame || !coreLocalFrame->document())
        return completionHandler(std::nullopt);

    completionHandler(ensureRealmForFrame(*coreLocalFrame));
}

void WebAutomationSessionProxy::runPreloadScriptsForFrame(WebFrame& frame)
{
    RefPtr page = frame.page();
    RefPtr coreFrame = frame.coreLocalFrame();
    if (!page || !page->isControlledByAutomation() || !coreFrame || !coreFrame->page() || !ScriptDisallowedScope::InMainThread::isScriptAllowed())
        return;

    auto& preloadScripts = page->bidiPreloadScripts();
    if (preloadScripts.sessionIdentifier != m_sessionIdentifier || preloadScripts.functionDeclarations.isEmpty())
        return;

    RefPtr document = coreFrame->document();
    RefPtr window = document ? document->window() : nullptr;
    if (!window || m_windowsWithPreloadsRun.contains(*window))
        return;

    // A preload can change the registry or detach the frame. Take a snapshot before entering JavaScript.
    auto functionDeclarations = preloadScripts.functionDeclarations;

    // The first navigation can reuse the Window of the initial empty document.
    // Record the Window before JavaScript can reenter this function.
    m_windowsWithPreloadsRun.add(*window);

    for (const auto& functionDeclaration : borrow(functionDeclarations)) {
        if (frame.coreLocalFrame() != coreFrame || coreFrame->document() != document || !coreFrame->page() || !page->isControlledByAutomation())
            return;
        runPreloadScript(frame, functionDeclaration);
    }
}

void WebAutomationSessionProxy::runPreloadScript(WebFrame& frame, const String& functionDeclaration)
{
    JSGlobalContextRef context = frame.jsContext();
    auto* scriptObject = scriptObjectForFrame(frame);
    if (!scriptObject)
        return;

    JSValueRef exception = nullptr;
    JSValueRef functionArguments[] = { toJSValue(context, functionDeclaration) };
    callPropertyFunction(context, scriptObject, "executePreloadScript"_s, std::size(functionArguments), functionArguments, &exception);
    if (exception)
        InjectedBundle::reportException(context, exception);
}

std::optional<String> WebAutomationSessionProxy::serializeConsoleArguments(WebFrame& frame, Inspector::ScriptArguments& arguments)
{
    if (RefPtr coreLocalFrame = frame.coreLocalFrame(); coreLocalFrame && !coreLocalFrame->isMainFrame())
        ensureObserverForFrame(frame);

    JSObjectRef scriptObject = scriptObjectForFrame(frame);
    if (!scriptObject)
        return std::nullopt;

    JSGlobalContextRef context = frame.jsContext();
    JSC::JSGlobalObject* globalObject = toJS(context);

    const Vector<JSValueRef, 8> argumentValues(arguments.argumentCount(), [&](size_t i) {
        return toRef(globalObject, arguments.argumentAt(i));
    });

    JSValueRef exception = nullptr;
    JSValueRef argumentArray = JSObjectMakeArray(context, argumentValues.size(), argumentValues.span().data(), &exception);
    if (exception)
        return std::nullopt;

    // Page getters run during serialization, and the console methods they call would be reported in the middle
    // of this message, or recursively. They're side effects of automation, not page behavior, so drop them.
    SetForScope isSerializingConsoleArguments(m_isSerializingConsoleArguments, true);
    JSValueRef functionArguments[] = { argumentArray };
    JSValueRef result = callPropertyFunction(context, scriptObject, "serializeConsoleArgumentsForBidi"_s, std::size(functionArguments), functionArguments, &exception);
    if (exception || !JSValueIsString(context, result))
        return std::nullopt;

    return adoptRef(JSValueToStringCopy(context, result, nullptr))->string();
}

void WebAutomationSessionProxy::addMessageToConsole(WebCore::FrameIdentifier frameID, const Inspector::ConsoleMessage& message)
{
    if (!m_logEntriesEnabled || m_isSerializingConsoleArguments)
        return;

    // The console spec's Printer, and with it BiDi's console steps, doesn't run for these.
    if (message.type() == JSC::MessageType::Clear || message.type() == JSC::MessageType::EndGroup)
        return;

    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreLocalFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!coreLocalFrame)
        return;

    // Pages that automation doesn't control can share the process, and serializing runs their script.
    RefPtr page = coreLocalFrame->page();
    if (!page || !page->isControlledByAutomation())
        return;

    // An initial empty document's realm is only reported when something asks for it, and reporting it doesn't create a
    // JS global object, so it's safe here.
    auto realmIdentifier = ensureRealmForFrame(*coreLocalFrame);
    if (!realmIdentifier)
        return;

    // Uncaught exceptions have no arguments, so they skip the check below. WebCore already drops the ones from a
    // window that its frame navigated away from.
    // FIXME: The message doesn't say which world threw, so exceptions in isolated worlds are reported with the
    // realm of the normal world.
    std::optional<String> serializedConsoleArguments;
    if (RefPtr arguments = message.arguments()) {
        auto* jsWindowProxy = protect(coreLocalFrame->windowProxy())->existingJSWindowProxy(mainThreadNormalWorldSingleton());
        // Only the frame's current window in the normal world has a BiDi realm. Isolated worlds, such as the ones
        // of user scripts, don't, and neither does a window that the frame has navigated away from.
        // FIXME: Report console calls in sandboxes, once script.evaluate and script.callFunction support them.
        if (!jsWindowProxy || jsWindowProxy->window() != arguments->globalObject())
            return;

        serializedConsoleArguments = serializeConsoleArguments(*frame, *arguments);
        // Serializing runs page script, which can remove the frame. Its console client is in use further up the stack
        // until the console method returns, and JSC checks that it outlives the call, so keep the frame until then.
        callOnMainRunLoop([frame = coreLocalFrame] { });
        if (!serializedConsoleArguments)
            return;
    }

    Vector<Inspector::InitiatorCallFrame> stackFrames;
    if (RefPtr callStack = message.callStack()) {
        for (size_t i = 0; i < callStack->size(); ++i) {
            auto& callFrame = callStack->at(i);
            if (!callFrame.isNative())
                stackFrames.append({ callFrame.functionName(), callFrame.sourceURL(), 0, callFrame.lineNumber(), callFrame.columnNumber() });
        }
    }

    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebAutomationSession::LogEntryAdded(frameID, *realmIdentifier, message.source(), message.level(), message.type(), message.message(), message.timestamp(), WTF::move(serializedConsoleArguments), WTF::move(stackFrames)), 0);
}

void WebAutomationSessionProxy::scriptRealmCreated(WebCore::FrameIdentifier frameID, const WebCore::GlobalWindowIdentifier& windowIdentifier, const WebCore::SecurityOriginData& origin)
{
    WeakPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    if (auto realm = m_frameRealms.getOptional(frameID)) {
        // The window already has its realm, which it may have got before script created its JS global object.
        // HTML gives a window to the next document only if their origins are the same origin-domain, and the
        // realm stays. WebKit also does if the initial empty document's origin was never initialized, as in a
        // window created through the API (see DocumentWriter::begin()). That would be a new window, so a new realm.
        if (realm->windowIdentifier == windowIdentifier && realm->origin == origin)
            return;

        // The frame has a new window, and nothing reported that the previous one left it.
        removeRealm(frameID);
    }

    auto realmIdentifier = RealmIdentifier::generate();
    m_frameRealms.set(frameID, WindowRealm { realmIdentifier, windowIdentifier, origin });

    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebAutomationSession::ScriptRealmCreated(frameID, realmIdentifier, origin), 0);
}

void WebAutomationSessionProxy::scriptRealmDestroyed(WebCore::FrameIdentifier frameID, const WebCore::GlobalWindowIdentifier& windowIdentifier)
{
    // A window that is no longer the frame's, such as one in the back/forward cache, has no realm to destroy.
    auto realm = m_frameRealms.getOptional(frameID);
    if (!realm || realm->windowIdentifier != windowIdentifier)
        return;

    removeRealm(frameID);
}

void WebAutomationSessionProxy::removeRealm(WebCore::FrameIdentifier frameID)
{
    discardBidiHandleState(m_bidiHandleOwners.take(frameID).get());

    auto realmIdentifier = m_frameRealms.take(frameID).realmIdentifier;

    m_dedicatedWorkerRealmInfo.removeIf([realmIdentifier](auto& entry) {
        return entry.value.ownerRealmIdentifier == realmIdentifier;
    });

    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebAutomationSession::ScriptRealmDestroyed(frameID, realmIdentifier), 0);
}

void WebAutomationSessionProxy::scriptDedicatedWorkerRealmCreated(const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier, const WebCore::SecurityOriginData& origin)
{
    WeakPtr ownerFrame = WebProcess::singleton().webFrame(ownerFrameIdentifier);
    if (!ownerFrame || !ownerFrame->isMainFrame())
        return;

    RefPtr coreFrame = ownerFrame->coreLocalFrame();
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    RefPtr page = document ? document->page() : nullptr;
    if (!document || document->identifier() != ownerDocumentIdentifier || !page || !page->isControlledByAutomation())
        return;

    auto ownerRealmIdentifier = ensureRealmForFrame(*coreFrame);
    if (!ownerRealmIdentifier)
        return;

    DedicatedWorkerRealmKey key { ownerFrameIdentifier, workerIdentifier };
    auto workerRealmInfo = m_dedicatedWorkerRealmInfo.getOptional(key);
    if (!workerRealmInfo) {
        auto realmIdentifier = RealmIdentifier::generate();
        workerRealmInfo = DedicatedWorkerRealmInfo { realmIdentifier, *ownerRealmIdentifier, ownerDocumentIdentifier };
        m_dedicatedWorkerRealmInfo.add(key, *workerRealmInfo);
    } else if (workerRealmInfo->ownerRealmIdentifier != *ownerRealmIdentifier
        || workerRealmInfo->ownerDocumentIdentifier != ownerDocumentIdentifier)
        return;

    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebAutomationSession::ScriptDedicatedWorkerRealmCreated(workerIdentifier, ownerFrameIdentifier, workerRealmInfo->realmIdentifier, workerRealmInfo->ownerRealmIdentifier, origin), 0);
}

void WebAutomationSessionProxy::scriptDedicatedWorkerRealmDestroyed(const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier)
{
    DedicatedWorkerRealmKey key { ownerFrameIdentifier, workerIdentifier };
    auto workerRealmIterator = m_dedicatedWorkerRealmInfo.find(key);
    if (workerRealmIterator == m_dedicatedWorkerRealmInfo.end() || workerRealmIterator->value.ownerDocumentIdentifier != ownerDocumentIdentifier)
        return;

    auto realmInfo = workerRealmIterator->value;
    m_dedicatedWorkerRealmInfo.remove(workerRealmIterator);

    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebAutomationSession::ScriptDedicatedWorkerRealmDestroyed(workerIdentifier, ownerFrameIdentifier, realmInfo.realmIdentifier, realmInfo.ownerRealmIdentifier), 0);
}

void WebAutomationSessionProxy::ensureRealmForInitialEmptyDocument(WebCore::PageIdentifier pageID)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return;

    RefPtr frame = &page->mainWebFrame();
    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

    ensureRealmForFrame(*coreFrame);
}

void WebAutomationSessionProxy::reloadFrame(WebCore::FrameIdentifier frameID, OptionSet<WebCore::ReloadOption> reloadOptions)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;
    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

    bool isRequestFromClientOrUserInput = true;
    protect(coreFrame->loader())->reload(reloadOptions, isRequestFromClientOrUserInput);
}

// Writes each page as one page of a PDF document. drawPage paints into a context whose
// origin is the top-left corner of the page, in points.
// FIXME: Both writers paint into a context local to this process, so under Site Isolation a cross-origin
// iframe, a RemoteFrame here, prints as a blank area. Painting it means building on WebPage's remote
// snapshot path instead of these writers. https://webkit.org/b/330899
// FIXME: Share the drawing helpers with WebPage's printing and WebPrintOperationGtk. https://webkit.org/b/330900
static RefPtr<WebCore::SharedBuffer> createPDFDocumentForBidiPrint(const WebCore::FloatSize& pageSizeInPoints, size_t pageCount, const String& title, NOESCAPE const Function<void(WebCore::GraphicsContext&, size_t)>& drawPage)
{
#if USE(CG)
    UNUSED_PARAM(title);
    auto buffer = WebCore::PDFDocumentBuffer::create(pageSizeInPoints);
    if (!buffer)
        return nullptr;

    auto& context = buffer->context();
    WebCore::FloatRect pageRect { { }, pageSizeInPoints };
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex) {
        context.beginPage(pageRect);
        context.save();
        // PDF contexts have their origin at the bottom-left corner of the page.
        context.scale(WebCore::FloatSize(1, -1));
        context.translate(0, -pageSizeInPoints.height());
        drawPage(context, pageIndex);
        context.restore();
        context.endPage();
    }
    return buffer->takeData();
#elif USE(SKIA)
    SkDynamicMemoryWStream stream;
    SkPDF::Metadata metadata;
    metadata.jpegDecoder = SkPDF::JPEG::Decode;
    metadata.jpegEncoder = SkPDF::JPEG::Encode;
    auto titleUTF8 = makeUTF8CString(title);
    auto titleCharacters = byteCast<char>(titleUTF8.span());
    metadata.fTitle = SkString(titleCharacters.data(), titleCharacters.size());

    auto document = SkPDF::MakeDocument(&stream, metadata);
    if (!document)
        return nullptr;

    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex) {
        auto* canvas = document->beginPage(pageSizeInPoints.width(), pageSizeInPoints.height());
        if (!canvas)
            return nullptr;
        {
            WebCore::GraphicsContextSkia context(*canvas, WebCore::RenderingMode::Unaccelerated, WebCore::RenderingPurpose::Unspecified);
            drawPage(context, pageIndex);
        }
        document->endPage();
    }
    document->close();
    return WebCore::SharedBuffer::create(stream.detachAsData());
#else
    UNUSED_PARAM(pageSizeInPoints);
    UNUSED_PARAM(pageCount);
    UNUSED_PARAM(title);
    UNUSED_PARAM(drawPage);
    return nullptr;
#endif
}

void WebAutomationSessionProxy::printBidiPage(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, bool background, WebCore::FloatSize pageSizeInCentimeters, WebCore::FloatBoxExtent marginInCentimeters, double scale, bool shrinkToFit, Vector<std::pair<uint64_t, uint64_t>>&& pageRanges, CompletionHandler<void(String&&, String&&)>&& completionHandler)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-print
    auto errorType = [](Inspector::Protocol::Automation::ErrorMessage error) {
        return Inspector::Protocol::AutomationHelpers::getEnumConstantValue(error);
    };

    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound));

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr frameView = coreFrame ? coreFrame->view() : nullptr;
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    if (!frameView || !document)
        return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    // The PDF page is measured in points, and the document is laid out in CSS pixels.
    static constexpr float pointsPerCentimeter = 72 / 2.54;
    static constexpr float pixelsPerCentimeter = 96 / 2.54;
    static constexpr float pointsPerPixel = 72. / 96.;

    WebCore::FloatSize contentSizeInCentimeters {
        pageSizeInCentimeters.width() - marginInCentimeters.left() - marginInCentimeters.right(),
        pageSizeInCentimeters.height() - marginInCentimeters.top() - marginInCentimeters.bottom()
    };
    // Margins that are larger than the page cannot produce a paginated representation.
    // https://github.com/w3c/webdriver-bidi/issues/473
    // Margins that leave a content area of about zero, as the page minus its margins can in floating
    // point, still print: the content area is then one CSS pixel.
    static constexpr float contentSizeTolerance = 0.01;
    auto contentSizeInPixels = contentSizeInCentimeters.scaled(pixelsPerCentimeter);
    if (contentSizeInPixels.width() < -contentSizeTolerance || contentSizeInPixels.height() < -contentSizeTolerance)
        return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::NotImplemented));
    contentSizeInPixels = contentSizeInPixels.expandedTo({ 1, 1 });

    // Laying the document out on a page 1 / scale as large zooms the content by scale once
    // each page is drawn into the content area. A large scale can make that page smaller than
    // a pixel, which lays out no pages, so it is at least one pixel too.
    auto layoutSize = contentSizeInPixels.scaled(static_cast<float>(1 / scale)).expandedTo({ 1, 1 });

    // A print the page started (window.print()) owns the frame's printing mode, and ending this
    // one would take the frame out of it underneath that print.
    if (page->hasActivePrintContext())
        return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::NotImplemented));

    frameView->updateLayoutAndStyleIfNeededRecursive();

    // The setting is page-wide; it is only read while painting, so restore it once the pages are drawn.
    Ref settings = coreFrame->settings();
    bool shouldPrintBackgrounds = settings->shouldPrintBackgrounds();
    settings->setShouldPrintBackgrounds(background);
    auto restoreSettings = makeScopeExit([&] {
        settings->setShouldPrintBackgrounds(shouldPrintBackgrounds);
    });

    // As WebPage::beginPrinting() does, keep the layer tree from updating while the document is laid out for printing.
    page->freezeLayerTree(WebPage::LayerTreeFreezeReason::Printing);
    auto unfreezeLayerTree = makeScopeExit([&] {
        page->unfreezeLayerTree(WebPage::LayerTreeFreezeReason::Printing);
    });

    Ref printContext = WebCore::PrintContext::create(coreFrame.get());
    // With shrinkToFit, content wider than the page is shrunk to fit it, by as much as other
    // printing in WebKit allows; without it, that content is clipped at the page width.
    printContext->begin(layoutSize, shrinkToFit ? WebCore::PrintContext::maximumShrinkFactor() : 1);
    auto endPrinting = makeScopeExit([&] {
        printContext->end();
    });

    // Printing laid out the document, which can run script that detaches the frame.
    if (!coreFrame->view() || !coreFrame->document())
        return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound));

    float fullPageHeight;
    printContext->computePageRects(WebCore::FloatRect({ }, layoutSize), 0, 0, 1, fullPageHeight);

    // An empty document still prints as one blank page.
    size_t totalPages = std::max<size_t>(printContext->pageCount(), 1);

    // https://w3c.github.io/webdriver/#dfn-parse-a-page-range
    Vector<size_t> pages;
    if (pageRanges.isEmpty()) {
        for (size_t pageIndex = 0; pageIndex < totalPages; ++pageIndex)
            pages.append(pageIndex);
    } else {
        Vector<bool> selectedPages(FillWith { }, totalPages, false);
        for (auto [lowerBound, upperBound] : pageRanges) {
            // The maximum upper bound stands for "a-", a through the last page, which is only an
            // inverted range once the page count is known. Pages past the last one are ignored.
            if (upperBound == std::numeric_limits<uint64_t>::max()) {
                upperBound = totalPages;
                if (lowerBound > upperBound)
                    return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::InvalidParameter));
            }
            upperBound = std::min<uint64_t>(upperBound, totalPages);
            for (auto pageNumber = std::max<uint64_t>(lowerBound, 1); pageNumber <= upperBound; ++pageNumber)
                selectedPages[pageNumber - 1] = true;
        }
        for (size_t pageIndex = 0; pageIndex < totalPages; ++pageIndex) {
            if (selectedPages[pageIndex])
                pages.append(pageIndex);
        }
        if (pages.isEmpty())
            return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::InvalidParameter));
    }

    auto pageSizeInPoints = pageSizeInCentimeters.scaled(pointsPerCentimeter);
    WebCore::FloatPoint contentOriginInPoints { marginInCentimeters.left() * pointsPerCentimeter, marginInCentimeters.top() * pointsPerCentimeter };
    bool hasPageRects = printContext->pageCount();
    auto pdfData = createPDFDocumentForBidiPrint(pageSizeInPoints, pages.size(), document->title(), [&](WebCore::GraphicsContext& context, size_t index) {
        if (!hasPageRects)
            return;
        context.translate(toFloatSize(contentOriginInPoints));
        context.scale(pointsPerPixel);
        // spoolPage scales the page's rectangle, in layout units, to the given width.
        printContext->spoolPage(context, pages[index], contentSizeInPixels.width());
    });

    if (!pdfData || pdfData->isEmpty())
        return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::NotImplemented));

    // Nothing bounds the page count, so a very long document can make a PDF too large to encode.
    String encodedData = WTF::base64EncodeToStringReturnNullIfOverflow(std::as_bytes(pdfData->span()));
    if (encodedData.isNull())
        return completionHandler({ }, errorType(Inspector::Protocol::Automation::ErrorMessage::InternalError));

    completionHandler(WTF::move(encodedData), { });
}

// https://w3c.github.io/webdriver-bidi/#render-document-to-a-canvas
static WebCore::IntSize paintSizeForBidiScreenshot(const WebCore::FloatRect& rect, float devicePixelRatio, std::optional<double> maxWidth, std::optional<double> maxHeight)
{
    double framebufferWidth = rect.width() * devicePixelRatio;
    double framebufferHeight = rect.height() * devicePixelRatio;

    double scale = 1;
    if (maxWidth && *maxWidth / framebufferWidth < scale)
        scale = *maxWidth / framebufferWidth;
    if (maxHeight && *maxHeight / framebufferHeight < scale)
        scale = *maxHeight / framebufferHeight;

    if (scale < 1) {
        // "Round a number" prefers the value closer to +Infinity on a tie, which std::round
        // matches for the positive values here.
        return {
            std::max(1, clampTo<int>(std::round(framebufferWidth * scale))),
            std::max(1, clampTo<int>(std::round(framebufferHeight * scale)))
        };
    }

    // A canvas takes its width and height as unsigned longs, which truncate.
    return { clampTo<int>(std::floor(framebufferWidth)), clampTo<int>(std::floor(framebufferHeight)) };
}

// WebPageProxy::takeSnapshot() takes a rect in whole pixels. Rounding each edge, rather than taking the enclosing rect, keeps
// a rect that is a hair off whole pixels after float math from growing by a pixel. A fractional clip can still come out up to
// a pixel off at the edges, because the bitmap keeps the size computed from the exact rect. The bitmap isn't empty here, so
// the rect must not be either.
static WebCore::IntRect snappedRectForBidiScreenshot(const WebCore::FloatRect& rect)
{
    int x = clampTo<int>(std::round(rect.x()));
    int y = clampTo<int>(std::round(rect.y()));
    int maxX = std::max(clampTo<int>(std::round(rect.maxX())), x + 1);
    int maxY = std::max(clampTo<int>(std::round(rect.maxY())), y + 1);
    return { x, y, maxX - x, maxY - y };
}

void WebAutomationSessionProxy::rectForBidiScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, bool documentOrigin, std::optional<WebCore::FloatRect>&& clip, std::optional<double>&& maxWidth, std::optional<double>&& maxHeight, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&, WebCore::IntSize&&)>&& completionHandler)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-captureScreenshot
    auto errorType = [](Inspector::Protocol::Automation::ErrorMessage error) {
        return Inspector::Protocol::AutomationHelpers::getEnumConstantValue(error);
    };

    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound), { }, { });

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreFrame = frame && frame->page() == page ? frame->coreLocalFrame() : nullptr;
    RefPtr frameView = coreFrame ? coreFrame->view() : nullptr;
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    if (!frameView || !document)
        return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::FrameNotFound), { }, { });

    // FIXME: The spec captures immediately after the next run of the animation frame callbacks, so that what they change
    // is in the capture. This captures right away, as classic screenshots do.
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-captureScreenshot

    // This lays out the parent documents in this process too, which give a child navigable its viewport size.
    // A parent in another process sends that size asynchronously.
    document->updateLayout();

    // The rectangles below are in the frame view's document coordinates: CSS pixels times the frame's zoom, which is
    // the page zoom and, for an iframe, its owner's CSS zoom.
    float zoomFactor = coreFrame->effectiveZoomFactor();

    // https://w3c.github.io/webdriver-bidi/#get-the-origin-rectangle
    WebCore::FloatRect originRect;
    if (documentOrigin) {
        CheckedPtr renderView = document->renderView();
        if (!document->documentElement() || !renderView)
            return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::ScreenshotError), { }, { });
        // The document element's scroll size. That's the size of the document that the render view lays out, which
        // is already in document coordinates; Element::scrollWidth() leaves an iframe owner's CSS zoom out of it.
        // FIXME: a document that overflows to the left or top (for example right-to-left content)
        // has a negative scroll origin, and that part is outside this rectangle. https://webkit.org/b/330898
        originRect = { { }, renderView->unscaledDocumentRect().size() };
    } else {
        // The visual viewport, which excludes scrollbars. Whether it should include them is
        // https://github.com/w3c/webdriver-bidi/issues/592.
        originRect = frameView->visualViewportRect();
    }

    // https://w3c.github.io/webdriver-bidi/#rectangle-intersection
    auto rect = originRect;
    if (clip) {
        // The clip is normalized, in CSS pixels, and relative to the origin rectangle.
        auto clipRect = *clip;
        clipRect.scale(zoomFactor);
        clipRect.moveBy(originRect.location());
        rect.intersect(clipRect);
    }
    if (rect.isEmpty())
        return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::ScreenshotError), { }, { });

    // https://w3c.github.io/webdriver-bidi/#determine-the-device-pixel-ratio
    // This is window.devicePixelRatio without the frame's zoom, which the rect already has.
    float devicePixelRatio = page->corePage()->deviceScaleFactor() * coreFrame->frameScaleFactor();

    auto paintSize = paintSizeForBidiScreenshot(rect, devicePixelRatio, maxWidth, maxHeight);
    if (paintSize.isEmpty())
        return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::ScreenshotError), { }, { });

    // Refuse bitmaps larger than the platform's largest canvas, so a very long document captured with
    // the "document" origin fails the command with "unsupported operation" instead of exhausting the
    // memory of the process that paints it.
    if (paintSize.unclampedArea() > WebCore::CanvasBase::maxCanvasArea())
        return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::NotImplemented), { }, { });

    // WebPageProxy::takeSnapshot() takes the rect in the frame view's contents coordinates, which also have the
    // frame's scale: the document is transformed by it.
    rect.scale(coreFrame->frameScaleFactor());
    completionHandler(std::nullopt, snappedRectForBidiScreenshot(rect), WTF::move(paintSize));
}
#endif

} // namespace WebKit
