/*
 * Copyright (C) 2016-2019 Apple Inc. All rights reserved.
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

#include "Connection.h"
#include "CoordinateSystem.h"
#include "WebAutomationScriptValues.h"
#include <JavaScriptCore/InspectorBackendDispatcher.h>
#include <JavaScriptCore/JSBase.h>
#include <JavaScriptCore/PrivateName.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/IntRect.h>
#include <WebCore/PageIdentifier.h>
#include <wtf/HashSet.h>
#include <wtf/ListHashSet.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/WTFString.h>

#if ENABLE(WEBDRIVER_BIDI)
#include "BidiScriptResultOwnership.h"
#include "IdentifierTypes.h"
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/Weak.h>
#include <WebCore/AutomationInstrumentation.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <wtf/WeakHashSet.h>
#endif

namespace JSC {
class JSGlobalObject;
class JSObject;
}

namespace WebCore {
struct Cookie;
class AccessibilityObject;
class Document;
class Element;
class HTMLInputElement;
class LocalDOMWindow;
class LocalFrame;
class Node;
class ShareableBitmapHandle;
class WeakPtrImplWithEventTargetData;
}

namespace WebKit {

class WebFrame;
class WebPage;
class WebAutomationDOMWindowObserver;
class WebAutomationScriptEvaluation;
class WebAutomationScriptState;
enum class WebAutomationScriptEvaluationKind : uint8_t { Classic, BidiEvaluate, BidiCallFunction };

class WebAutomationSessionProxy : public IPC::MessageReceiver
#if ENABLE(WEBDRIVER_BIDI)
    , public WebCore::AutomationInstrumentationClient
#endif
    , public ThreadSafeRefCounted<WebAutomationSessionProxy> {
    WTF_MAKE_TZONE_ALLOCATED(WebAutomationSessionProxy);
public:
    static Ref<WebAutomationSessionProxy> create(const String& sessionIdentifier);
    ~WebAutomationSessionProxy();

    void ref() const final { ThreadSafeRefCounted::ref(); }
    void deref() const final { ThreadSafeRefCounted::deref(); }

    String sessionIdentifier() const { return m_sessionIdentifier; }
    // The name of the global object's property that holds the session's WebAutomationScriptState.
    const JSC::PrivateName& scriptStateName() const { return m_scriptStateName; }

    void didClearWindowObjectForFrame(WebFrame&);
    void willDestroyGlobalObjectForFrame(WebCore::FrameIdentifier);
#if ENABLE(WEBDRIVER_BIDI)
    void runPreloadScriptsForFrame(WebFrame&);
#endif

    struct JSCallbackIdentifierType { };
    using JSCallbackIdentifier = ObjectIdentifier<JSCallbackIdentifierType>;

    void didEvaluateJavaScriptFunction(WebCore::FrameIdentifier, JSCallbackIdentifier, const String& result, const String& errorType);

    void endAutomationSession();

    bool isKnownReference(WebCore::FrameIdentifier, const String& nodeHandle);
    void addKnownReference(WebCore::FrameIdentifier, const String& nodeHandle);

#if ENABLE(WEBDRIVER_BIDI)
    // Whether a BiDi session is subscribed to a network event, so loads of pages controlled by automation are reported.
    bool networkEventsEnabled() const { return m_networkEventsEnabled; }
#endif

private:
    explicit WebAutomationSessionProxy(const String& sessionIdentifier);
    std::optional<WebAutomationScriptState> existingScriptState(WebFrame&);
    std::optional<WebAutomationScriptState> ensureScriptState(WebFrame&);

    Ref<WebAutomationScriptEvaluation> startScriptEvaluation(WebAutomationScriptEvaluationKind, WebCore::FrameIdentifier, WebCore::Document&, std::optional<double> timeout, CompletionHandler<void(String&&, String&&)>&&);
    void runClassicScript(WebAutomationScriptState&, WebAutomationScriptEvaluation&, const String& function, const Vector<String>& arguments, bool expectsImplicitCallbackArgument);
    void didSettleClassicScript(JSC::JSGlobalObject&, WebAutomationScriptEvaluation&, JSC::JSValue, bool isRejected);
    std::expected<Ref<WebCore::Element>, String> elementForNodeHandle(WebFrame&, const String&);
    RefPtr<WebCore::Node> nodeForNodeHandle(WebFrame&, const String&);
    String nodeHandleForNode(WebFrame&, WebCore::Node&);
    std::expected<Ref<WebCore::HTMLInputElement>, String> fileInputForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, const String& nodeHandle, uint64_t fileCount);
    WebCore::AccessibilityObject* getAccessibilityObjectForNode(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, const String& nodeHandle, String& error);

    void ensureObserverForFrame(WebFrame&);

    // Implemented in generated WebAutomationSessionProxyMessageReceiver.cpp
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

    // Called by WebAutomationSessionProxy messages
    void evaluateJavaScriptFunction(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& function, const Vector<String>& arguments, bool expectsImplicitCallbackArgument, bool forceUserGesture, std::optional<double> callbackTimeout, CompletionHandler<void(String&&, String&&)>&&);
    void locateNodesForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, const String& locator, std::optional<Vector<String>>&& startNodeIdentifiers, std::optional<uint64_t> maxNodeCount, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, std::optional<WebCore::FrameIdentifier> containerFrameID, CompletionHandler<void(String&&, String&&)>&&);
#if ENABLE(WEBDRIVER_BIDI)
    using BidiScriptCompletionHandler = CompletionHandler<void(String&&, std::optional<RealmIdentifier>, String&&)>;
    void evaluateBidiScript(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& expression, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, BidiScriptResultOwnership, bool userActivation, std::optional<double> callbackTimeout, BidiScriptCompletionHandler&&);
    void releaseBidiHandles(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, std::optional<RealmIdentifier> expectedRealmIdentifier, Vector<String>&& handles, CompletionHandler<void(std::expected<void, String>&&)>&&);
    void evaluateBidiCallFunction(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, std::optional<RealmIdentifier>, RefPtr<StringImpl>&& functionDeclaration, const Vector<String>& arguments, std::optional<String> thisValue, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, bool userActivation, std::optional<double> callbackTimeout, BidiScriptCompletionHandler&&);
    void nodeHandleForActiveFileChooser(WebCore::PageIdentifier, WebCore::FrameIdentifier, CompletionHandler<void(std::optional<String>&&)>&&);
#endif
    void resolveChildFrameWithOrdinal(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, uint32_t ordinal, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&&);
    void resolveChildFrameWithNodeHandle(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&&);
    void resolveChildFrameWithName(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& name, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&&);
    void resolveParentFrame(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&&);
    void focusFrame(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::expected<void, String>)>&&);
    void computeElementLayout(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, bool scrollIntoViewIfNeeded, CoordinateSystem, bool isSharedReference, CompletionHandler<void(std::optional<String>, WebCore::FloatRect, std::optional<WebCore::IntPoint>, bool)>&&);
    void frameViewportInLayoutViewport(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FloatRect>)>&&);
    void getComputedRole(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<String>)>&&);
    void getComputedLabel(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<String>)>&&);
    void getAccessibilityPropertiesForElement(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>, String)>&&);
    void getAccessibilityPropertiesForAccessibilityNode(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& accessibilityNodeID, CompletionHandler<void(std::optional<String>, String)>&&);
    void consumeUserActivation(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<String>, bool)>&&);
    void selectOptionElement(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>)>&&);
    void setFilesForInputFileUpload(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, const String& nodeHandle, Vector<String>&& filenames, CompletionHandler<void(std::optional<String>)>&&);
    void validateFileInputForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, const String& nodeHandle, uint64_t fileCount, CompletionHandler<void(std::expected<void, String>)>&&);
    void setFilesForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, const String& nodeHandle, Vector<String>&& paths, CompletionHandler<void(std::expected<void, String>)>&&);
    void takeScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&, String&&)>&&);
    void documentRectForScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&)>&&);
    void snapshotRectForScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&)>&&);
    void getCookiesForFrame(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<String>, Vector<WebCore::Cookie>)>&&);
    void deleteCookie(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, RefPtr<StringImpl>&& cookieName, CompletionHandler<void(std::optional<String>)>&&);

#if ENABLE(WEBDRIVER_BIDI)
    Ref<WebAutomationScriptEvaluation> startBidiScriptEvaluation(WebAutomationScriptEvaluationKind, WebCore::FrameIdentifier, WebCore::Document&, RealmIdentifier, BidiSerializationOptions&&, std::optional<double> timeout, BidiScriptCompletionHandler&&);
    void registerBidiHandleOwner(WebCore::FrameIdentifier, WebAutomationScriptState&);
    void awaitBidiScriptResultIfNeeded(JSC::JSGlobalObject&, WebAutomationScriptEvaluation&, JSC::JSValue, bool awaitPromise);
    void didSettleBidiScript(JSC::JSGlobalObject&, WebAutomationScriptEvaluation&, JSC::JSValue, bool isException);

    struct BidiLocateNodesParameters {
        String locator;
        std::optional<Vector<String>> startNodeIdentifiers;
        std::optional<uint64_t> maxNodeCount;
        BidiSerializationOptions serializationOptions;
        RefPtr<WebCore::Element> containerElement;
    };
    String locateNodesForBidiResult(WebAutomationScriptState&, BidiLocateNodesParameters&&);

    JSC::JSValue createBidiChannel(JSC::JSGlobalObject&, WebCore::FrameIdentifier, const String& channel, bool rootOwnership, BidiSerializationOptions&&);
    void sendBidiScriptMessage(JSC::JSGlobalObject&, WebCore::FrameIdentifier, RealmIdentifier, const String& channel, bool rootOwnership, const BidiSerializationOptions&, JSC::JSValue message);
    void runPreloadScript(WebFrame&, const String& functionDeclaration);
    std::optional<RealmIdentifier> realmIdentifierForFrame(WebCore::LocalFrame&) const;
    std::optional<RealmIdentifier> ensureRealmForFrame(WebCore::LocalFrame&);
    void removeRealm(WebCore::FrameIdentifier);
    void getBidiRealmInfo(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<RealmIdentifier>&&)>&&);
    void addMessageToConsole(WebCore::FrameIdentifier, const Inspector::ConsoleMessage&) override;
    std::optional<String> serializeConsoleArguments(WebFrame&, Inspector::ScriptArguments&);
    void scriptRealmCreated(WebCore::FrameIdentifier, const WebCore::GlobalWindowIdentifier&, const WebCore::SecurityOriginData&) override;
    void scriptRealmDestroyed(WebCore::FrameIdentifier, const WebCore::GlobalWindowIdentifier&) override;
    void scriptDedicatedWorkerRealmCreated(const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier, const WebCore::SecurityOriginData&) override;
    void scriptDedicatedWorkerRealmDestroyed(const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier) override;
    void ensureRealmForInitialEmptyDocument(WebCore::PageIdentifier);
    void reloadFrame(WebCore::FrameIdentifier, OptionSet<WebCore::ReloadOption>);
    void rectForBidiScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, bool documentOrigin, std::optional<WebCore::FloatRect>&& clip, const String& clipElementSharedId, std::optional<double>&& maxWidth, std::optional<double>&& maxHeight, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&, WebCore::IntSize&&)>&&);
    void setLogEntriesEnabled(bool enabled) { m_logEntriesEnabled = enabled; }
    void setNetworkEventsEnabled(bool enabled) { m_networkEventsEnabled = enabled; }
#endif

    String m_sessionIdentifier;
    JSC::PrivateName m_scriptStateName;
    // The property that stands for a node in the JSON of classic script arguments and results.
    String m_sessionNodePropertyName;

    HashMap<WebCore::FrameIdentifier, HashMap<JSCallbackIdentifier, CompletionHandler<void(String&&, String&&)>>> m_webFramePendingEvaluateJavaScriptCallbacksMap;
    // The evaluations that can still report a result, for their timeouts.
    HashMap<JSCallbackIdentifier, Ref<WebAutomationScriptEvaluation>> m_scriptEvaluations;
    HashMap<WebCore::FrameIdentifier, Ref<WebAutomationDOMWindowObserver>> m_frameObservers;

    // Outlives the page's global object, which is where the node handle maps live, so a
    // reference minted in a previous document can still be told apart from one this
    // navigable never issued.
    //
    // Only a cache in front of WebAutomationSession, which holds the authoritative copy
    // and survives the process swaps this cannot. Evicting an entry therefore costs one
    // synchronous lookup, never a wrong answer, so it is bounded far more tightly than
    // the UI-process copy.
    HashMap<WebCore::FrameIdentifier, ListHashSet<String>> m_knownReferences;
#if ENABLE(WEBDRIVER_BIDI)
    WeakHashSet<WebCore::LocalDOMWindow, WebCore::WeakPtrImplWithEventTargetData> m_windowsWithPreloadsRun;

    struct DedicatedWorkerRealmInfo {
        RealmIdentifier realmIdentifier { WTF::HashTraits<RealmIdentifier>::emptyValue() };
        RealmIdentifier ownerRealmIdentifier { WTF::HashTraits<RealmIdentifier>::emptyValue() };
        WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier { WTF::HashTraits<WebCore::ScriptExecutionContextIdentifier>::emptyValue() };
    };

    using DedicatedWorkerRealmKey = std::pair<WebCore::FrameIdentifier, String>;

    // A frame's realm belongs to one of its windows, which may not have a JS global object yet, and to the origin of the
    // window's document.
    struct WindowRealm {
        RealmIdentifier realmIdentifier { WTF::HashTraits<RealmIdentifier>::emptyValue() };
        WebCore::GlobalWindowIdentifier windowIdentifier { WTF::HashTraits<WebCore::GlobalWindowIdentifier>::emptyValue() };
        WebCore::SecurityOriginData origin;
    };
    HashMap<WebCore::FrameIdentifier, WindowRealm> m_frameRealms;
    HashMap<DedicatedWorkerRealmKey, DedicatedWorkerRealmInfo> m_dedicatedWorkerRealmInfo;
    // Keep a reference to the exact realm's WebAutomationScriptState object for cleanup, without keeping the realm alive.
    HashMap<WebCore::FrameIdentifier, JSC::Weak<JSC::JSObject>> m_bidiHandleOwners;

    // Whether a BiDi session is subscribed to log.entryAdded in any browsing context. Serializing console
    // arguments runs page getters, so it only happens when someone listens.
    bool m_logEntriesEnabled { false };
    bool m_isSerializingConsoleArguments { false };
    bool m_networkEventsEnabled { false };
#endif
};

} // namespace WebKit
