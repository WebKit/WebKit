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
#include "WebAutomationScriptState.h"
#include "WebAutomationScriptValues.h"
#include "WebAutomationSessionMacros.h"
#include "WebAutomationSessionMessages.h"
#include "WebAutomationSessionProxyMessages.h"
#include "WebFrame.h"
#include "WebImage.h"
#include "WebOpenPanelResultListener.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/CallData.h>
#include <JavaScriptCore/Completion.h>
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/JSArray.h>
#include <JavaScriptCore/JSCJSValuePropertyInlines.h>
#include <JavaScriptCore/JSNativeStdFunction.h>
#include <JavaScriptCore/JSObject.h>
#include <JavaScriptCore/JSObjectInlines.h>
#include <JavaScriptCore/JSPromise.h>
#include <JavaScriptCore/SourceCode.h>
#include <JavaScriptCore/SourceTaintedness.h>
#include <WebCore/AXObjectCache.h>
#include <WebCore/AccessibilityObject.h>
#include <WebCore/CanvasBase.h>
#include <WebCore/CommonVM.h>
#include <WebCore/ContainerNodeInlines.h>
#include <WebCore/Cookie.h>
#include <WebCore/CookieJar.h>
#include <WebCore/DOMException.h>
#include <WebCore/DOMRect.h>
#include <WebCore/DOMRectList.h>
#include <WebCore/Document.h>
#include <WebCore/DocumentFragment.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/DocumentView.h>
#include <WebCore/ElementAncestorIteratorInlines.h>
#include <WebCore/ElementChildIteratorInlines.h>
#include <WebCore/EventLoop.h>
#include <WebCore/File.h>
#include <WebCore/FileChooser.h>
#include <WebCore/FileList.h>
#include <WebCore/FocusController.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameInlines.h>
#include <WebCore/FrameLoader.h>
#include <WebCore/FrameTree.h>
#include <WebCore/HTMLDataListElement.h>
#include <WebCore/HTMLElement.h>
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
#include <WebCore/NodeList.h>
#include <WebCore/RenderElement.h>
#include <WebCore/RenderView.h>
#include <WebCore/ScriptController.h>
#include <WebCore/ScriptDisallowedScope.h>
#include <WebCore/ShadowRoot.h>
#include <WebCore/WindowProxy.h>
#include <WebCore/XPathNSResolver.h>
#include <WebCore/XPathResult.h>
#include <wtf/Borrow.h>
#include <wtf/JSONValues.h>
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>
#include <wtf/SetForScope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UUID.h>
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
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/JSDOMExceptionHandling.h>
#include <WebCore/Page.h>
#include <WebCore/SecurityOrigin.h>
#endif

namespace WebKit {

using namespace WebCore;

using Inspector::Protocol::Automation::ErrorMessage;
using Inspector::Protocol::AutomationHelpers::getEnumConstantValue;

// Evaluates a script in the global object's realm. Like the scripts of both WebDriver specs, it isn't subject to the
// document's CSP.
static JSC::JSValue evaluateScript(JSC::JSGlobalObject& globalObject, const String& source, NakedPtr<JSC::Exception>& exception)
{
    return JSC::profiledEvaluate(&globalObject, JSC::ProfilingReason::API, JSC::makeSource(source.impl(), JSC::SourceOrigin { }, JSC::SourceTaintedOrigin::Untainted), JSC::JSValue(), exception);
}

static JSC::JSValue callFunction(JSC::JSGlobalObject& globalObject, JSC::JSValue function, JSC::JSValue thisValue, const JSC::ArgList& arguments, NakedPtr<JSC::Exception>& exception)
{
    auto callData = JSC::getCallData(function);
    ASSERT(callData.type != JSC::CallData::Type::None);
    return JSC::profiledCall(&globalObject, JSC::ProfilingReason::API, function, callData, thisValue, arguments, exception);
}

#if ENABLE(WEBDRIVER_BIDI)
static JSC::JSValue runWithUserActivation(WebCore::Document& document, bool userActivation, NOESCAPE const Function<JSC::JSValue()>& steps)
{
    auto isProcessingUserGesture = userActivation ? std::optional { WebCore::IsProcessingUserGesture::Yes } : std::nullopt;
    WebCore::UserGestureIndicator gestureIndicator { isProcessingUserGesture, &document };
    return steps();
}
#endif

// A function declaration is evaluated in parentheses, so its leading line comments, such as a "//# sourceURL" comment,
// stay outside them: the line break after a comment would otherwise end the expression early.
static std::pair<String, String> splitLeadingLineComments(const String& source)
{
    unsigned bodyStart = 0;
    while (source.length() >= bodyStart + 2 && source[bodyStart] == '/' && source[bodyStart + 1] == '/') {
        auto lineEnd = source.find('\n', bodyStart);
        if (lineEnd == notFound) {
            bodyStart = source.length();
            break;
        }
        bodyStart = lineEnd + 1;
    }

    auto prefix = source.left(bodyStart);
    if (!prefix.isEmpty() && !prefix.endsWith('\n'))
        prefix = makeString(prefix, '\n');
    return { WTF::move(prefix), source.substring(bodyStart) };
}

// Calls back into the automation when the promise settles, from reactions that page script never sees. The reactions keep
// capturedValue alive.
static void whenSettled(JSC::JSGlobalObject& globalObject, JSC::JSPromise& promise, Function<void(JSC::JSGlobalObject&, JSC::JSValue)>&& onFulfilled, Function<void(JSC::JSGlobalObject&, JSC::JSValue)>&& onRejected, JSC::JSValue capturedValue = JSC::jsUndefined())
{
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto createReaction = [&](Function<void(JSC::JSGlobalObject&, JSC::JSValue)>&& reaction) {
        return JSC::JSNativeStdFunction::create(vm, &globalObject, 1, StringImpl::emptySingleton(), [reaction = WTF::move(reaction)](JSC::JSGlobalObject*, JSC::CallFrame* callFrame) {
            reaction(*callFrame->jsCallee()->realm(), callFrame->argument(0));
            return JSC::JSValue::encode(JSC::jsUndefined());
        }, capturedValue);
    };
    promise.performPromiseThenExported(vm, &globalObject, createReaction(WTF::move(onFulfilled)), createReaction(WTF::move(onRejected)), JSC::jsUndefined());
}

// The frame that a script command runs in, which must have a window and a document.
struct ScriptTarget {
    Ref<WebFrame> frame;
    Ref<WebCore::LocalFrame> coreFrame;
    Ref<WebCore::Document> document;
};

static std::expected<ScriptTarget, ErrorMessage> scriptTarget(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, ErrorMessage frameNotFoundError)
{
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page)
        return makeUnexpected(ErrorMessage::WindowNotFound);

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr window = coreFrame ? coreFrame->window() : nullptr;
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    if (!window || !window->frame() || !document)
        return makeUnexpected(frameNotFoundError);

    return ScriptTarget { frame.releaseNonNull(), coreFrame.releaseNonNull(), document.releaseNonNull() };
}

// A script command whose result can come later: from a promise that the script returned, from the callback of Execute
// Async Script, or from its timeout, whichever comes first. WebAutomationSessionProxy keeps it, along with the evaluate
// message's completion handler, until it reports a result.
class WebAutomationScriptEvaluation : public RefCounted<WebAutomationScriptEvaluation>, public CanMakeWeakPtr<WebAutomationScriptEvaluation> {
    WTF_MAKE_TZONE_ALLOCATED(WebAutomationScriptEvaluation);
public:
    using Kind = WebAutomationScriptEvaluationKind;

    static Ref<WebAutomationScriptEvaluation> create(Kind kind, WebCore::FrameIdentifier frameID, WebAutomationSessionProxy::JSCallbackIdentifier callbackID)
    {
        return adoptRef(*new WebAutomationScriptEvaluation(kind, frameID, callbackID));
    }

    Kind kind() const { return m_kind; }
    WebCore::FrameIdentifier frameID() const { return m_frameID; }
    WebAutomationSessionProxy::JSCallbackIdentifier callbackID() const { return m_callbackID; }
    bool isFinished() const { return m_isFinished; }

#if ENABLE(WEBDRIVER_BIDI)
    BidiSerializationOptions serializationOptions;
    bool resultOwnershipRoot { false };
    uint64_t bidiHandleTableGeneration { 0 };
#endif

