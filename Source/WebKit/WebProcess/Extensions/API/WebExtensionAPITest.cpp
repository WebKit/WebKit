/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Igalia, S.L. All rights reserved.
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
#include "WebExtensionAPITest.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include "MessageSenderInlines.h"
#include "WebExtensionAPINamespace.h"
#include "WebExtensionAPIWebPageNamespace.h"
#include "WebExtensionControllerMessages.h"
#include "WebExtensionControllerProxy.h"
#include "WebExtensionEventListenerType.h"
#include "WebFrame.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/LocalFrameInlines.h>

namespace WebKit {

std::pair<RefPtr<StringImpl>, unsigned> WebExtensionAPITest::scriptLocation(JSContextRef context)
{
    auto callStack = Inspector::createScriptCallStack(toJS(context));
    if (const Inspector::ScriptCallFrame* frame = callStack->firstNonNativeCallFrame()) {
        auto sourceURL = frame->sourceURL();
        if (isEmpty(sourceURL))
            sourceURL = "global code"_si;
        return { sourceURL, frame->lineNumber() };
    }

    return { "unknown"_s, 0 };
}

template<size_t ArgumentCount>
JSValueRef WebExtensionAPITest::invokeMethod(JSContextRef context, JSValueRef value, StringImpl* method, std::array<JSValueRef, ArgumentCount>&& arguments, JSValueRef* exception)
{
    if (!context || !value)
        return JSValueMakeUndefined(context);

    if (!JSValueIsObject(context, value))
        return JSValueMakeUndefined(context);

    JSObjectRef thisObject = JSValueToObject(context, value, exception);
    if (!thisObject || (exception && *exception))
        return JSValueMakeUndefined(context);

    JSValueRef function = JSObjectGetProperty(context, thisObject, toJSString(method).get(), exception);
    if (!function || (exception && *exception))
        return JSValueMakeUndefined(context);

    JSObjectRef funcObject = JSValueToObject(context, function, exception);
    if (!funcObject || (exception && *exception))
        return JSValueMakeUndefined(context);

    return JSObjectCallAsFunction(context, funcObject, thisObject, ArgumentCount, arguments.data(), exception);
}

void WebExtensionAPITest::notifyFail(JSContextRef context, StringImpl* message)
{
    auto location = scriptLocation(context);

    RefPtr page = toWebPage(context);
    if (!page)
        return;

    RefPtr webExtensionControllerProxy = page->webExtensionControllerProxy();
    if (!webExtensionControllerProxy)
        return;

    WebProcess::singleton().send(Messages::WebExtensionController::TestFinished(nullString(), false, message, location.first, location.second), webExtensionControllerProxy->identifier());
}

void WebExtensionAPITest::notifyPass(JSContextRef context, StringImpl* message)
{
    auto location = scriptLocation(context);

    RefPtr page = toWebPage(context);
    if (!page)
        return;

    RefPtr webExtensionControllerProxy = page->webExtensionControllerProxy();
    if (!webExtensionControllerProxy)
        return;

    WebProcess::singleton().send(Messages::WebExtensionController::TestFinished(nullString(), true, message, location.first, location.second), webExtensionControllerProxy->identifier());
}

void WebExtensionAPITest::sendMessage(JSContextRef context, StringImpl* message, JSValueRef argument)
{
    auto location = scriptLocation(context);

    RefPtr page = toWebPage(context);
    if (!page)
        return;

    RefPtr webExtensionControllerProxy = page->webExtensionControllerProxy();
    if (!webExtensionControllerProxy)
        return;

    WebProcess::singleton().send(Messages::WebExtensionController::TestSentMessage(message, toSortedJSONString(context, argument), location.first, location.second), webExtensionControllerProxy->identifier());
}

WebExtensionAPIEvent& WebExtensionAPITest::onMessage() LIFETIME_BOUND
{
    if (!m_onMessage)
        lazyInitialize(m_onMessage, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::TestOnMessage));

    return *m_onMessage;
}

WebExtensionAPIEvent& WebExtensionAPITest::onTestStarted() LIFETIME_BOUND
{
    if (!m_onTestStarted)
        lazyInitialize(m_onTestStarted, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::TestOnTestStarted));

    return *m_onTestStarted;
}

WebExtensionAPIEvent& WebExtensionAPITest::onTestFinished() LIFETIME_BOUND
{
    if (!m_onTestFinished)
        lazyInitialize(m_onTestFinished, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::TestOnTestFinished));

    return *m_onTestFinished;
}

JSValueRef WebExtensionAPITest::runWithUserGesture(WebFrame& frame, JSContextRef context, JSValueRef function)
{
    RefPtr coreFrame = frame.coreLocalFrame();
    WebCore::UserGestureIndicator gestureIndicator(WebCore::IsProcessingUserGesture::Yes, protect(coreFrame ? coreFrame->document() : nullptr));

    return callObjectWithArguments<0>(function, context, { });
}

