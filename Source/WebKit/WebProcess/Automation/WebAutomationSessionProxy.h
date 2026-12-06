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
#endif

namespace JSC {
class JSObject;
}

namespace WebCore {
struct Cookie;
class AccessibilityObject;
class Element;
class HTMLInputElement;
class LocalFrame;
class Node;
class ShareableBitmapHandle;
}

namespace WebKit {

class WebFrame;
class WebPage;
class WebAutomationDOMWindowObserver;

class WebAutomationSessionProxy : public IPC::MessageReceiver
#if ENABLE(WEBDRIVER_BIDI)
    , public WebCore::AutomationInstrumentationClient
#endif
    , public ThreadSafeRefCounted<WebAutomationSessionProxy> {
    WTF_MAKE_TZONE_ALLOCATED(WebAutomationSessionProxy);
public:
    static Ref<WebAutomationSessionProxy> create(StringImpl* sessionIdentifier);
    ~WebAutomationSessionProxy();

    void ref() const final { ThreadSafeRefCounted::ref(); }
    void deref() const final { ThreadSafeRefCounted::deref(); }

    RefPtr<StringImpl> sessionIdentifier() const { return m_sessionIdentifier; }

    void didClearWindowObjectForFrame(WebFrame&);
    void willDestroyGlobalObjectForFrame(WebCore::FrameIdentifier);

    struct JSCallbackIdentifierType { };
    using JSCallbackIdentifier = ObjectIdentifier<JSCallbackIdentifierType>;

    void didEvaluateJavaScriptFunction(WebCore::FrameIdentifier, JSCallbackIdentifier, StringImpl* result, StringImpl* errorType);

    void endAutomationSession();

    bool isKnownReference(WebCore::FrameIdentifier, StringImpl* nodeHandle);
    void addKnownReference(WebCore::FrameIdentifier, StringImpl* nodeHandle);

private:
    explicit WebAutomationSessionProxy(StringImpl* sessionIdentifier);
    JSObjectRef scriptObject(JSGlobalContextRef);
    void setScriptObject(JSGlobalContextRef, JSObjectRef);
    JSObjectRef scriptObjectForFrame(WebFrame&);
    std::expected<Ref<WebCore::Element>, RefPtr<StringImpl>> elementForNodeHandle(WebFrame&, StringImpl*);
    RefPtr<WebCore::Node> nodeForNodeHandle(WebFrame&, StringImpl*);
    std::expected<Ref<WebCore::HTMLInputElement>, RefPtr<StringImpl>> fileInputForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, uint64_t fileCount);
    static RefPtr<StringImpl> errorTypeFromJavaScriptExceptionName(StringImpl* exceptionName);
    WebCore::AccessibilityObject* getAccessibilityObjectForNode(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, RefPtr<StringImpl>& error);

    void ensureObserverForFrame(WebFrame&);

    // Implemented in generated WebAutomationSessionProxyMessageReceiver.cpp
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

    // Called by WebAutomationSessionProxy messages
    void evaluateJavaScriptFunction(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* function, const Vector<RefPtr<StringImpl>>& arguments, bool expectsImplicitCallbackArgument, bool forceUserGesture, std::optional<double> callbackTimeout, CompletionHandler<void(RefPtr<StringImpl>&&, RefPtr<StringImpl>&&)>&&);
    void locateNodesForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* locator, std::optional<Vector<RefPtr<StringImpl>>>&& startNodeIdentifiers, std::optional<uint64_t> maxNodeCount, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, StringImpl* includeShadowTree, std::optional<WebCore::FrameIdentifier> containerFrameID, CompletionHandler<void(RefPtr<StringImpl>&&, RefPtr<StringImpl>&&)>&&);