    void startTimeout(WebCore::Document&, std::optional<double> milliseconds);
    void finish(const String& result) { complete(result, { }); }
    void fail(const WebAutomationScriptError& error) { complete(error.message, getEnumConstantValue(error.type)); }
    // For an evaluation whose completion handler was called elsewhere, for example because its frame went away.
    void cancel();

private:
    WebAutomationScriptEvaluation(Kind kind, WebCore::FrameIdentifier frameID, WebAutomationSessionProxy::JSCallbackIdentifier callbackID)
        : m_kind(kind)
        , m_frameID(frameID)
        , m_callbackID(callbackID)
        , m_timeoutTimer(RunLoop::mainSingleton(), "WebAutomationScriptEvaluation::timeoutTimer"_s, this, &WebAutomationScriptEvaluation::timeoutTimerFired)
    {
    }

    void timeoutTimerFired();
    void complete(const String& result, const String& errorType);

    Kind m_kind;
    WebCore::FrameIdentifier m_frameID;
    WebAutomationSessionProxy::JSCallbackIdentifier m_callbackID;
    RunLoop::Timer m_timeoutTimer;
    double m_timeout { 0 };
    WeakPtr<WebCore::Document, WebCore::WeakPtrImplWithEventTargetData> m_document;
    bool m_isFinished { false };
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebAutomationScriptEvaluation);

void WebAutomationScriptEvaluation::startTimeout(WebCore::Document& document, std::optional<double> milliseconds)
{
    ASSERT(!m_timeoutTimer.isActive());
    if (!milliseconds || !std::isfinite(*milliseconds) || *milliseconds < 0)
        return;

    m_timeout = *milliseconds;
    m_document = document;
    m_timeoutTimer.startOneShot(Seconds::fromMilliseconds(*milliseconds));
}

void WebAutomationScriptEvaluation::timeoutTimerFired()
{
    // The script's results are reported from promise reactions, which run at the document's next microtask checkpoint.
    // The timeout is reported from a microtask too, queued by a task, so that a result that's already waiting for that
    // checkpoint comes first, as it did when the timeout was a setTimeout() racing the script's promise.
    RefPtr document = m_document;
    if (m_isFinished || !document)
        return;

    protect(document->eventLoop())->queueTask(WebCore::TaskSource::Timer, [weakThis = WeakPtr { *this }, document] {
        protect(document->eventLoop())->queueMicrotask(WebCore::commonVM(), [weakThis] {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || protectedThis->m_isFinished)
                return;
            protectedThis->fail({ ErrorMessage::JavaScriptTimeout, makeString("script timed out after "_s, String::number(protectedThis->m_timeout), "ms"_s) });
        });
    });
}

void WebAutomationScriptEvaluation::cancel()
{
    m_isFinished = true;
    m_timeoutTimer.stop();
}

void WebAutomationScriptEvaluation::complete(const String& result, const String& errorType)
{
    // Page script that runs while the result is prepared can end the evaluation, for example by navigating.
    if (m_isFinished)
        return;

    Ref protectedThis { *this };
    cancel();
    if (RefPtr proxy = WebProcess::singleton().automationSessionProxy())
        proxy->didEvaluateJavaScriptFunction(m_frameID, m_callbackID, result, errorType);
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebAutomationSessionProxy);

Ref<WebAutomationSessionProxy> WebAutomationSessionProxy::create(const String& sessionIdentifier)
{
    return adoptRef(*new WebAutomationSessionProxy(sessionIdentifier));
}

WebAutomationSessionProxy::WebAutomationSessionProxy(const String& sessionIdentifier)
    : m_sessionIdentifier(sessionIdentifier)
    , m_scriptStateName(JSC::PrivateName::PrivateSymbol, "automationSessionState"_s)
    , m_sessionNodePropertyName(makeString("session-node-"_s, sessionIdentifier))
{
    WebProcess::singleton().addMessageReceiver(Messages::WebAutomationSessionProxy::messageReceiverName(), *this);
#if ENABLE(WEBDRIVER_BIDI)
    AutomationInstrumentation::setClient(*this);
#endif
}

WebAutomationSessionProxy::~WebAutomationSessionProxy() = default;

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

#if ENABLE(WEBDRIVER_BIDI)
// The role and the accessible name of an element, with null strings for the ones that weren't asked for. The caller asks for
// a cache update once per command, since it lays out the page.
static std::optional<std::pair<String, String>> accessibilityPropertiesForElement(WebCore::Element& element, bool includeRole, bool includeName, bool updateCache)
{
    WebCore::AXObjectCache::enableAccessibility();
    CheckedPtr axObjectCache = protect(element.document())->axObjectCache();
    if (!axObjectCache)
        return std::nullopt;

    // Without a layout and cache update, an element whose renderer was just created has no accessibility object.
    if (updateCache)
        axObjectCache->performDeferredCacheUpdate(ForceLayout::Yes);
    RefPtr axObject = axObjectCache->exportedGetOrCreate(element);
    if (!axObject)
        return std::nullopt;

    return std::pair { includeRole ? axObject->computedRoleString() : String(), includeName ? axObject->computedLabel() : String() };
}
#endif

std::optional<WebAutomationScriptState> WebAutomationSessionProxy::existingScriptState(WebFrame& frame)
{
    auto* globalObject = toJS(frame.jsContext());
    return globalObject ? WebAutomationScriptState::existing(*this, frame.frameID(), *globalObject) : std::nullopt;
}

std::optional<WebAutomationScriptState> WebAutomationSessionProxy::ensureScriptState(WebFrame& frame)
{
    auto* globalObject = toJS(frame.jsContext());
    return globalObject ? WebAutomationScriptState::ensure(*this, frame.frameID(), *globalObject) : std::nullopt;
}

std::expected<Ref<WebCore::Element>, String> WebAutomationSessionProxy::elementForNodeHandle(WebFrame& frame, const String& nodeHandle)
{
    JSC::JSLockHolder locker(WebCore::commonVM());
    // Without state, every handle this frame issued belongs to a previous document.
    auto state = existingScriptState(frame);
    if (!state)
        return makeUnexpected(getEnumConstantValue(isKnownReference(frame.frameID(), nodeHandle) ? ErrorMessage::StaleNode : ErrorMessage::NodeNotFound));

    state->clearStaleNodes();
    auto node = state->nodeForNodeHandle(nodeHandle);
    if (!node)
        return makeUnexpected(getEnumConstantValue(node.error()));

    auto* elementWrapper = dynamicDowncast<WebCore::JSElement>(*node);
    if (!elementWrapper)
        return makeUnexpected(getEnumConstantValue(ErrorMessage::InvalidNodeIdentifier));
    return Ref { elementWrapper->wrapped() };
}

RefPtr<WebCore::Node> WebAutomationSessionProxy::nodeForNodeHandle(WebFrame& frame, const String& nodeHandle)
{
    JSC::JSLockHolder locker(WebCore::commonVM());
    auto state = existingScriptState(frame);
    if (!state)
        return nullptr;

    auto node = state->nodeForNodeHandle(nodeHandle);
    return node ? &(*node)->wrapped() : nullptr;
}