bool WebExtensionAPITest::isProcessingUserGesture()
{
    return WebCore::UserGestureIndicator::processingUserGesture();
}

RefPtr<StringImpl> WebExtensionAPITest::debugString(JSContextRef contextRef, JSValueRef valueRef)
{
    if (isRegularExpression(contextRef, valueRef) || isFunction(contextRef, valueRef))
        return toString(contextRef, valueRef);
    auto sortedJSON = toSortedJSONString(contextRef, valueRef);
    if (!isEmpty(sortedJSON))
        return sortedJSON;
    return "undefined"_si;
}

void WebExtensionAPITest::log(JSContextRef context, JSValueRef value)
{
    auto location = scriptLocation(context);

    RefPtr page = toWebPage(context);
    if (!page)
        return;

    RefPtr webExtensionControllerProxy = page->webExtensionControllerProxy();
    if (!webExtensionControllerProxy)
        return;

    WebProcess::singleton().send(Messages::WebExtensionController::TestLogMessage(debugString(context, value), location.first, location.second), webExtensionControllerProxy->identifier());
}

void WebExtensionAPITest::fail(JSContextRef context, StringImpl* message)
{
    RefPtr<StringImpl> empty = nullString();
    assertTrue(context, false, message, empty);
}

void WebExtensionAPITest::succeed(JSContextRef context, StringImpl* message)
{
    RefPtr<StringImpl> empty = nullString();
    assertTrue(context, true, message, empty);
}

void WebExtensionAPITest::assertTrue(JSContextRef context, bool actualValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    auto location = scriptLocation(context);

    RefPtr page = toWebPage(context);
    if (!page)
        return;

    RefPtr webExtensionControllerProxy = page->webExtensionControllerProxy();
    if (!webExtensionControllerProxy)
        return;

    recordAssertionIfNeeded(actualValue, message, location, outExceptionString);

    WebProcess::singleton().send(Messages::WebExtensionController::TestResult(actualValue, message, location.first, location.second), webExtensionControllerProxy->identifier());

    failRunOutsideTestIfNeeded(webExtensionControllerProxy->identifier(), actualValue, message, location);
}

void WebExtensionAPITest::assertFalse(JSContextRef context, bool actualValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    assertTrue(context, !actualValue, message, outExceptionString);
}

void WebExtensionAPITest::assertDeepEq(JSContextRef context, JSValueRef actualValue, JSValueRef expectedValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    RefPtr<StringImpl> expectedJSONValue = debugString(context, expectedValue);
    RefPtr<StringImpl> actualJSONValue = debugString(context, actualValue);

    // FIXME: Comparing JSON is a quick attempt that works, but can still fail due to any non-JSON values.
    // See Firefox's implementation: https://searchfox.org/mozilla-central/source/toolkit/components/extensions/child/ext-test.js#78
    bool strictEqual = JSValueIsStrictEqual(context, expectedValue, actualValue);
    bool deepEqual = strictEqual || equal(expectedJSONValue, actualJSONValue);

    auto location = scriptLocation(context);

    RefPtr page = toWebPage(context);
    if (!page)
        return;

    RefPtr webExtensionControllerProxy = page->webExtensionControllerProxy();
    if (!webExtensionControllerProxy)
        return;

    recordAssertionIfNeeded(deepEqual, message, location, outExceptionString);

    WebProcess::singleton().send(Messages::WebExtensionController::TestEqual(deepEqual, expectedJSONValue, actualJSONValue, message, location.first, location.second), webExtensionControllerProxy->identifier());

    failRunOutsideTestIfNeeded(webExtensionControllerProxy->identifier(), deepEqual, message, location);
}

RefPtr<StringImpl> WebExtensionAPITest::combineMessages(StringImpl* messageOne, StringImpl* messageTwo)
{
    if (!isEmpty(messageOne) && !isEmpty(messageTwo)) {
        const Vector<RefPtr<StringImpl>> stringList = { messageOne, messageTwo };
        return makeStringByJoining(stringList, "\n"_si);
    }

    if (!isEmpty(messageOne) && isEmpty(messageTwo))
        return messageOne;
    return messageTwo;
}

void WebExtensionAPITest::assertEquals(JSContextRef context, bool result, StringImpl* expectedString, StringImpl* actualString, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    auto location = scriptLocation(context);

    RefPtr page = toWebPage(context);
    if (!page)
        return;

    RefPtr webExtensionControllerProxy = page->webExtensionControllerProxy();
    if (!webExtensionControllerProxy)
        return;

    recordAssertionIfNeeded(result, message, location, outExceptionString);

    WebProcess::singleton().send(Messages::WebExtensionController::TestEqual(result, expectedString, actualString, message, location.first, location.second), webExtensionControllerProxy->identifier());

    failRunOutsideTestIfNeeded(webExtensionControllerProxy->identifier(), result, message, location);
}

