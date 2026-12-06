/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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

#include "JSWebExtensionAPITest.h"
#include "WebExtensionAPIEvent.h"
#include "WebExtensionAPIObject.h"
#include "WebExtensionAPIWebNavigationEvent.h"
#include "WebExtensionControllerIdentifier.h"
#include <wtf/Deque.h>
#include <wtf/Function.h>

namespace WebKit {

class WebExtensionAPITest : public WebExtensionAPIObject, public JSWebExtensionWrappable {
    WEB_EXTENSION_DECLARE_JS_WRAPPER_CLASS(WebExtensionAPITest, test, test);

public:
    void notifyFail(JSContextRef, StringImpl* message);
    void notifyPass(JSContextRef, StringImpl* message);

    void sendMessage(JSContextRef, StringImpl* message, JSValueRef argument);
    WebExtensionAPIEvent& onMessage() LIFETIME_BOUND;
    WebExtensionAPIEvent& onTestStarted() LIFETIME_BOUND;
    WebExtensionAPIEvent& onTestFinished() LIFETIME_BOUND;

    JSValueRef runWithUserGesture(WebFrame&, JSContextRef, JSValueRef function);
    bool isProcessingUserGesture();

    void log(JSContextRef, JSValueRef);

    void fail(JSContextRef, StringImpl* message);
    void succeed(JSContextRef, StringImpl* message);

    void assertTrue(JSContextRef, bool testValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString);
    void assertFalse(JSContextRef, bool testValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString);

    void assertDeepEq(JSContextRef, JSValueRef actualValue, JSValueRef expectedValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString);
    void assertEq(JSContextRef, JSValueRef actualValue, JSValueRef expectedValue, StringImpl* message, RefPtr<StringImpl>& outExceptionString);

    JSValueRef assertRejects(JSContextRef, JSValueRef promise, JSValueRef expectedError, StringImpl* message);
    JSValueRef assertResolves(JSContextRef, JSValueRef promise, StringImpl* message);

    void assertThrows(JSContextRef, JSValueRef function, JSValueRef expectedError, StringImpl* message, RefPtr<StringImpl>& outExceptionString);
    JSValueRef assertSafe(JSContextRef, JSValueRef function, StringImpl* message, RefPtr<StringImpl>& outExceptionString);

    JSValueRef assertSafeResolve(JSContextRef, JSValueRef function, StringImpl* message, RefPtr<StringImpl>& outExceptionString);

    JSValueRef addTest(JSContextRef, JSValueRef testFunction);
    JSValueRef runTests(JSContextRef, Vector<Protected<JSValueRef>> testFunctions);

private:
    const RefPtr<WebExtensionAPIEvent> m_onMessage;
    const RefPtr<WebExtensionAPIEvent> m_onTestStarted;
    const RefPtr<WebExtensionAPIEvent> m_onTestFinished;

    struct Test {
        RefPtr<StringImpl> testName;
        std::pair<RefPtr<StringImpl>, unsigned> location;
        WebExtensionControllerIdentifier webExtensionControllerIdentifier;
        Protected<JSValueRef> testFunction;
        Protected<JSValueRef> resolveCallback;
        Protected<JSValueRef> rejectCallback;
    };

    Deque<Test> m_testQueue;
    bool m_runningTest { false };
    bool m_testInProgress { false };
    bool m_notifiedFailure { false };
    bool m_hitAssertion { false };
    RefPtr<StringImpl> m_assertionMessage;
    unsigned m_testGeneration { 0 };
    unsigned m_pendingAsyncAssertions { 0 };

    template<size_t ArgumentCount>
    JSValueRef invokeMethod(JSContextRef, JSValueRef, StringImpl* method, std::array<JSValueRef, ArgumentCount>&& arguments, JSValueRef* exception = nullptr);
    std::pair<RefPtr<StringImpl>, unsigned> scriptLocation(JSContextRef);
    RefPtr<StringImpl> debugString(JSContextRef, JSValueRef);
    RefPtr<StringImpl> combineMessages(StringImpl* messageOne, StringImpl* messageTwo);

    JSValueRef addTest(JSContextRef, JSValueRef testFunction, StringImpl* callingAPIName);
    void assertEquals(JSContextRef, bool result, StringImpl* expectedString, StringImpl* actualString, StringImpl* message, RefPtr<StringImpl>& outExceptionString);
    void startNextTest();
    std::optional<unsigned> beginAsyncAssertion();
    void settleAsyncAssertion(std::optional<unsigned> generation, NOESCAPE const Function<void()>& recordAssertions);
    void recordAssertionIfNeeded(bool result, StringImpl* message, std::pair<RefPtr<StringImpl>, unsigned> location, RefPtr<StringImpl>& outExceptionString);
    void failRunOutsideTestIfNeeded(WebExtensionControllerIdentifier, bool result, StringImpl* message, std::pair<RefPtr<StringImpl>, unsigned> location);
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_WEB_EXTENSION(WebExtensionAPITest, test);

#endif // ENABLE(WK_WEB_EXTENSIONS)