String WebAutomationSessionProxy::nodeHandleForNode(WebFrame& frame, WebCore::Node& node)
{
    ensureObserverForFrame(frame);

    JSC::JSLockHolder locker(WebCore::commonVM());
    auto state = ensureScriptState(frame);
    auto* globalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(toJS(frame.jsContext()));
    if (!state || !globalObject)
        return { };

    auto* nodeWrapper = dynamicDowncast<WebCore::JSNode>(WebCore::toJS(globalObject, globalObject, node));
    return nodeWrapper ? state->nodeHandleForNode(*nodeWrapper) : String();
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

    if (!WebAutomationScriptState::isValidNodeHandle(nodeHandle)) {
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
    // No need to track the main frame, this is handled by didClearWindowObjectForFrame.
    RefPtr coreLocalFrame = frame.coreLocalFrame();
    if (!coreLocalFrame || coreLocalFrame->isMainFrame())
        return;

    // If the frame and LocalDOMWindow have become disconnected, then frame is already being destroyed
    // and there is no way to get access to the frame from the observer's LocalDOMWindow reference.
    RefPtr window = coreLocalFrame->window();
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
static void discardBidiHandleState(JSC::JSObject* stateObject)
{
    if (stateObject)
        WebAutomationScriptState::discardBidiHandleTable(*stateObject);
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

    m_scriptEvaluations.removeIf([&](auto& entry) {
        if (entry.value->frameID() != frameID)
            return false;
        protect(entry.value)->cancel();
        return true;
    });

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

    for (auto& evaluation : std::exchange(m_scriptEvaluations, { }).values())
        evaluation->cancel();

    auto pendingCallbacksMap = std::exchange(m_webFramePendingEvaluateJavaScriptCallbacksMap, { });
    for (auto& frameCallbacks : borrow(pendingCallbacksMap).values()) {
        for (auto& callback : borrow(frameCallbacks).values())
            callback(String(errorMessage), String(errorType));
    }

    m_frameObservers.clear();
}

#if ENABLE(WEBDRIVER_BIDI)
namespace {

// https://w3c.github.io/webdriver-bidi/#command-browsingContext-locateNodes, from the context nodes on, natively: the DOM
// methods and getters that page script can replace would receive the nodes, even ones in a closed shadow tree.
class BidiNodeLocator {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    explicit BidiNodeLocator(std::optional<uint64_t> maxNodeCount)
        : m_maxNodeCount(maxNodeCount)
    {
    }

    using NodesOrError = std::expected<Vector<Ref<WebCore::Node>>, WebAutomationScriptError>;
    NodesOrError locate(WebCore::Document&, const JSON::Object& locator, const Vector<Ref<WebCore::Node>>& contextNodes);

private:
    bool hasReachedMaxNodeCount(size_t count) const { return m_maxNodeCount && count >= *m_maxNodeCount; }
    NodesOrError locateUsingCSS(const Vector<Ref<WebCore::Node>>&, const String& selector);
    NodesOrError locateUsingXPath(WebCore::Document&, const Vector<Ref<WebCore::Node>>&, const String& expression);
    Vector<Ref<WebCore::Node>> locateUsingInnerText(const Vector<Ref<WebCore::Node>>&, const String& searchText, std::optional<double> maxDepth, bool partialMatch, bool ignoreCase);
    bool collectUsingAccessibilityAttributes(const Vector<Ref<WebCore::Node>>&, Vector<Ref<WebCore::Node>>& returnedNodes);
    static Vector<Ref<WebCore::Node>> elementChildren(WebCore::Node&);
    bool isSafeToRecurse();

    std::optional<uint64_t> m_maxNodeCount;
    bool m_exceededStackLimit { false };
    // For the accessibility locator.
    String m_role;
    String m_name;
    bool m_includeRole { false };
    bool m_includeName { false };
    bool m_needsAccessibilityCacheUpdate { true };
};

// The exception's message in JavaScript, where an exception without one gets its code's.
static String messageForException(const WebCore::Exception& exception)
{
    return exception.message().isEmpty() ? String { WebCore::DOMException::message(exception.code()) } : exception.message();
}

Vector<Ref<WebCore::Node>> BidiNodeLocator::elementChildren(WebCore::Node& node)
{
    Vector<Ref<WebCore::Node>> children;
    if (RefPtr container = dynamicDowncast<WebCore::ContainerNode>(node)) {
        for (Ref child : WebCore::childrenOfType<WebCore::Element>(*container))
            children.append(WTF::move(child));
    }
    return children;
}

// https://w3c.github.io/webdriver-bidi/#locate-nodes-using-css
BidiNodeLocator::NodesOrError BidiNodeLocator::locateUsingCSS(const Vector<Ref<WebCore::Node>>& contextNodes, const String& selector)
{
    Vector<Ref<WebCore::Node>> returnedNodes;
    for (auto& contextNode : borrow(contextNodes)) {
        RefPtr container = dynamicDowncast<WebCore::ContainerNode>(contextNode);
        if (!container)
            continue;
        auto elements = container->querySelectorAll(selector);
        if (elements.hasException())
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InvalidSelector, makeString("Invalid CSS selector: "_s, messageForException(elements.exception())) });

        Ref list = elements.releaseReturnValue();
        for (unsigned i = 0; i < list->length(); ++i) {
            if (RefPtr element = list->item(i))
                returnedNodes.append(element.releaseNonNull());
            if (hasReachedMaxNodeCount(returnedNodes.size()))
                return returnedNodes;
        }
    }
    return returnedNodes;
}

// https://w3c.github.io/webdriver-bidi/#locate-nodes-using-xpath
BidiNodeLocator::NodesOrError BidiNodeLocator::locateUsingXPath(WebCore::Document& document, const Vector<Ref<WebCore::Node>>& contextNodes, const String& expression)
{
    static constexpr unsigned short orderedNodeSnapshotType = 7;

    Vector<Ref<WebCore::Node>> returnedNodes;
    for (Ref contextNode : borrow(contextNodes)) {
        auto result = document.evaluate(expression, contextNode, nullptr, orderedNodeSnapshotType, nullptr);
        if (result.hasException()) {
            auto& exception = result.exception();
            if (exception.code() == WebCore::ExceptionCode::SyntaxError)
                return makeUnexpected(WebAutomationScriptError { ErrorMessage::InvalidSelector, makeString("Invalid XPath expression: "_s, messageForException(exception)) });
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, makeString("Evaluating the XPath expression failed: "_s, messageForException(exception)) });
        }

        Ref snapshot = result.releaseReturnValue();
        auto length = snapshot->snapshotLength();
        for (unsigned i = 0; !length.hasException() && i < length.returnValue(); ++i) {
            auto item = snapshot->snapshotItem(i);
            if (RefPtr node = !item.hasException() ? item.returnValue() : nullptr)
                returnedNodes.append(node.releaseNonNull());
            if (hasReachedMaxNodeCount(returnedNodes.size()))
                return returnedNodes;
        }
    }
    return returnedNodes;
}

// A tree nested too deeply to walk on the native stack fails the command.
bool BidiNodeLocator::isSafeToRecurse()
{
    if (!WebCore::commonVM().isSafeToRecurse())
        m_exceededStackLimit = true;
    return !m_exceededStackLimit;
}

// https://w3c.github.io/webdriver-bidi/#locate-nodes-using-inner-text. "Children" are element children, as in other
// implementations and the WPT expectations.
Vector<Ref<WebCore::Node>> BidiNodeLocator::locateUsingInnerText(const Vector<Ref<WebCore::Node>>& contextNodes, const String& searchText, std::optional<double> maxDepth, bool partialMatch, bool ignoreCase)
{
    Vector<Ref<WebCore::Node>> returnedNodes;
    if (!isSafeToRecurse()) [[unlikely]]
        return returnedNodes;
    for (Ref contextNode : borrow(contextNodes)) {
        if (is<WebCore::Document>(contextNode) || is<WebCore::DocumentFragment>(contextNode)) {
            // Max depth isn't decreased, so searching a document matches searching its document element.
            returnedNodes.appendVector(locateUsingInnerText(elementChildren(contextNode), searchText, maxDepth, partialMatch, ignoreCase));
            continue;
        }

        RefPtr element = dynamicDowncast<WebCore::Element>(contextNode);
        if (!element)
            continue;

        // Elements that aren't HTML elements, such as SVG text, have no innerText. Match their text content instead.
        auto nodeInnerText = is<WebCore::HTMLElement>(*element) ? element->innerText() : element->textContent();
        auto nodeText = ignoreCase ? nodeInnerText.convertToUppercaseWithoutLocale() : nodeInnerText;
        if (!nodeText.contains(searchText))
            continue;

        auto childNodes = elementChildren(*element);
        if (childNodes.isEmpty() || (maxDepth && !*maxDepth)) {
            if (partialMatch || nodeText == searchText)
                returnedNodes.append(*element);
            continue;
        }

        auto childMaxDepth = maxDepth ? std::optional { *maxDepth - 1 } : std::nullopt;
        auto childNodeMatches = locateUsingInnerText(childNodes, searchText, childMaxDepth, partialMatch, ignoreCase);
        if (childNodeMatches.isEmpty() && partialMatch)
            returnedNodes.append(*element);
        else
            returnedNodes.appendVector(WTF::move(childNodeMatches));
    }

    if (m_maxNodeCount && returnedNodes.size() > *m_maxNodeCount)
        returnedNodes.shrink(*m_maxNodeCount);
    return returnedNodes;
}