void WebExtensionAPITest::assertEq(JSContextRef context, JSValueRef actualValue, JSValueRef expectedValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    RefPtr<StringImpl> expectedJSONValue = debugString(context, expectedValue);
    RefPtr<StringImpl> actualJSONValue = debugString(context, actualValue);

    bool strictEqual = JSValueIsStrictEqual(context, expectedValue, actualValue);
    if (!strictEqual && equal(expectedJSONValue, actualJSONValue))
        actualJSONValue = makeString(actualJSONValue, " (different)"_s);

    assertEquals(context, strictEqual, expectedJSONValue, actualJSONValue, message, outExceptionString);
}

void WebExtensionAPITest::assertThrows(JSContextRef context, JSValueRef function, JSValueRef expectedError, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    JSValueRef exceptionValue = nullptr;
    callObjectWithArguments<0>(function, context, { }, &exceptionValue, false);

    if (!exceptionValue) {
        assertEquals(context, false, expectedError ? debugString(context, expectedError) : "(any exception)"_si, "(no exception)"_si, combineMessages(message, "Function did not throw an exception"_si), outExceptionString);
        return;
    }

    JSValueRef exceptionMessageValue = exceptionValue;
    if (JSValueIsObject(context, exceptionValue)) {
        JSObjectRef object = JSValueToObject(context, exceptionValue, nullptr);

        if (JSObjectHasProperty(context, object, toJSString("message"_si).get()))
            exceptionMessageValue = JSObjectGetProperty(context, object, toJSString("message"_si).get(), 0);
    }

    // Clear the exception since it was caught.
    exceptionValue = nullptr;

    if (JSValueIsUndefined(context, expectedError) || !expectedError) {
        assertEquals(context, true, "(any exception)"_si, debugString(context, exceptionMessageValue), combineMessages(message, "Function threw an exception"_si), outExceptionString);
        return;
    }

    if (isRegularExpression(context, expectedError)) {
        JSValueRef testResult = invokeMethod<1>(context, expectedError, "test"_si, { exceptionMessageValue });
        assertEquals(context, JSValueToBoolean(context, testResult), debugString(context, expectedError), debugString(context, exceptionMessageValue), combineMessages(message, "Function threw an exception that didn't match the regular expression"_si), outExceptionString);
        return;
    }

    assertEquals(context, JSValueIsEqual(context, expectedError, exceptionMessageValue, nullptr), debugString(context, expectedError), debugString(context, exceptionMessageValue), combineMessages(message, "Function threw an exception that didn't equal"_si), outExceptionString);
}

JSValueRef WebExtensionAPITest::assertSafe(JSContextRef context, JSValueRef function, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    JSValueRef exceptionValue = nullptr;
    JSValueRef result = callObjectWithArguments<0>(function, context, { }, &exceptionValue, false);

    if (!exceptionValue) {
        succeed(context, "Function did not throw an exception"_si);
        return result;
    }

    JSValueRef exceptionMessageValue = exceptionValue;
    if (JSValueIsObject(context, exceptionValue)) {
        JSObjectRef object = JSValueToObject(context, exceptionValue, nullptr);

        if (JSObjectHasProperty(context, object, toJSString("message"_si).get()))
            exceptionMessageValue = JSObjectGetProperty(context, object, toJSString("message"_si).get(), 0);
    }

    // Clear the exception since it was caught.
    exceptionValue = nullptr;

    assertTrue(context, false, combineMessages(message, makeString("Function threw an exception: "_s, debugString(context, exceptionMessageValue))), outExceptionString);

    return JSValueMakeUndefined(context);
}

JSValueRef WebExtensionAPITest::assertSafeResolve(JSContextRef context, JSValueRef function, StringImpl* message, RefPtr<StringImpl>& outExceptionString)
{
    JSValueRef result = assertSafe(context, function, message, outExceptionString);
    if (!isThenable(context, result))
        return result;

    return assertResolves(context, result, message);
}

JSValueRef WebExtensionAPITest::addTest(JSContextRef context, JSValueRef testFunction)
{
    return addTest(context, testFunction, "test.addTest()"_si);
}

