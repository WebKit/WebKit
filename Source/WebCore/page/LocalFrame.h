/*
 * Copyright (C) 1998, 1999 Torben Weis <weis@kde.org>
 *                     1999-2001 Lars Knoll <knoll@kde.org>
 *                     1999-2001 Antti Koivisto <koivisto@kde.org>
 *                     2000-2001 Simon Hausmann <hausmann@kde.org>
 *                     2000-2001 Dirk Mueller <mueller@kde.org>
 *                     2000 Stefan Schimanski <1Stein@gmx.de>
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2008 Eric Seidel <eric@webkit.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include <WebCore/BackForwardItemIdentifier.h>
#include <WebCore/DOMPasteAccess.h>
#include <WebCore/Frame.h>
#include <WebCore/HitTestRequest.h>
#include <WebCore/ScrollbarMode.h>
#include <wtf/HashSet.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakRef.h>

#if PLATFORM(WIN)
#include "FrameWin.h"
#endif

#if PLATFORM(COCOA)
OBJC_CLASS NSArray;
#endif

#if PLATFORM(WIN)
typedef struct HBITMAP__* HBITMAP;
#endif

typedef const struct OpaqueJSContext* JSContextRef;
typedef const struct OpaqueJSValue* JSValueRef;

namespace JSC {
class Debugger;

namespace Yarr {
class RegularExpression;
}
} // namespace JSC

namespace WTF {
class TextStream;
}

namespace WebCore {

class Color;
class LocalDOMWindow;
class DOMWrapperWorld;
class DataDetectionResultsStorage;
class Document;
class Editor;
class Element;
class EventHandler;
class FloatPoint;
class FloatSize;
class FrameDestructionObserver;
class FrameConsoleClient;
class FrameInspectorController;
class FrameLoader;
class FrameSelection;
class HTMLFrameOwnerElement;
class HTMLIFrameElement;
class HTMLTableCellElement;
class HitTestResult;
class ImageBuffer;
class IntPoint;
class IntRect;
class IntSize;
class LocalFrameLoaderClient;
class LocalFrameView;
class Node;
class Page;
class RegistrableDomain;
class RenderLayer;
class RenderView;
class RenderWidget;
class ResourceMonitor;
class ScriptController;
class SecurityOrigin;
class UserContentProvider;
class UserScript;
class VisiblePosition;
class Widget;

#if PLATFORM(IOS_FAMILY)
class VisibleSelection;
struct ViewportArguments;
#endif

enum class ReferrerPolicy : uint8_t;
enum class SandboxFlag : uint16_t;
enum class ShouldFireErrorEvent : bool;
enum class UserScriptInjectionTime : bool;

using SandboxFlags = OptionSet<SandboxFlag>;
using IntDegrees = int32_t;

struct DocumentSecurityPolicy;
struct OverrideScreenSize;
struct SimpleRange;

#if PLATFORM(IOS_FAMILY)
enum {
    OverflowScrollNone = 0,
    OverflowScrollLeft = 1 << 0,
    OverflowScrollRight = 1 << 1,
    OverflowScrollUp = 1 << 2,
    OverflowScrollDown = 1 << 3
};

enum OverflowScrollAction { DoNotPerformOverflowScroll, PerformOverflowScroll };
#endif

#if PLATFORM(COCOA)
using NodeQualifier = Function<RefPtr<Node> (const HitTestResult&, Node* terminationNode, IntRect* nodeBounds)>;
#endif

class LocalFrame final : public Frame {
public:
    using ClientCreator = CompletionHandler<UniqueRef<LocalFrameLoaderClient>(LocalFrame&, FrameLoader&)>;
    WEBCORE_EXPORT static Ref<LocalFrame> createMainFrame(Page&, ClientCreator&&, FrameIdentifier, SandboxFlags, ReferrerPolicy, Frame* opener, Ref<FrameTreeSyncData>&&, float pageZoomFactor = 1, float textZoomFactor = 1);
    WEBCORE_EXPORT static Ref<LocalFrame> createSubframe(Page&, ClientCreator&&, FrameIdentifier, SandboxFlags, ReferrerPolicy, HTMLFrameOwnerElement&, Ref<FrameTreeSyncData>&&);
    WEBCORE_EXPORT static Ref<LocalFrame> createProvisionalSubframe(Page&, ClientCreator&&, FrameIdentifier, SandboxFlags, ReferrerPolicy, ScrollbarMode, Frame& parent, Ref<FrameTreeSyncData>&&, float pageZoomFactor, float textZoomFactor);

    WEBCORE_EXPORT void init();
#if PLATFORM(IOS_FAMILY)
    // Creates <html><body style="..."></body></html> doing minimal amount of work.
    WEBCORE_EXPORT void initWithSimpleHTMLDocument(const AtomString& style, const URL&);
#endif
    WEBCORE_EXPORT void setView(RefPtr<LocalFrameView>&&);
    WEBCORE_EXPORT void createView(const IntSize&, const std::optional<Color>& backgroundColor, const IntSize& fixedLayoutSize, bool useFixedLayout = false, ScrollbarMode = ScrollbarMode::Auto, bool horizontalLock = false, ScrollbarMode = ScrollbarMode::Auto, bool verticalLock = false);

    WEBCORE_EXPORT ~LocalFrame();

    NODELETE WEBCORE_EXPORT LocalDOMWindow* window() const;

    void addDestructionObserver(FrameDestructionObserver&);
    void removeDestructionObserver(FrameDestructionObserver&);

    WEBCORE_EXPORT void willDetachPage();

    inline Document* document() const; // Defined in LocalFrameInlines.h
    inline LocalFrameView* view() const; // Defined in DocumentView.h
    NODELETE WEBCORE_EXPORT RefPtr<const LocalFrame> localMainFrame() const;
    NODELETE WEBCORE_EXPORT RefPtr<LocalFrame> localMainFrame();

    inline Editor& editor() LIFETIME_BOUND; // Defined in LocalFrameInlines.h
    inline const Editor& editor() const LIFETIME_BOUND; // Defined in LocalFrameInlines.h

    EventHandler& eventHandler() LIFETIME_BOUND { return m_eventHandler; }
    const EventHandler& eventHandler() const LIFETIME_BOUND { return m_eventHandler; }

    const FrameLoader& loader() const LIFETIME_BOUND { return m_loader.get(); }
    FrameLoader& loader() LIFETIME_BOUND { return m_loader.get(); }

    bool renderFallbackContentInOwnerElement(ShouldFireErrorEvent);

    inline FrameSelection& selection(); // Defined in LocalFrameInlines.h
    inline const FrameSelection& selection() const; // Defined in LocalFrameInlines.h
    ScriptController& script() LIFETIME_BOUND { return m_script; }
    const ScriptController& script() const LIFETIME_BOUND { return m_script; }
    void resetScript();
    NODELETE FrameView* virtualView() const final;

    NODELETE bool isRootFrame() const final { return m_rootFrame.get() == this; }
    const LocalFrame& rootFrame() const { return *m_rootFrame; }
    LocalFrame& rootFrame() { return *m_rootFrame; }

    NODELETE WEBCORE_EXPORT RenderView* contentRenderer() const; // Root of the render tree for the document contained in this frame.

    bool documentIsBeingReplaced() const { return m_documentIsBeingReplaced; }

    Frame* frameBeingReplaced() const { return m_frameBeingReplaced.get(); }
    void setFrameBeingReplaced(Frame* frame) { m_frameBeingReplaced = frame; }

    bool hasHadUserInteraction() const { return m_hasHadUserInteraction; }
    void setHasHadUserInteraction() { m_hasHadUserInteraction = true; }

    unsigned cachedPageCount() const { return m_cachedPageCount; }
    void incrementCachedPageCount() { ++m_cachedPageCount; }
    void decrementCachedPageCount() { --m_cachedPageCount; }
    bool existsOnlyForCachedPages() const { return m_existsOnlyForCachedPages; }
    WEBCORE_EXPORT void willBeReplacedByRemoteFrame();
    WEBCORE_EXPORT void willReplaceRemoteFrame();

    bool requestDOMPasteAccess(DOMPasteAccessCategory = DOMPasteAccessCategory::General);

    String debugDescription() const override;

    WEBCORE_EXPORT static LocalFrame* fromJSContext(JSContextRef);
    WEBCORE_EXPORT static Frame* contentFrameFromWindowOrFrameElement(JSContextRef, JSValueRef);
    WEBCORE_EXPORT static bool isWindowOrFrameElement(JSContextRef, JSValueRef);

// ======== All public functions below this point are candidates to move out of Frame into another class. ========

    WEBCORE_EXPORT void injectUserScripts(UserScriptInjectionTime);
    WEBCORE_EXPORT void injectUserScriptImmediately(DOMWrapperWorld&, const UserScript&);
    NODELETE UserContentProvider* userContentProvider();
    NODELETE const UserContentProvider* userContentProvider() const;
    NODELETE WEBCORE_EXPORT bool hasUserContentProvider(const UserContentProvider&);

    WEBCORE_EXPORT String trackedRepaintRectsAsText() const;

    NODELETE WEBCORE_EXPORT static LocalFrame* frameForWidget(const Widget&);

    WEBCORE_EXPORT void setPrinting(bool printing, FloatSize pageSize, FloatSize originalPageSize, float maximumShrinkRatio, AdjustViewSize, NotifyUIProcess = NotifyUIProcess::Yes) final;
    NODELETE bool shouldUsePrintingLayout() const;
    WEBCORE_EXPORT FloatSize resizePageRectsKeepingRatio(const FloatSize& originalSize, const FloatSize& expectedSize);

    void setDocument(RefPtr<Document>&&);

    // These recursively set zoom on all LocalFrame descendants,
    // use WebPageProxy instead to zoom the entire frame tree.
    WEBCORE_EXPORT void setPageZoomFactor(float);
    WEBCORE_EXPORT void setTextZoomFactor(float);
    WEBCORE_EXPORT void setPageAndTextZoomFactors(float pageZoomFactor, float textZoomFactor);
    WEBCORE_EXPORT void frameOwnerZoomDidChange();

    float pageZoomFactor() const { return m_pageZoomFactor; }
    // The zoom of this frame's document. Use it to convert between CSS and layout units.
    float effectiveZoomFactor() const { return m_pageZoomFactor * m_frameOwnerZoomFactor; }
    float textZoomFactor() const { return m_textZoomFactor; }
    float frameOwnerZoomFactor() const { return m_frameOwnerZoomFactor; }

    float frameOwnerZoomFactorForChild(const Frame&) const final;

    void deviceOrPageScaleFactorChanged();

    WEBCORE_EXPORT void disposeOfForwardNavigationEntriesInParents(FrameIdentifier navigatedFrameID, BackForwardItemIdentifier);

#if ENABLE(DATA_DETECTION)
    DataDetectionResultsStorage* dataDetectionResultsIfExists() const LIFETIME_BOUND { return m_dataDetectionResults.get(); }
    WEBCORE_EXPORT DataDetectionResultsStorage& dataDetectionResults() LIFETIME_BOUND;
#endif

#if PLATFORM(COCOA)
    RefPtr<Node> betterApproximateNode(const IntPoint& testPoint, const NodeQualifier&, Node* best, Node* failedNode, IntPoint& bestPoint, IntRect& bestRect, const IntRect& testRect);

    WEBCORE_EXPORT RefPtr<Node> nodeRespondingToInteraction(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation);

    enum class ShouldApproximate : bool { No, Yes };
    enum class ShouldFindRootEditableElement : bool { No, Yes };
    RefPtr<Node> qualifyingNodeAtViewportLocation(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation, const NodeQualifier&, ShouldApproximate, ShouldFindRootEditableElement = ShouldFindRootEditableElement::Yes);
    bool hitTestResultAtViewportLocation(const FloatPoint& viewportLocation, HitTestResult&, IntPoint& center);

    WEBCORE_EXPORT RefPtr<Node> nodeRespondingToClickEvents(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation, SecurityOrigin* = nullptr);
    WEBCORE_EXPORT RefPtr<Node> nodeRespondingToDoubleClickEvent(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation);

    static bool nodeWillRespondToMouseEvents(Node&);

    WEBCORE_EXPORT RefPtr<LocalDOMWindow> windowWithDoubleClickEventListener() const;
#endif // PLATFORM(COCOA)

#if PLATFORM(IOS_FAMILY)
    const ViewportArguments& viewportArguments() const LIFETIME_BOUND;
    WEBCORE_EXPORT void setViewportArguments(const ViewportArguments&);

    WEBCORE_EXPORT RefPtr<Node> deepestNodeAtLocation(const FloatPoint& viewportLocation);
    WEBCORE_EXPORT RefPtr<Node> nodeRespondingToScrollWheelEvents(const FloatPoint& viewportLocation);
    WEBCORE_EXPORT RefPtr<Node> approximateNodeAtViewportLocationLegacy(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation);

    WEBCORE_EXPORT NSArray *wordsInCurrentParagraph() const;
    WEBCORE_EXPORT CGRect renderRectForPoint(CGPoint, bool* isReplaced, float* fontSize) const;

    WEBCORE_EXPORT void setSelectionChangeCallbacksDisabled(bool = true);
    bool selectionChangeCallbacksDisabled() const;

    enum ViewportOffsetChangeType { IncrementalScrollOffset, CompletedScrollOffset };
    WEBCORE_EXPORT void viewportOffsetChanged(ViewportOffsetChangeType);
    bool containsTiledBackingLayers() const;

    WEBCORE_EXPORT void overflowScrollPositionChangedForNode(const IntPoint&, Node*, bool isUserScroll);

    WEBCORE_EXPORT void resetAllGeolocationPermission();
#endif

#if ENABLE(ORIENTATION_EVENTS)
    // Orientation is the interface orientation in degrees. Some examples are:
    //  0 is straight up; -90 is when the device is rotated 90 clockwise;
    //  90 is when rotated counter clockwise.
    WEBCORE_EXPORT void orientationChanged();
    IntDegrees orientation() const;
#endif

    void clearTimers();
    static void clearTimers(LocalFrameView*, Document*);

    WEBCORE_EXPORT String displayStringModifiedByEncoding(const String&) const;

    WEBCORE_EXPORT VisiblePosition visiblePositionForPoint(const IntPoint& framePoint) const;
    HitTestResult hitTestResultAtPoint(IntPoint, OptionSet<HitTestRequest::Type>);
    Document* documentAtPoint(const IntPoint& windowPoint);
    WEBCORE_EXPORT std::optional<SimpleRange> rangeForPoint(const IntPoint& framePoint);

    WEBCORE_EXPORT String searchForLabelsAboveCell(const JSC::Yarr::RegularExpression&, HTMLTableCellElement*, size_t* resultDistanceFromStartOfCell);
    WEBCORE_EXPORT String searchForLabelsBeforeElement(const Vector<String>& labels, Element*, size_t* resultDistance, bool* resultIsInCellAbove);
    WEBCORE_EXPORT String matchLabelsAgainstElement(const Vector<String>& labels, Element*);

#if PLATFORM(IOS_FAMILY)
    WEBCORE_EXPORT int preferredHeight() const;
    WEBCORE_EXPORT void updateLayout() const;
    WEBCORE_EXPORT IntRect caretRect();
    WEBCORE_EXPORT IntRect rectForScrollToVisible();

    // This function is used by Legacy WebKit.
    WEBCORE_EXPORT void setTimersPaused(bool);

    WEBCORE_EXPORT void dispatchPageHideEventBeforePause();
    WEBCORE_EXPORT void dispatchPageShowEventBeforeResume();
    WEBCORE_EXPORT void setRangedSelectionBaseToCurrentSelection();
    WEBCORE_EXPORT void setRangedSelectionBaseToCurrentSelectionStart();
    WEBCORE_EXPORT void setRangedSelectionBaseToCurrentSelectionEnd();
    WEBCORE_EXPORT void clearRangedSelectionInitialExtent();
    WEBCORE_EXPORT void setRangedSelectionInitialExtentToCurrentSelectionStart();
    WEBCORE_EXPORT void setRangedSelectionInitialExtentToCurrentSelectionEnd();
    WEBCORE_EXPORT VisibleSelection rangedSelectionBase() const;
    WEBCORE_EXPORT VisibleSelection rangedSelectionInitialExtent() const;
    WEBCORE_EXPORT void recursiveSetUpdateAppearanceEnabled(bool);
    WEBCORE_EXPORT NSArray *interpretationsForCurrentRoot() const;
#endif
    void suspendActiveDOMObjectsAndAnimations();
    void resumeActiveDOMObjectsAndAnimations();
    bool activeDOMObjectsAndAnimationsSuspended() const { return m_activeDOMObjectsAndAnimationsSuspendedCount > 0; }

    enum class InvalidateContentEventRegionsReason { Layout, EventHandlerChange };
    void invalidateContentEventRegionsIfNeeded(InvalidateContentEventRegionsReason);

    WEBCORE_EXPORT FloatSize screenSize() const;
    void setOverrideScreenSize(FloatSize&&);

    NODELETE void selfOnlyRef();
    void selfOnlyDeref();

    void documentURLOrOriginDidChange();
    bool dispatchLoadEventToRemoteParent();
    void dispatchLoadEventToParent();

    void storageAccessExceptionReceivedForDomain(const RegistrableDomain&);
    bool requestSkipUserActivationCheckForStorageAccess(const RegistrableDomain&);

    String customUserAgent() const final;
    String customUserAgentAsSiteSpecificQuirks() const final;
    String customNavigatorPlatform() const final;
    OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections() const final;
    bool allowPrivacyProxy() const final;
    AutoplayPolicy autoplayPolicy() const final;
    ColorSchemePreference colorSchemePreference() const final;

    NODELETE WEBCORE_EXPORT SandboxFlags effectiveSandboxFlags() const;
    SandboxFlags sandboxFlagsFromSandboxAttributeNotCSP() { return m_sandboxFlags; }
    WEBCORE_EXPORT void updateSandboxFlags(SandboxFlags, NotifyUIProcess) final;

    NODELETE WEBCORE_EXPORT ReferrerPolicy effectiveReferrerPolicy() const;
    WEBCORE_EXPORT void updateReferrerPolicy(ReferrerPolicy) final;

    ScrollbarMode scrollingMode() const { return m_scrollingMode; }
    WEBCORE_EXPORT void updateScrollingMode() final;
    WEBCORE_EXPORT void reportMixedContentViolation(bool blocked, const URL& target) const final;
    WEBCORE_EXPORT void setScrollingMode(ScrollbarMode);
    WEBCORE_EXPORT void showMemoryMonitorError();
    WEBCORE_EXPORT static void applyMemoryMonitorErrorToIFrameElement(HTMLIFrameElement&);

#if ENABLE(CONTENT_EXTENSIONS)
    WEBCORE_EXPORT void showResourceMonitoringError();
    WEBCORE_EXPORT void reportResourceMonitoringWarning();
    WEBCORE_EXPORT static void applyResourceMonitorErrorToIFrameElement(HTMLIFrameElement&);
#endif

    bool frameCanCreatePaymentSession() const final;

    FrameInspectorController& inspectorController() LIFETIME_BOUND { return m_inspectorController.get(); }
    const FrameInspectorController& inspectorController() const LIFETIME_BOUND { return m_inspectorController.get(); }
    FrameConsoleClient& console() LIFETIME_BOUND { return m_consoleClient.get(); }
    const FrameConsoleClient& console() const LIFETIME_BOUND { return m_consoleClient.get(); }

    // The debugger to attach to this frame's global objects.
    NODELETE JSC::Debugger* debugger() const LIFETIME_BOUND;

protected:
    void frameWasDisconnectedFromOwner() const final;

private:
    friend class NavigationDisabler;

    LocalFrame(Page&, ClientCreator&&, FrameIdentifier, SandboxFlags, ReferrerPolicy, std::optional<ScrollbarMode>, HTMLFrameOwnerElement*, Frame* parent, Frame* opener, Ref<FrameTreeSyncData>&&, float pageZoomFactor, float textZoomFactor, AddToFrameTree = AddToFrameTree::Yes);

    void dropChildren();

    void frameDetached() final;
    bool preventsParentFromBeingComplete() const final;
    void changeLocation(FrameLoadRequest&&) final;
    void loadFrameRequest(FrameLoadRequest&&, Event*) final;
    void didFinishLoadInAnotherProcess() final;
    SecurityOrigin* frameDocumentSecurityOrigin() const final;
    std::optional<DocumentSecurityPolicy> frameDocumentSecurityPolicy() const final;
    std::optional<AgentClusterIdentifier> frameAgentClusterIdentifier() const final;
    String frameURLProtocol() const final;

    void disconnectView() final;
    NODELETE DOMWindow* virtualWindow() const final;
    void reinitializeDocumentSecurityContext() final;
    NODELETE FrameLoaderClient& loaderClient() LIFETIME_BOUND final;
    URL urlForConsoleLog() const final;

    WeakHashSet<FrameDestructionObserver> m_destructionObservers;

    const UniqueRef<FrameLoader> m_loader;

    RefPtr<LocalFrameView> m_view;
    RefPtr<Document> m_doc;

    UniqueRef<ScriptController> m_script;

#if ENABLE(DATA_DETECTION)
    const std::unique_ptr<DataDetectionResultsStorage> m_dataDetectionResults;
#endif
#if PLATFORM(IOS_FAMILY)
    void setTimersPausedInternal(bool);

    const UniqueRef<ViewportArguments> m_viewportArguments;
    const UniqueRef<VisibleSelection> m_rangedSelectionBase;
    const UniqueRef<VisibleSelection> m_rangedSelectionInitialExtent;
    bool m_selectionChangeCallbacksDisabled { false };
#endif

    float m_pageZoomFactor;
    float m_textZoomFactor;
    float m_frameOwnerZoomFactor { 1 };
    ScrollbarMode m_scrollingMode { ScrollbarMode::Auto };

    int m_activeDOMObjectsAndAnimationsSuspendedCount { 0 };
    bool m_documentIsBeingReplaced { false };
    unsigned m_navigationDisableCount { 0 };
    unsigned m_selfOnlyRefCount { 0 };
    unsigned m_cachedPageCount { 0 };
    bool m_hasHadUserInteraction { false };
    bool m_existsOnlyForCachedPages { false };

    std::unique_ptr<OverrideScreenSize> m_overrideScreenSize;

    const WeakPtr<LocalFrame> m_rootFrame;
    WeakPtr<Frame> m_frameBeingReplaced;
    SandboxFlags m_sandboxFlags;
    ReferrerPolicy m_parentFrameOrOpenerReferrerPolicy;
    const UniqueRef<EventHandler> m_eventHandler;
    const std::unique_ptr<HashSet<RegistrableDomain>> m_storageAccessExceptionDomains;

    const UniqueRef<FrameInspectorController> m_inspectorController;
    const UniqueRef<FrameConsoleClient> m_consoleClient;
};

WTF::TextStream& operator<<(WTF::TextStream&, const LocalFrame&);
FrameAncestorRange<Frame> ancestorFramesOfPossiblyProvisionalFrame(const LocalFrame&);

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::LocalFrame)
static bool isType(const WebCore::Frame& frame) { return frame.frameType() == WebCore::Frame::FrameType::Local; }
SPECIALIZE_TYPE_TRAITS_END()