// https://w3c.github.io/webdriver-bidi/#collect-nodes-using-accessibility-attributes. Returns true once the maximum node
// count is reached, so the whole walk stops.
bool BidiNodeLocator::collectUsingAccessibilityAttributes(const Vector<Ref<WebCore::Node>>& contextNodes, Vector<Ref<WebCore::Node>>& returnedNodes)
{
    if (!isSafeToRecurse()) [[unlikely]]
        return true;

    for (Ref contextNode : borrow(contextNodes)) {
        bool match = false;
        if (RefPtr element = dynamicDowncast<WebCore::Element>(contextNode)) {
            auto properties = accessibilityPropertiesForElement(*element, m_includeRole, m_includeName, m_needsAccessibilityCacheUpdate);
            m_needsAccessibilityCacheUpdate = false;
            match = properties
                && (!m_includeRole || properties->first == m_role)
                && (!m_includeName || properties->second == m_name);
        }

        if (match) {
            returnedNodes.append(contextNode);
            if (hasReachedMaxNodeCount(returnedNodes.size()))
                return true;
        }

        if (collectUsingAccessibilityAttributes(elementChildren(contextNode), returnedNodes))
            return true;
    }
    return false;
}

BidiNodeLocator::NodesOrError BidiNodeLocator::locate(WebCore::Document& document, const JSON::Object& locator, const Vector<Ref<WebCore::Node>>& contextNodes)
{
    String type = locator.getString("type"_s);
    if (type == "css"_s)
        return locateUsingCSS(contextNodes, String { locator.getString("value"_s) });
    if (type == "xpath"_s)
        return locateUsingXPath(document, contextNodes, String { locator.getString("value"_s) });
    if (type == "innerText"_s) {
        String value = locator.getString("value"_s);
        if (value.isEmpty())
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InvalidSelector, "The innerText locator value must not be empty."_s });
        bool ignoreCase = locator.getBoolean("ignoreCase"_s).value_or(false);
        auto searchText = ignoreCase ? value.convertToUppercaseWithoutLocale() : value;
        auto maxDepth = locator.getDouble("maxDepth"_s);
        bool partialMatch = equal(locator.getString("matchType"_s).get(), "partial"_s);
        auto returnedNodes = locateUsingInnerText(contextNodes, searchText, maxDepth, partialMatch, ignoreCase);
        if (m_exceededStackLimit) [[unlikely]]
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, "The document is nested too deeply to search."_s });
        return returnedNodes;
    }
    if (type == "accessibility"_s) {
        RefPtr selector = locator.getObject("value"_s);
        if (selector) {
            if (RefPtr role = selector->getValue("role"_s)) {
                m_includeRole = true;
                m_role = role->asString();
            }
            if (RefPtr name = selector->getValue("name"_s)) {
                m_includeName = true;
                m_name = name->asString();
            }
        }
        Vector<Ref<WebCore::Node>> returnedNodes;
        collectUsingAccessibilityAttributes(contextNodes, returnedNodes);
        if (m_exceededStackLimit) [[unlikely]]
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, "The document is nested too deeply to search."_s });
        return returnedNodes;
    }

    return makeUnexpected(WebAutomationScriptError { ErrorMessage::InvalidParameter, makeString("Unknown locator type '"_s, type, "'."_s) });
}

} // namespace

// Returns JSON, either { nodes } with each node serialized as a remote value, or { error, message } where error names an
// ErrorMessage value. The UI process validates the parameters.
String WebAutomationSessionProxy::locateNodesForBidiResult(WebAutomationScriptState& state, BidiLocateNodesParameters&& parameters)
{
    auto errorResult = [](const WebAutomationScriptError& error) {
        auto result = JSON::Object::create();
        result->setString("error"_s, getEnumConstantValue(error.type));
        result->setString("message"_s, error.message.impl());
        return result->toJSONString();
    };

    RefPtr document = state.document();
    auto* globalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(&state.globalObject());
    if (!document || !globalObject)
        return errorResult({ ErrorMessage::InternalError, { } });
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject->vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    // Check the type of each start node before clearing stale nodes, since a node that isn't in the document, such as an
    // attribute, is invalid as a start node rather than unknown.
    if (parameters.startNodeIdentifiers) {
        for (auto& identifier : borrow(*parameters.startNodeIdentifiers)) {
            auto* node = state.existingNodeForNodeHandle(identifier);
            if (!node)
                continue;
            auto nodeType = node->wrapped().nodeType();
            if (nodeType != WebCore::NodeType::Element && nodeType != WebCore::NodeType::Document && nodeType != WebCore::NodeType::DocumentFragment)
                return errorResult({ ErrorMessage::InvalidParameter, "startNodes must be elements, documents or document fragments."_s });
        }
    }

    state.clearStaleNodes();

    RefPtr locatorValue = JSON::Value::parseJSON(parameters.locator);
    RefPtr locator = locatorValue ? locatorValue->asObject() : nullptr;
    if (!locator)
        return errorResult({ ErrorMessage::InternalError, "Invalid locator."_s });

    Vector<Ref<WebCore::Node>> contextNodes;
    if (parameters.startNodeIdentifiers) {
        // https://w3c.github.io/webdriver-bidi/#deserialize-shared-reference
        // FIXME: Look up nodes serialized in other same origin-domain frames of the browsing context group too. <https://webkit.org/b/333203>
        for (auto& identifier : borrow(*parameters.startNodeIdentifiers)) {
            auto node = state.nodeForNodeHandle(identifier);
            if (!node)
                return errorResult({ ErrorMessage::NodeNotFound, makeString("No node with sharedId '"_s, identifier, "' was found in this browsing context."_s) });
            contextNodes.append(protect((*node)->wrapped()));
        }
    } else
        contextNodes.append(*document);

    Vector<Ref<WebCore::Node>> nodes;
    if (equal(locator->getString("type"_s).get(), "context"_s)) {
        // The UI process checked that the context is a child of this one.
        if (parameters.startNodeIdentifiers)
            return errorResult({ ErrorMessage::InvalidParameter, "The context locator can't be used with startNodes."_s });
        if (parameters.containerElement)
            nodes.append(protect(*parameters.containerElement));
    } else {
        BidiNodeLocator nodeLocator { parameters.maxNodeCount };
        auto locatedNodes = nodeLocator.locate(*document, *locator, contextNodes);
        if (!locatedNodes)
            return errorResult(locatedNodes.error());
        nodes = WTF::move(*locatedNodes);
    }

    // Each node gets its own serialization internal map.
    auto serializedNodes = JSON::Array::create();
    for (auto& node : borrow(nodes)) {
        auto wrapper = WebCore::toJS(globalObject, globalObject, node.get());
        RefPtr serializedNode = !scope.exception() ? serializeBidiRemoteValue(state, wrapper, parameters.serializationOptions) : nullptr;
        if (scope.exception() || !serializedNode) [[unlikely]] {
            scope.clearExceptionExceptTermination();
            return errorResult({ ErrorMessage::InternalError, "Serializing the nodes failed."_s });
        }
        serializedNodes->pushObject(serializedNode.releaseNonNull());
    }

    auto result = JSON::Object::create();
    result->setArray("nodes"_s, WTF::move(serializedNodes));
    return result->toJSONString();
}
#endif

void WebAutomationSessionProxy::evaluateJavaScriptFunction(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, RefPtr<StringImpl>&& function, const Vector<String>& arguments, bool expectsImplicitCallbackArgument, bool forceUserGesture, std::optional<double> callbackTimeout, CompletionHandler<void(String&&, String&&)>&& completionHandler)
{
    auto target = scriptTarget(pageID, optionalFrameID, ErrorMessage::WindowNotFound);
    if (!target)
        return completionHandler({ }, getEnumConstantValue(target.error()));

    ensureObserverForFrame(target->frame);
    JSC::JSLockHolder locker(WebCore::commonVM());
    auto state = ensureScriptState(target->frame);
    if (!state)
        return completionHandler({ }, getEnumConstantValue(ErrorMessage::InternalError));

    Ref evaluation = startScriptEvaluation(WebAutomationScriptEvaluationKind::Classic, target->frame->frameID(), target->document, callbackTimeout, WTF::move(completionHandler));

    auto isProcessingUserGesture = forceUserGesture ? std::optional { WebCore::IsProcessingUserGesture::Yes } : std::nullopt;
    WebCore::UserGestureIndicator gestureIndicator { isProcessingUserGesture, target->document.ptr() };
    runClassicScript(*state, evaluation, String { WTF::move(function) }, arguments, expectsImplicitCallbackArgument);
}

