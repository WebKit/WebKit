/*
 * Copyright (C) 2006-2017 Apple Inc. All rights reserved.
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies)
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <JavaScriptCore/HandleForward.h>
#include <JavaScriptCore/Weak.h>
#include <WebCore/ContextDestructionObserver.h>
#include <WebCore/DOMHighResTimeStamp.h>
#include <WebCore/DOMWindow.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/PerformanceEventTimingCandidate.h>
#include <WebCore/PushSubscriptionOwner.h>
#include <WebCore/Supplementable.h>
#include <WebCore/UserGestureTokenIdentifier.h>
#include <WebCore/WindowOrWorkerGlobalScope.h>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/CompletionHandler.h>
#include <wtf/FixedVector.h>
#include <wtf/Function.h>
#include <wtf/HashSet.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Platform.h>
#include <wtf/ReducedResolutionSeconds.h>
#include <wtf/WeakHashSet.h>

namespace JSC {
class CallFrame;
class JSObject;
class JSValue;
template <typename, ShouldStrongDestructorGrabLock> class Strong;
}

namespace WebCore {

class CloseWatcherManager;
#if ENABLE(DOCUMENT_PIP)
class DocumentPictureInPicture;
#endif
class JSDOMGlobalObject;
class SecurityOrigin;
class SecurityOriginData;
class Viewport;
struct RemoteMessageCallFrame;
struct ScrollToOptions;
class UserGestureToken;
struct UserGestureTokenData;
struct WindowPostMessageOptions;

enum class PlatformEventModifier : uint8_t;

template<typename> class ExceptionOr;

struct StickyActivationCarryOverTarget {
    bool documentWasCreatedViaCrossOriginRedirects { false };
    bool isReload { false };
    RefPtr<SecurityOrigin> initiatorOrigin;
};

class LocalDOMWindowObserver : public AbstractRefCountedAndCanMakeWeakPtr<LocalDOMWindowObserver> {
public:
    virtual ~LocalDOMWindowObserver() { }

    virtual void suspendForBackForwardCache() { }
    virtual void resumeFromBackForwardCache() { }
    virtual void willDestroyGlobalObjectInCachedFrame() { }
    virtual void willDestroyGlobalObjectInFrame() { }
    virtual void willDetachGlobalObjectFromFrame() { }
};

class LocalDOMWindow final
    : public DOMWindow
    , public ContextDestructionObserver
    , public WindowOrWorkerGlobalScope
    , public Supplementable<LocalDOMWindow>
#if ENABLE(DECLARATIVE_WEB_PUSH)
    , public PushSubscriptionOwner
#endif
    {
    WTF_MAKE_TZONE_ALLOCATED(LocalDOMWindow);
public:

    static Ref<LocalDOMWindow> create(Document& document) { return adoptRef(*new LocalDOMWindow(document)); }
    WEBCORE_EXPORT virtual ~LocalDOMWindow();

    // ContextDestructionObserver.
    void ref() const final { DOMWindow::ref(); }
    void deref() const final { DOMWindow::deref(); }
    USING_CAN_MAKE_WEAKPTR(DOMWindow);

    // In some rare cases, we'll reuse a LocalDOMWindow for a new Document. For example,
    // when a script calls window.open("..."), the browser gives JavaScript a window
    // synchronously but kicks off the load in the window asynchronously. Web sites
    // expect that modifications that they make to the window object synchronously
    // won't be blown away when the network load commits. To make that happen, we
    // "securely transition" the existing LocalDOMWindow to the Document that results from
    // the network load. See also SecurityContext::isSecureTransitionTo.
    void didSecureTransitionTo(Document&);

    WEBCORE_EXPORT void registerObserver(LocalDOMWindowObserver&);
    WEBCORE_EXPORT void unregisterObserver(LocalDOMWindowObserver&);

    void resetUnlessSuspendedForDocumentSuspension();
    void suspendForBackForwardCache();
    void resumeFromBackForwardCache();

    NODELETE WEBCORE_EXPORT LocalFrame* frame() const final;

    RefPtr<WebCore::MediaQueryList> matchMedia(const String&);

    WEBCORE_EXPORT unsigned pendingUnloadEventListeners() const;

    WEBCORE_EXPORT static bool dispatchAllPendingBeforeUnloadEvents();
    WEBCORE_EXPORT static void dispatchAllPendingUnloadEvents();

    static FloatRect adjustWindowRect(Page&, const FloatRect& pendingChanges);

    bool allowPopUp(); // Call on first window, not target window.
    static bool allowPopUp(LocalFrame& firstFrame);
    static bool canShowModalDialog(const LocalFrame&);
    NODELETE WEBCORE_EXPORT void setCanShowModalDialogOverride(bool);

    Screen& screen();
    WEBCORE_EXPORT History& history();
    Crypto& crypto() const;
    Scheduler& scheduler() const;
    BarProp& locationbar();
    BarProp& menubar();
    BarProp& personalbar();
    BarProp& scrollbars();
    BarProp& statusbar();
    BarProp& toolbar();
    WEBCORE_EXPORT Navigator& navigator();
    Navigator* optionalNavigator() const LIFETIME_BOUND { return m_navigator.get(); }

    NODELETE WEBCORE_EXPORT static void overrideTransientActivationDurationForTesting(std::optional<Seconds>&&);
    // If forcedActivationToken is set, the activation was granted by the forced user gesture (e.g. evaluateJavaScript:)
    // with that token, and is taken back once that gesture ends.
    WEBCORE_EXPORT void updateActivation(MonotonicTime activationTime, std::optional<UserGestureTokenIdentifier> forcedActivationToken = std::nullopt);
    WEBCORE_EXPORT void consumeLastActivationIfNecessary();
    void consumeHistoryActionActivation() { m_hasHistoryActionActivation = false; }
    NODELETE MonotonicTime lastActivationTimestamp() const;
    WEBCORE_EXPORT void revokeForcedActivation(UserGestureTokenIdentifier);
    void notifyActivated(UserGestureToken&);
    WEBCORE_EXPORT bool hasTransientActivation() const;
    NODELETE bool hasStickyActivation() const;
    void carryOverStickyActivationFromPreviousWindow(const LocalDOMWindow& previousWindow, const SecurityOrigin& previousOrigin, const StickyActivationCarryOverTarget&);
    WEBCORE_EXPORT bool consumeTransientActivation();
    NODELETE WEBCORE_EXPORT bool hasHistoryActionActivation() const;
    WEBCORE_EXPORT bool consumeHistoryActionUserActivation();
    NODELETE WEBCORE_EXPORT static Seconds transientActivationDuration();

    struct ClickEventData {
        MonotonicTime time;
        OptionSet<PlatformEventModifier> modifiers;
    };
    void updateLastUserClickEvent(OptionSet<PlatformEventModifier>);
    NODELETE WEBCORE_EXPORT std::optional<ClickEventData> consumeLastUserClickEvent();

    DOMSelection* getSelection();

    NODELETE HTMLFrameOwnerElement* frameElement() const;

    WEBCORE_EXPORT void focus(bool allowFocus = false);
    void focus(LocalDOMWindow& incumbentWindow);
    void blur();
    void print();
    void stop();
    bool isStopping() const { return m_isStopping; }

    WEBCORE_EXPORT ExceptionOr<RefPtr<WindowProxy>> open(LocalDOMWindow& activeWindow, LocalDOMWindow& firstWindow, const String& urlString, const AtomString& frameName, const String& windowFeaturesString);

    void showModalDialog(const String& urlString, const String& dialogFeaturesString, LocalDOMWindow& activeWindow, LocalDOMWindow& firstWindow, NOESCAPE const Function<void(LocalDOMWindow&)>& prepareDialogFunction);

    void prewarmLocalStorageIfNecessary();

    void alert(const String& message);
    bool confirmForBindings(const String& message);
    String prompt(const String& message, const String& defaultValue);

    bool find(const String&, bool caseSensitive, bool backwards, bool wrap, bool wholeWord, bool searchInFrames, bool showDialog) const;

    NODELETE bool offscreenBuffering() const;

    int outerHeight() const;
    int outerWidth() const;
    int innerHeight() const;
    int innerWidth() const;
    int screenX() const;
    int screenY() const;
    int screenLeft() const { return screenX(); }
    int screenTop() const { return screenY(); }
    int scrollX() const;
    int scrollY() const;

    unsigned length() const;

    NODELETE AtomString name() const;
    void setName(const AtomString&);

    String status() const;
    void setStatus(const String&);

    void disownOpener();

    String origin() const;
    SecurityOrigin* securityOrigin() const;

    // DOM Level 2 AbstractView Interface

    NODELETE WEBCORE_EXPORT Document* document() const;

    // CSSOM View Module

    StyleMedia& styleMedia();

    // DOM Level 2 Style Interface

    WEBCORE_EXPORT Ref<CSSStyleDeclaration> getComputedStyle(Element&, const String& pseudoElt) const;

    // WebKit extensions

    WEBCORE_EXPORT RefPtr<CSSRuleList> getMatchedCSSRules(Element*, const String& pseudoElt, bool authorOnly = true) const;
    double devicePixelRatio() const;

    RefPtr<WebKitPoint> webkitConvertPointFromPageToNode(Node*, const WebKitPoint*) const;
    RefPtr<WebKitPoint> webkitConvertPointFromNodeToPage(Node*, const WebKitPoint*) const;

    ExceptionOr<void> postMessage(JSC::JSGlobalObject&, LocalDOMWindow& incumbentWindow, JSC::JSValue message, WindowPostMessageOptions&&);
    WEBCORE_EXPORT void postMessageFromRemoteFrame(JSC::JSGlobalObject&, RefPtr<WindowProxy>&& source, const SecurityOriginData& sourceOrigin, std::optional<WebCore::SecurityOriginData>&& targetOrigin, const WebCore::MessageWithMessagePorts&, std::optional<UserGestureTokenData>&&, const Vector<Vector<RemoteMessageCallFrame>>& senderStackTrace, CompletionHandlerCallingScope&& didDispatch);

    void languagesChanged();

    void scrollBy(const ScrollToOptions&) const;
    void scrollBy(double x, double y) const;
    void scrollTo(const ScrollToOptions&, ScrollClamping = ScrollClamping::Clamped, ScrollSnapPointSelectionMethod = ScrollSnapPointSelectionMethod::Closest, std::optional<FloatSize> originalScrollDelta = std::nullopt) const;
    void scrollTo(double x, double y, ScrollClamping = ScrollClamping::Clamped) const;

    void moveBy(int x, int y) const;
    void moveTo(int x, int y) const;

    ExceptionOr<void> resizeBy(int x, int y);
    ExceptionOr<void> resizeTo(int width, int height);

    Viewport& viewport();
    VisualViewport& visualViewport();

    // Timers
    ExceptionOr<int> setTimeout(std::unique_ptr<ScheduledAction>, int timeout, FixedVector<JSC::Strong<JSC::Unknown>>&& arguments);
    void clearTimeout(int timeoutId);
    ExceptionOr<int> setInterval(std::unique_ptr<ScheduledAction>, int timeout, FixedVector<JSC::Strong<JSC::Unknown>>&& arguments);
    void clearInterval(int timeoutId);

    unsigned requestAnimationFrame(Ref<RequestAnimationFrameCallback>&&);
    unsigned webkitRequestAnimationFrame(Ref<RequestAnimationFrameCallback>&&);
    void cancelAnimationFrame(unsigned id);

    unsigned requestIdleCallback(Ref<IdleRequestCallback>&&, const IdleRequestOptions&);
    void cancelIdleCallback(unsigned id);

    // ImageBitmap
    void createImageBitmap(ImageBitmap::Source&&, ImageBitmapOptions&&, ImageBitmap::Promise&&);
    void createImageBitmap(ImageBitmap::Source&&, int sx, int sy, int sw, int sh, ImageBitmapOptions&&, ImageBitmap::Promise&&);

    // Secure Contexts
    bool isSecureContext() const;

    bool crossOriginIsolated() const;
    bool originAgentCluster() const;

    // Events
    // EventTarget API
    WEBCORE_EXPORT bool addEventListener(const AtomString& eventType, Ref<EventListener>&&, const AddEventListenerOptions&) final;
    using EventTarget::addEventListener;
    WEBCORE_EXPORT bool removeEventListener(const AtomString& eventType, EventListener&, const EventListenerOptions&) final;
    void removeAllEventListeners() final;

    using EventTarget::dispatchEvent;
    void dispatchEvent(Event&, EventTarget*);

    void dispatchLoadEvent();

    NODELETE void captureEvents();
    NODELETE void releaseEvents();

    void runPrintWhenLoadedSteps();

    // EventTiming API
    PerformanceEventTimingCandidate initializeEventTiming(Event&, EventType);
    void markEndOfProcessingForEventTiming(PerformanceEventTimingCandidate&, const Event&, EventType);
    void finalizeAndQueueEventTimingEntries();
    uint64_t interactionCount() { return m_interactionCount; }
    // Misleading function names that mirror the spec; see https://github.com/w3c/event-timing/issues/158 :
    bool hasDispatchedInputEvent() const { return m_hasDispatchedInputEvent; }
    void setDispatchedInputEvent() { m_hasDispatchedInputEvent = true; }

    // HTML 5 key/value storage
    ExceptionOr<Storage*> sessionStorage();
    ExceptionOr<Storage*> localStorage();
    Storage* optionalSessionStorage() const LIFETIME_BOUND { return m_sessionStorage.get(); }
    Storage* optionalLocalStorage() const LIFETIME_BOUND { return m_localStorage.get(); }

    NODELETE CustomElementRegistry& customElementRegistry();

    ExceptionOr<Ref<NodeList>> collectMatchingElementsInFlatTree(Node&, const String& selectors);
    ExceptionOr<RefPtr<Element>> matchingElementInFlatTree(Node&, const String& selectors);

    ExceptionOr<Ref<DOMRect>> convertRectToMainFrameCoordinates(const DOMRectInit&);

#if ENABLE(ORIENTATION_EVENTS)
    // This is the interface orientation in degrees. Some examples are:
    //  0 is straight up; -90 is when the device is rotated 90 clockwise;
    //  90 is when rotated counter clockwise.
    IntDegrees orientation() const;
#endif

    Performance& performance() const;

    WEBCORE_EXPORT ReducedResolutionSeconds nowTimestamp() const;
    void freezeNowTimestamp();
    NODELETE void unfreezeNowTimestamp();
    ReducedResolutionSeconds frozenNowTimestamp() const;

#if PLATFORM(IOS_FAMILY)
    void incrementScrollEventListenersCount();
    void decrementScrollEventListenersCount(unsigned count = 1);
    unsigned scrollEventListenerCount() const { return m_scrollEventListenerCount; }
#endif

#if ENABLE(DEVICE_ORIENTATION)
    void startListeningForDeviceOrientationIfNecessary();
    void stopListeningForDeviceOrientationIfNecessary();
    void startListeningForDeviceMotionIfNecessary();
    void stopListeningForDeviceMotionIfNecessary();

    bool isAllowedToUseDeviceOrientation(String& message) const;
    bool isAllowedToUseDeviceMotion(String& message) const;

    DeviceOrientationController* deviceOrientationController() const;
    DeviceMotionController* deviceMotionController() const;
#endif

    void resetAllGeolocationPermission();

#if ENABLE(IOS_TOUCH_EVENTS) || ENABLE(IOS_GESTURE_EVENTS)
    bool hasTouchOrGestureEventListeners() const { return m_touchAndGestureEventListenerCount > 0; }
#endif

#if ENABLE(USER_MESSAGE_HANDLERS)
    bool shouldHaveWebKitNamespaceForWorld(DOMWrapperWorld&, JSC::JSGlobalObject*);
    WebKitNamespace* webkitNamespace();
#endif

    // Navigation API
    NODELETE WEBCORE_EXPORT Navigation& navigation();

    void willDetachDocumentFromFrame();
    void willDestroyCachedFrame();

    NODELETE JSDOMGlobalObject* cachedMainWorldGlobalObject() const;
    void setCachedMainWorldGlobalObject(JSDOMGlobalObject*);

    void enableSuddenTermination();
    void disableSuddenTermination();

    void willDestroyDocumentInFrame();
    void frameDestroyed();

    bool wasWrappedWithoutInitializedSecurityOrigin() const { return m_wasWrappedWithoutInitializedSecurityOrigin; }
    void setAsWrappedWithoutInitializedSecurityOrigin() { m_wasWrappedWithoutInitializedSecurityOrigin = true; }

    void setMayReuseForNavigation(bool mayReuseForNavigation) { m_mayReuseForNavigation = mayReuseForNavigation; }
    bool mayReuseForNavigation() const { return m_mayReuseForNavigation; }

    NODELETE Page* page() const;

    WEBCORE_EXPORT static void forEachWindowInterestedInStorageEvents(NOESCAPE const Function<void(LocalDOMWindow&)>&);

    CookieStore& cookieStore();

#if ENABLE(DOCUMENT_PIP)
    DocumentPictureInPicture& documentPictureInPicture();
    DocumentPictureInPicture* documentPictureInPictureIfExists() const LIFETIME_BOUND { return m_documentPictureInPicture.get(); }
#endif

    CloseWatcherManager& closeWatcherManager();

#if ENABLE(DECLARATIVE_WEB_PUSH)
    PushManager& pushManager();
#endif

#if ENABLE(DOCUMENT_PIP)
    void closePage() final;
#endif

private:
    explicit LocalDOMWindow(Document&);

    void dispatchEventWithoutDebuggerDeferral(Event&, EventTarget*);

    NODELETE ScriptExecutionContext* scriptExecutionContext() const final;

#if !ENABLE(DOCUMENT_PIP)
    void closePage() final;
#endif
    void eventListenersDidChange() final;
    void setLocation(LocalDOMWindow& activeWindow, const URL& completedURL, NavigationHistoryBehavior, ReplaceIfNotCompletelyLoaded, SetLocationLocking, CanNavigateState) final;

    NODELETE bool allowedToChangeWindowGeometry() const;

    static ExceptionOr<RefPtr<Frame>> createWindow(const String& urlString, const AtomString& frameName, const WindowFeatures&, LocalDOMWindow& activeWindow, LocalFrame& firstFrame, LocalFrame& openerFrame, NOESCAPE const Function<void(LocalDOMWindow&)>& prepareDialogFunction = nullptr);

#if ENABLE(DEVICE_ORIENTATION)
    bool isAllowedToUseDeviceMotionOrOrientation(String& message) const;
    bool hasPermissionToReceiveDeviceMotionOrOrientationEvents(String& message) const;
    void failedToRegisterDeviceMotionEventListener();
#endif

    EventTimingInteractionID computeInteractionID(Event&, EventType);
    EventTimingInteractionID currentInteractionID();
    EventTimingInteractionID& ensureUserInteractionValue();
    EventTimingInteractionID generateInteractionID();
    EventTimingInteractionID generateInteractionIDWithoutIncreasingInteractionCount();
    void queueEventTimingCandidateForDispatch(PerformanceEventTimingCandidate&);

    bool isSameSecurityOriginAsMainFrame() const;

#if ENABLE(GAMEPAD)
    void incrementGamepadEventListenerCount();
    void decrementGamepadEventListenerCount();
#endif

    void processPostMessage(JSC::JSGlobalObject&, Ref<SecurityOrigin>&&, const MessageWithMessagePorts&, RefPtr<WindowProxy>&&, RefPtr<SecurityOrigin>&&, CompletionHandlerCallingScope&& didDispatch = { }, const Vector<Vector<RemoteMessageCallFrame>>* remoteSenderStackTrace = nullptr);

#if ENABLE(DECLARATIVE_WEB_PUSH)
    bool isActive() const final { return true; }

    void subscribeToPushService(const Vector<uint8_t>& applicationServerKey, DOMPromiseDeferred<IDLInterface<PushSubscription>>&&) final;
    void unsubscribeFromPushService(std::optional<PushSubscriptionIdentifier>, DOMPromiseDeferred<IDLBoolean>&&) final;
    void getPushSubscription(DOMPromiseDeferred<IDLNullable<IDLInterface<PushSubscription>>>&&) final;
    void getPushPermissionState(DOMPromiseDeferred<IDLEnumeration<PushPermissionState>>&&) final;
#endif // ENABLE(DECLARATIVE_WEB_PUSH)

    bool m_shouldPrintWhenLoaded { false };
    bool m_suspendedForDocumentSuspension { false };
    bool m_isSuspendingObservers { false };
    std::optional<bool> m_canShowModalDialogOverride;

    WeakHashSet<LocalDOMWindowObserver> m_observers;

    mutable RefPtr<Crypto> m_crypto;
    const RefPtr<History> m_history;
    const RefPtr<BarProp> m_locationbar;
    const RefPtr<StyleMedia> m_media;
    const RefPtr<BarProp> m_menubar;
    mutable RefPtr<Navigator> m_navigator;
    const RefPtr<BarProp> m_personalbar;
    const RefPtr<Scheduler> m_scheduler;
    const RefPtr<Screen> m_screen;
    const RefPtr<BarProp> m_scrollbars;
    const RefPtr<DOMSelection> m_selection;
    const RefPtr<BarProp> m_statusbar;
    const RefPtr<BarProp> m_toolbar;
    const RefPtr<Viewport> m_viewport;
    const RefPtr<VisualViewport> m_visualViewport;
    const RefPtr<Navigation> m_navigation;
    const RefPtr<CloseWatcherManager> m_closeWatcherManager;

    // Equivalent to the list of PerformanceEventTiming objects mentioned in https://www.w3.org/TR/event-timing/#sec-modifications-HTML :
    Vector<PerformanceEventTimingCandidate, 6> m_performanceEventTimingCandidates;

    // FIXME: support multiple pointers by implementing m_pointerMap
    // as an actual map with PointerID as key:
    EventTimingInteractionID m_pointerMap;
    std::optional<PerformanceEventTimingCandidate> m_pendingPointerDown;

    bool m_contextMenuTriggered { false };

    // Workaround for https://webkit.org/b/301443 causing very old timestamps to be produced:
    ReducedResolutionSeconds m_lastInputEventStartTime;

    struct PendingKeyDownState {
        PerformanceEventTimingCandidate keyDown;
        std::optional<PerformanceEventTimingCandidate> keyPress { std::nullopt };
    };
    HashMap<int64_t, PendingKeyDownState> m_pendingKeyDowns;

    EventTimingInteractionID m_userInteractionValue;
    uint64_t m_interactionCount { 0 };
    bool m_hasDispatchedInputEvent { false };

    String m_status;

#if PLATFORM(IOS_FAMILY)
    unsigned m_scrollEventListenerCount { 0 };
#endif

#if ENABLE(IOS_TOUCH_EVENTS) || ENABLE(IOS_GESTURE_EVENTS)
    unsigned m_touchAndGestureEventListenerCount { 0 };
#endif

#if ENABLE(GAMEPAD)
    uint64_t m_gamepadEventListenerCount { 0 };
#endif

    const RefPtr<Storage> m_sessionStorage;
    const RefPtr<Storage> m_localStorage;

    mutable RefPtr<Performance> m_performance;

    std::optional<ReducedResolutionSeconds> m_frozenNowTimestamp;

    // User activation data model. lastActivationTimestamp() drives transient
    // activation only. m_hasStickyActivation and m_hasHistoryActionActivation
    // replace the published spec's timestamp-derived states per the proposed
    // whatwg/html#11454 (https://github.com/whatwg/html/pull/11454): sticky is
    // monotonic (set once, never cleared), history-action is consumable.
    MonotonicTime m_lastActivationTimestamp { MonotonicTime::infinity() };

    struct ForcedActivation {
        UserGestureTokenIdentifier grantingToken;
        MonotonicTime timestamp;
    };
    Vector<ForcedActivation> m_forcedActivations;

    std::optional<ClickEventData> m_lastUserClickEvent;

    bool m_hasStickyActivation { false };
    bool m_hasHistoryActionActivation { false };
    bool m_wasWrappedWithoutInitializedSecurityOrigin { false };
    bool m_mayReuseForNavigation { true };
    bool m_isStopping { false };
#if ENABLE(USER_MESSAGE_HANDLERS)
    const RefPtr<WebKitNamespace> m_webkitNamespace;
#endif

    const RefPtr<CookieStore> m_cookieStore;
#if ENABLE(DOCUMENT_PIP)
    const RefPtr<DocumentPictureInPicture> m_documentPictureInPicture;
#endif

#if ENABLE(DECLARATIVE_WEB_PUSH)
    const std::unique_ptr<PushManager> m_pushManager;
#endif

    JSC::Weak<JSDOMGlobalObject> m_cachedMainWorldGlobalObject;
};

inline String LocalDOMWindow::status() const
{
    return m_status;
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::LocalDOMWindow)
    static bool isType(const WebCore::DOMWindow& window) { return window.isLocalDOMWindow(); }
    static bool isType(const WebCore::EventTarget& target) { return is<WebCore::DOMWindow>(target) && is<WebCore::LocalDOMWindow>(downcast<WebCore::DOMWindow>(target)); }
SPECIALIZE_TYPE_TRAITS_END()