#if ENABLE(WEBDRIVER_BIDI)
    void evaluateBidiScript(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* expression, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, StringImpl* includeShadowTree, BidiScriptResultOwnership, bool userActivation, std::optional<double> callbackTimeout, CompletionHandler<void(RefPtr<StringImpl>&&, std::optional<RealmIdentifier>, RefPtr<StringImpl>&&)>&&);
    void releaseBidiHandles(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, std::optional<RealmIdentifier> expectedRealmIdentifier, Vector<RefPtr<StringImpl>>&& handles, CompletionHandler<void(std::expected<void, RefPtr<StringImpl>>&&)>&&);
    void evaluateBidiCallFunction(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, std::optional<RealmIdentifier>, StringImpl* functionDeclaration, const Vector<RefPtr<StringImpl>>& arguments, std::optional<RefPtr<StringImpl>> thisValue, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, StringImpl* includeShadowTree, bool userActivation, std::optional<double> callbackTimeout, CompletionHandler<void(RefPtr<StringImpl>&&, std::optional<RealmIdentifier>, RefPtr<StringImpl>&&)>&&);
#endif
    void resolveChildFrameWithOrdinal(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, uint32_t ordinal, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, std::optional<WebCore::FrameIdentifier>)>&&);
    void resolveChildFrameWithNodeHandle(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, std::optional<WebCore::FrameIdentifier>)>&&);
    void resolveChildFrameWithName(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* name, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, std::optional<WebCore::FrameIdentifier>)>&&);
    void resolveParentFrame(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, std::optional<WebCore::FrameIdentifier>)>&&);
    void focusFrame(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(Inspector::CommandResult<void>)>&&);
    void computeElementLayout(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, bool scrollIntoViewIfNeeded, CoordinateSystem, bool isSharedReference, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, WebCore::FloatRect, std::optional<WebCore::IntPoint>, bool)>&&);
    void frameViewportInLayoutViewport(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, std::optional<WebCore::FloatRect>)>&&);
    void getComputedRole(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, std::optional<RefPtr<StringImpl>>)>&&);
    void getComputedLabel(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, std::optional<RefPtr<StringImpl>>)>&&);
    void consumeUserActivation(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, bool)>&&);
    void selectOptionElement(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, CompletionHandler<void(std::optional<RefPtr<StringImpl>>)>&&);
    void setFilesForInputFileUpload(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, Vector<RefPtr<StringImpl>>&& filenames, CompletionHandler<void(std::optional<RefPtr<StringImpl>>)>&&);
    void validateFileInputForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, uint64_t fileCount, CompletionHandler<void(std::expected<void, RefPtr<StringImpl>>)>&&);
    void setFilesForBidi(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, Vector<RefPtr<StringImpl>>&& paths, CompletionHandler<void(std::expected<void, RefPtr<StringImpl>>)>&&);
    void takeScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&, RefPtr<StringImpl>&&)>&&);
    void documentRectForScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, WebCore::IntRect&&)>&&);
    void snapshotRectForScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, WebCore::IntRect&&)>&&);
    void getCookiesForFrame(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, Vector<WebCore::Cookie>)>&&);
    void deleteCookie(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, StringImpl* cookieName, CompletionHandler<void(std::optional<RefPtr<StringImpl>>)>&&);