Ref<WebAutomationScriptEvaluation> WebAutomationSessionProxy::startScriptEvaluation(WebAutomationScriptEvaluationKind kind, WebCore::FrameIdentifier frameID, WebCore::Document& document, std::optional<double> timeout, CompletionHandler<void(String&&, String&&)>&& completionHandler)
{
    auto callbackID = JSCallbackIdentifier::generate();
    m_webFramePendingEvaluateJavaScriptCallbacksMap.add(frameID, HashMap<JSCallbackIdentifier, CompletionHandler<void(String&&, String&&)>>()).iterator->value.set(callbackID, WTF::move(completionHandler));

    Ref evaluation = WebAutomationScriptEvaluation::create(kind, frameID, callbackID);
    m_scriptEvaluations.set(callbackID, evaluation);
    evaluation->startTimeout(document, timeout);
    return evaluation;
}

// The function that Execute Async Script passes to the script, which resolves the command's promise.
static JSC::JSNativeStdFunction* createResolveFunction(JSC::JSGlobalObject& globalObject, JSC::JSPromise& promise)
{
    return JSC::JSNativeStdFunction::create(globalObject.vm(), &globalObject, 1, StringImpl::emptySingleton(), [promise = &promise](JSC::JSGlobalObject*, JSC::CallFrame* callFrame) {
        auto* globalObject = callFrame->jsCallee()->realm();
        auto scope = DECLARE_THROW_SCOPE(globalObject->vm());
        promise->resolve(globalObject, globalObject->vm(), callFrame->argument(0));
        RELEASE_AND_RETURN(scope, JSC::JSValue::encode(JSC::jsUndefined()));
    }, &promise);
}

// https://w3c.github.io/webdriver/#dfn-execute-a-function-body. The body is evaluated as an async function, so that a script
// can await, and the command waits for the promise it returns, or for the callback of Execute Async Script.
void WebAutomationSessionProxy::runClassicScript(WebAutomationScriptState& state, WebAutomationScriptEvaluation& evaluation, const String& function, const Vector<String>& arguments, bool expectsImplicitCallbackArgument)
{
    auto& globalObject = state.globalObject();
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    ASSERT(vm.currentThreadIsHoldingAPILock());

    auto reportWhenSettled = [&](JSC::JSPromise& promise) {
        whenSettled(globalObject, promise, [evaluation = Ref { evaluation }](JSC::JSGlobalObject& globalObject, JSC::JSValue value) {
            if (RefPtr proxy = WebProcess::singleton().automationSessionProxy())
                proxy->didSettleClassicScript(globalObject, evaluation, value, false);
        }, [evaluation = Ref { evaluation }](JSC::JSGlobalObject& globalObject, JSC::JSValue error) {
            if (RefPtr proxy = WebProcess::singleton().automationSessionProxy())
                proxy->didSettleClassicScript(globalObject, evaluation, error, true);
        });
    };

    // Execute Async Script ends when page script calls the callback, which resolves this promise. Page script sees the
    // promise only through the callback.
    JSC::JSPromise* callbackPromise = nullptr;
    if (expectsImplicitCallbackArgument) {
        callbackPromise = JSC::JSPromise::create(vm, globalObject.promiseStructure());
        reportWhenSettled(*callbackPromise);
    }

    auto [prefix, body] = splitLeadingLineComments(function);
    NakedPtr<JSC::Exception> exception;
    auto functionValue = evaluateScript(globalObject, makeString(prefix, "(async "_s, body, ')'), exception);
    if (exception)
        return didSettleClassicScript(globalObject, evaluation, exception->value(), true);
    if (!functionValue.isCallable())
        return didSettleClassicScript(globalObject, evaluation, JSC::createTypeError(&globalObject, "Script did not evaluate to a function."_s), true);

    state.clearStaleNodes();
    JSC::MarkedArgumentBuffer argumentValues;
    argumentValues.ensureCapacity(arguments.size() + (callbackPromise ? 1 : 0));
    if (argumentValues.hasOverflowed()) [[unlikely]]
        return evaluation.fail({ ErrorMessage::InternalError, { } });
    for (auto& argument : borrow(arguments)) {
        auto value = parseClassicScriptArgument(state, m_sessionNodePropertyName, argument);
        if (!value)
            return evaluation.fail(value.error());
        argumentValues.append(*value);
    }
    if (callbackPromise)
        argumentValues.append(createResolveFunction(globalObject, *callbackPromise));

    auto result = callFunction(globalObject, functionValue, JSC::jsNull(), argumentValues, exception);
    if (exception)
        return didSettleClassicScript(globalObject, evaluation, exception->value(), true);

    // The function is async, unless the script ended its body early, as in "}, () => {". Execute Script then resolves a
    // promise with the result, as promise-calling the script does, which follows a thenable.
    auto* resultPromise = dynamicDowncast<JSC::JSPromise>(result);
    if (!resultPromise) {
        if (!callbackPromise) {
            auto* promise = JSC::JSPromise::create(vm, globalObject.promiseStructure());
            reportWhenSettled(*promise);
            promise->resolve(&globalObject, vm, result);
        }
        return;
    }

    if (!callbackPromise)
        return reportWhenSettled(*resultPromise);

    // A rejection ends Execute Async Script too, though it reports its result through the callback.
    whenSettled(globalObject, *resultPromise, [](JSC::JSGlobalObject&, JSC::JSValue) { }, [callbackPromise](JSC::JSGlobalObject& globalObject, JSC::JSValue error) {
        callbackPromise->reject(globalObject.vm(), error);
    }, callbackPromise);
}

void WebAutomationSessionProxy::didSettleClassicScript(JSC::JSGlobalObject& globalObject, WebAutomationScriptEvaluation& evaluation, JSC::JSValue value, bool isRejected)
{
    if (evaluation.isFinished())
        return;

    if (isRejected)
        return evaluation.fail(classicScriptErrorForException(globalObject, value));

    auto state = WebAutomationScriptState::ensure(*this, evaluation.frameID(), globalObject);
    if (!state)
        return evaluation.fail({ ErrorMessage::InternalError, { } });

    auto result = serializeClassicScriptResult(*state, m_sessionNodePropertyName, value);
    if (!result)
        return evaluation.fail(result.error());
    evaluation.finish(*result);
}

