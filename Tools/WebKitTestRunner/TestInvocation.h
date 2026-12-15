/*
 * Copyright (C) 2010 Apple Inc. All rights reserved.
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

#include "JSWrappable.h"
#include "TestOptions.h"
#include "UIScriptContext.h"
#include "WhatToDump.h"
#include <WebKit/WKRetainPtr.h>
#include <string>
#include <wtf/Noncopyable.h>
#include <wtf/RefCounted.h>
#include <wtf/RunLoop.h>
#include <wtf/Seconds.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/UTF8CStringView.h>

namespace WTR {

class TestInvocation final : public RefCounted<TestInvocation>, public UIScriptContextDelegate, public CanMakeWeakPtr<TestInvocation> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(TestInvocation);
    WTF_MAKE_NONCOPYABLE(TestInvocation);
public:
    static Ref<TestInvocation> create(WKURLRef, const TestOptions&);
    ~TestInvocation();

    uint64_t identifier() const { return m_identifier; }
    WKURLRef url() const { return m_url.get(); }
    bool urlContains(StringView) const;
    
    const TestOptions& options() const { return m_options; }

    void setIsPixelTest(const std::string& expectedPixelHash);
    void setForceDumpPixels(bool forceDumpPixels) { m_forceDumpPixels = forceDumpPixels; }
    void setIsReference(bool isReference) { m_isReference = isReference; }

    void setCustomTimeout(Seconds duration) { m_timeout = duration; }
    void setDumpJSConsoleLogInStdErr(bool value) { m_dumpJSConsoleLogInStdErr = value; }
    bool shouldDumpJSConsoleLogInStdErr() const { return m_dumpJSConsoleLogInStdErr; }
    bool gotFinalMessage() const { return m_gotFinalMessage; }
    bool gotInitialResponse() const { return m_gotInitialResponse; }
    void webProcessTerminatedAsExpected();

    Seconds shortTimeout() const;

    void invoke();
    void didReceiveMessageFromInjectedBundle(WKStringRef messageName, WKTypeRef messageBody);
    WKRetainPtr<WKTypeRef> didReceiveSynchronousMessageFromInjectedBundle(WKStringRef messageName, WKTypeRef messageBody, bool fromMainFrameProcess);

    static void dumpWebProcessUnresponsiveness(ASCIILiteral errorMessage);
    void outputText(const String&);
    void outputResourceLoadCallback(const String&);

    void notifyDownloadDone();

    void dumpResourceLoadStatistics();

    bool canOpenWindows() const { return m_canOpenWindows; }

    void dumpPrivateClickMeasurement();

    void willCreateNewPage();

    void loadTestInCrossOriginIframe();

    void dumpResourceLoadStatisticsIfNecessary();

    void runUISideScript(WKStringRef, unsigned callbackID);

    void dontForceRepaint() { m_forceRepaint = false; }
    bool isPrinting() const { return m_isPrinting; }
    void setPrinting() { m_isPrinting = true; }

private:
    TestInvocation(WKURLRef, const TestOptions&);

    WKRetainPtr<WKMutableDictionaryRef> createTestSettingsDictionary();

    void waitToDumpWatchdogTimerFired();
    void initializeWaitToDumpWatchdogTimerIfNeeded();
    void invalidateWaitToDumpWatchdogTimer();

    void waitForPostDumpWatchdogTimerFired();
    void initializeWaitForPostDumpWatchdogTimerIfNeeded();
    void invalidateWaitForPostDumpWatchdogTimer();
    
    void done();
    void setWaitUntilDone(bool);

    // Returns true if the caller bundle should complete the dump locally (as without site isolation), false if
    // the WKTR routes it to the main-frame process. Resets waitUntilDone. canCompleteSynchronously reflects
    // whether the message came from the main-frame process.
    bool resolveNotifyDone(bool canCompleteSynchronously);
    bool resolveForceImmediateCompletion(bool canCompleteSynchronously);

    void dumpResults();
    static void dump(UTF8CStringView textToStdout, UTF8CStringView textToStderr = { }, bool seenError = false);
    enum class SnapshotResultType { WebView, WebContents };
    void dumpPixelsAndCompareWithExpected(SnapshotResultType, WKArrayRef repaintRects, WKImageRef = nullptr);
    void dumpAudio(WKDataRef);
    bool compareActualHashToExpectedAndDumpResults(const std::string&);

    static void forceRepaintDoneCallback(WKErrorRef, void* context);
#if PLATFORM(GTK) || PLATFORM(WPE)
    static void presentationUpdateDoneCallback(WKErrorRef, void* context);
#endif
    void waitForPresentationUpdate();

    bool shouldLogHistoryClientCallbacks() const;

    // UIScriptContextDelegate
    void uiScriptDidComplete(const String& result, unsigned callbackID) override;

    const TestOptions m_options;
    
    uint64_t m_identifier;
    WKRetainPtr<WKURLRef> m_url;
    String m_urlString;
    RunLoop::Timer m_waitToDumpWatchdogTimer;
    RunLoop::Timer m_waitForPostDumpWatchdogTimer;

    std::string m_expectedPixelHash;

    Seconds m_timeout;
    bool m_dumpJSConsoleLogInStdErr { false };

    // Invocation state
    bool m_startedTesting { false };
    bool m_gotInitialResponse { false };
    bool m_gotFinalMessage { false };
    bool m_didTerminateWebProcess { false };
    bool m_gotRepaint { false };
#if PLATFORM(GTK) || PLATFORM(WPE)
    bool m_gotPresentationUpdate { false };
#endif
    bool m_error { false };

    bool m_waitUntilDone { false };
    bool m_notifyDoneMessageSent { false };
    bool m_notifyDoneDeferredForWorkQueue { false };
    bool m_dumpFrameLoadCallbacks { false };
    bool m_globalFlag { false };
    bool m_dumpPixels { false };
    bool m_forceDumpPixels { false };
    bool m_isReference { false };
    bool m_pixelResultIsPending { false };
    bool m_forceRepaint { true };
    bool m_shouldDumpResourceLoadStatistics { false };
    bool m_canOpenWindows { true };
    bool m_shouldDumpPrivateClickMeasurement { false };
    bool m_shouldDumpBackForwardListsForAllWindows { false };
    bool m_shouldDumpAllFrameScrollPositions { false };
    bool m_isPrinting { false };
    WhatToDump m_whatToDump { WhatToDump::RenderTree };

    StringBuilder m_textOutput;
    String m_savedResourceLoadStatistics;
    StringBuilder m_savedResourceLoadCallbacks;
    WKRetainPtr<WKDataRef> m_audioResult;
    WKRetainPtr<WKImageRef> m_pixelResult;
    WKRetainPtr<WKArrayRef> m_repaintRects;
    
    RefPtr<UIScriptContext> m_UIScriptContext;
};

} // namespace WTR