JSValueRef WebExtensionAPITest::runTests(JSContextRef context, Vector<Protected<JSValueRef>> testFunctions)
{
    JSObjectRef testResultPromises = JSObjectMakeArray(context, 0, nullptr, nullptr);

    for (Protected<JSValueRef> testFunction : testFunctions)
        invokeMethod<1>(context, testResultPromises, "push"_si, { addTest(context, testFunction.get(), "test.runTests()"_si) });

    return invokeMethod<1>(context, JSObjectGetProperty(context, JSContextGetGlobalObject(context), toJSString("Promise"_si).get(), nullptr), "all"_si, { testResultPromises });
}

std::optional<unsigned> WebExtensionAPITest::beginAsyncAssertion()
{
    if (!m_testInProgress)
        return std::nullopt;

    ++m_pendingAsyncAssertions;

    return m_testGeneration;
}

void WebExtensionAPITest::settleAsyncAssertion(std::optional<unsigned> generation, NOESCAPE const Function<void()>& recordAssertions)
{
    if (!generation) {
        recordAssertions();
        return;
    }

    if (m_testInProgress && *generation == m_testGeneration) {
        --m_pendingAsyncAssertions;
        recordAssertions();
        return;
    }

    // The test that started this assertion already finished and was reported, so its result must not fail the current test.
    bool hitAssertion = std::exchange(m_hitAssertion, false);
    auto assertionMessage = std::exchange(m_assertionMessage, nullptr);

    recordAssertions();

    m_hitAssertion = hitAssertion;
    m_assertionMessage = WTF::move(assertionMessage);
}

void WebExtensionAPITest::failRunOutsideTestIfNeeded(WebExtensionControllerIdentifier identifier, bool result, StringImpl* message, std::pair<RefPtr<StringImpl>, unsigned> location)
{
    if (result || m_runningTest || m_notifiedFailure)
        return;

    // No queued test is running to fail, so finish the run like notifyFail() instead of waiting for a timeout.
    m_notifiedFailure = true;

    WebProcess::singleton().send(Messages::WebExtensionController::TestFinished(nullString(), false, message, location.first, location.second), identifier);
}

void WebExtensionAPITest::recordAssertionIfNeeded(bool result, StringImpl* message, std::pair<RefPtr<StringImpl>, unsigned> location, RefPtr<StringImpl>& outExceptionString)
{
    if (!m_runningTest || (m_runningTest && result))
        return;

    m_hitAssertion = true;
    m_assertionMessage = message;

    const Vector<RefPtr<StringImpl>> locationVector = { location.first, makeString(location.second) };
    auto locationString = makeStringByJoining(locationVector, ":"_si);
    outExceptionString = !message
        ? makeString("Assertion Failed: "_s, locationString)
        : makeString("Assertion Failed: "_s, message, ". "_s, locationString);
}

void WebExtensionContextProxy::dispatchTestMessageEvent(StringImpl* message, StringImpl* argumentJSON, WebExtensionContentWorldType contentWorldType)
{
    if (contentWorldType == WebExtensionContentWorldType::WebPage) {
        enumerateFramesAndWebPageNamespaceObjects([&](auto&, auto& namespaceObject) {
            namespaceObject.test().onMessage().invokeListenersWithJSONArgument(message, argumentJSON);
        });

        return;
    }

    enumerateFramesAndNamespaceObjects([&](auto&, auto& namespaceObject) {
        protect(protect(namespaceObject.test())->onMessage())->invokeListenersWithJSONArgument(message, argumentJSON);
    }, toDOMWrapperWorld(contentWorldType));
}

void WebExtensionContextProxy::dispatchTestStartedEvent(StringImpl* argumentJSON, WebExtensionContentWorldType contentWorldType)
{
    if (contentWorldType == WebExtensionContentWorldType::WebPage) {
        enumerateFramesAndWebPageNamespaceObjects([&](auto&, auto& namespaceObject) {
            namespaceObject.test().onTestStarted().invokeListenersWithJSONArgument(argumentJSON);
        });

        return;
    }

    enumerateFramesAndNamespaceObjects([&](auto&, auto& namespaceObject) {
        protect(protect(namespaceObject.test())->onTestStarted())->invokeListenersWithJSONArgument(argumentJSON);
    }, toDOMWrapperWorld(contentWorldType));
}

void WebExtensionContextProxy::dispatchTestFinishedEvent(StringImpl* argumentJSON, WebExtensionContentWorldType contentWorldType)
{
    if (contentWorldType == WebExtensionContentWorldType::WebPage) {
        enumerateFramesAndWebPageNamespaceObjects([&](auto&, auto& namespaceObject) {
            namespaceObject.test().onTestFinished().invokeListenersWithJSONArgument(argumentJSON);
        });

        return;
    }

    enumerateFramesAndNamespaceObjects([&](auto&, auto& namespaceObject) {
        protect(protect(namespaceObject.test())->onTestFinished())->invokeListenersWithJSONArgument(argumentJSON);
    }, toDOMWrapperWorld(contentWorldType));
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