void WebAutomationSessionProxy::didEvaluateJavaScriptFunction(WebCore::FrameIdentifier frameID, JSCallbackIdentifier callbackID, const String& result, const String& errorType)
{
    m_scriptEvaluations.remove(callbackID);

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
Ref<WebAutomationScriptEvaluation> WebAutomationSessionProxy::startBidiScriptEvaluation(WebAutomationScriptEvaluationKind kind, WebCore::FrameIdentifier frameID, WebCore::Document& document, RealmIdentifier realm, BidiSerializationOptions&& serializationOptions, std::optional<double> timeout, BidiScriptCompletionHandler&& completionHandler)
{
    Ref evaluation = startScriptEvaluation(kind, frameID, document, timeout, [completionHandler = WTF::move(completionHandler), realm](String&& result, String&& errorType) mutable {
        completionHandler(WTF::move(result), realm, WTF::move(errorType));
    });
    evaluation->serializationOptions = WTF::move(serializationOptions);
    return evaluation;
}

void WebAutomationSessionProxy::registerBidiHandleOwner(WebCore::FrameIdentifier frameID, WebAutomationScriptState& state)
{
    ASSERT(state.globalObject().vm().currentThreadIsHoldingAPILock());
    m_bidiHandleOwners.set(frameID, JSC::Weak<JSC::JSObject> { &state.object() });
}

// https://w3c.github.io/webdriver-bidi/#command-script-evaluate
void WebAutomationSessionProxy::evaluateBidiScript(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, RefPtr<StringImpl>&& expression, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, BidiScriptResultOwnership resultOwnership, bool userActivation, std::optional<double> callbackTimeout, BidiScriptCompletionHandler&& completionHandler)
{
    auto target = scriptTarget(pageID, optionalFrameID, ErrorMessage::FrameNotFound);
    if (!target)
        return completionHandler({ }, std::nullopt, getEnumConstantValue(target.error()));

    ensureObserverForFrame(target->frame);
    JSC::JSLockHolder locker(WebCore::commonVM());
    auto state = ensureScriptState(target->frame);
    if (!state)
        return completionHandler({ }, std::nullopt, getEnumConstantValue(ErrorMessage::InternalError));
    auto realm = ensureRealmForFrame(target->coreFrame);
    if (!realm)
        return completionHandler({ }, std::nullopt, getEnumConstantValue(ErrorMessage::FrameNotFound));

    auto frameID = target->frame->frameID();
    Ref evaluation = startBidiScriptEvaluation(WebAutomationScriptEvaluationKind::BidiEvaluate, frameID, target->document, *realm, { maxObjectDepth, maxDomDepth, parseIncludeShadowTree(includeShadowTree) }, callbackTimeout, WTF::move(completionHandler));
    if (resultOwnership == BidiScriptResultOwnership::Root) {
        evaluation->resultOwnershipRoot = true;
        evaluation->bidiHandleTableGeneration = state->ensureBidiHandleTable();
        registerBidiHandleOwner(frameID, *state);
    }

    auto& globalObject = state->globalObject();
    state->clearStaleNodes();

    NakedPtr<JSC::Exception> exception;
    auto result = runWithUserActivation(target->document, userActivation, [&] {
        return evaluateScript(globalObject, String { WTF::move(expression) }, exception);
    });
    if (exception)
        return didSettleBidiScript(globalObject, evaluation, exception->value(), true);
    awaitBidiScriptResultIfNeeded(globalObject, evaluation, result, awaitPromise);
}

// Await(), if the value is a promise. Only the promise's reactions run, not a then() that page script installed.
void WebAutomationSessionProxy::awaitBidiScriptResultIfNeeded(JSC::JSGlobalObject& globalObject, WebAutomationScriptEvaluation& evaluation, JSC::JSValue value, bool awaitPromise)
{
    auto* promise = awaitPromise ? dynamicDowncast<JSC::JSPromise>(value) : nullptr;
    if (!promise)
        return didSettleBidiScript(globalObject, evaluation, value, false);

    whenSettled(globalObject, *promise, [evaluation = Ref { evaluation }](JSC::JSGlobalObject& globalObject, JSC::JSValue value) {
        if (RefPtr proxy = WebProcess::singleton().automationSessionProxy())
            proxy->didSettleBidiScript(globalObject, evaluation, value, false);
    }, [evaluation = Ref { evaluation }](JSC::JSGlobalObject& globalObject, JSC::JSValue error) {
        if (RefPtr proxy = WebProcess::singleton().automationSessionProxy())
            proxy->didSettleBidiScript(globalObject, evaluation, error, true);
    });
}

// The command's error for what serialization threw.
static WebAutomationScriptError serializationError(JSC::JSGlobalObject& globalObject, JSC::JSValue thrownValue)
{
    String message;
    if (thrownValue.isString())
        message = asString(thrownValue)->tryGetValue()->get();
    else if (thrownValue.isObject())
        message = stringPropertyIgnoringExceptions(globalObject, thrownValue, JSC::Identifiers::messageAtom());
    return { ErrorMessage::InternalError, message.isEmpty() ? "Script result serialization failed."_s : message };
}

// https://w3c.github.io/webdriver-bidi/#type-script-EvaluateResult
static std::expected<Ref<JSON::Object>, WebAutomationScriptError> bidiScriptResult(WebAutomationScriptState& state, JSC::JSValue value, bool isException, const BidiSerializationOptions& serializationOptions)
{
    if (isException)
        return bidiExceptionResult(state, value);

    auto& globalObject = state.globalObject();
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    RefPtr remoteValue = serializeBidiRemoteValue(state, value, serializationOptions);
    if (auto* exception = scope.exception()) [[unlikely]] {
        auto thrownValue = exception->value();
        if (!scope.clearExceptionExceptTermination())
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, "Script result serialization failed."_s });
        return makeUnexpected(serializationError(globalObject, thrownValue));
    }

    auto result = JSON::Object::create();
    result->setBoolean("success"_s, true);
    result->setObject("result"_s, remoteValue.releaseNonNull());
    return result;
}

static Ref<JSON::Object> remoteValueOfBidiScriptResult(JSON::Object& result, bool isException)
{
    RefPtr remoteValue = isException ? result.getObject("error"_s)->getObject("exception"_s) : result.getObject("result"_s);
    ASSERT(remoteValue);
    return remoteValue.releaseNonNull();
}

void WebAutomationSessionProxy::didSettleBidiScript(JSC::JSGlobalObject& globalObject, WebAutomationScriptEvaluation& evaluation, JSC::JSValue value, bool isException)
{
    if (evaluation.isFinished())
        return;

    auto state = WebAutomationScriptState::ensure(*this, evaluation.frameID(), globalObject);
    if (!state)
        return evaluation.fail({ ErrorMessage::InternalError, "Script evaluation failed."_s });

    auto result = bidiScriptResult(*state, value, isException, evaluation.serializationOptions);
    if (!result)
        return evaluation.fail(result.error());

    if (evaluation.resultOwnershipRoot) {
        ASSERT(evaluation.kind() == WebAutomationScriptEvaluationKind::BidiEvaluate);
        // Serialization can run page script that discards the handle table, for example by navigating.
        if (evaluation.bidiHandleTableGeneration != state->bidiHandleTableGeneration())
            return evaluation.fail({ ErrorMessage::FrameNotFound, "The script realm is no longer available."_s });

        // FIXME: <https://webkit.org/b/333032> The WebProcess needs to release this handle
        // if the UIProcess rejects the reply or serialization omits the handle from an accepted reply.
        if (bidiValueCanHaveHandle(value))
            remoteValueOfBidiScriptResult(*result, isException)->setString("handle"_s, state->retainBidiHandle(value).releaseImpl());
    }

    evaluation.finish(protect(*result)->toJSONString());
}

void WebAutomationSessionProxy::releaseBidiHandles(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, std::optional<RealmIdentifier> expectedRealmIdentifier, Vector<String>&& handles, CompletionHandler<void(std::expected<void, String>&&)>&& completionHandler)
{
    auto target = scriptTarget(pageID, optionalFrameID, ErrorMessage::FrameNotFound);
    if (!target)
        return completionHandler(makeUnexpected(getEnumConstantValue(target.error())));
    if (expectedRealmIdentifier && realmIdentifierForFrame(target->coreFrame) != expectedRealmIdentifier)
        return completionHandler(makeUnexpected(getEnumConstantValue(ErrorMessage::FrameNotFound)));

    // Every path that issues handles registers its state in m_bidiHandleOwners for disown and session teardown.
    if (m_bidiHandleOwners.contains(target->frame->frameID())) {
        JSC::JSLockHolder locker(WebCore::commonVM());
        if (auto state = existingScriptState(target->frame))
            state->releaseBidiHandles(handles);
    }
    completionHandler({ });
}

// https://w3c.github.io/webdriver-bidi/#command-script-callFunction
void WebAutomationSessionProxy::evaluateBidiCallFunction(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, std::optional<RealmIdentifier> expectedRealmIdentifier, RefPtr<StringImpl>&& functionDeclaration, const Vector<String>& arguments, std::optional<String> thisValue, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, bool userActivation, std::optional<double> callbackTimeout, BidiScriptCompletionHandler&& completionHandler)
{
    auto target = scriptTarget(pageID, optionalFrameID, ErrorMessage::FrameNotFound);
    if (!target)
        return completionHandler({ }, std::nullopt, getEnumConstantValue(target.error()));
    if (expectedRealmIdentifier && realmIdentifierForFrame(target->coreFrame) != expectedRealmIdentifier)
        return completionHandler({ }, std::nullopt, getEnumConstantValue(ErrorMessage::FrameNotFound));

    ensureObserverForFrame(target->frame);
    JSC::JSLockHolder locker(WebCore::commonVM());
    auto state = ensureScriptState(target->frame);
    if (!state)
        return completionHandler({ }, std::nullopt, getEnumConstantValue(ErrorMessage::InternalError));
    auto realm = ensureRealmForFrame(target->coreFrame);
    if (!realm || (expectedRealmIdentifier && *realm != *expectedRealmIdentifier))
        return completionHandler({ }, std::nullopt, getEnumConstantValue(ErrorMessage::FrameNotFound));

    auto frameID = target->frame->frameID();
    Ref evaluation = startBidiScriptEvaluation(WebAutomationScriptEvaluationKind::BidiCallFunction, frameID, target->document, *realm, { maxObjectDepth, maxDomDepth, parseIncludeShadowTree(includeShadowTree) }, callbackTimeout, WTF::move(completionHandler));

    auto& globalObject = state->globalObject();
    state->clearStaleNodes();

    // The arguments are deserialized before the function declaration is evaluated, so that an invalid argument fails the
    // command before the declaration has any side effects.
    BidiChannelCreator createChannel = [protectedThis = Ref { *this }, &globalObject, frameID](const String& channel, bool rootOwnership, BidiSerializationOptions&& options) {
        return protectedThis->createBidiChannel(globalObject, frameID, channel, rootOwnership, WTF::move(options));
    };
    auto deserialize = [&](const String& json) -> std::expected<JSC::JSValue, WebAutomationScriptError> {
        RefPtr localValue = JSON::Value::parseJSON(json);
        if (!localValue)
            return makeUnexpected(WebAutomationScriptError { ErrorMessage::InternalError, "Script call failed."_s });
        return deserializeBidiLocalValue(*state, *localValue, createChannel);
    };

    JSC::MarkedArgumentBuffer argumentValues;
    argumentValues.ensureCapacity(arguments.size());
    if (argumentValues.hasOverflowed()) [[unlikely]]
        return evaluation->fail({ ErrorMessage::InternalError, "Script call failed."_s });
    for (auto& argument : borrow(arguments)) {
        auto value = deserialize(argument);
        if (!value)
            return evaluation->fail(value.error());
        argumentValues.append(*value);
    }

    JSC::JSValue thisObject = JSC::jsNull();
    if (thisValue) {
        auto value = deserialize(*thisValue);
        if (!value)
            return evaluation->fail(value.error());
        thisObject = *value;
    }

    auto [prefix, body] = splitLeadingLineComments(String { WTF::move(functionDeclaration) });
    NakedPtr<JSC::Exception> exception;
    auto functionValue = evaluateScript(globalObject, makeString(prefix, '(', body, "\n)"_s), exception);
    if (exception)
        return didSettleBidiScript(globalObject, evaluation, exception->value(), true);
    if (!functionValue.isCallable())
        return evaluation->fail({ ErrorMessage::InvalidParameter, "Function declaration did not evaluate to a callable value."_s });

    auto result = runWithUserActivation(target->document, userActivation, [&] {
        return callFunction(globalObject, functionValue, thisObject, argumentValues, exception);
    });
    if (exception)
        return didSettleBidiScript(globalObject, evaluation, exception->value(), true);
    awaitBidiScriptResultIfNeeded(globalObject, evaluation, result, awaitPromise);
}
#endif

