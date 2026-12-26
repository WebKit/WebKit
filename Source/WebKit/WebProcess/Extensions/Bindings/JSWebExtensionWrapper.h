/*
 * Copyright (C) 2022-2024 Apple Inc. All rights reserved.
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

#pragma once

#if ENABLE(WK_WEB_EXTENSIONS)

#include "Protected.h"
#include "WebExtensionMessage.h"
#include "WebExtensionUtilities.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/JSCJSValuePropertyInlines.h>
#include <JavaScriptCore/JSCellInlines.h>
#include <JavaScriptCore/JSContextRefPrivate.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/JSRetainPtr.h>
#include <JavaScriptCore/JSStringRefCPP.h>
#if PLATFORM(COCOA)
#include <JavaScriptCore/JavaScriptCore.h>
#else
#include <JavaScriptCore/JavaScript.h>
#endif
#include <WebCore/JSDOMExceptionHandling.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/ScriptExecutionContext.h>
#include <optional>
#include <wtf/JSONValues.h>
#include <wtf/WeakPtr.h>

namespace WebKit {

class WebFrame;
class WebPage;

class JSWebExtensionWrappable;
class WebExtensionAPIRuntimeBase;
class WebExtensionCallbackHandler;

class JSWebExtensionWrapper {
public:
    static JSValueRef wrap(JSContextRef, JSWebExtensionWrappable*);
    static JSWebExtensionWrappable* unwrap(JSContextRef, JSValueRef);

    static void initialize(JSContextRef, JSObjectRef);
    static void finalize(JSObjectRef);
};

class WebExtensionCallbackHandler : public RefCounted<WebExtensionCallbackHandler> {
public:
    static Ref<WebExtensionCallbackHandler> create(JSContextRef, JSObjectRef resolveFunction, JSObjectRef rejectFunction);
    static Ref<WebExtensionCallbackHandler> create(JSContextRef, JSObjectRef callbackFunction, WebExtensionAPIRuntimeBase&);
    static Ref<WebExtensionCallbackHandler> create(JSContextRef, WebExtensionAPIRuntimeBase&);

    ~WebExtensionCallbackHandler();

    JSGlobalContextRef globalContext() const { return m_globalContext.get(); }
    NODELETE JSValueRef callbackFunction() const;

    void reportError(const String&);

    JSValueRef call();
    JSValueRef call(JSValueRef argument);
    JSValueRef call(JSValueRef argumentOne, JSValueRef argumentTwo);
    JSValueRef call(JSValueRef argumentOne, JSValueRef argumentTwo, JSValueRef argumentThree);

private:
    WebExtensionCallbackHandler(JSContextRef, JSObjectRef resolveFunction, JSObjectRef rejectFunction);
    WebExtensionCallbackHandler(JSContextRef, JSObjectRef callbackFunction, WebExtensionAPIRuntimeBase&);
    WebExtensionCallbackHandler(JSContextRef, WebExtensionAPIRuntimeBase&);

    JSObjectRef m_callbackFunction = nullptr;
    JSObjectRef m_rejectFunction = nullptr;
    JSRetainPtr<JSGlobalContextRef> m_globalContext;
    const RefPtr<WebExtensionAPIRuntimeBase> m_runtime;
};

enum class NullStringPolicy : uint8_t {
    NoNullString,
    NullAsNullString,
    NullAndUndefinedAsNullString
};

enum class NullValuePolicy : bool {
    NotAllowed,
    Allowed,
};

enum class ValuePolicy : bool {
    Recursive,
    StopAtTopLevel,
};

RefPtr<WebFrame> toWebFrame(JSContextRef);
RefPtr<WebPage> toWebPage(JSContextRef);

inline JSValueRef toJSValueRefOrJSNull(JSContextRef context, JSValueRef value)
{
    ASSERT(context);
    return value ? value : JSValueMakeNull(context);
}

inline JSValueRef toJS(JSContextRef context, JSWebExtensionWrappable* impl)
{
    return JSWebExtensionWrapper::wrap(context, impl);
}

inline Ref<WebExtensionCallbackHandler> toJSPromiseCallbackHandler(JSContextRef context, JSObjectRef resolveFunction, JSObjectRef rejectFunction)
{
    return WebExtensionCallbackHandler::create(context, resolveFunction, rejectFunction);
}

inline Ref<WebExtensionCallbackHandler> toJSErrorCallbackHandler(JSContextRef context, WebExtensionAPIRuntimeBase& runtime)
{
    return WebExtensionCallbackHandler::create(context, runtime);
}

// Stops JSC's API exception reporting from also logging to the console client while a call is made that reports on its own.
class ScopedAPIExceptionConsoleReportingDisabler {
    WTF_MAKE_NONCOPYABLE(ScopedAPIExceptionConsoleReportingDisabler);
public:
    explicit ScopedAPIExceptionConsoleReportingDisabler(JSC::JSGlobalObject& globalObject)
        : m_globalObject(globalObject)
        , m_previousValue(globalObject.reportsAPIExceptionsToConsoleClient())
    {
        globalObject.setReportsAPIExceptionsToConsoleClient(false);
    }

    ~ScopedAPIExceptionConsoleReportingDisabler()
    {
        m_globalObject.setReportsAPIExceptionsToConsoleClient(m_previousValue);
    }

private:
    JSC::JSGlobalObject& m_globalObject;
    bool m_previousValue;
};

template<size_t ArgumentCount>
JSValueRef callObjectWithArguments(JSValueRef callbackFunction, JSContextRef context, std::array<JSValueRef, ArgumentCount>&& arguments, JSValueRef* exception = nullptr, bool reportException = true)
{
    if (!context || !callbackFunction)
        return nullptr;

    if (!JSValueIsObject(context, callbackFunction))
        return nullptr;

    JSObjectRef callbackObject = JSValueToObject(context, callbackFunction, exception);
    if (!callbackObject)
        return nullptr;

    JSGlobalContextRef globalContext = JSContextGetGlobalContext(context);
    auto* globalObject = toJS(globalContext);
    RefPtr executionContext = globalObject ? downcast<WebCore::JSDOMGlobalObject>(globalObject)->scriptExecutionContext() : nullptr;
    if (!executionContext || executionContext->activeDOMObjectsAreStopped())
        return nullptr;

    bool includesNativeCallStack = JSGlobalContextGetIncludesNativeCallStackWhenReportingExceptions(globalContext);
    if (!reportException)
        JSGlobalContextSetIncludesNativeCallStackWhenReportingExceptions(globalContext, false);

    JSValueRef internalException = nullptr;
    JSValueRef result = nullptr;
    {
        ScopedAPIExceptionConsoleReportingDisabler disabler(*globalObject);
        result = JSObjectCallAsFunction(context, callbackObject, nullptr, ArgumentCount, arguments.data(), &internalException);
    }

    if (!reportException)
        JSGlobalContextSetIncludesNativeCallStackWhenReportingExceptions(globalContext, includesNativeCallStack);

    if (internalException && reportException) {
        JSC::JSLockHolder lock(globalObject->vm());
        auto exceptionValue = toJS(globalObject, internalException);
        WebCore::reportException(globalObject, exceptionValue);
    }

    if (exception && internalException)
        *exception = internalException;

    return result;
}

template<typename T> Vector<T> toVector(JSContextRef, JSValueRef);

template<> Vector<Protected<JSValueRef>> toVector<Protected<JSValueRef>>(JSContextRef, JSValueRef);

RefPtr<WebExtensionCallbackHandler> toJSCallbackHandler(JSContextRef, JSValueRef callback, WebExtensionAPIRuntimeBase&);

String toString(JSContextRef, JSValueRef, NullStringPolicy = NullStringPolicy::NullAndUndefinedAsNullString);

JSValueRef deserializeJSONString(JSContextRef, const String& jsonString);

// Serializes with structured clone when requested, otherwise as JSON. Returns nothing when the value
// cannot be serialized, and structured clone also sets the exception.
std::optional<WebExtensionMessage> serializeMessage(JSContextRef, JSValueRef, bool useStructuredClone, JSValueRef* exception);
std::optional<WebExtensionMessage> serializeMessage(JSContextRef, JSValueRef, bool useStructuredClone, String& outExceptionString);

String toSortedJSONString(JSContextRef, JSValueRef);

JSValueRef fromArray(JSContextRef, Vector<Protected<JSValueRef>>&&);
JSValueRef fromArray(JSContextRef, Vector<size_t>&&);
JSValueRef fromArray(JSContextRef, Vector<String>&&);

JSValueRef fromJSON(JSContextRef, RefPtr<JSON::Value>);
JSValueRef fromMessageJSON(JSContextRef, JSStringRef messageJSON);
JSValueRef fromObject(JSContextRef, HashMap<String, Protected<JSValueRef>>&&);
JSValueRef makeEnumObject(JSContextRef, std::initializer_list<std::pair<ASCIILiteral, ASCIILiteral>> entries);

JSValueRef toJSValueRef(JSContextRef, const URL&, NullOrEmptyString = NullOrEmptyString::NullStringAsEmptyString);

JSValueRef toWindowObject(JSContextRef, WebFrame&);
JSValueRef toWindowObject(JSContextRef, WebPage&);

RefPtr<JSON::Value> fromJSValue(JSContextRef, JSValueRef, NullValuePolicy = NullValuePolicy::NotAllowed, ValuePolicy = ValuePolicy::Recursive);
RefPtr<JSON::Value> toJSONValue(JSContextRef, JSValueRef, NullValuePolicy = NullValuePolicy::NotAllowed, ValuePolicy = ValuePolicy::Recursive);
inline JSValueRef toJSValueRefOrJSNull(JSContextRef context, RefPtr<JSON::Object> value)
{
    ASSERT(context);
    return value ? fromJSON(context, value) : JSValueMakeNull(context);
}

#ifdef __OBJC__

id toNSObject(JSContextRef, JSValueRef, Class containingObjectsOfClass = Nil, NullValuePolicy = NullValuePolicy::NotAllowed, ValuePolicy = ValuePolicy::Recursive);
NSDictionary *toNSDictionary(JSContextRef, JSValueRef, NullValuePolicy = NullValuePolicy::NotAllowed, ValuePolicy = ValuePolicy::Recursive);

NSArray *toNSArray(JSContextRef, JSValueRef, Class containingObjectsOfClass = NSObject.class);

JSValueRef toJSValueRef(JSContextRef, id);

JSValueRef toJSValueRef(JSContextRef, NSURL *, NullOrEmptyString = NullOrEmptyString::NullStringAsEmptyString);

JSValueRef toJSValueRefOrJSNull(JSContextRef, id);

#endif // __OBJC__

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