#if ENABLE(WEBDRIVER_BIDI)
    std::optional<RealmIdentifier> realmIdentifierForFrame(WebCore::LocalFrame&) const;
    std::optional<RealmIdentifier> ensureRealmForFrame(WebCore::LocalFrame&);
    void removeRealm(WebCore::FrameIdentifier);
    void getBidiRealmInfo(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void(std::optional<RealmIdentifier>&&)>&&);
    void addMessageToConsole(WebCore::FrameIdentifier, const Inspector::ConsoleMessage&) override;
    std::optional<RefPtr<StringImpl>> serializeConsoleArguments(WebFrame&, Inspector::ScriptArguments&);
    void scriptRealmCreated(WebCore::FrameIdentifier, const WebCore::GlobalWindowIdentifier&, const WebCore::SecurityOriginData&) override;
    void scriptRealmDestroyed(WebCore::FrameIdentifier, const WebCore::GlobalWindowIdentifier&) override;
    void scriptDedicatedWorkerRealmCreated(StringImpl* workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier, const WebCore::SecurityOriginData&) override;
    void scriptDedicatedWorkerRealmDestroyed(StringImpl* workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier) override;
    void ensureRealmForInitialEmptyDocument(WebCore::PageIdentifier);
    void reloadFrame(WebCore::FrameIdentifier, OptionSet<WebCore::ReloadOption>);
    void rectForBidiScreenshot(WebCore::PageIdentifier, std::optional<WebCore::FrameIdentifier>, bool documentOrigin, std::optional<WebCore::FloatRect>&& clip, std::optional<double>&& maxWidth, std::optional<double>&& maxHeight, CompletionHandler<void(std::optional<RefPtr<StringImpl>>, WebCore::IntRect&&, WebCore::IntSize&&)>&&);
    void setLogEntriesEnabled(bool enabled) { m_logEntriesEnabled = enabled; }
#endif

    RefPtr<StringImpl> m_sessionIdentifier;
    JSC::PrivateName m_scriptObjectIdentifier;

    HashMap<WebCore::FrameIdentifier, HashMap<JSCallbackIdentifier, CompletionHandler<void(RefPtr<StringImpl>&&, RefPtr<StringImpl>&&)>>> m_webFramePendingEvaluateJavaScriptCallbacksMap;
    HashMap<WebCore::FrameIdentifier, Ref<WebAutomationDOMWindowObserver>> m_frameObservers;

    // Outlives the page's global object, which is where the JS-side maps live, so a
    // reference minted in a previous document can still be told apart from one this
    // navigable never issued.
    //
    // Only a cache in front of WebAutomationSession, which holds the authoritative copy
    // and survives the process swaps this cannot. Evicting an entry therefore costs one
    // synchronous lookup, never a wrong answer, so it is bounded far more tightly than
    // the UI-process copy.
    HashMap<WebCore::FrameIdentifier, ListHashSet<RefPtr<StringImpl>>> m_knownReferences;
#if ENABLE(WEBDRIVER_BIDI)
    struct DedicatedWorkerRealmInfo {
        RealmIdentifier realmIdentifier { WTF::HashTraits<RealmIdentifier>::emptyValue() };
        RealmIdentifier ownerRealmIdentifier { WTF::HashTraits<RealmIdentifier>::emptyValue() };
        WebCore::ScriptExecutionContextIdentifier ownerDocumentIdentifier { WTF::HashTraits<WebCore::ScriptExecutionContextIdentifier>::emptyValue() };
    };

    using DedicatedWorkerRealmKey = std::pair<WebCore::FrameIdentifier, RefPtr<StringImpl>>;

    // A frame's realm belongs to one of its windows, which may not have a JS global object yet, and to the origin of the
    // window's document.
    struct WindowRealm {
        RealmIdentifier realmIdentifier { WTF::HashTraits<RealmIdentifier>::emptyValue() };
        WebCore::GlobalWindowIdentifier windowIdentifier { WTF::HashTraits<WebCore::GlobalWindowIdentifier>::emptyValue() };
        WebCore::SecurityOriginData origin;
    };
    HashMap<WebCore::FrameIdentifier, WindowRealm> m_frameRealms;
    HashMap<DedicatedWorkerRealmKey, DedicatedWorkerRealmInfo> m_dedicatedWorkerRealmInfo;
    // Keep a reference to the exact realm's proxy for cleanup, without keeping the realm alive.
    HashMap<WebCore::FrameIdentifier, JSC::Weak<JSC::JSObject>> m_bidiHandleOwners;

    // Whether a BiDi session is subscribed to log.entryAdded in any browsing context. Serializing console
    // arguments runs page getters, so it only happens when someone listens.
    bool m_logEntriesEnabled { false };
    bool m_isSerializingConsoleArguments { false };
#endif
};

} // namespace WebKit