void WebAutomationSessionProxy::locateNodesForBidi(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> optionalFrameID, const String& locator, std::optional<Vector<String>>&& startNodeIdentifiers, std::optional<uint64_t> maxNodeCount, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, std::optional<WebCore::FrameIdentifier> containerFrameID, CompletionHandler<void(String&&, String&&)>&& completionHandler)
{
#if ENABLE(WEBDRIVER_BIDI)
    auto target = scriptTarget(pageID, optionalFrameID, ErrorMessage::FrameNotFound);
    if (!target)
        return completionHandler({ }, getEnumConstantValue(target.error()));

    ensureObserverForFrame(target->frame);
    JSC::JSLockHolder locker(WebCore::commonVM());
    auto state = ensureScriptState(target->frame);
    if (!state)
        return completionHandler({ }, getEnumConstantValue(ErrorMessage::InternalError));

    // https://w3c.github.io/webdriver-bidi/#locate-the-container-element
    // The context locator names a child frame, which may be in another process. Its owner element is in this frame's
    // document, possibly in a closed shadow tree that script can't reach.
    RefPtr<WebCore::Element> containerElement;
    if (containerFrameID) {
        RefPtr childFrame = WebProcess::singleton().webFrame(*containerFrameID);
        RefPtr coreChildFrame = childFrame ? childFrame->coreFrame() : nullptr;
        RefPtr ownerElement = coreChildFrame ? coreChildFrame->ownerElement() : nullptr;
        if (ownerElement && ownerElement->document().frame() == target->coreFrame.ptr())
            containerElement = WTF::move(ownerElement);
    }

    completionHandler(locateNodesForBidiResult(*state, { locator, WTF::move(startNodeIdentifiers), maxNodeCount, { maxObjectDepth, maxDomDepth, parseIncludeShadowTree(includeShadowTree) }, WTF::move(containerElement) }), { });
#else
    UNUSED_PARAM(pageID);
    UNUSED_PARAM(optionalFrameID);
    UNUSED_PARAM(locator);
    UNUSED_PARAM(startNodeIdentifiers);
    UNUSED_PARAM(maxNodeCount);
    UNUSED_PARAM(maxObjectDepth);
    UNUSED_PARAM(maxDomDepth);
    UNUSED_PARAM(includeShadowTree);
    UNUSED_PARAM(containerFrameID);
    completionHandler({ }, getEnumConstantValue(ErrorMessage::InternalError));
#endif
}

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

void WebAutomationSessionProxy::resolveChildFrameWithNodeHandle(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandleMoveIn, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&& completionHandler)
{
    const String nodeHandle { WTF::move(nodeHandleMoveIn) };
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

    if (!WebAutomationScriptState::isValidNodeHandle(nodeHandle)) {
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

void WebAutomationSessionProxy::resolveChildFrameWithName(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& name, CompletionHandler<void(std::optional<String>, std::optional<WebCore::FrameIdentifier>)>&& completionHandler)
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

    RefPtr coreChildFrame = coreFrame->tree().scopedChildByUniqueName(AtomString { String { WTF::move(name) } });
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

void WebAutomationSessionProxy::focusFrame(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, CompletionHandler<void(std::expected<void, String>)>&& callback)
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

void WebAutomationSessionProxy::computeElementLayout(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandleMoveIn, bool scrollIntoViewIfNeeded, CoordinateSystem coordinateSystem, bool isSharedReference, CompletionHandler<void(std::optional<String>, WebCore::FloatRect, std::optional<WebCore::IntPoint>, bool)>&& completionHandler)
{
    const String nodeHandle { WTF::move(nodeHandleMoveIn) };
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
        if (!WebAutomationScriptState::isValidNodeHandle(nodeHandle)) {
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

void WebAutomationSessionProxy::getComputedRole(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<String>)>&& completionHandler)
{
    String errorType;
    RefPtr axObject = getAccessibilityObjectForNode(pageID, frameID, String { WTF::move(nodeHandle) }, errorType);

    if (!errorType.isNull()) {
        completionHandler(errorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, axObject->computedRoleString());
}

void WebAutomationSessionProxy::getComputedLabel(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>, std::optional<String>)>&& completionHandler)
{
    String errorType;
    RefPtr axObject = getAccessibilityObjectForNode(pageID, frameID, String { WTF::move(nodeHandle) }, errorType);

    if (!errorType.isNull()) {
        completionHandler(errorType, std::nullopt);
        return;
    }

    completionHandler(std::nullopt, axObject->computedLabel());
}

void WebAutomationSessionProxy::getAccessibilityPropertiesForElement(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandle, CompletionHandler<void(std::optional<String>, String)>&& completionHandler)
{
    String errorType;
    RefPtr axObject = getAccessibilityObjectForNode(pageID, frameID, String { WTF::move(nodeHandle) }, errorType);

    if (!errorType.isNull()) {
        completionHandler(errorType, { });
        return;
    }

    RefPtr properties = axObject->computedAccessibilityProperties();
    completionHandler(std::nullopt, properties ? properties->toJSONString() : String());
}

void WebAutomationSessionProxy::getAccessibilityPropertiesForAccessibilityNode(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& accessibilityNodeImpl, CompletionHandler<void(std::optional<String>, String)>&& completionHandler)
{
    String accessibilityNodeID { WTF::move(accessibilityNodeImpl) };
    RefPtr page = WebProcess::singleton().webPage(pageID);
    if (!page) {
        completionHandler(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound), { });
        return;
    }

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &page->mainWebFrame();
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    if (!document || !coreFrame->view()) {
        completionHandler(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::WindowNotFound), { });
        return;
    }

    WebCore::AXObjectCache::enableAccessibility();

    CheckedPtr axObjectCache = document->axObjectCache();
    if (!axObjectCache) {
        completionHandler(Inspector::Protocol::AutomationHelpers::getEnumConstantValue(Inspector::Protocol::Automation::ErrorMessage::InternalError), { });
        return;
    }

    axObjectCache->performDeferredCacheUpdate(ForceLayout::Yes);

    RefPtr axObject = axObjectCache->objectForAccessibilityNodeID(accessibilityNodeID);
    if (!axObject || axObject->document() != document.get()) {
        completionHandler(std::nullopt, { });
        return;
    }

    RefPtr properties = axObject->computedAccessibilityProperties();
    completionHandler(std::nullopt, properties ? properties->toJSONString() : String());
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

void WebAutomationSessionProxy::selectOptionElement(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandleMoveIn, CompletionHandler<void(std::optional<String>)>&& completionHandler)
{
    const String nodeHandle { WTF::move(nodeHandleMoveIn) };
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

    if (!WebAutomationScriptState::isValidNodeHandle(nodeHandle)) {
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

void WebAutomationSessionProxy::takeScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&, String&&)>&& completionHandler)
{
    documentRectForScreenshot(pageID, frameID, WTF::move(nodeHandle), scrollIntoViewIfNeeded, clipToViewport, [pageID, completionHandler = WTF::move(completionHandler)](std::optional<String> errorString, WebCore::IntRect&& snapshotRect) mutable {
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

void WebAutomationSessionProxy::snapshotRectForScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandle, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&)>&& completionHandler)
{
    documentRectForScreenshot(pageID, frameID, WTF::move(nodeHandle), scrollIntoViewIfNeeded, clipToViewport, [pageID, completionHandler = WTF::move(completionHandler)](std::optional<String> errorString, WebCore::IntRect&& rect) mutable {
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

void WebAutomationSessionProxy::documentRectForScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& nodeHandleMoveIn, bool scrollIntoViewIfNeeded, bool clipToViewport, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&)>&& completionHandler)
{
    const String nodeHandle { WTF::move(nodeHandleMoveIn) };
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
        if (!WebAutomationScriptState::isValidNodeHandle(nodeHandle)) {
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

void WebAutomationSessionProxy::deleteCookie(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, RefPtr<StringImpl>&& cookieName, CompletionHandler<void(std::optional<String>)>&& completionHandler)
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

    protect(page->corePage()->cookieJar())->deleteCookie(*document, document->cookieURL(), String { WTF::move(cookieName) }, [completionHandler = WTF::move(completionHandler)] mutable {
        completionHandler(std::nullopt);
    });
}

#if ENABLE(WEBDRIVER_BIDI)
// https://w3c.github.io/webdriver-bidi/#create-a-channel. The function sends what page script calls it with to the client,
// serialized with the channel's options. It's undefined if the frame has no realm.
JSC::JSValue WebAutomationSessionProxy::createBidiChannel(JSC::JSGlobalObject& globalObject, WebCore::FrameIdentifier frameID, const String& channel, bool rootOwnership, BidiSerializationOptions&& serializationOptions)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr localFrame = frame ? frame->coreLocalFrame() : nullptr;
    auto realm = localFrame ? realmIdentifierForFrame(*localFrame) : std::nullopt;
    if (!realm || toJS(frame->jsContext()) != &globalObject)
        return JSC::jsUndefined();

    return JSC::JSNativeStdFunction::create(globalObject.vm(), &globalObject, 1, StringImpl::emptySingleton(), [sessionIdentifier = m_sessionIdentifier, frameID, realm = *realm, channel, rootOwnership, serializationOptions = WTF::move(serializationOptions)](JSC::JSGlobalObject*, JSC::CallFrame* callFrame) -> JSC::EncodedJSValue {
        auto* globalObject = callFrame->jsCallee()->realm();
        auto scope = DECLARE_THROW_SCOPE(globalObject->vm());
        RefPtr proxy = WebProcess::singleton().automationSessionProxy();
        if (proxy && proxy->sessionIdentifier() == sessionIdentifier)
            proxy->sendBidiScriptMessage(*globalObject, frameID, realm, channel, rootOwnership, serializationOptions, callFrame->argument(0));
        // Serializing the message can throw, for example from a getter, and the exception is the caller's.
        RETURN_IF_EXCEPTION(scope, { });
        return JSC::JSValue::encode(JSC::jsUndefined());
    });
}

void WebAutomationSessionProxy::sendBidiScriptMessage(JSC::JSGlobalObject& globalObject, WebCore::FrameIdentifier frameID, RealmIdentifier realm, const String& channel, bool rootOwnership, const BidiSerializationOptions& serializationOptions, JSC::JSValue message)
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

    auto state = WebAutomationScriptState::ensure(*this, frameID, globalObject);
    if (!state)
        return;

    // A Window can survive navigation after the previous handle table was
    // cleared. Register its owner before serialization can reenter page code.
    if (rootOwnership)
        registerBidiHandleOwner(frameID, *state);

    bool retainsMessage = rootOwnership && bidiValueCanHaveHandle(message);
    auto bidiHandleTableGeneration = retainsMessage ? state->ensureBidiHandleTable() : 0;

    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    RefPtr data = serializeBidiRemoteValue(*state, message, serializationOptions);
    RETURN_IF_EXCEPTION(scope, void());
    ASSERT(data);

    String handle;
    if (retainsMessage) {
        // Serialization can run page script that retires the realm or ends the session.
        if (bidiHandleTableGeneration != state->bidiHandleTableGeneration() || WebProcess::singleton().automationSessionProxy() != this)
            return;
        handle = state->retainBidiHandle(message);
        data->setString("handle"_s, handle.impl());
    }

    connection->sendWithAsyncReply(Messages::WebAutomationSession::BidiScriptMessageSent(m_sessionIdentifier, frameID, realm, channel, data->toJSONString(), handle), [sessionIdentifier = m_sessionIdentifier, pageID = page->identifier(), frameID, realm, handle](bool forwarded) {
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

// https://w3c.github.io/webdriver-bidi/#run-WebDriver-BiDi-preload-scripts
void WebAutomationSessionProxy::runPreloadScript(WebFrame& frame, const String& functionDeclaration)
{
    JSGlobalContextRef context = frame.jsContext();
    auto& globalObject = *toJS(context);
    SUPPRESS_UNCOUNTED_LOCAL JSC::VM& vm = globalObject.vm();
    JSC::JSLockHolder locker(vm);

    NakedPtr<JSC::Exception> exception;
    auto function = evaluateScript(globalObject, makeString('(', functionDeclaration, ')'), exception);
    JSC::JSValue thrownValue;
    if (exception)
        thrownValue = exception->value();
    else if (!function.isCallable())
        thrownValue = JSC::createTypeError(&globalObject, "Script did not evaluate to a function."_s);
    else {
        callFunction(globalObject, function, JSC::jsNull(), JSC::MarkedArgumentBuffer { }, exception);
        if (exception)
            thrownValue = exception->value();
    }

    if (thrownValue)
        InjectedBundle::reportException(context, toRef(&globalObject, thrownValue));
}

std::optional<String> WebAutomationSessionProxy::serializeConsoleArguments(WebFrame& frame, Inspector::ScriptArguments& arguments)
{
    ensureObserverForFrame(frame);
    JSC::JSLockHolder locker(WebCore::commonVM());
    auto state = ensureScriptState(frame);
    if (!state)
        return std::nullopt;

    // The arguments keep their values alive.
    const Vector<JSC::JSValue> argumentValues(arguments.argumentCount(), [&](size_t i) {
        return arguments.argumentAt(i);
    });

    // Page getters run during serialization, and the console methods they call would be reported in the middle
    // of this message, or recursively. They're side effects of automation, not page behavior, so drop them.
    SetForScope isSerializingConsoleArguments(m_isSerializingConsoleArguments, true);
    return serializeBidiConsoleArguments(*state, argumentValues.span());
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

void WebAutomationSessionProxy::rectForBidiScreenshot(WebCore::PageIdentifier pageID, std::optional<WebCore::FrameIdentifier> frameID, bool documentOrigin, std::optional<WebCore::FloatRect>&& clip, const String& clipElementSharedId, std::optional<double>&& maxWidth, std::optional<double>&& maxHeight, CompletionHandler<void(std::optional<String>, WebCore::IntRect&&, WebCore::IntSize&&)>&& completionHandler)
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
    if (!clipElementSharedId.isNull()) {
        RefPtr node = nodeForNodeHandle(*frame, clipElementSharedId);
        if (!node)
            return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::NodeNotFound), { }, { });

        RefPtr element = dynamicDowncast<WebCore::Element>(*node);
        if (!element || &element->document() != document.get())
            return completionHandler(errorType(Inspector::Protocol::Automation::ErrorMessage::NodeIsNotAnElement), { }, { });

        // The element's bounding box is in CSS pixels, relative to the viewport. Unlike a box clip, it is not
        // relative to the origin rectangle: moving it by the viewport's scroll position gives its place in the document.
        auto clipRect = frameView->clientToDocumentRect(element->boundingClientRect());
        clipRect.scale(zoomFactor);
        rect.intersect(clipRect);
    } else if (clip) {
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
