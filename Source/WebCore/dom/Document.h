/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 *           (C) 2006 Alexey Proskuryakov (ap@webkit.org)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2011 Google Inc. All rights reserved.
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
 *
 */

#pragma once

#include <WebCore/AgentClusterIdentifier.h>
#include <WebCore/Color.h>
#include <WebCore/ColorHash.h>
#include <WebCore/ContainerNode.h>
#include <WebCore/ContextDestructionObserver.h>
#include <WebCore/DocumentClasses.h>
#include <WebCore/DocumentEnums.h>
#include <WebCore/DocumentEventTiming.h>
#include <WebCore/Element.h>
#include <WebCore/ExceptionOr.h>
#include <WebCore/FindOptions.h>
#include <WebCore/FocusControllerTypes.h>
#include <WebCore/FontSelectorClient.h>
#include <WebCore/FrameDestructionObserver.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/HitTestSource.h>
#include <WebCore/MutationObserverOptions.h>
#include <WebCore/OriginKeyed.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/PlaybackTargetClientContextIdentifier.h>
#include <WebCore/PseudoElementIdentifier.h>
#include <WebCore/QualifiedName.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/RenderPtr.h>
#include <WebCore/ReportingClient.h>
#include <WebCore/ScriptExecutionContext.h>
#include <WebCore/StringWithDirection.h>
#include <WebCore/Supplementable.h>
#include <WebCore/Timer.h>
#include <WebCore/TreeScope.h>
#include <WebCore/TrustedHTML.h>
#include <WebCore/URLKeepingBlobAlive.h>
#include <WebCore/UserActionElementSet.h>
#include <WebCore/ViewportArguments.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Deque.h>
#include <wtf/HashCountedSet.h>
#include <wtf/HashSet.h>
#include <wtf/Logger.h>
#include <wtf/Observer.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/RobinHoodHashMap.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakHashCountedSet.h>
#include <wtf/WeakHashMap.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakListHashSet.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/AtomStringHash.h>

#if ENABLE(IOS_TOUCH_EVENTS)
#include <WebCore/IntRect.h>
#include <wtf/ThreadingPrimitives.h>
#endif

#if __has_include(<WebKitAdditions/DocumentAdditionsIncludes.h>)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnon-modular-include-in-module"
#include <WebKitAdditions/DocumentAdditionsIncludes.h>
#pragma clang diagnostic pop
#endif

namespace JSC {
class CallFrame;
class InputCursor;
class JSObject;
}

namespace WTF {
class TextStream;
class TextPosition;
}

namespace PAL {
class SessionID;
class TextEncoding;
}

namespace WebCore {

class AXObjectCache;
#if ENABLE(ADAPTIVE_DARK_MODE)
class AXCustomColorModeController;
#endif
class AppHighlightStorage;
class Attr;
class CanvasBase;
class CDATASection;
class CSSCounterStyleRegistry;
class CSSFontSelector;
class CSSStyleProperties;
class CSSStyleSheet;
class CachedCSSStyleSheet;
class CachedImage;
class CachedFrameBase;
class CachedResourceLoader;
class CachedScript;
class CanvasRenderingContext;
class CanvasRenderingContext2D;
class CaretPosition;
class CharacterData;
class Comment;
class ContentVisibilityDocumentState;
class CustomElementRegistry;
class DOMImplementation;
class DOMSelection;
class LocalDOMWindow;
class DOMWrapperWorld;
class Database;
class DatabaseThread;
class DeviceMotionClient;
class DeviceMotionController;
class DeviceOrientationClient;
class DeviceOrientationController;
class DocumentFontLoader;
class DocumentFragment;
class DocumentFullscreen;
class DocumentLoader;
class DocumentMarkerController;
class DocumentParser;
class DocumentSharedObjectPool;
class DocumentSyncData;
class DocumentTimeline;
class AnimationTimelinesController;
class DocumentType;
class EditingBehavior;
class Editor;
class EventLoop;
class EventLoopTaskGroup;
class ExtensionStyleSheets;
class FloatQuad;
class FloatRect;
class FloatSize;
class FontFaceSet;
class FontLoadRequest;
class FormController;
class FragmentDirective;
class FrameSelection;
class Frame;
class GPUCanvasContext;
class GraphicsClient;
class HTMLAllCollection;
class HTMLAnchorElement;
class HTMLAttachmentElement;
class HTMLBaseElement;
class HTMLBodyElement;
class HTMLCanvasElement;
class HTMLCollection;
class HTMLDialogElement;
class HTMLDocument;
class HTMLDocumentParser;
class HTMLElement;
class HTMLFrameOwnerElement;
class HTMLHeadElement;
class HTMLIFrameElement;
class HTMLImageElement;
class HTMLMapElement;
class HTMLMediaElement;
class HTMLMetaElement;
class HTMLVideoElement;
class HighlightRange;
class HighlightRegistry;
class HitTestLocation;
class HitTestRequest;
class HitTestResult;
class IdleCallbackController;
class IdleRequestCallback;
class ImageBitmapRenderingContext;
class IntPoint;
class IntersectionObserver;
class JSNode;
class JSViewTransitionUpdateCallback;
class LargestContentfulPaintData;
class LayoutPoint;
class LayoutRect;
class LazyLoadElementObserver;
class LiveNodeList;
class LocalFrame;
class LocalFrameView;
class Locale;
class Location;
class MediaCanStartListener;
class MediaPlaybackTarget;
class MediaPlaybackTargetClient;
class MediaProducer;
class MediaQueryList;
class MediaQueryMatcher;
class MessagePortChannelProvider;
class MouseEventWithHitTestResults;
class NavigationActivation;
class NodeFilter;
class NodeIterator;
class NodeList;
class OrientationNotifier;
class Page;
class PaintWorklet;
class PaintWorkletGlobalScope;
class PermissionsPolicy;
class PlatformMouseEvent;
class PointerEvent;
class ProcessingInstruction;
class QualifiedName;
class Quirks;
class RTCNetworkManager;
class Range;
class RealtimeMediaSource;
template<typename> class RectEdges;
class Region;
class RenderBlockFlow;
class RenderTreeBuilder;
class RenderView;
class DeferredFetchRegistry;
class ReportingScope;
class RequestAnimationFrameCallback;
class ResizeObserver;
class ResourceMonitor;
class FrameMemoryMonitor;
class SVGDocumentExtensions;
class SVGElement;
class SVGSVGElement;
class SVGUseElement;
class SWClientConnection;
class ScriptModuleLoader;
class ScriptRunner;
class ScriptableDocumentParser;
class ScriptedAnimationController;
class SecurityOrigin;
class SegmentedString;
class SelectorQuery;
class SelectorQueryCache;
class SerializedScriptValue;
class Settings;
class SleepDisabler;
class SpaceSplitString;
class SpeculationRules;
class LoadableSpeculationRules;
class SpeechRecognition;
class StorageConnection;
class StringCallback;
class StyleOriginatedTimelinesController;
class StyleSheet;
class StyleSheetContents;
class StyleSheetList;
class Text;
class TextAutoSizing;
class TextManipulationController;
class TextResourceDecoder;
class TransformSource;
class TreeWalker;
class UndoManager;
class UserScript;
class ValidationMessage;
class VisibilityChangeClient;
class ViewTransition;
class ViewTransitionUpdateCallback;
class VisitedLinkState;
class WakeLockManager;
class WebAnimation;
class WebGL2RenderingContext;
class WebGLRenderingContext;
class WindowEventLoop;
class WindowProxy;
class XPathEvaluator;
class XPathExpression;
class XPathNSResolver;
class XPathResult;

#if ENABLE(ATTACHMENT_ELEMENT)
class AttachmentAssociatedElement;
#endif

#if ENABLE(CONTENT_CHANGE_OBSERVER)
class ContentChangeObserver;
class DOMTimerHoldingTank;
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
class DocumentImmersive;
#endif

struct ApplicationManifest;
struct AriaNotifyOptions;
struct BoundaryPoint;
struct CSSParserContext;
struct CaretPositionFromPointOptions;
struct ClientOrigin;
struct CueMatch;
struct ElementCreationOptions;
struct FocusOptions;
struct ImportNodeOptions;
struct IntersectionObserverData;
struct OwnerPermissionsPolicyData;
struct SecurityPolicyViolationEventInit;
struct StartViewTransitionOptions;
struct ViewTransitionParams;

#if ENABLE(TOUCH_EVENTS)
struct EventTrackingRegions;
#endif

#if USE(SYSTEM_PREVIEW)
struct SystemPreviewInfo;
#endif

#if ENABLE(WEB_RTC)
class RTCPeerConnection;
#endif

enum class CollectionType : uint8_t;
enum class CSSPropertyID : uint16_t;
enum class DidUpdateAnyContentRelevancy : bool;

enum class CompositeOperator : uint8_t;
enum class ConsistentQueryParameterFilteringLevel : uint8_t;
enum class ContentRelevancy : uint8_t;
#if ENABLE(DOM_AUDIO_SESSION)
enum class DOMAudioSessionType : uint8_t;
#endif
enum class DisabledAdaptations : uint8_t;
enum class FireEvents : bool;
enum class FocusDirection : uint8_t;
enum class FocusPreviousElement : bool;
enum class FocusTrigger : uint8_t;
enum class MediaProducerMediaCaptureKind : uint8_t;
enum class MediaProducerMediaState : uint32_t;
enum class MediaProducerMutedState : uint8_t;
enum class MutationObserverOptionType : uint8_t;
enum class NoiseInjectionPolicy : uint8_t;
enum class ParserContentPolicy : uint8_t;
enum class PlatformEventType : uint8_t;
enum class DocumentSyncDataType : uint8_t;
enum class ReferrerPolicySource : uint8_t;
enum class RenderingUpdateStep : uint32_t;
enum class RouteSharingPolicy : uint8_t;
enum class ScheduleLocationChangeResult : uint8_t;
enum class ScrollEventType : bool;
enum class ShouldOpenExternalURLsPolicy : uint8_t;
enum class StyleColorOptions : uint8_t;
enum class ViolationReportType : uint8_t;
enum class VisibilityState : bool;

#if ENABLE(TOUCH_EVENTS)
enum class EventTrackingRegionsEventType : uint8_t;
#endif

#if ENABLE(MEDIA_SESSION)
enum class MediaSessionAction : uint8_t;
#endif

using IntDegrees = int32_t;
using MediaProducerMediaStateFlags = OptionSet<MediaProducerMediaState>;
using MediaProducerMutedStateFlags = OptionSet<MediaProducerMutedState>;
using PlatformDisplayID = uint32_t;

namespace CSSCalc {
class RandomCachingKeyMap;
struct RandomCachingKey;
}

namespace Style {
class ComputedStyle;
class CustomPropertyRegistry;
class Resolver;
class Scope;
class DocumentScope;
class Update;
enum class SVGRendererUpdateType : bool;
}

enum class PageshowEventPersistence : bool { NotPersisted, Persisted };

enum class EventHandlerRemoval : bool { One, All };
enum class EventHandlerRemovalReason : bool { RendererDetached, Other };
enum class HoverFollowsMouseCapture : bool { No, Yes };
using EventTargetSet = WeakHashCountedSet<Node, WeakPtrImplWithEventTargetData>;

struct CachedSetInnerHTML {
    String source;
    WeakPtr<ContainerNode, WeakPtrImplWithEventTargetData> cachedContainer;
    ElementName contextElementName;
};

struct QuerySelectorResults {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(QuerySelectorResults);
public:
    static constexpr unsigned maxSize = 8;

    struct Entry {
        String selector;
        // GC DOM: weak. A pinned list would keep reporting the opaque roots of the nodes it holds,
        // which keeps the context's tree (and so this weakly keyed entry) alive: a leak cycle. A pin
        // here would also root the document. A cleared entry is a cache miss.
        // The first element of querySelector() is weak for the same reason: the document owns this
        // cache, so a pin on one of its elements would keep the document alive after it left its frame
        // (every Speedometer suite page). It cannot go stale while the entry is valid: removing the element
        // from the context's subtree invalidates the context's entries, so a cleared pointer only means the
        // context is unreachable too.
        Variant<WeakPtr<NodeList>, WeakPtr<Element, WeakPtrImplWithEventTargetData>> result;
        bool hasFirstElement { false };
        AtomString classNameToMatch;
    };

    Entry* find(const String& selector);
    void add(Entry&&);

    Vector<Entry, maxSize> entries;
};

enum class DimensionsCheck : uint8_t {
    Left = 1 << 0,
    Top = 1 << 1,
    Width = 1 << 2,
    Height = 1 << 3,
    IgnoreOverflow = 1 << 4,
};

enum class HttpEquivPolicy : uint8_t {
    Enabled,
    DisabledBySettings,
    DisabledByContentDispositionAttachmentSandbox
};

enum class ClonedDocumentType : uint8_t { XMLDocument, XHTMLDocument, HTMLDocument, SVGDocument, Document };

enum class TextScaleMeta : bool { Legacy, Scale };

using RenderingContext = Variant<
#if ENABLE(WEBGL)
    Ref<WebGLRenderingContext>,
    Ref<WebGL2RenderingContext>,
#endif
    Ref<GPUCanvasContext>,
    Ref<ImageBitmapRenderingContext>,
    Ref<CanvasRenderingContext2D>
>;

class DocumentParserYieldToken {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(DocumentParserYieldToken, WEBCORE_EXPORT);
public:
    WEBCORE_EXPORT DocumentParserYieldToken(Document&);
    WEBCORE_EXPORT ~DocumentParserYieldToken();

private:
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_document;
};

class Document
    : public ContainerNode
    , public TreeScope
    , public ScriptExecutionContext
    , public FontSelectorClient
    , public FrameDestructionObserver
    , public Supplementable<Document>
    , public Logger::Observer
    , public ReportingClient {
    WEBCORE_MAKE_NODE_ALLOCATED_EXPORT(Document, WEBCORE_EXPORT);
public:
    USING_CAN_MAKE_WEAKPTR(EventTarget);
    // Weak pointer factories besides EventTarget's, cleared when a GC finds the document dead (phase3-spec §7.4).
    using GCWeakPtrBases = GCWeakPtrBaseList<FrameDestructionObserver, TimerAlignment>;
    // And those of the helpers it owns that queued work and client callbacks reach through WeakPtrs (GCObject.h, INTERFACE-CHANGES P4-XC).
    void gcClearWeakPointersOfOwnedObjects() const;

    OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(ContainerNode);

    using ContainerNode::checkedPtrCount;
    using ContainerNode::checkedPtrCountWithoutThreadCheck;
    using ContainerNode::decrementCheckedPtrCount;
    using ContainerNode::incrementCheckedPtrCount;
    using ContainerNode::setDidBeginCheckedPtrDeletion;

    inline static Document& create(const Settings&, const URL&);
    static Document& createNonRenderedPlaceholder(LocalFrame&, const URL&);
    static Document& create(Document&);
    static Document& create(Document& contextDocument, const URL&, RefPtr<SecurityOriginPolicy>&&);
    static Document& createCloned(ClonedDocumentType, const URL&, const URL& baseURL, const URL& aboutBaseURL, const Variant<String, URL>& documentURI, DocumentCompatibilityMode, OptionSet<ParserContentPolicy>, Document& contextDocument, SecurityOriginPolicy*, const String& contentType, TextResourceDecoder*);

    virtual ~Document();

    // FrameDestructionObserver.
    SWIFT_UNSAFE void ref() const final { ContainerNode::ref(); }
    SWIFT_UNSAFE void deref() const final { ContainerNode::deref(); }

    // A node traces its tree scope, so its document outlives it without a count (phase3-spec §15.1 X1). Kept for
    // Internals and the Cocoa showAllDocuments notification (PageCocoa.mm), which still print it.
    unsigned referencingNodeCount() const { return 0; }

    // + the owned edges (§8.1), the template and transform documents, the composition node, the highlight
    // registries, the CSS canvas elements, and this document's opaque root as a ScriptExecutionContext.
    template<typename Visitor> void visitGCMembers(Visitor&) const;

    // Every document, by identifier. A document's entry is cleared at the end of the GC that finds the
    // document dead (phase3-spec §7.3) and pruned afterwards (addToDocumentsMap()), so readers of the map
    // must null-check (get() returns a pointer). allDocuments() skips cleared entries.
    using DocumentsMap = HashMap<ScriptExecutionContextIdentifier, WeakPtr<Document, WeakPtrImplWithEventTargetData>>;
    class AllDocumentsRange;
    NODELETE WEBCORE_EXPORT static AllDocumentsRange allDocuments();
    NODELETE WEBCORE_EXPORT static DocumentsMap& allDocumentsMap();

    MediaQueryMatcher& mediaQueryMatcher();

    using ContainerNode::ref;
    using ContainerNode::deref;
    using TreeScope::rootNode;

#if ENABLE(FULLSCREEN_API) || ENABLE(MODEL_ELEMENT_IMMERSIVE)
    class CompletionHandlerScope final {
    public:
        CompletionHandlerScope(CompletionHandler<void(ExceptionOr<void>)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler)) { }
        CompletionHandlerScope(CompletionHandlerScope&&) = default;
        CompletionHandlerScope& operator=(CompletionHandlerScope&&) = default;
        ~CompletionHandlerScope()
        {
            if (m_completionHandler)
                m_completionHandler({ });
        }
        CompletionHandler<void(ExceptionOr<void>)> release() { return WTF::move(m_completionHandler); }
    private:
        CompletionHandler<void(ExceptionOr<void>)> m_completionHandler;
    };
#endif

    bool canContainRangeEndPoint() const final { return true; }

    bool shouldNotFireMutationEvents() const { return m_shouldNotFireMutationEvents; }
    void setShouldNotFireMutationEvents(bool fire) { m_shouldNotFireMutationEvents = fire; }

    void setMarkupUnsafe(const String&, OptionSet<ParserContentPolicy>);
    static ExceptionOr<Ref<Document>> parseHTMLUnsafe(Document&, Variant<Ref<TrustedHTML>, String>&&);

    Element* elementForAccessKey(const String& key);
    inline void invalidateAccessKeyCache(); // Defined in DocumentInlines.h

    RefPtr<NodeList> resultForSelectorAll(ContainerNode&, const String&);
    void addResultForSelectorAll(ContainerNode&, const String&, NodeList&, const AtomString& classNameToMatch);
    std::optional<Element*> resultForSelector(ContainerNode&, const String&);
    void addResultForSelector(ContainerNode&, const String&, Element*, const AtomString& classNameToMatch);
    void invalidateQuerySelectorResults(Node&);
    void invalidateQuerySelectorResultsForClassAttributeChange(Node&, const SpaceSplitString& oldClasses, const SpaceSplitString& newClasses);
    void removeQuerySelectorResults(Node&);
    void clearQuerySelectorResults();

    ExceptionOr<SelectorQuery&> selectorQueryForString(const String&);

    void setViewportArguments(const ViewportArguments& viewportArguments) { m_viewportArguments = viewportArguments; }
    WEBCORE_EXPORT ViewportArguments viewportArguments() const;

    // Whether this document asked to lay out underneath the safe area insets, via "viewport-fit=cover"
    // in its <meta name="viewport"> tag. Tracked while the document is parsing and frozen afterwards:
    // rewriting the meta tag from script once loaded does not make the platform start honoring the
    // safe area insets, so it must not change the answer here either.
    // This is per-document, not per-page, so embedded content can opt in independently of its embedder.
    enum class SafeAreaInsetOptIn : uint8_t { Undetermined, OptedIn, NotOptedIn };
    SafeAreaInsetOptIn safeAreaInsetOptIn() const { return m_safeAreaInsetOptIn; }

    OptionSet<DisabledAdaptations> disabledAdaptations() const { return m_disabledAdaptations; }

    NODELETE WEBCORE_EXPORT DocumentType* doctype() const;

    WEBCORE_EXPORT DOMImplementation& implementation();
    
    Element* documentElement() const LIFETIME_BOUND { return m_documentElement.get(); }
    static constexpr ptrdiff_t documentElementMemoryOffset() { return OBJECT_OFFSETOF(Document, m_documentElement); }

    NODELETE WEBCORE_EXPORT Element* activeElement();
    NODELETE WEBCORE_EXPORT bool hasFocus() const;
    void whenVisible(Function<void()>&&);

    WEBCORE_EXPORT ExceptionOr<Element&> createElementForBindings(const AtomString& tagName);
    // FIXME: Remove the #if once WebKit no longer builds Swift with Swift 6.3.
#if !defined(__swift__) || __swift__ >= 60400
    ExceptionOr<Element&> createElementForBindings(const AtomString& tagName, Variant<String, ElementCreationOptions>&&);
#endif
    WEBCORE_EXPORT DocumentFragment& createDocumentFragment();
    WEBCORE_EXPORT Text& createTextNode(String&& data);
    WEBCORE_EXPORT Comment& createComment(String&& data);
    WEBCORE_EXPORT ExceptionOr<CDATASection&> createCDATASection(String&& data);
    WEBCORE_EXPORT ExceptionOr<ProcessingInstruction&> createProcessingInstruction(String&& target, String&& data);
    WEBCORE_EXPORT ExceptionOr<Ref<Attr>> createAttribute(const AtomString& name);
    WEBCORE_EXPORT ExceptionOr<Ref<Attr>> createAttributeNS(const AtomString& namespaceURI, const AtomString& qualifiedName, bool shouldIgnoreNamespaceChecks = false);
    WEBCORE_EXPORT ExceptionOr<Ref<Node>> importNode(Node& nodeToImport, Variant<bool, ImportNodeOptions>&&);
    WEBCORE_EXPORT ExceptionOr<Element&> createElementNS(const AtomString& namespaceURI, const AtomString& qualifiedName);
    // FIXME: Remove the #if once WebKit no longer builds Swift with Swift 6.3.
#if !defined(__swift__) || __swift__ >= 60400
    ExceptionOr<Element&> createElementNS(const AtomString& namespaceURI, const AtomString& qualifiedName, Variant<String, ElementCreationOptions>&&);
#endif

    WEBCORE_EXPORT Element& createElement(const QualifiedName&, bool createdByParser, CustomElementRegistry* = nullptr);

    NODELETE CustomElementRegistry* effectiveGlobalCustomElementRegistry();
    void addCustomElementUpgradeCandidateLocalName(const AtomString& localName) { m_customElementUpgradeCandidateLocalNames.add(localName); }
    void removeCustomElementUpgradeCandidateLocalName(const AtomString& localName) { m_customElementUpgradeCandidateLocalNames.remove(localName); }
    bool mayHaveCustomElementUpgradeCandidate(const AtomString& localName) const { return m_customElementUpgradeCandidateLocalNames.contains(localName); }

    WEBCORE_EXPORT RefPtr<Range> caretRangeFromPoint(int x, int y, HitTestSource = HitTestSource::Script);
    std::optional<BoundaryPoint> caretPositionFromPoint(const LayoutPoint& clientPoint, HitTestSource);
    RefPtr<CaretPosition> caretPositionFromPoint(double x, double y, CaretPositionFromPointOptions);

    WEBCORE_EXPORT RefPtr<Element> scrollingElementForAPI();
    WEBCORE_EXPORT RefPtr<Element> scrollingElement();

    enum class ReadyState : uint8_t { Loading, Interactive, Complete };
    ReadyState readyState() const { return m_readyState; }

    WEBCORE_EXPORT String defaultCharsetForLegacyBindings() const;

    inline ASCIILiteral charset() const;
    WEBCORE_EXPORT ASCIILiteral characterSetWithUTF8Fallback() const;
    inline PAL::TextEncoding textEncoding() const;

    inline ASCIILiteral encoding() const;

    WEBCORE_EXPORT void setCharset(const String&); // Used by ObjC / GOBject bindings only.

    WEBCORE_EXPORT String suggestedMIMEType() const;

    void overrideMIMEType(const String&);
    WEBCORE_EXPORT String contentType() const;

    const AtomString& contentLanguage() const LIFETIME_BOUND { return m_contentLanguage; }
    void setContentLanguage(const AtomString&);

    NODELETE const AtomString& effectiveDocumentElementLanguage() const;
    void setDocumentElementLanguage(const AtomString&);
    TextDirection documentElementTextDirection() const { return m_documentElementTextDirection; }
    void setDocumentElementTextDirection(TextDirection textDirection) { m_documentElementTextDirection = textDirection; }

    void addElementWithLangAttrMatchingDocumentElement(Element&);
    void removeElementWithLangAttrMatchingDocumentElement(Element&);

    String xmlEncoding() const { return m_xmlEncoding; }
    String xmlVersion() const { return m_xmlVersion; }
    enum class StandaloneStatus : uint8_t { Unspecified, Standalone, NotStandalone };
    bool xmlStandalone() const { return m_xmlStandalone == StandaloneStatus::Standalone; }
    StandaloneStatus xmlStandaloneStatus() const { return m_xmlStandalone; }
    bool hasXMLDeclaration() const { return m_hasXMLDeclaration; }

    bool shouldPreventEnteringBackForwardCacheForTesting() const { return m_shouldPreventEnteringBackForwardCacheForTesting; }
    void preventEnteringBackForwardCacheForTesting() { m_shouldPreventEnteringBackForwardCacheForTesting = true; }

    SecurityOrigin* loadSourceOriginOverrideForTesting() const LIFETIME_BOUND { return m_loadSourceOriginOverrideForTesting.get(); }
    WEBCORE_EXPORT void setLoadSourceOriginOverrideForTesting(RefPtr<SecurityOrigin>&&);

    void setXMLEncoding(const String& encoding) { m_xmlEncoding = encoding; } // read-only property, only to be set from XMLDocumentParser
    WEBCORE_EXPORT ExceptionOr<void> setXMLVersion(const String&);
    NODELETE WEBCORE_EXPORT void setXMLStandalone(bool);
    void setHasXMLDeclaration(bool hasXMLDeclaration) { m_hasXMLDeclaration = hasXMLDeclaration; }

    WEBCORE_EXPORT String documentURI() const;
    WEBCORE_EXPORT void setDocumentURI(const String&);

    WEBCORE_EXPORT VisibilityState visibilityState() const;
    void visibilityStateChanged();
    WEBCORE_EXPORT bool hidden() const;

    void setTimerThrottlingEnabled(bool);
    bool isTimerThrottlingEnabled() const { return m_isTimerThrottlingEnabled; }

    void setVisibilityHiddenDueToDismissal(bool);
    NODELETE void clearRevealForReactivation();

    WEBCORE_EXPORT ExceptionOr<Ref<Node>> adoptNode(Node& source);

    WEBCORE_EXPORT Ref<HTMLCollection> images();
    WEBCORE_EXPORT Ref<HTMLCollection> embeds();
    WEBCORE_EXPORT Ref<HTMLCollection> applets();
    WEBCORE_EXPORT Ref<HTMLCollection> links();
    WEBCORE_EXPORT Ref<HTMLCollection> forms();
    WEBCORE_EXPORT Ref<HTMLCollection> anchors();
    WEBCORE_EXPORT Ref<HTMLCollection> scripts();
    Ref<HTMLAllCollection> all();
    Ref<HTMLCollection> allFilteredByName(const AtomString&);

    Ref<HTMLCollection> windowNamedItems(const AtomString&);
    Ref<HTMLCollection> documentNamedItems(const AtomString&);

    WEBCORE_EXPORT Ref<NodeList> getElementsByName(const AtomString& elementName);

    WakeLockManager& wakeLockManager();

    // Other methods (not part of DOM)
    bool isSynthesized() const { return m_isSynthesized; }

    bool isHTMLDocument() const { return m_documentClasses.contains(DocumentClass::HTML); }
    bool isXHTMLDocument() const { return m_documentClasses.contains(DocumentClass::XHTML); }
    bool isXMLDocument() const { return m_documentClasses.contains(DocumentClass::XML); }
    bool isImageDocument() const { return m_documentClasses.contains(DocumentClass::Image); }
    bool isSVGDocument() const { return m_documentClasses.contains(DocumentClass::SVG); }
    bool isPluginDocument() const { return m_documentClasses.contains(DocumentClass::Plugin); }
    bool isMediaDocument() const { return m_documentClasses.contains(DocumentClass::Media); }
    bool isTextDocument() const { return m_documentClasses.contains(DocumentClass::Text); }
#if ENABLE(MODEL_ELEMENT)
    bool isModelDocument() const { return m_documentClasses.contains(DocumentClass::Model); }
#endif
    bool isPDFJSDocument() const { return m_documentClasses.contains(DocumentClass::PDFJS); }

    NODELETE bool hasSVGRootNode() const;
    virtual bool isFrameSet() const { return false; }

#if HAVE(SUPPORT_HDR_DISPLAY)
    void setHasHDRContent();
    bool hasHDRContent() const { return m_hasHDRContent; }
    bool drawsHDRContent() const;
#endif

    static constexpr ptrdiff_t documentClassesMemoryOffset() { return OBJECT_OFFSETOF(Document, m_documentClasses); }
    static auto isHTMLDocumentClassFlag() { return std::to_underlying(DocumentClass::HTML); }

    bool isSrcdocDocument() const { return m_isSrcdocDocument; }

    bool sawElementsInKnownNamespaces() const { return m_sawElementsInKnownNamespaces; }
    bool wasRemovedLastRefCalled() const { return m_wasRemovedLastRefCalled; }

    Style::Resolver& userAgentShadowTreeStyleResolver();

    bool isDirAttributeDirty() const { return m_isDirAttributeDirty; }
    void setIsDirAttributeDirty() { m_isDirAttributeDirty = true; }

    CSSFontSelector* fontSelectorIfExists() LIFETIME_BOUND { return m_fontSelector.get(); }
    const CSSFontSelector* fontSelectorIfExists() const LIFETIME_BOUND { return m_fontSelector.get(); }
    inline CSSFontSelector& fontSelector() const; // Defined in DocumentInlines.h.

    NODELETE WEBCORE_EXPORT bool haveStylesheetsLoaded() const;
    bool isIgnoringPendingStylesheets() const { return m_ignorePendingStylesheets; }

    WEBCORE_EXPORT StyleSheetList& styleSheets();

    Style::DocumentScope& styleScope() LIFETIME_BOUND { return m_styleScope; }
    const Style::DocumentScope& styleScope() const LIFETIME_BOUND { return m_styleScope; }

    ExtensionStyleSheets* extensionStyleSheetsIfExists() LIFETIME_BOUND { return m_extensionStyleSheets.get(); }
    inline ExtensionStyleSheets& extensionStyleSheets(); // Defined in DocumentInlines.h.

    NODELETE const Style::CustomPropertyRegistry& customPropertyRegistry() const;
    NODELETE const CSSCounterStyleRegistry& counterStyleRegistry() const;
    NODELETE CSSCounterStyleRegistry& counterStyleRegistry();
    // Returns true the first time a user script with this world, URL and source is recorded for this document.
    // The match patterns and page ID are not part of the identity, so a page-scoped copy and a wider copy of the same script count as one.
    bool recordInjectedUserScript(const DOMWrapperWorld&, const UserScript&);

    WEBCORE_EXPORT const CSSParserContext& cssParserContext() const LIFETIME_BOUND;
    void invalidateCachedCSSParserContext();

    bool gotoAnchorNeededAfterStylesheetsLoad() { return m_gotoAnchorNeededAfterStylesheetsLoad; }
    void setGotoAnchorNeededAfterStylesheetsLoad(bool b) { m_gotoAnchorNeededAfterStylesheetsLoad = b; }

    void updateElementsAffectedByMediaQueries();
    WEBCORE_EXPORT void evaluateMediaQueriesAndReportChanges();

    WEBCORE_EXPORT FormController& formController();
    Vector<AtomString> formElementsState() const;
    void setStateForNewFormElements(const Vector<AtomString>&);

    inline LocalFrameView* view() const; // Defined in DocumentView.h.
    NODELETE inline Page* page() const; // Defined in DocumentPage.h.
    NODELETE WEBCORE_EXPORT RefPtr<LocalFrame> localMainFrame() const;
    NODELETE WEBCORE_EXPORT RefPtr<LocalFrame> rootFrame() const;
    const Settings& settings() const LIFETIME_BOUND { return m_settings.get(); }
    NODELETE EditingBehavior editingBehavior() const;

    NODELETE inline Quirks& quirks(); // Defined in DocumentQuirks.h
    NODELETE inline const Quirks& quirks() const; // Defined in DocumentQuirks.h
    void urlsAffectingQuirksDidChange();

    // The page's device scale factor, or 1 without a page.
    NODELETE float deviceScaleFactor() const { return m_deviceScaleFactor; }
    void updateDeviceScaleFactor();
    NODELETE float pixelSnappingScaleFactor() const;

    NODELETE WEBCORE_EXPORT bool useElevatedUserInterfaceLevel() const;
    WEBCORE_EXPORT bool useDarkAppearance(const Style::ComputedStyle*) const;
    void appearanceDidChange();
#if ENABLE(DARK_MODE_CSS)
    OptionSet<ColorScheme> resolvedColorScheme(const Style::ComputedStyle*) const;
    bool allowsColorSchemeTransformations() const { return m_allowsColorSchemeTransformations; }
#endif

    OptionSet<StyleColorOptions> styleColorOptions(const Style::ComputedStyle*, StyleColorOptionsPurpose) const;

    CompositeOperator compositeOperatorForBackgroundColor(const Color&, const RenderElement&) const;

    bool backgroundColorIsPunchedOut(const Color&, const RenderElement&) const;

    WEBCORE_EXPORT Ref<Range> createRange();

    // The last bool parameter is for ObjC bindings.
    WEBCORE_EXPORT Ref<NodeIterator> createNodeIterator(Node& root, unsigned long whatToShow = 0xFFFFFFFF, RefPtr<NodeFilter>&& = nullptr, bool = false);

    // The last bool parameter is for ObjC bindings.
    WEBCORE_EXPORT Ref<TreeWalker> createTreeWalker(Node& root, unsigned long whatToShow = 0xFFFFFFFF, RefPtr<NodeFilter>&& = nullptr, bool = false);

    // Special support for editing
    WEBCORE_EXPORT Ref<CSSStyleProperties> createCSSStyleDeclaration();
    Text& createEditingTextNode(String&&);

    enum class ResolveStyleType : bool { Normal, Rebuild };
    WEBCORE_EXPORT void resolveStyle(ResolveStyleType = ResolveStyleType::Normal);
    WEBCORE_EXPORT bool updateStyleIfNeeded();
    bool updateStyleIfNeededIgnoringPendingStylesheets();
    NODELETE bool needsStyleRecalc() const;
    unsigned lastStyleUpdateSizeForTesting() const { return m_lastStyleUpdateSizeForTesting; }
    size_t styleInvalidationTraversalCountForTesting() const { return m_styleInvalidationTraversalCountForTesting; }
    void incrementStyleInvalidationTraversalCountForTesting(size_t count) { m_styleInvalidationTraversalCountForTesting += count; }
    void resetStyleInvalidationTraversalCountForTesting() { m_styleInvalidationTraversalCountForTesting = 0; }

    enum class UpdateLayoutResult {
        NoChange,
        ChangesDone,
    };
    WEBCORE_EXPORT UpdateLayoutResult updateLayout(OptionSet<LayoutOptions> = { }, const Element* = nullptr);

    // updateLayoutIgnorePendingStylesheets() forces layout even if we are waiting for pending stylesheet loads,
    // so calling this may cause a flash of unstyled content (FOUC).
    WEBCORE_EXPORT UpdateLayoutResult updateLayoutIgnorePendingStylesheets(OptionSet<LayoutOptions> = { }, const Element* = nullptr);

    std::unique_ptr<Style::ComputedStyle> styleForElementIgnoringPendingStylesheets(Element&, const Style::ComputedStyle* parentStyle, const std::optional<Style::PseudoElementIdentifier>& = std::nullopt);

    // Returns true if page box (margin boxes and page borders) is visible.
    WEBCORE_EXPORT bool isPageBoxVisible(int pageIndex);

    // Returns the preferred page size and margins in pixels, assuming 96
    // pixels per inch. pageSize, marginTop, marginRight, marginBottom,
    // marginLeft must be initialized to the default values that are used if
    // auto is specified.
    WEBCORE_EXPORT void pageSizeAndMarginsInPixels(int pageIndex, IntSize& pageSize, int& marginTop, int& marginRight, int& marginBottom, int& marginLeft);
    // Auto sides are std::nullopt.
    RectEdges<std::optional<float>> pageMarginInPixels(int pageIndex, FloatSize pageBoxSizeInPixels);

    inline CachedResourceLoader& cachedResourceLoader(); // Defined in DocumentResourceLoader.h

    WEBCORE_EXPORT void didBecomeCurrentDocumentInFrame();
    void destroyRenderTree();
    WEBCORE_EXPORT void willBeRemovedFromFrame();

    // Override ScriptExecutionContext methods to do additional work
    WEBCORE_EXPORT bool shouldBypassMainWorldContentSecurityPolicy() const final;
    void suspendActiveDOMObjects(ReasonForSuspension) final;
    void resumeActiveDOMObjects(ReasonForSuspension) final;
    void stopActiveDOMObjects() final;
    bool isEventLoopGroupStoppedPermanently() const final;
    GraphicsClient* graphicsClient() final;

    NODELETE inline const SettingsValues& settingsValues() const final; // Defined in DocumentSettingsValues.h.

    const NetworkLoadPolicy& networkLoadPolicy() const final;

#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    void suspendDeviceMotionAndOrientationUpdates();
    void resumeDeviceMotionAndOrientationUpdates();
#else
    NODELETE void suspendDeviceMotionAndOrientationUpdates();
    NODELETE void resumeDeviceMotionAndOrientationUpdates();
#endif

    void suspendFontLoading();

    RenderView* renderView() const LIFETIME_BOUND { return m_renderView.get(); }
    const Style::ComputedStyle* initialContainingBlockStyle() const LIFETIME_BOUND { return m_initialContainingBlockStyle.get(); } // This may end up differing from renderView()->style() due to adjustments.

    const Style::ComputedStyle& initialStyle() const LIFETIME_BOUND;
    void invalidateCachedInitialStyle();

    enum class RenderTreeState : uint8_t {
        NotBuilt,
        Built,
        BeingDestroyed,
    };
    RenderTreeState renderTreeState() const { return m_renderTreeState; }

    WEBCORE_EXPORT bool canEverRender() const;

    void updateRenderTree(std::unique_ptr<Style::Update> styleUpdate);

    bool updateLayoutIfDimensionsOutOfDate(Element&, OptionSet<DimensionsCheck> = { DimensionsCheck::Width, DimensionsCheck::Height }, OptionSet<LayoutOptions> = { });

    inline AXObjectCache* existingAXObjectCache() const;
    WEBCORE_EXPORT AXObjectCache* axObjectCache() const;
    void clearAXObjectCache();

    NODELETE WEBCORE_EXPORT std::optional<PageIdentifier> pageID() const;
    std::optional<FrameIdentifier> frameID() const { return m_frameIdentifier; }

    // to get visually ordered hebrew and arabic pages right
    void setVisuallyOrdered();
    bool visuallyOrdered() const { return m_visuallyOrdered; }

    NODELETE WEBCORE_EXPORT DocumentLoader* loader() const;

    WEBCORE_EXPORT ExceptionOr<RefPtr<WindowProxy>> openForBindings(LocalDOMWindow& activeWindow, LocalDOMWindow& firstDOMWindow, const String& url, const AtomString& name, const String& features);
    WEBCORE_EXPORT ExceptionOr<Document&> openForBindings(Document* entryDocument, const String&, const String&);

    // FIXME: We should rename this at some point and give back the name 'open' to the HTML specified ones.
    WEBCORE_EXPORT ExceptionOr<void> open(Document* entryDocument = nullptr);
    void implicitOpen();

    WEBCORE_EXPORT ExceptionOr<void> closeForBindings();

    // FIXME: We should rename this at some point and give back the name 'close' to the HTML specified one.
    WEBCORE_EXPORT void close();
    // In some situations (see the code), we ignore document.close().
    // explicitClose() bypass these checks and actually tries to close the
    // input stream.
    void explicitClose();
    // implicitClose() actually does the work of closing the input stream.
    void implicitClose();

    void cancelParsing();

    ExceptionOr<void> write(Document* entryDocument, SegmentedString&&);
    ExceptionOr<void> write(Document* entryDocument, FixedVector<Variant<Ref<TrustedHTML>, String>>&&);
    ExceptionOr<void> writeln(Document* entryDocument, FixedVector<Variant<Ref<TrustedHTML>, String>>&&);
    WEBCORE_EXPORT ExceptionOr<void> write(Document* entryDocument, FixedVector<String>&&);
    WEBCORE_EXPORT ExceptionOr<void> writeln(Document* entryDocument, FixedVector<String>&&);

    bool wellFormed() const { return m_wellFormed; }

    NODELETE const URL& url() const LIFETIME_BOUND final { return m_url; }
    WEBCORE_EXPORT void setURL(URL&&);
    WEBCORE_EXPORT const URL& urlForBindings();

    URL adjustedURL() const;
    ConsistentQueryParameterFilteringLevel consistentQueryParameterFilteringLevelForBindings();

    const URL& creationURL() const LIFETIME_BOUND { return m_creationURL; }

    // To understand how these concepts relate to one another, please see the
    // comments surrounding their declaration.
    const URL& baseURL() const LIFETIME_BOUND { return m_baseURL; }
    void setBaseURLOverride(const URL&);
    const URL& baseElementURL() const LIFETIME_BOUND { return m_baseElementURL; }
    const AtomString& baseTarget() const LIFETIME_BOUND { return m_baseTarget; }
    NODELETE HTMLBaseElement* firstBaseElement() const;
    void processBaseElement();

    // https://wicg.github.io/nav-speculation/speculation-rules.html#consider-speculation
    void considerSpeculationRules();
    void processSpeculationRules();
    NODELETE SpeculationRules& speculationRules() const;

    NODELETE URL baseURLForComplete(const URL& baseURLOverride) const;
    WEBCORE_EXPORT URL parseURL(const String&) const final;
    WEBCORE_EXPORT URL encodingParseURL(const String&) const final;
    URL encodingParseURL(const String&, const URL& baseURLOverride) const;

    inline bool shouldMaskURLForBindings(const URL&) const;
    inline const URL& maskedURLForBindingsIfNeeded(const URL&) const;
    NODELETE static StaticStringImpl& maskedURLStringForBindings();
    static const URL& maskedURLForBindings();

    WEBCORE_EXPORT String userAgent(const URL&) const final;
    String navigatorPlatform() const final;

    void disableEval(const String& errorMessage) final;
    void disableWebAssembly(const String& errorMessage) final;
    void setTrustedTypesEnforcement(JSC::TrustedTypesEnforcement) final;

    bool requiresTrustedTypes() const { return m_requiresTrustedTypes && !shouldBypassMainWorldContentSecurityPolicy(); }

    IDBClient::IDBConnectionProxy* idbConnectionProxy() final;
    StorageConnection* storageConnection();
    NODELETE SocketProvider* socketProvider() final;
    RefPtr<RTCDataChannelRemoteHandlerConnection> createRTCDataChannelRemoteHandlerConnection() final;

#if ENABLE(WEB_RTC)
    RTCNetworkManager* rtcNetworkManager() LIFETIME_BOUND { return m_rtcNetworkManager.get(); }
    WEBCORE_EXPORT void setRTCNetworkManager(Ref<RTCNetworkManager>&&);
    void startGatheringRTCLogs(Function<void(String&& logType, String&& logMessage, String&& logLevel, RefPtr<RTCPeerConnection>&&)>&&);
    void stopGatheringRTCLogs();
#endif

    CanNavigateState canNavigate(Frame* targetFrame, const URL& destinationURL = URL());

    bool usesStyleBasedEditability() const;
    NODELETE void setHasElementUsingStyleBasedEditability();
    
    virtual Ref<DocumentParser> createParser();
    DocumentParser* parser() const LIFETIME_BOUND { return m_parser.get(); }
    ScriptableDocumentParser* scriptableDocumentParser() const;
    HTMLDocumentParser* htmlDocumentParser() const;

    NODELETE WEBCORE_EXPORT bool printing() const;

    bool paginatedForScreen() const { return m_paginatedForScreen; }
    void setPaginatedForScreen(bool p) { m_paginatedForScreen = p; }
    
    bool paginated() const { return printing() || paginatedForScreen(); }

    void setCompatibilityMode(DocumentCompatibilityMode);
    void lockCompatibilityMode() { m_compatibilityModeLocked = true; }
    static constexpr ptrdiff_t compatibilityModeMemoryOffset() { return OBJECT_OFFSETOF(Document, m_compatibilityMode); }

    WEBCORE_EXPORT String compatMode() const;

    bool inQuirksMode() const { return m_compatibilityMode == DocumentCompatibilityMode::QuirksMode; }
    bool inLimitedQuirksMode() const { return m_compatibilityMode == DocumentCompatibilityMode::LimitedQuirksMode; }
    bool inNoQuirksMode() const { return m_compatibilityMode == DocumentCompatibilityMode::NoQuirksMode; }
    DocumentCompatibilityMode compatibilityMode() const { return m_compatibilityMode; }

    void setReadyState(ReadyState);
    void setParsing(bool);
    bool parsing() const { return m_bParsing; }

    NODELETE bool shouldScheduleLayout() const;
    NODELETE bool isLayoutPending() const;
#if !LOG_DISABLED
    Seconds timeSinceDocumentCreation() const { return MonotonicTime::now() - m_documentCreationTime; };
#endif

    const Color& themeColor();

    Color linkColor(const Style::ComputedStyle&, StyleColorOptionsPurpose) const;
    Color visitedLinkColor(const Style::ComputedStyle&, StyleColorOptionsPurpose) const;
    Color activeLinkColor(const Style::ComputedStyle&, StyleColorOptionsPurpose) const;
    void setLinkColor(const Color& c) { m_linkColor = c; }
    void setVisitedLinkColor(const Color& c) { m_visitedLinkColor = c; }
    void setActiveLinkColor(const Color& c) { m_activeLinkColor = c; }
    void resetLinkColor();
    void resetVisitedLinkColor();
    void resetActiveLinkColor();
    VisitedLinkState* visitedLinkStateIfExists() const LIFETIME_BOUND { return m_visitedLinkState.get(); }
    inline VisitedLinkState& visitedLinkState() const;

    MouseEventWithHitTestResults prepareMouseEvent(const HitTestRequest&, const DoublePoint&, const PlatformMouseEvent&, HoverFollowsMouseCapture = HoverFollowsMouseCapture::No);
    // Returns whether focus was blocked. A true value does not necessarily mean the element was focused.
    // The element could have already been focused or may not be focusable (e.g. <input disabled>).
    WEBCORE_EXPORT bool setFocusedElement(Element*, const FocusOptions& = { });
    Element* focusedElement() const LIFETIME_BOUND { return m_focusedElement.get(); }
    inline bool wasLastFocusByClick() const;
    void setLatestFocusTrigger(FocusTrigger trigger) { m_latestFocusTrigger = trigger; }
    UserActionElementSet& userActionElements() LIFETIME_BOUND  { return m_userActionElements; }
    const UserActionElementSet& userActionElements() const LIFETIME_BOUND { return m_userActionElements; }

    void setFocusNavigationStartingNode(Node*);
    Element* focusNavigationStartingNode(FocusDirection) const;

    void didRejectSyncXHRDuringPageDismissal();
    NODELETE bool shouldIgnoreSyncXHRs() const;

    enum class NodeRemoval : bool { Node, ChildrenOfNode };
    void adjustFocusedNodeOnNodeRemoval(Node&, NodeRemoval = NodeRemoval::Node);
    void adjustFocusNavigationNodeOnNodeRemoval(Node&, NodeRemoval = NodeRemoval::Node);

    void appendAutofocusCandidate(Element&);
    void clearAutofocusCandidates();
    void flushAutofocusCandidates();

    void reveal();
    bool hasBeenRevealed() const { return m_hasBeenRevealed; }

    void hoveredElementDidDetach(Element&);
    void elementInActiveChainDidDetach(Element&);

    Element* hoveredElement() const LIFETIME_BOUND { return m_hoveredElement.get(); }
    Element* activatedElement() const LIFETIME_BOUND { return m_activeElement.get(); }

    enum class CaptureChange : bool { No, Yes };
    void updateHoverActiveState(const HitTestRequest&, Element*, CaptureChange = CaptureChange::No);

    // Updates for :target (CSS3 selector).
    void setCSSTarget(Element*);
    inline Element* cssTarget() const; // Defined in ElementInlines.h.

    WEBCORE_EXPORT void scheduleFullStyleRebuild();
    WEBCORE_EXPORT void updateStyleAfterChangeInEnvironment();
    void scheduleStyleRecalc();
    void unscheduleStyleRecalc();
    NODELETE bool hasPendingStyleRecalc() const;
    NODELETE bool hasPendingFullStyleRebuild() const;

    void registerNodeListForInvalidation(LiveNodeList&);
    void unregisterNodeListForInvalidation(LiveNodeList&);
    WEBCORE_EXPORT void registerCollection(HTMLCollection&);
    WEBCORE_EXPORT void unregisterCollection(HTMLCollection&);
    // A list or collection died with a valid cache; the GC already cleared its weak-set entries.
    void nodeListOrCollectionWithValidCacheDied(NodeListInvalidationType type)
    {
        ASSERT(m_nodeListAndCollectionCounts[static_cast<unsigned>(type)]);
        m_nodeListAndCollectionCounts[static_cast<unsigned>(type)]--;
    }
    NODELETE void collectionCachedIdNameMap(const HTMLCollection&);
    NODELETE void collectionWillClearIdNameMap(const HTMLCollection&);
    NODELETE bool shouldInvalidateNodeListAndCollectionCaches() const;
    NODELETE bool shouldInvalidateNodeListAndCollectionCachesForAttribute(const QualifiedName& attrName) const;

    template <typename InvalidationFunction>
    void invalidateNodeListAndCollectionCaches(InvalidationFunction);

    void attachNodeIterator(NodeIterator&);
    void detachNodeIterator(NodeIterator&);
    inline bool hasNodeIterators() const;
    void moveNodeIteratorsToNewDocument(Node&, Document&);

    void attachRange(Range&);
    void detachRange(Range&);
    bool hasRanges() { return !m_ranges.isEmptyIgnoringNullReferences(); }

    void updateRangesAfterChildrenChanged(ContainerNode&);
    // nodeChildrenWillBeRemoved is used when removing all node children at once.
    void nodeChildrenWillBeRemoved(ContainerNode&);
    // nodeWillBeRemoved is only safe when removing one node at a time.
    void nodeWillBeRemoved(Node&);
    void nodeWillBeMoved(Node&);
    void parentlessNodeMovedToNewDocument(Node&);

    NODELETE bool canAcceptChild(const Node& newChild, const Node* refChild, AcceptChildOperation) const;

    void textInserted(Node&, unsigned offset, unsigned length);
    void textRemoved(Node&, unsigned offset, unsigned length);
    void textNodesMerged(Text& oldNode, unsigned offset);
    void textNodeSplit(Text& oldNode);

    void createDOMWindow();
    void takeDOMWindowFrom(Document&);

    LocalDOMWindow* window() const LIFETIME_BOUND { return m_domWindow.get(); }

    // In DOM Level 2, the Document's LocalDOMWindow is called the defaultView.
    NODELETE WEBCORE_EXPORT WindowProxy* windowProxy() const;

    inline bool hasBrowsingContext() const; // Defined in DocumentInlines.h.

    NODELETE Document& contextDocument() const;
    
    OptionSet<ParserContentPolicy> parserContentPolicy() const { return m_parserContentPolicy; }
    void setParserContentPolicy(OptionSet<ParserContentPolicy> policy) { m_parserContentPolicy = policy; }

    // Helper functions for forwarding LocalDOMWindow event related tasks to the LocalDOMWindow if it exists.
    void setWindowAttributeEventListener(const AtomString& eventType, const QualifiedName& attributeName, const AtomString& value, DOMWrapperWorld&);
    WEBCORE_EXPORT void dispatchWindowEvent(Event&, EventTarget* = nullptr);
    void dispatchWindowLoadEvent();

    void whenWindowLoadEventOrDestroyed(CompletionHandler<void()>&&);

    WEBCORE_EXPORT ExceptionOr<Ref<Event>> createEvent(const String& eventType);

    // keep track of what types of event listeners are registered, so we don't
    // dispatch events unnecessarily
    // FIXME: Consider using OptionSet.
    enum class ListenerType : uint16_t {
        DOMSubtreeModified = 1 << 0,
        DOMNodeInserted = 1 << 1,
        DOMNodeRemoved = 1 << 2,
        DOMNodeRemovedFromDocument = 1 << 3,
        DOMNodeInsertedIntoDocument = 1 << 4,
        DOMCharacterDataModified = 1 << 5,
        Scroll = 1 << 6,
        ForceWillBegin = 1 << 7,
        ForceChanged = 1 << 8,
        ForceDown = 1 << 9,
        ForceUp = 1 << 10,
        FocusIn = 1 << 11,
        FocusOut = 1 << 12,
        CSSAnimation = 1 << 13,
    };

    bool hasListenerType(ListenerType listenerType) const { return m_listenerTypes.contains(listenerType); }
    bool hasAnyListenerOfType(OptionSet<ListenerType> listenerTypes) const { return m_listenerTypes.containsAny(listenerTypes); }
    NODELETE bool hasListenerTypeForEventType(PlatformEventType) const;
    void addListenerTypeIfNeeded(const AtomString& eventType);

    enum class IsCapture : bool { No, Yes };

    struct EventListenerCounts {
        uint16_t capturing { 0 };
        uint16_t bubbling { 0 };

        bool hasAny() const { return capturing || bubbling; }
        bool hasCapturing() const { return capturing; }
    };

    void didAddEventListenersOfType(const AtomString&, IsCapture, uint16_t count = 1);
    NODELETE void didRemoveEventListenersOfType(const AtomString&, IsCapture, uint16_t count = 1);
    bool hasNodeWithEventListeners() const { return !m_eventListenerCounts.isEmpty(); }
    EventListenerCounts eventListenerCountsOfType(const AtomString& type) const { return m_eventListenerCounts.inlineGet(type); }

    bool hasConnectedPluginElements() { return m_connectedPluginElementCount; }
    void didConnectPluginElement() { ++m_connectedPluginElementCount; }
    void didDisconnectPluginElement() { ASSERT(m_connectedPluginElementCount); --m_connectedPluginElementCount; }

    bool hasMutationObserversOfType(MutationObserverOptionType type) const { return m_mutationObserverTypes.containsAny(type); }
    bool hasMutationObservers() const { return !m_mutationObserverTypes.isEmpty(); }
    void addMutationObserverTypes(MutationObserverOptions types) { m_mutationObserverTypes.add(types); }

    // Handles an HTTP header equivalent set by a meta tag using <meta http-equiv="..." content="...">. This is called
    // when a meta tag is encountered during document parsing, and also when a script dynamically changes or adds a meta
    // tag. This enables scripts to use meta tags to perform refreshes and set expiry dates in addition to them being
    // specified in an HTML file.
    void processMetaHttpEquiv(const String& equiv, const AtomString& content, bool isInDocumentHead);

#if PLATFORM(IOS_FAMILY)
    void processFormatDetection(const String&);

    // Called when <meta name="apple-mobile-web-app-orientations"> changes.
    void processWebAppOrientations();
#endif

#if ENABLE(CONTENT_CHANGE_OBSERVER)
    ContentChangeObserver* contentChangeObserverIfExists() LIFETIME_BOUND { return m_contentChangeObserver.get(); }
    WEBCORE_EXPORT ContentChangeObserver& contentChangeObserver();

    DOMTimerHoldingTank* domTimerHoldingTankIfExists() LIFETIME_BOUND { return m_domTimerHoldingTank.get(); }
    DOMTimerHoldingTank& domTimerHoldingTank();
#endif
    void processViewport(const String& features, ViewportArguments::Type origin);
    WEBCORE_EXPORT bool isViewportDocument() const;
    void processDisabledAdaptations(const String& adaptations);
    void updateViewportArguments();
#if PLATFORM(IOS_FAMILY)
    void updateViewportDefaultConfiguration();
#endif
    void processReferrerPolicy(const String& policy, ReferrerPolicySource);

    void metaElementThemeColorChanged(HTMLMetaElement&);

#if ENABLE(DARK_MODE_CSS)
    void processColorScheme(const String& colorScheme);
    void metaElementColorSchemeChanged();
#endif

    void metaElementTextScaleChanged();
    NODELETE WEBCORE_EXPORT TextScaleMeta textScaleMeta() const;
    float textScaleFactor() const;
    bool textAutosizingEnabled() const;

#if ENABLE(APPLICATION_MANIFEST)
    void processApplicationManifest(const ApplicationManifest&);
#endif

    // Returns the owning element in the parent document.
    // Returns nullptr if this is the top level document.
    NODELETE WEBCORE_EXPORT HTMLFrameOwnerElement* ownerElement() const;
    WEBCORE_EXPORT std::optional<OwnerPermissionsPolicyData> ownerPermissionsPolicy() const;

    // Used by DOM bindings; no direction known.
    const String& title() const LIFETIME_BOUND { return m_title.string; }
    WEBCORE_EXPORT void setTitle(String&&);
    const StringWithDirection& titleWithDirection() const LIFETIME_BOUND { return m_title; }

    WEBCORE_EXPORT const AtomString& dir() const;
    WEBCORE_EXPORT void setDir(const AtomString&);

    void titleElementAdded(Element& titleElement);
    void titleElementRemoved(Element& titleElement);
    void titleElementTextChanged(Element& titleElement);

    WEBCORE_EXPORT ExceptionOr<String> cookie();
    WEBCORE_EXPORT ExceptionOr<void> setCookie(const String&);

    WEBCORE_EXPORT String referrer();
    String referrerForBindings();

    WEBCORE_EXPORT String domain() const;
    ExceptionOr<void> setDomain(const String& newDomain);

    NODELETE void overrideLastModified(const std::optional<WallTime>&);
    WEBCORE_EXPORT String lastModified() const;

    // The cookieURL is used to query the cookie database for this document's
    // cookies. For example, if the cookie URL is http://example.com, we'll
    // use the non-Secure cookies for example.com when computing
    // document.cookie.
    //
    // Q: How is the cookieURL different from the document's URL?
    // A: The two URLs are the same almost all the time.  However, if one
    //    document inherits the security context of another document, it
    //    inherits its cookieURL but not its URL.
    //
    const URL& cookieURL() const LIFETIME_BOUND final { return m_cookieURL; }
    void setCookieURL(const URL&);

    // The firstPartyForCookies is used to compute whether this document
    // appears in a "third-party" context for the purpose of third-party
    // cookie blocking.  The document is in a third-party context if the
    // cookieURL and the firstPartyForCookies are from different hosts.
    //
    // Note: Some ports (including possibly Apple's) only consider the
    //       document in a third-party context if the cookieURL and the
    //       firstPartyForCookies have a different registry-controlled
    //       domain.
    //
    const URL& firstPartyForCookies() const LIFETIME_BOUND { return m_firstPartyForCookies; }
    void setFirstPartyForCookies(const URL&);
    std::optional<bool> cachedCookiesEnabled() const { return m_cachedCookiesEnabled; }
    void setCachedCookiesEnabled(bool enabled) { m_cachedCookiesEnabled = enabled; }
    WEBCORE_EXPORT void updateCachedCookiesEnabled();

    WEBCORE_EXPORT bool isFullyActive() const;

    // https://html.spec.whatwg.org/multipage/interaction.html#fully-active-descendant-of-a-top-level-traversable-with-user-attention
    bool isFullyActiveAndHasUserAttention() const;

    // https://w3c.github.io/webappsec-credential-management/#same-origin-with-its-ancestors
    bool isSameOriginWithAncestors() const;

    // The full URL corresponding to the "site for cookies" in the Same-Site Cookies spec.,
    // <https://tools.ietf.org/html/draft-ietf-httpbis-cookie-same-site-00>. It is either
    // the URL of the top-level document or the null URL depending on whether the registrable
    // domain of this document's URL matches the registrable domain of its parent's/opener's
    // URL. For the top-level document, it is set to the document's URL.
    const URL& siteForCookies() const LIFETIME_BOUND { return m_siteForCookies; }
    void setSiteForCookies(const URL& url) { m_siteForCookies = url; }
    bool isSameSiteForCookies(const URL&) const;

    // This is the "HTML body element" as defined by CSSOM View spec, the first body child of the
    // document element. See http://dev.w3.org/csswg/cssom-view/#the-html-body-element.
    NODELETE WEBCORE_EXPORT HTMLBodyElement* body() const;

    // This is the "body element" as defined by HTML5, the first body or frameset child of the
    // document element. See https://html.spec.whatwg.org/multipage/dom.html#the-body-element-2.
    NODELETE WEBCORE_EXPORT HTMLElement* bodyOrFrameset() const;
    WEBCORE_EXPORT ExceptionOr<void> setBodyOrFrameset(RefPtr<HTMLElement>&&);

    Location* location() const;

    NODELETE WEBCORE_EXPORT HTMLHeadElement* head();

    inline const DocumentMarkerController* markersIfExists() const LIFETIME_BOUND { return m_markers.get(); }
    inline DocumentMarkerController* markersIfExists() LIFETIME_BOUND { return m_markers.get(); }
    inline DocumentMarkerController& markers(); // Defined in DocumentMarkers.h.
    inline const DocumentMarkerController& markers() const; // Defined in DocumentMarkers.h.

    WEBCORE_EXPORT ExceptionOr<bool> execCommand(const String& command, bool userInterface = false, const Variant<String, Ref<TrustedHTML>>& value = String());
    WEBCORE_EXPORT ExceptionOr<bool> queryCommandEnabled(const String& command);
    WEBCORE_EXPORT ExceptionOr<bool> queryCommandIndeterm(const String& command);
    WEBCORE_EXPORT ExceptionOr<bool> queryCommandState(const String& command);
    WEBCORE_EXPORT ExceptionOr<bool> queryCommandSupported(const String& command);
    WEBCORE_EXPORT ExceptionOr<String> queryCommandValue(const String& command);

    UndoManager& undoManager() const;

    // designMode support
    enum class DesignMode : bool { Off, On };
    bool inDesignMode() const { return m_designMode == DesignMode::On; }
    NODELETE WEBCORE_EXPORT String designMode() const;
    WEBCORE_EXPORT void setDesignMode(const String&);

    NODELETE WEBCORE_EXPORT Document* parentDocument() const;

    WEBCORE_EXPORT Document* mainFrameDocument() const;
    bool isTopDocument() const { return mainFrameDocument() == this; }

    RefPtr<Document> sameOriginTopLevelTraversable() const;

    ScriptRunner* scriptRunnerIfExists() LIFETIME_BOUND { return m_scriptRunner.get(); }
    inline ScriptRunner& scriptRunner();
    inline ScriptModuleLoader& moduleLoader();

    Element* currentScript() const { return !m_currentScriptStack.isEmpty() ? m_currentScriptStack.last().get() : nullptr; }
    void pushCurrentScript(Element*);
    void popCurrentScript();

    NODELETE bool shouldDeferAsynchronousScriptsUntilParsingFinishes() const;

    bool supportsPaintTiming() const;
    NODELETE bool supportsLargestContentfulPaint() const;

#if ENABLE(XSLT)
    void scheduleToApplyXSLTransforms();
    void applyPendingXSLTransformsNowIfScheduled();
    void logXSLTDeprecationWarningIfNeeded();
    RefPtr<Document> transformSourceDocument() { return m_transformSourceDocument.get(); }
    void setTransformSourceDocument(Document* document) { m_transformSourceDocument.set(*this, document); }

    void setTransformSource(std::unique_ptr<TransformSource>);
    TransformSource* transformSource() const LIFETIME_BOUND { return m_transformSource.get(); }
#endif

    void logXMLExternalEntityDeprecationWarningIfNeeded();

    void incDOMTreeVersion() { m_domTreeVersion = ++s_globalTreeVersion; }
    uint64_t domTreeVersion() const { return m_domTreeVersion; }

    void incRenderTreeVersion() { ++m_renderTreeVersion; }
    uint64_t renderTreeVersion() const { return m_renderTreeVersion; }

    WEBCORE_EXPORT String originIdentifierForPasteboard() const;

    // XPathEvaluator methods
    WEBCORE_EXPORT ExceptionOr<Ref<XPathExpression>> createExpression(const String& expression, RefPtr<XPathNSResolver>&&);
    WEBCORE_EXPORT Ref<XPathNSResolver> createNSResolver(Node& nodeResolver);
    WEBCORE_EXPORT ExceptionOr<Ref<XPathResult>> evaluate(const String& expression, Node& contextNode, RefPtr<XPathNSResolver>&&, unsigned short type, XPathResult*);
    static void createNSResolverForBindings(Node&) { } // Legacy.

    bool hasNodesWithMissingStyle() const { return m_hasNodesWithMissingStyle; }
    void setHasNodesWithMissingStyle() { m_hasNodesWithMissingStyle = true; }

    // Extension for manipulating canvas drawing contexts for use in CSS
    std::optional<RenderingContext> getCSSCanvasContext(const String& type, const String& name, int width, int height);
    HTMLCanvasElement& getCSSCanvasElement(const String& name);
    NODELETE String nameForCSSCanvasElement(const HTMLCanvasElement&) const;

    WEBCORE_EXPORT void postTask(Task&&) final; // Executes the task on context's thread asynchronously.

    WEBCORE_EXPORT EventLoopTaskGroup& eventLoop() final;
    WindowEventLoop& windowEventLoop();

    ScriptedAnimationController* scriptedAnimationController() LIFETIME_BOUND { return m_scriptedAnimationController.get(); }
    void suspendScriptedAnimationControllerCallbacks();
    void resumeScriptedAnimationControllerCallbacks();

    void serviceRequestAnimationFrameCallbacks();
    void serviceRequestVideoFrameCallbacks();

    void serviceCaretAnimation();

    void windowScreenDidChange(PlatformDisplayID);
    void screenPropertiesDidChange(PlatformDisplayID);

    void finishedParsing();

    void queueCompressionDictionaryLoad(Function<void()>&&);

    enum BackForwardCacheState : uint8_t { NotInBackForwardCache, AboutToEnterBackForwardCache, InBackForwardCache };

    BackForwardCacheState backForwardCacheState() const { return m_backForwardCacheState; }
    void setBackForwardCacheState(BackForwardCacheState);

    void registerForDocumentSuspensionCallbacks(Element&);
    void unregisterForDocumentSuspensionCallbacks(Element&);

    void documentWillBecomeInactive();
    void suspend(ReasonForSuspension);
    void resume(ReasonForSuspension);

#if ENABLE(VIDEO)
    void registerMediaElement(HTMLMediaElement&);
    void unregisterMediaElement(HTMLMediaElement&);
#endif

    NODELETE bool requiresUserGestureForAudioPlayback() const;
    NODELETE bool requiresUserGestureForVideoPlayback() const;
    NODELETE bool mediaDataLoadsAutomatically() const;

    void privateBrowsingStateDidChange(PAL::SessionID);

    NODELETE void storageBlockingStateDidChange();

#if ENABLE(VIDEO)
    void registerForCaptionPreferencesChangedCallbacks(HTMLMediaElement&);
    void unregisterForCaptionPreferencesChangedCallbacks(HTMLMediaElement&);
    void captionPreferencesChanged();
    NODELETE void setMediaElementShowingTextTrack(const HTMLMediaElement&);
    NODELETE void clearMediaElementShowingTextTrack();
    void updateTextTrackRepresentationImageIfNeeded();
    WEBCORE_EXPORT void shouldSuppressHDRDidChange();
#endif

    void registerForVisibilityStateChangedCallbacks(VisibilityChangeClient&);
    void unregisterForVisibilityStateChangedCallbacks(VisibilityChangeClient&);

    NODELETE WEBCORE_EXPORT void setShouldCreateRenderers(bool);
    bool shouldCreateRenderers() const { return m_createRenderers; }

    void setDecoder(RefPtr<TextResourceDecoder>&&);
    TextResourceDecoder* decoder() const LIFETIME_BOUND { return m_decoder.get(); }

    WEBCORE_EXPORT String displayStringModifiedByEncoding(const String&) const;

    void scheduleDeferredAXObjectCacheUpdate();
    WEBCORE_EXPORT void flushDeferredAXObjectCacheUpdate();

    void updateAccessibilityObjectRegions();
    void updateEventRegions();
#if ENABLE(ADAPTIVE_DARK_MODE)
    void updateAXCustomColorModeTextBackdrops();
#endif

#if PLATFORM(IOS_FAMILY)
    void invalidateRenderingDependentRegions();
#else
    NODELETE void invalidateRenderingDependentRegions();
#endif
    void invalidateEventRegionsForFrame(HTMLFrameOwnerElement&);

    void invalidateEventListenerRegions();

    void removeAllEventListeners() final;

    SVGDocumentExtensions* svgExtensionsIfExists() LIFETIME_BOUND { return m_svgExtensions.get(); }
    WEBCORE_EXPORT SVGDocumentExtensions& svgExtensions();

    void initSecurityContext(RefPtr<SecurityOriginPolicy>&& = nullptr);
    void initContentSecurityPolicy();

    void inheritPolicyContainerFrom(const PolicyContainer&) final;

    WEBCORE_EXPORT void updateURLForPushOrReplaceState(const URL&);
    void statePopped(Ref<SerializedScriptValue>&&);

    bool processingLoadEvent() const { return m_processingLoadEvent; }
    bool loadEventFinished() const { return m_loadEventFinished; }

    bool isContextThread() const final;
    WEBCORE_EXPORT bool isSecureContext() const final;
    bool crossOriginIsolated() const final;
    bool isInCrossOriginIsolatedAgentCluster() const;
    bool originAgentCluster() const;
    String agentClusterID() const final;
    bool isJSExecutionForbidden() const final { return false; }

    void queueTaskToDispatchEventOnWindow(LocalDOMWindow&, TaskSource, Ref<Event>&&);
    inline bool shouldDeferLifecycleEventForDebugger(const Event&) const;
    void queueTaskToDispatchDeferredLifecycleEvent(Node&, Function<void(Node&)>&&);
    void dispatchPageshowEvent(PageshowEventPersistence);
    void dispatchPagehideEvent(PageshowEventPersistence);
    // With proceedWithNavigation, a view transition is captured in a later rendering update, and the
    // navigation proceeds once it has been. Without it, no view transition is started.
    WEBCORE_EXPORT void dispatchPageswapEvent(CanTriggerCrossDocumentViewTransition, RefPtr<NavigationActivation>&&, CompletionHandler<void()>&& proceedWithNavigation = { });
    void transferViewTransitionParams(Document&);
    WEBCORE_EXPORT void enqueueSecurityPolicyViolationEvent(SecurityPolicyViolationEventInit&&);
    void enqueueHashchangeEvent(const String& oldURL, const String& newURL);
    void dispatchPopstateEvent(RefPtr<SerializedScriptValue>&& stateObject);

    class SkipTransition { };
    Variant<SkipTransition, Vector<AtomString>> resolveViewTransitionRule();

    WEBCORE_EXPORT void addMediaCanStartListener(MediaCanStartListener&);
    WEBCORE_EXPORT void removeMediaCanStartListener(MediaCanStartListener&);
    MediaCanStartListener* takeAnyMediaCanStartListener();

    using DisplayChangedObserver = WTF::Observer<void(PlatformDisplayID)>;
    void addDisplayChangedObserver(const DisplayChangedObserver&);

    using ScreenPropertiesChangedObserver = WTF::Observer<void(PlatformDisplayID)>;
    WEBCORE_EXPORT void addScreenPropertiesChangedObserver(const ScreenPropertiesChangedObserver&);

#if HAVE(SPATIAL_TRACKING_LABEL)
    String defaultSpatialTrackingLabel() const;
    void defaultSpatialTrackingLabelChanged(const String&);

    using DefaultSpatialTrackingLabelChangedObserver = WTF::Observer<void(const String&)>;
    void addDefaultSpatialTrackingLabelChangedObserver(const DefaultSpatialTrackingLabelChangedObserver&);
#endif

#if ENABLE(FULLSCREEN_API)
    DocumentFullscreen* fullscreenIfExists() LIFETIME_BOUND { return m_fullscreen.get(); }
    const DocumentFullscreen* fullscreenIfExists() const LIFETIME_BOUND { return m_fullscreen.get(); }
    WEBCORE_EXPORT DocumentFullscreen& fullscreen();
    WEBCORE_EXPORT const DocumentFullscreen& fullscreen() const;
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    DocumentImmersive* immersiveIfExists() LIFETIME_BOUND { return m_immersive.get(); }
    const DocumentImmersive* immersiveIfExists() const LIFETIME_BOUND { return m_immersive.get(); }
    NODELETE WEBCORE_EXPORT DocumentImmersive& immersive();
    NODELETE WEBCORE_EXPORT const DocumentImmersive& immersive() const;
#endif

#if ENABLE(POINTER_LOCK)
    WEBCORE_EXPORT void exitPointerLock();
#endif

    OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections() const final;

    std::optional<uint64_t> noiseInjectionHashSalt() const final;
    OptionSet<NoiseInjectionPolicy> noiseInjectionPolicies() const final;

    // Used to allow element that loads data without going through a FrameLoader to delay the 'load' event.
    void incrementLoadEventDelayCount() { ++m_loadEventDelayCount; }
    void decrementLoadEventDelayCount();
    bool isDelayingLoadEvent() const { return m_loadEventDelayCount; }
    WEBCORE_EXPORT void checkCompleted();
    WEBCORE_EXPORT void checkLoadComplete();

#if ENABLE(IOS_TOUCH_EVENTS)
// FIXME: Properly support using WKA in modules.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnon-modular-include-in-module"
#include <WebKitAdditions/DocumentIOS.h>
#pragma clang diagnostic pop
#endif

#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    NODELETE DeviceMotionController& deviceMotionController() const;
    WEBCORE_EXPORT void simulateDeviceMotionChange(double xAcceleration, double yAcceleration, double zAcceleration, double xAccelerationIncludingGravity, double yAccelerationIncludingGravity, double zAccelerationIncludingGravity, double xRotationRate, double yRotationRate, double zRotationRate);

    NODELETE DeviceOrientationController& deviceOrientationController() const;
    WEBCORE_EXPORT void simulateDeviceOrientationChange(double alpha, double beta, double gamma);
#endif

    WEBCORE_EXPORT double monotonicTimestamp() const;
    const DocumentEventTiming& eventTiming() const LIFETIME_BOUND { return m_eventTiming; }

    LargestContentfulPaintData& largestContentfulPaintData() const;
    void didLoadImage(Element&, CachedImage*) const;
    void didPaintImage(Element&, CachedImage*, FloatRect localRect) const;
    void didPaintText(const RenderBlockFlow&, FloatRect localRect, bool isOnlyTextBoxForElement) const;

    unsigned requestAnimationFrame(Ref<RequestAnimationFrameCallback>&&);
    void cancelAnimationFrame(unsigned id);

    unsigned requestIdleCallback(Ref<IdleRequestCallback>&&, Seconds timeout);
    void cancelIdleCallback(unsigned id);
    NODELETE bool hasPendingIdleCallback() const;
    IdleCallbackController* idleCallbackController() const LIFETIME_BOUND { return m_idleCallbackController.get(); }

    NODELETE EventTarget* errorEventTarget() final;
    void logExceptionToConsole(const String& errorMessage, const String& sourceURL, int lineNumber, int columnNumber, RefPtr<Inspector::ScriptCallStack>&&) final;

    WEBCORE_EXPORT void didAddWheelEventHandler(Node&);
    WEBCORE_EXPORT void didRemoveWheelEventHandler(Node&, EventHandlerRemoval = EventHandlerRemoval::One);

    void didAddOrRemoveMouseEventHandler(Node&);

    MonotonicTime lastHandledUserGestureTimestamp() const { return m_lastHandledUserGestureTimestamp; }
    bool hasHadUserInteraction() const { return static_cast<bool>(m_lastHandledUserGestureTimestamp); }
    bool mainFrameDocumentHasHadUserInteraction() const;
    WEBCORE_EXPORT void updateLastHandledUserGestureTimestamp(MonotonicTime);
    bool processingUserGestureForMedia() const;

    // Identifies which branch of processingUserGestureForMedia() authorizes media playback.
    enum class MediaGestureReason : uint8_t { None, ActiveToken, TransientActivation, MediaFinishedGrace, InheritsFromDocumentSetting, InheritedUserGesturesQuirk };
    MediaGestureReason mediaUserGestureReason() const;

    bool hasRecentUserInteractionForNavigationFromJS() const;
    void userActivatedMediaFinishedPlaying() { m_userActivatedMediaFinishedPlayingTimestamp = MonotonicTime::now(); }
    void updateMostRecentAudiblePlaybackEndedTime() { m_mostRecentAudiblePlaybackEndedTime = MonotonicTime::now(); }
    Markable<MonotonicTime> mostRecentAudiblePlaybackEndedTime() const { return m_mostRecentAudiblePlaybackEndedTime; }

    // Used for testing. Count handlers in the main document, and one per frame which contains handlers.
    NODELETE WEBCORE_EXPORT unsigned wheelEventHandlerCount() const;
    NODELETE WEBCORE_EXPORT unsigned touchEventHandlerCount() const;

    NODELETE WEBCORE_EXPORT void startTrackingStyleRecalcs();
    unsigned styleRecalcCount() const { return m_styleRecalcCount; }

#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
    bool hasTouchEventHandlers() const;
    bool touchEventTargetsContain(Node& node) const { return m_touchEventTargets.contains(node); }
    const EventTargetSet& touchEventTargetsIncludingSubframeDocuments() const LIFETIME_BOUND { return m_touchEventTargets; }
#else
    bool hasTouchEventHandlers() const { return false; }
    bool touchEventTargetsContain(Node&) const { return false; }
#endif
#if ENABLE(IOS_TOUCH_EVENTS) && ENABLE(TOUCH_EVENT_REGIONS)
    // Nodes that handle touches themselves, such as switches and range inputs.
    const EventTargetSet& touchEventHandlers() const LIFETIME_BOUND { return m_touchEventHandlerCounts; }
#endif
#if ENABLE(TOUCH_ACTION_REGIONS)
    bool mayHaveElementsWithNonAutoTouchAction() const { return m_mayHaveElementsWithNonAutoTouchAction; }
    void setMayHaveElementsWithNonAutoTouchAction() { m_mayHaveElementsWithNonAutoTouchAction = true; }
#endif
#if ENABLE(EDITABLE_REGION)
    bool mayHaveEditableElements() const { return m_mayHaveEditableElements; }
    void setMayHaveEditableElements() { m_mayHaveEditableElements = true; }
#endif

    bool mayHaveRenderedSVGRootElements() const { return m_mayHaveRenderedSVGRootElements; }
    void setMayHaveRenderedSVGRootElements() { m_mayHaveRenderedSVGRootElements = true; }

    bool mayHaveRenderedSVGForeignObjects() const { return m_mayHaveRenderedSVGForeignObjects; }
    void setMayHaveRenderedSVGForeignObjects() { m_mayHaveRenderedSVGForeignObjects = true; }

#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
    void didAddTouchEventHandler(Node&);
    void didRemoveTouchEventHandler(Node&, EventHandlerRemoval = EventHandlerRemoval::One);
#else
    NODELETE void didAddTouchEventHandler(Node&);
    NODELETE void didRemoveTouchEventHandler(Node&, EventHandlerRemoval = EventHandlerRemoval::One);
#endif

    void didRemoveEventTargetNode(Node&);

    bool hasWheelEventHandlers() const { return !m_wheelEventTargets.computeIsEmpty(); }
    bool mayHaveListBoxes() const { return m_mayHaveListBoxes; }
    void setMayHaveListBoxes() { m_mayHaveListBoxes = true; }

    using RegionFixedPair = std::pair<Region, bool>;
    RegionFixedPair absoluteRegionForWheelEventTargets();

    LayoutRect absoluteEventHandlerBounds(bool&) final;

    bool visualUpdatesAllowed() const { return m_visualUpdatesPreventedReasons.isEmpty(); }

    bool isInDocumentWrite() const { return m_writeRecursionDepth > 0; }

    void suspendScheduledTasks(ReasonForSuspension);
    void resumeScheduledTasks(ReasonForSuspension);

    NODELETE std::optional<float> zoomForClient(const Style::ComputedStyle&) const;
    void convertAbsoluteToClientQuads(Vector<FloatQuad>&, const Style::ComputedStyle&);
    void convertAbsoluteToClientRects(Vector<FloatRect>&, const Style::ComputedStyle&);
    void convertAbsoluteToClientRect(FloatRect&, const Style::ComputedStyle&);

    bool hasActiveParser();
    void incrementActiveParserCount() { ++m_activeParserCount; }
    void decrementActiveParserCount();

    std::unique_ptr<DocumentParserYieldToken> createParserYieldToken()
    {
        return makeUnique<DocumentParserYieldToken>(*this);
    }

    bool hasActiveParserYieldToken() const { return m_parserYieldTokenCount; }

    DocumentSharedObjectPool* sharedObjectPool() LIFETIME_BOUND { return m_sharedObjectPool.get(); }

    void invalidateMatchedPropertiesCacheAndForceStyleRecalc();

    void didRemoveAllPendingStylesheet();

    bool inStyleRecalc() const { return m_inStyleRecalc; }
    bool inRenderTreeUpdate() const { return m_inRenderTreeUpdate; }
    bool isInStyleInterleavedLayout() const { return m_isInStyleInterleavedLayout; };
    NODELETE bool isInStyleInterleavedLayoutForSelfOrAncestor() const;
    bool isResolvingTreeStyle() const { return m_isResolvingTreeStyle; }
    NODELETE void setIsResolvingTreeStyle(bool);

    void updateTextRenderer(Text&, unsigned offsetOfReplacedText, unsigned lengthOfReplacedText);
    void updateSVGRenderer(SVGElement&, Style::SVGRendererUpdateType = Style::SVGRendererUpdateType { });
    void updateRendererState(Element&);

    // Return a Locale for the default locale if the argument is null or empty.
    Locale& getCachedLocale(const AtomString& locale = nullAtom());

    const Document* templateDocument() const;
    Document& ensureTemplateDocument();
    void setTemplateDocumentHost(Document* templateDocumentHost) { m_templateDocumentHost = templateDocumentHost; }
    Document* templateDocumentHost() { return m_templateDocumentHost.get(); }
    bool isTemplateDocument() const { return !!m_templateDocumentHost; }

    Ref<DocumentFragment> documentFragmentForInnerOuterHTML();

    void didAssociateFormControl(Element&);

#if ENABLE(ADAPTIVE_DARK_MODE)
    AXCustomColorModeController* axCustomColorModeControllerIfExists() LIFETIME_BOUND { return m_axCustomColorModeController.get(); }
    const AXCustomColorModeController* axCustomColorModeControllerIfExists() const LIFETIME_BOUND { return m_axCustomColorModeController.get(); }
    AXCustomColorModeController& axCustomColorModeController();

    WEBCORE_EXPORT bool isAXCustomColorModeActive() const;
#endif

    NODELETE void adjustStyleColorOptionsIfNeeded(OptionSet<StyleColorOptions>&) const;

    // Weak sets rather than counts, so that a dying element need not update them (phase3-spec §7.2, C2).
    bool hasDisabledFieldsetElement() const { return !m_disabledFieldsetElements.computeIsEmpty(); }
    void addDisabledFieldsetElement(Element& fieldset) { m_disabledFieldsetElements.add(fieldset); }
    void removeDisabledFieldsetElement(Element& fieldset) { ASSERT(m_disabledFieldsetElements.contains(fieldset)); m_disabledFieldsetElements.remove(fieldset); }
    bool hasConnectedDisabledFieldsetElement() const { return m_connectedDisabledFieldsetElementsCount; }
    void addConnectedDisabledFieldsetElement() { m_connectedDisabledFieldsetElementsCount++; }
    void removeConnectedDisabledFieldsetElement() { ASSERT(m_connectedDisabledFieldsetElementsCount); m_connectedDisabledFieldsetElementsCount--; }

    bool hasDataListElements() const { return !m_dataListElements.computeIsEmpty(); }
    void addDataListElement(Element& dataList) { m_dataListElements.add(dataList); }
    void removeDataListElement(Element& dataList) { ASSERT(m_dataListElements.contains(dataList)); m_dataListElements.remove(dataList); }

    void getParserLocation(String& url, unsigned& line, unsigned& column) const;

    WEBCORE_EXPORT void addConsoleMessage(std::unique_ptr<Inspector::ConsoleMessage>&&) final;

    // The following addConsoleMessage function is deprecated.
    // Callers should try to create the ConsoleMessage themselves.
    WEBCORE_EXPORT void addConsoleMessage(MessageSource, MessageLevel, const String& message, unsigned long requestIdentifier = 0) final;

    // The following addMessage function is deprecated.
    // Callers should try to create the ConsoleMessage themselves.
    void addMessage(MessageSource, MessageLevel, const String& message, const String& sourceURL, unsigned lineNumber, unsigned columnNumber, RefPtr<Inspector::ScriptCallStack>&&, JSC::JSGlobalObject* = nullptr, unsigned long requestIdentifier = 0) final;

    SecurityOrigin& securityOrigin() const { return *SecurityContext::securityOrigin(); }
    WEBCORE_EXPORT SecurityOrigin& topOrigin() const final;
    bool hasUnpartitionedStorageAccess() const final { return m_hasUnpartitionedStorageAccess; }
    void updateHasUnpartitionedStorageAccess(const DocumentLoader*);
    URL topURL() const;
    inline ClientOrigin clientOrigin() const;

    inline bool isSameOriginAsTopDocument() const; // Defined in DocumentSecurityOrigin
    bool shouldForceNoOpenerBasedOnCOOP() const;

    WEBCORE_EXPORT CrossOriginOpenerPolicy crossOriginOpenerPolicy() const final;

    // https://html.spec.whatwg.org/multipage/origin.html#origin-keyed-agent-clusters
    OriginKeyed isOriginKeyed() const { return m_isOriginKeyed; }
    void setIsOriginKeyed(OriginKeyed value) { m_isOriginKeyed = value; }

    std::optional<AgentClusterIdentifier> agentClusterIdentifier() const { return m_agentClusterIdentifier; }
    void setAgentClusterIdentifier(std::optional<AgentClusterIdentifier>);

    void willLoadScriptElement(const URL&);
    void willLoadFrameElement(const URL&);
    bool hasLoadedThirdPartyScript() const { return m_hasLoadedThirdPartyScript; }
    bool hasLoadedThirdPartyFrame() const { return m_hasLoadedThirdPartyFrame; }

    Ref<FontFaceSet> fonts();

    std::optional<Vector<uint8_t>> serializeAndWrapCryptoKey(CryptoKeyData&&) final;
    std::optional<Vector<uint8_t>> unwrapCryptoKey(const Vector<uint8_t>&) final;

    void setHasStyleWithViewportUnits() { m_hasStyleWithViewportUnits = true; }
    bool hasStyleWithViewportUnits() const { return m_hasStyleWithViewportUnits; }
    void updateViewportUnitsOnResize();

    WEBCORE_EXPORT void setNeedsDOMWindowResizeEvent();
    void setNeedsVisualViewportResize();
    void runResizeSteps();
    void flushDeferredResizeEvents();

    void addPendingScrollEventTarget(ContainerNode&, ScrollEventType);
    void setNeedsVisualViewportScrollEvent();
    void runScrollSteps();
    void flushDeferredScrollEvents();
    void flushDeferredIntersectionObservations();

    void invalidateScrollbars();

    void scheduleToAdjustValidationMessagePosition(ValidationMessage&);
    void adjustValidationMessagePositions();

    WEBCORE_EXPORT void addAudioProducer(MediaProducer&);
    WEBCORE_EXPORT void removeAudioProducer(MediaProducer&);
    void setActiveSpeechRecognition(SpeechRecognition*);
    MediaProducerMediaStateFlags mediaState() const { return m_mediaState; }
    void noteUserInteractionWithMediaElement();
    void noteUserDidEnableMediaElementAudio(const Document&);
    NODELETE bool isCapturing() const;
    WEBCORE_EXPORT void updateIsPlayingMedia();

#if ENABLE(MEDIA_STREAM) && ENABLE(MEDIA_SESSION)
    void processCaptureStateDidChange(Function<bool(const Page&)>&&, Function<bool(const RealtimeMediaSource&)>&&, MediaSessionAction);
    void cameraCaptureStateDidChange();
    void microphoneCaptureStateDidChange();
    void screenshareCaptureStateDidChange();
    void setShouldListenToVoiceActivity(bool);
    void voiceActivityDetected();
    NODELETE bool hasMutedAudioCaptureDevice() const;
#endif
    void pageMutedStateDidChange();
    void visibilityAdjustmentStateDidChange();
#if PLATFORM(IOS_FAMILY)
    void sceneIdentifierDidChange();
#endif

    bool hasEverHadSelectionInsideTextFormControl() const { return m_hasEverHadSelectionInsideTextFormControl; }
    void setHasEverHadSelectionInsideTextFormControl() { m_hasEverHadSelectionInsideTextFormControl = true; }

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
    void addPlaybackTargetPickerClient(MediaPlaybackTargetClient&);
    void removePlaybackTargetPickerClient(MediaPlaybackTargetClient&);
    void showPlaybackTargetPicker(MediaPlaybackTargetClient&, bool, RouteSharingPolicy, const String&);
    void playbackTargetPickerClientStateDidChange(MediaPlaybackTargetClient&, MediaProducerMediaStateFlags);

    void setPlaybackTarget(PlaybackTargetClientContextIdentifier, Ref<MediaPlaybackTarget>&&);
    void playbackTargetAvailabilityDidChange(PlaybackTargetClientContextIdentifier, bool);
    void setShouldPlayToPlaybackTarget(PlaybackTargetClientContextIdentifier, bool);
    void playbackTargetPickerWasDismissed(PlaybackTargetClientContextIdentifier);
#endif

    ShouldOpenExternalURLsPolicy shouldOpenExternalURLsPolicyToPropagate() const;
    bool shouldEnforceContentDispositionAttachmentSandbox() const;
    void applyContentDispositionAttachmentSandbox();

    void addDynamicMediaQueryDependentImage(HTMLImageElement&);
    void removeDynamicMediaQueryDependentImage(HTMLImageElement&);

    void scheduleRenderingUpdate(OptionSet<RenderingUpdateStep>);

    void addIntersectionObserver(IntersectionObserver&);
    void removeIntersectionObserver(IntersectionObserver&);
    unsigned numberOfIntersectionObservers() const { return m_localIntersectionObservers.size() + m_remoteIntersectionObservers.size(); }

    // Update ONLY remote intersection observers registered to this document.
    // This is called when an ancestor frame in another process updates geometry that could affect
    // IntersectionObservers in this document.
    WEBCORE_EXPORT void updateRemoteIntersectionObservers();

    // Update local and remote intersection observers that are registered to this document.
    void updateIntersectionObservers();

    void scheduleInitialIntersectionObservationUpdate();
    IntersectionObserverData& ensureIntersectionObserverData();
    IntersectionObserverData* intersectionObserverDataIfExists() LIFETIME_BOUND { return m_intersectionObserverData.get(); }

    void addResizeObserver(ResizeObserver&);
    void removeResizeObserver(ResizeObserver&);
    unsigned numberOfResizeObservers() const { return m_resizeObservers.size(); }
    NODELETE bool hasResizeObservers();
    // Return the minDepth of the active observations.
    size_t gatherResizeObservations(size_t deeperThan);
    void deliverResizeObservations();
    NODELETE bool hasSkippedResizeObservations() const;
    NODELETE void setHasSkippedResizeObservations(bool);
    void updateResizeObservations(Page&);

    size_t gatherResizeObservationsForContainIntrinsicSize();
    void observeForContainIntrinsicSize(Element&);
    void unobserveForContainIntrinsicSize(Element&);
    void resetObservationSizeForContainIntrinsicSize(Element&);

    // FIXME: Remove the #if once WebKit no longer builds Swift with Swift 6.3.
#if !defined(__swift__) || __swift__ >= 60400
    using StartViewTransitionCallbackOptions = Variant<RefPtr<JSViewTransitionUpdateCallback>, StartViewTransitionOptions>;
    RefPtr<ViewTransition> startViewTransition(StartViewTransitionCallbackOptions&&);
#endif
    NODELETE WEBCORE_EXPORT ViewTransition* activeViewTransition() const;
    bool activeViewTransitionCapturedDocumentElement() const;
    void setActiveViewTransition(RefPtr<ViewTransition>&&);

    Vector<Ref<ViewTransition>>& viewTransitionUpdateCallbackQueue() LIFETIME_BOUND { return m_viewTransitionUpdateCallbackQueue; }

    bool hasViewTransitionPseudoElementTree() const { return m_hasViewTransitionPseudoElementTree; }
    NODELETE void setHasViewTransitionPseudoElementTree(bool);

    void performPendingViewTransitions();

    bool renderingIsSuppressedForViewTransition() const { return m_renderingIsSuppressedForViewTransition; }
    NODELETE void setRenderingIsSuppressedForViewTransitionAfterUpdateRendering();
    void setRenderingIsSuppressedForViewTransitionImmediately();
    void clearRenderingIsSuppressedForViewTransition();
    void flushDeferredRenderingIsSuppressedForViewTransitionChanges();

#if ENABLE(MEDIA_STREAM)
    void setHasCaptureMediaStreamTrack() { m_hasHadCaptureMediaStreamTrack = true; }
    bool hasHadCaptureMediaStreamTrack() const { return m_hasHadCaptureMediaStreamTrack; }
    void stopMediaCapture(MediaProducerMediaCaptureKind);
    void mediaStreamCaptureStateChanged();
    size_t activeMediaElementsWithMediaStreamCount() const { return m_activeMediaElementsWithMediaStreamCount; }
    void addCaptureSource(Ref<RealtimeMediaSource>&&);
    void updateVideoCaptureStateForMicrophoneInterruption(bool);
#endif

// FIXME: Find a better place for this functionality.
#if ENABLE(TELEPHONE_NUMBER_DETECTION)
    // These functions provide a two-level setting:
    //    - A user-settable wantsTelephoneNumberParsing (at the Page / WebView level)
    //    - A read-only telephoneNumberParsingAllowed which is set by the
    //      document if it has the appropriate meta tag.
    //    - isTelephoneNumberParsingEnabled() == isTelephoneNumberParsingAllowed() && page()->settings()->isTelephoneNumberParsingEnabled()
    WEBCORE_EXPORT bool isTelephoneNumberParsingAllowed() const { return m_isTelephoneNumberParsingAllowed; }
    NODELETE WEBCORE_EXPORT bool isTelephoneNumberParsingEnabled() const;
#endif

    using ContainerNode::setAttributeEventListener;
    void setAttributeEventListener(const AtomString& eventType, const QualifiedName& attributeName, const AtomString& value, DOMWrapperWorld& isolatedWorld);

    DOMSelection* getSelection();

    void didInsertInDocumentShadowRoot(ShadowRoot&);
    void didRemoveInDocumentShadowRoot(ShadowRoot&);
    const WeakListHashSet<ShadowRoot, WeakPtrImplWithEventTargetData>& inDocumentShadowRoots() const LIFETIME_BOUND { return m_inDocumentShadowRoots; }

    void attachToCachedFrame(CachedFrameBase&);
    void detachFromCachedFrame(CachedFrameBase&);

    WEBCORE_EXPORT void orientationChanged(IntDegrees orientation);
    OrientationNotifier& orientationNotifier();

    NODELETE WEBCORE_EXPORT const AtomString& bgColor() const;
    WEBCORE_EXPORT void setBgColor(const AtomString&);
    NODELETE WEBCORE_EXPORT const AtomString& fgColor() const;
    WEBCORE_EXPORT void setFgColor(const AtomString&);
    NODELETE WEBCORE_EXPORT const AtomString& alinkColor() const;
    WEBCORE_EXPORT void setAlinkColor(const AtomString&);
    NODELETE WEBCORE_EXPORT const AtomString& linkColorForBindings() const;
    WEBCORE_EXPORT void setLinkColorForBindings(const AtomString&);
    NODELETE WEBCORE_EXPORT const AtomString& vlinkColor() const;
    WEBCORE_EXPORT void setVlinkColor(const AtomString&);

    // Per https://html.spec.whatwg.org/multipage/obsolete.html#dom-document-clear, this method does nothing.
    void clear() { }
    // Per https://html.spec.whatwg.org/multipage/obsolete.html#dom-document-captureevents, this method does nothing.
    void captureEvents() { }
    // Per https://html.spec.whatwg.org/multipage/obsolete.html#dom-document-releaseevents, this method does nothing.
    void releaseEvents() { }

    TextAutoSizing& textAutoSizing();

    Logger& logger();
    const Logger& logger() const { return const_cast<Document&>(*this).logger(); }
    WEBCORE_EXPORT static const Logger& sharedLogger();

    void updateAnimationsAndSendEvents();
    void updateStaleScrollTimelines();
#if ENABLE(THREADED_ANIMATIONS)
    void runPostRenderingUpdateAnimationTasks();
#endif
    WEBCORE_EXPORT DocumentTimeline& timeline();
    DocumentTimeline* existingTimeline() const LIFETIME_BOUND { return m_timeline.get(); }
    Vector<Ref<WebAnimation>> getAnimations();
    Vector<Ref<WebAnimation>> matchingAnimations(NOESCAPE const Function<bool(Element&)>&);
    AnimationTimelinesController* timelinesController() const LIFETIME_BOUND { return m_timelinesController.get(); }
    WEBCORE_EXPORT AnimationTimelinesController& ensureTimelinesController();
    WEBCORE_EXPORT bool hasProgressBasedScrollDrivenAnimation() const;
    StyleOriginatedTimelinesController* styleOriginatedTimelinesController() LIFETIME_BOUND { return m_styleOriginatedTimelinesController.get(); }
    StyleOriginatedTimelinesController& ensureStyleOriginatedTimelinesController();
    void keyframesRuleDidChange(const String& name);

    void addTopLayerElement(Element&);
    void removeTopLayerElement(Element&);
    const NodeMemberOrderedSet<Element>& topLayerElements() const LIFETIME_BOUND { return m_topLayerElements; }
    bool hasTopLayerElement() const { return !m_topLayerElements.isEmpty(); }

    const NodeMemberOrderedSet<HTMLElement>& autoPopoverList() const LIFETIME_BOUND { return m_autoPopoverList; }
    const NodeMemberOrderedSet<HTMLElement>& hintPopoverList() const LIFETIME_BOUND { return m_hintPopoverList; }

    const NodeMemberOrderedSet<HTMLDialogElement>& openDialogsList() const LIFETIME_BOUND { return m_openDialogsList; }
    void addOpenDialog(HTMLDialogElement&);
    void removeOpenDialog(HTMLDialogElement&);

    NODELETE HTMLDialogElement* activeModalDialog() const;
    NODELETE HTMLElement* topmostAutoPopover() const;
    NODELETE HTMLElement* topmostHintPopover() const;
    NODELETE HTMLElement* nearestOpenHintAncestor(Element&) const;
    RefPtr<HTMLDialogElement> nearestClickedDialog(const PointerEvent&, Node&) const;

    void hideAutoPopoversUntil(HTMLElement*, FocusPreviousElement, FireEvents);
    void closeAllHintPopovers(FocusPreviousElement, FireEvents);
    void closeHintPopoversUntil(const HTMLElement* endpoint, FocusPreviousElement, FireEvents);
    void hidePopoversForTopLayerElement(Element&, FireEvents);
    void handlePopoverLightDismiss(const PointerEvent&, Node&);
    void handleDialogLightDismiss(const PointerEvent&, Node&);
    bool needsPointerEventHandlingForPopoverOrDialog() const { return !m_autoPopoverList.isEmpty() || !m_hintPopoverList.isEmpty() || !m_openDialogsList.isEmpty(); }

    // True while a popover show or hide algorithm is running (including during the beforetoggle
    // event it dispatches). Showing a popover reentrantly during this window must throw.
    bool isRunningPopoverShowOrHide() const { return m_popoverShowOrHideDepth; }
    class PopoverShowOrHideScope {
    public:
        explicit PopoverShowOrHideScope(Document& document)
            : m_document(document) { ++m_document->m_popoverShowOrHideDepth; }
        ~PopoverShowOrHideScope() { ASSERT(m_document->m_popoverShowOrHideDepth); --m_document->m_popoverShowOrHideDepth; }
    private:
        const Ref<Document> m_document;
    };

#if ENABLE(ATTACHMENT_ELEMENT)
    void registerAttachmentIdentifier(const String&, const AttachmentAssociatedElement&);
    void didInsertAttachmentElement(HTMLAttachmentElement&);
    void didRemoveAttachmentElement(HTMLAttachmentElement&);
    WEBCORE_EXPORT RefPtr<HTMLAttachmentElement> attachmentForIdentifier(const String&) const;
    Vector<Ref<HTMLAttachmentElement>> attachmentElements() const;
#endif

    void setServiceWorkerConnection(RefPtr<SWClientConnection>&&);
    void updateServiceWorkerClientData() final;
    WEBCORE_EXPORT void navigateFromServiceWorker(const URL&, CompletionHandler<void(ScheduleLocationChangeResult)>&&);

    bool allowsAddingRenderBlockedElements() const;
    NODELETE bool isRenderBlocked() const;

    enum class ImplicitRenderBlocking : bool { No, Yes };
    void blockRenderingOn(Element&, ImplicitRenderBlocking = ImplicitRenderBlocking::No);
    void unblockRenderingOn(Element&);
    void processInternalResourceLinks(Element* = nullptr);

#if ENABLE(VIDEO)
    WEBCORE_EXPORT void forEachMediaElement(NOESCAPE const Function<void(HTMLMediaElement&)>&);
    WEBCORE_EXPORT Vector<CueMatch> findCueMatches(const String&, FindOptions);
#endif

#if ENABLE(IOS_TOUCH_EVENTS)
    bool handlingTouchEvent() const { return m_handlingTouchEvent; }
#endif

    NODELETE WEBCORE_EXPORT bool hasRequestedPageSpecificStorageAccessWithUserInteraction(const RegistrableDomain&);
    WEBCORE_EXPORT void setHasRequestedPageSpecificStorageAccessWithUserInteraction(const RegistrableDomain&);
    WEBCORE_EXPORT void wasLoadedWithDataTransferFromPrevalentResource();
    void downgradeReferrerToRegistrableDomain();

    void registerArticleElement(Element&);
    void unregisterArticleElement(Element&);
    void updateMainArticleElementAfterLayout();
    bool hasMainArticleElement() const { return !!m_mainArticleElement; }

    const FixedVector<CSSPropertyID>& exposedComputedCSSPropertyIDs();

    PaintWorklet& ensurePaintWorklet();
    PaintWorkletGlobalScope* paintWorkletGlobalScopeForName(const String& name);
    void setPaintWorkletGlobalScopeForName(const String& name, Ref<PaintWorkletGlobalScope>&&);

    WEBCORE_EXPORT bool hitTest(const HitTestRequest&, HitTestResult&);
    WEBCORE_EXPORT bool hitTest(const HitTestRequest&, const HitTestLocation&, HitTestResult&);
#if ASSERT_ENABLED
    bool inHitTesting() const { return m_inHitTesting; }
#endif

    MessagePortChannelProvider& messagePortChannelProvider();

#if USE(SYSTEM_PREVIEW)
    WEBCORE_EXPORT void dispatchSystemPreviewActionEvent(const SystemPreviewInfo&, const String& message);
#endif

#if ENABLE(PICTURE_IN_PICTURE_API)
    HTMLVideoElement* pictureInPictureElement() const;
    void setPictureInPictureElement(HTMLVideoElement*);
#endif

    WEBCORE_EXPORT TextManipulationController& textManipulationController();
    TextManipulationController* textManipulationControllerIfExists() LIFETIME_BOUND { return m_textManipulationController.get(); }

    NODELETE bool hasHighlight() const;
    HighlightRegistry* highlightRegistryIfExists() const LIFETIME_BOUND { return m_highlightRegistry.get(); }
    HighlightRegistry& highlightRegistry();
    void updateHighlightPositions();

    HighlightRegistry* fragmentHighlightRegistryIfExists() const LIFETIME_BOUND { return m_fragmentHighlightRegistry.get(); }
    HighlightRegistry& fragmentHighlightRegistry();

    HighlightRegistry* textExtractionHighlightRegistryIfExists() const LIFETIME_BOUND { return m_textExtractionHighlightRegistry.get(); }
    HighlightRegistry& textExtractionHighlightRegistry();

#if ENABLE(APP_HIGHLIGHTS)
    HighlightRegistry* appHighlightRegistryIfExists() LIFETIME_BOUND { return m_appHighlightRegistry.get(); }
    WEBCORE_EXPORT HighlightRegistry& appHighlightRegistry();

    WEBCORE_EXPORT AppHighlightStorage& appHighlightStorage();
    AppHighlightStorage* appHighlightStorageIfExists() const LIFETIME_BOUND { return m_appHighlightStorage.get(); };

    void restoreUnrestoredAppHighlights(MonotonicTime renderingUpdateTime);
#endif

    bool allowsContentJavaScript() const;

    LazyLoadElementObserver& lazyLoadElementObserver() LIFETIME_BOUND;
    LazyLoadElementObserver* lazyLoadElementObserverIfExists() LIFETIME_BOUND { return m_lazyLoadElementObserver.get(); }

    ContentVisibilityDocumentState& contentVisibilityDocumentState();

    void setHasVisuallyNonEmptyCustomContent() { m_hasVisuallyNonEmptyCustomContent = true; }
    bool hasVisuallyNonEmptyCustomContent() const { return m_hasVisuallyNonEmptyCustomContent; }
    void enqueuePaintTimingEntryIfNeeded();

    void enqueueEventTimingEntriesIfNeeded();

    WEBCORE_EXPORT Editor& editor();
    WEBCORE_EXPORT const Editor& editor() const;
    Editor* editorIfExists() LIFETIME_BOUND { return m_editor.get(); }
    FrameSelection& selection() LIFETIME_BOUND { return m_selection; }
    const FrameSelection& selection() const LIFETIME_BOUND { return m_selection; }

    void setFragmentDirective(const String& fragmentDirective) { m_fragmentDirective = fragmentDirective; }
    const String& fragmentDirective() const LIFETIME_BOUND { return m_fragmentDirective; }

    NODELETE FragmentDirective& fragmentDirectiveForBindings();

    void prepareCanvasesForDisplayOrFlushIfNeeded();
    void addCanvasNeedingPreparationForDisplayOrFlush(CanvasRenderingContext&);
    void removeCanvasNeedingPreparationForDisplayOrFlush(CanvasRenderingContext&);

    void serviceCanvasPaintEvents();
    void requestCanvasPaintEvent(HTMLCanvasElement&);
    void cancelCanvasPaintEvent(HTMLCanvasElement&);

    bool contains(const Node& node) const { return this == &node.treeScope() && node.isConnected(); }
    bool contains(const Node* node) const { return node && contains(*node); }

    WEBCORE_EXPORT JSC::VM& vm() final;
    JSC::VM* vmIfExists() const final;

    String debugDescription() const override;

    URL fallbackBaseURL() const;

    void createNewIdentifier();

    NODELETE WEBCORE_EXPORT bool hasElementWithPendingUserAgentShadowTreeUpdate(Element&) const;
    void addElementWithPendingUserAgentShadowTreeUpdate(Element&);
    WEBCORE_EXPORT void removeElementWithPendingUserAgentShadowTreeUpdate(Element&);

    bool usesHeadingOffsetAttribute() const { return m_usesHeadingOffsetAttribute; }
    void setUsesHeadingOffsetAttribute() { m_usesHeadingOffsetAttribute = true; }

    std::optional<PAL::SessionID> sessionID() const final;

    DeferredFetchRegistry* deferredFetchRegistryIfExists() const LIFETIME_BOUND { return m_deferredFetchRegistry.get(); }
    DeferredFetchRegistry& ensureDeferredFetchRegistry();

    ReportingScope* reportingScopeIfExists() const LIFETIME_BOUND { return m_reportingScope.get(); }
    inline ReportingScope& reportingScope() const;
    WEBCORE_EXPORT String endpointURIForToken(const String&) const final;

    bool hasSleepDisabler() const { return !!m_sleepDisabler; }

    void notifyReportObservers(Ref<Report>&&) final;
    void sendReportToEndpoints(const URL& baseURL, std::span<const String> endpointURIs, std::span<const String> endpointTokens, Ref<FormData>&& report, ViolationReportType) final;
    String httpUserAgent() const final;
    ReportingClient* reportingClient() final { return this; }

    virtual void didChangeViewSize() { }
    static bool isNavigationBlockedByThirdPartyIFrameRedirectBlocking(const NavigationRequester&, Frame& targetFrame, const URL& destinationURL);

    enum UpdateLayoutIfContentVisibilityChanged : bool { No, Yes };
    DidUpdateAnyContentRelevancy updateRelevancyOfContentVisibilityElements(UpdateLayoutIfContentVisibilityChanged = UpdateLayoutIfContentVisibilityChanged::Yes);
    void scheduleContentRelevancyUpdate(ContentRelevancy);
    void updateContentRelevancyForScrollIfNeeded(const Element& scrollAnchor);

    String mediaKeysStorageDirectory();

    WEBCORE_EXPORT void invalidateDOMCookieCache();

    void detachFromFrame();
    void willBeDisconnectedFromFrame(Document&);

    PermissionsPolicy permissionsPolicy() const;

    unsigned unloadCounter() const { return m_unloadCounter; }

    WEBCORE_EXPORT FrameMemoryMonitor& frameMemoryMonitor();

#if ENABLE(CONTENT_EXTENSIONS)
    NODELETE ResourceMonitor* resourceMonitorIfExists();
    ResourceMonitor& resourceMonitor();
    NODELETE ResourceMonitor* parentResourceMonitorIfExists();

#endif

    double lookupCSSRandomBaseValue(const CSSCalc::RandomCachingKey&) const;

    // Cache of the first (in tree order) Element with 'attribute'.
    NODELETE Element* cachedFirstElementWithAttribute(const QualifiedName& attribute) const;
    void setCachedFirstElementWithAttribute(const QualifiedName& attribute, Element&);
    void attributeAddedToElement(const QualifiedName& attribute);
    void elementDisconnectedFromDocument(const Element&);

    WEBCORE_EXPORT void prefetch(const URL&, const Vector<String>&, std::optional<ReferrerPolicy>, bool lowPriority = false);

    void processSpeculationRulesHeader(const String& headerValue, const URL& baseURL);
    CachedSetInnerHTML& cachedSetInnerHTML() LIFETIME_BOUND { return m_cachedSetInnerHTML; }
    void updateCachedSetInnerHTML(const String& sourceString, ContainerNode&, Element& contextElement);
    void invalidateCachedSetInnerHTML();

    WEBCORE_EXPORT void ariaNotify(const String&);
    WEBCORE_EXPORT void ariaNotify(const String&, const AriaNotifyOptions&);

    WEBCORE_EXPORT std::optional<TextPosition> currentParserSourcePosition() const;

    NODELETE bool shouldUseTouchEventRegions() const;

protected:
    enum class ConstructionFlag : uint8_t {
        Synthesized = 1 << 0,
        NonRenderedPlaceholder = 1 << 1
    };
    WEBCORE_EXPORT Document(LocalFrame*, const Settings&, const URL&, DocumentClasses = { }, OptionSet<ConstructionFlag> = { }, std::optional<ScriptExecutionContextIdentifier> = std::nullopt);
    Document(Document& contextDocument, const URL&, RefPtr<SecurityOriginPolicy>&&, DocumentClasses = { });

    void clearXMLVersion() { m_xmlVersion = String(); }

private:
    Document(LocalFrame*, Document* contextDocument, RefPtr<SecurityOriginPolicy>&&, const Settings&, const URL&, DocumentClasses, OptionSet<ConstructionFlag>, std::optional<ScriptExecutionContextIdentifier>);

    enum class PopoverListType : bool { Auto, Hint };
    void addPopoverToList(PopoverListType, HTMLElement&);
    void removePopoverFromList(PopoverListType, HTMLElement&);

    bool isDeferrableLifecycleEventForDebugger(const Event&) const;

    friend class DocumentParserYieldToken;
    friend class DocumentSyncData;
    friend class IgnoreDestructiveWriteCountIncrementer;
    friend class Node;
    friend class Page;
    friend class ThrowOnDynamicMarkupInsertionCountIncrementer;
    friend class UnloadCountIncrementer;

    void flushPendingCompressionDictionaryLoads();

    bool shouldUseTextScaleFactor() const;

    bool canDispatchFocusOrBlurEvents() const;

    void updateTitleElement(Element& changingTitleElement);
    void willDetachPage() final;
    void frameDestroyed() final;

    void commonTeardown();
    Ref<HighlightRegistry> createHighlightRegistry();

    ExceptionOr<void> write(Document* entryDocument, FixedVector<Variant<Ref<TrustedHTML>, String>>&&, ASCIILiteral lineFeed);

    NODELETE WEBCORE_EXPORT Quirks& ensureQuirks();
    WEBCORE_EXPORT CachedResourceLoader& ensureCachedResourceLoader();
    WEBCORE_EXPORT ExtensionStyleSheets& ensureExtensionStyleSheets();
    WEBCORE_EXPORT DocumentMarkerController& ensureMarkers();
    VisitedLinkState& ensureVisitedLinkState();
    ScriptRunner& ensureScriptRunner();
    ScriptModuleLoader& ensureModuleLoader();
    WEBCORE_EXPORT DocumentFullscreen& ensureFullscreen();
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    NODELETE WEBCORE_EXPORT DocumentImmersive& ensureImmersive();
#endif
    inline DocumentFontLoader& fontLoader();
    DocumentFontLoader& ensureFontLoader();
    CSSFontSelector& ensureFontSelector();
    UndoManager& ensureUndoManager();
    Editor& ensureEditor();
    WEBCORE_EXPORT ReportingScope& ensureReportingScope();

    RenderObject* renderer() const = delete;
    void setRenderer(RenderObject*) = delete;

    void createRenderTree();
    void detachParser();

    // Recomputes the safe area opt-in from the current viewport arguments and, if it changed, pushes
    // the new answer through the quirks and into the already-created bindings.
    void updateSafeAreaInsetOptIn();


    DocumentEventTiming* documentEventTimingFromNavigationTiming();

    // ScriptExecutionContext
    CSSFontSelector* cssFontSelector() final;
    RefPtr<FontLoadRequest> fontLoadRequest(const CSS::URL&, bool isSVG, bool isInitiatingElementInUserAgentShadowTree) final;
    void beginLoadingFontSoon(FontLoadRequest&) final;

    // FontSelectorClient
    void fontsNeedUpdate(FontSelector&) final;

    void childrenChanged(const ChildChange&) final;

    String nodeName() const final;
    NODELETE bool childTypeAllowed(NodeType) const final;
    Node& cloneNodeInternal(Document&, CloningOperation, CustomElementRegistry*) const final;
    NODELETE ClonedDocumentType clonedDocumentType() const;

    SerializedNode serializeNode(CloningOperation) const final;

    Seconds minimumDOMTimerInterval() const final;

    Seconds domTimerAlignmentInterval(bool hasReachedMaxNestingLevel) const final;

    void updateTitleFromTitleElement();
    void updateTitle(const StringWithDirection&);
    void updateBaseURL();

    RefPtr<HTMLMetaElement> determineActiveThemeColorMetaElement();
    void themeColorChanged();

    void invalidateAccessKeyCacheSlowCase();
    void buildAccessKeyCache();

    void styleRecalcTimerFired();

    NODELETE QuerySelectorResults* querySelectorResults(ContainerNode&);
    QuerySelectorResults& ensureQuerySelectorResults(ContainerNode&);

    void intersectionObserversInitialUpdateTimerFired();

    void loadEventDelayTimerFired();

    void pendingTasksTimerFired();
    bool isCookieAverse() const;

    template<CollectionType> Ref<HTMLCollection> ensureCachedCollection();

    void dispatchDisabledAdaptationsDidChangeForMainFrame();

    void setVisualUpdatesAllowed(ReadyState);

    enum class VisualUpdatesPreventedReason : uint8_t {
        ReadyState     = 1 << 0,
        Suspension     = 1 << 1,
        RenderBlocking = 1 << 2,
    };
    friend WTF::TextStream& operator<<(WTF::TextStream&, const VisualUpdatesPreventedReason&);
    static constexpr OptionSet<VisualUpdatesPreventedReason> visualUpdatePreventReasonsClearedByTimer() { return { VisualUpdatesPreventedReason::ReadyState, VisualUpdatesPreventedReason::RenderBlocking }; }
    static constexpr OptionSet<VisualUpdatesPreventedReason> visualUpdatePreventRequiresLayoutMilestones() { return { VisualUpdatesPreventedReason::ReadyState }; }

    enum class CompletePageTransition : bool { No, Yes };
    void addVisualUpdatePreventedReason(VisualUpdatesPreventedReason, CompletePageTransition = CompletePageTransition::Yes);
    void removeVisualUpdatePreventedReasons(OptionSet<VisualUpdatesPreventedReason>);

    void visualUpdatesSuppressionTimerFired();

    void addListenerType(ListenerType listenerType) { m_listenerTypes.add(listenerType); }

    void didAssociateFormControlsTimerFired();

    void wheelEventHandlersChanged(Node* = nullptr);
    void wheelOrTouchEventHandlersChanged(Node* = nullptr);

    HttpEquivPolicy httpEquivPolicy() const;
    NODELETE AXObjectCache* existingAXObjectCacheSlow() const;

    bool shouldMaskURLForBindingsInternal(const URL&) const;

    // DOM Cookies caching.
    const String& cachedDOMCookies() const LIFETIME_BOUND { return m_cachedDOMCookies; }
    void setCachedDOMCookies(const String&);
    bool isDOMCookieCacheValid() const { return m_cookieCacheExpiryTimer.isActive(); }
    void didLoadResourceSynchronously(const URL&) final;

    bool canNavigateInternal(Frame& targetFrame);

#if USE(QUICK_LOOK)
    bool shouldEnforceQuickLookSandbox() const;
    void applyQuickLookSandbox();
#endif

    bool shouldEnforceHTTP09Sandbox() const;

    bool computeIsSecureContext() const;

#if ENABLE(CONTENT_CHANGE_OBSERVER)
    void platformSuspendOrStopActiveDOMObjects();
#else
    NODELETE void platformSuspendOrStopActiveDOMObjects();
#endif

    void collectHighlightRangesFromRegister(Vector<WeakPtr<HighlightRange>>&, const HighlightRegistry&);

    bool isBodyPotentiallyScrollable(HTMLBodyElement&);

    void didLogMessage(const WTFLogChannel&, WTFLogLevel, std::optional<WTFLogLocation>, Vector<JSONLogValue>&&) final;
    static void configureSharedLogger();

    void addToDocumentsMap();
    void removeFromDocumentsMap();

    Style::Update& ensurePendingRenderTreeUpdate();

    NotificationClient* notificationClient() final;

    void updateSleepDisablerIfNeeded();

    RefPtr<ResizeObserver> ensureResizeObserverForContainIntrinsicSize();
    void parentOrShadowHostNode() const = delete; // Call parentNode() instead.

    bool isObservingContentVisibilityTargets() const;

#if ENABLE(MEDIA_STREAM)
    void updateCaptureAccordingToMutedState();
    MediaProducerMediaStateFlags computeCaptureState() const;
#endif
    void securityOriginDidChange() final;
    bool computeHasUnpartitionedStorageAccess(const DocumentLoader*) const;

    inline Ref<DocumentSyncData> syncData();
    void populateDocumentSyncDataForNewlyConstructedDocument(DocumentSyncDataType);

    RegionFixedPair absoluteEventRegionForNode(Node&);

    const Ref<const Settings> m_settings;

    const std::unique_ptr<Quirks> m_quirks;

    const Ref<SpeculationRules> m_speculationRules;
    bool m_speculationRulesConsiderationScheduled { false };

    RefPtr<LocalDOMWindow> m_domWindow;
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_contextDocument;
    OptionSet<ParserContentPolicy> m_parserContentPolicy;

    const RefPtr<CachedResourceLoader> m_cachedResourceLoader;
    RefPtr<DocumentParser> m_parser;

    // Document URLs.
    URLKeepingBlobAlive m_url; // Document.URL: The URL from which this document was retrieved.
    URL m_creationURL; // https://html.spec.whatwg.org/multipage/webappapis.html#concept-environment-creation-url.
    URL m_baseURL; // Node.baseURI: The URL to use when resolving relative URLs.
    URL m_baseURLOverride; // An alternative base URL that takes precedence over m_baseURL (but not m_baseElementURL).
    URL m_baseElementURL; // The URL set by the <base> element.
    URL m_aboutBaseURL; // https://html.spec.whatwg.org/#concept-document-about-base-url
    URL m_cookieURL; // The URL to use for cookie access.
    URL m_firstPartyForCookies; // The policy URL for third-party cookie blocking.
    URL m_siteForCookies; // The policy URL for Same-Site cookies.
    URL m_adjustedURL; // The URL to return for bindings after a cross-site navigation when advanced privacy protections are enabled.
    std::optional<ConsistentQueryParameterFilteringLevel> m_consistentQueryParameterFilteringLevelForBindings;

    // Document.documentURI:
    // Although URL-like, Document.documentURI can actually be set to any
    // string by content.  Document.documentURI affects m_baseURL unless the
    // document contains a <base> element, in which case the <base> element
    // takes precedence.
    //
    // This property is read-only from JavaScript, but writable from Objective C.
    Variant<String, URL> m_documentURI;

    AtomString m_baseTarget;

    WeakPtr<HTMLBaseElement, WeakPtrImplWithEventTargetData> m_firstBaseElement;

    // MIME type of the document in case it was cloned or created by XHR.
    String m_overriddenMIMEType;

    GCMember<DOMImplementation> m_implementation; // Traced (visitGCMembers); it traces this document.

    // Owned edges (phase3-spec §8.1): traced by the document, because a pin would keep the document alive
    // through its own descendant. The raw pointer stays at offset 0 (DOMJIT reads m_documentElement).
    GCMember<Node> m_focusNavigationStartingNode;
    Deque<WeakPtr<Element, WeakPtrImplWithEventTargetData>> m_autofocusCandidates;
    GCMember<Element> m_focusedElement;
    GCMember<Element> m_hoveredElement;
    GCMember<Element> m_activeElement;
    GCMember<Element> m_documentElement;
    UserActionElementSet m_userActionElements;

    uint64_t m_domTreeVersion;
    static uint64_t s_globalTreeVersion;
    uint64_t m_renderTreeVersion { 0 };

    mutable String m_uniqueIdentifier;

    WeakHashSet<NodeIterator> m_nodeIterators;
    SingleThreadWeakHashSet<Range> m_ranges; // GC-allocated ranges; entries are cleared when a range dies.

    const UniqueRef<Style::DocumentScope> m_styleScope;
    const std::unique_ptr<ExtensionStyleSheets> m_extensionStyleSheets;
    std::unique_ptr<SingleThreadWeakHashMap<DOMWrapperWorld, HashSet<std::pair<String, String>>>> m_injectedUserScripts;
    GCMember<StyleSheetList> m_styleSheetList; // Traced (visitGCMembers); it traces this document.

    std::unique_ptr<FormController> m_formController;

    Color m_cachedThemeColor;
    std::optional<Vector<WeakPtr<HTMLMetaElement, WeakPtrImplWithEventTargetData>>> m_metaThemeColorElements;
    WeakPtr<HTMLMetaElement, WeakPtrImplWithEventTargetData> m_activeThemeColorMetaElement;
    Color m_applicationManifestThemeColor;
    Color m_applicationManifestThemeColorDark;

    Color m_linkColor;
    Color m_visitedLinkColor;
    Color m_activeLinkColor;
    const std::unique_ptr<VisitedLinkState> m_visitedLinkState;

    StringWithDirection m_title;
    StringWithDirection m_rawTitle;
    GCMember<Element> m_titleElement;

    const std::unique_ptr<DocumentMarkerController> m_markers;
    
    Timer m_styleRecalcTimer;

    std::unique_ptr<Style::Update> m_pendingRenderTreeUpdate;

    WeakPtr<Element, WeakPtrImplWithEventTargetData> m_cssTarget;

    std::unique_ptr<LazyLoadElementObserver> m_lazyLoadElementObserver;

    const std::unique_ptr<ContentVisibilityDocumentState> m_contentVisibilityDocumentState;

#if !LOG_DISABLED
    MonotonicTime m_documentCreationTime;
#endif
    const std::unique_ptr<ScriptRunner> m_scriptRunner;
    std::unique_ptr<ScriptModuleLoader> m_moduleLoader;

    Vector<RefPtr<Element>> m_currentScriptStack;

#if ENABLE(XSLT)
    void applyPendingXSLTransformsTimerFired();

    std::unique_ptr<TransformSource> m_transformSource;
    GCMember<Document> m_transformSourceDocument;
    Timer m_applyPendingXSLTransformsTimer;
#endif

    String m_xmlEncoding;
    String m_xmlVersion;

    AtomString m_contentLanguage;
    AtomString m_documentElementLanguage;

    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_elementsWithLangAttrMatchingDocumentElement;

    RefPtr<TextResourceDecoder> m_decoder;

    // GC DOM: weak, because lists are GC objects. A dead list's entry is cleared by the GC before
    // the list is swept, so invalidation never touches (or pins) a dead list. Its destructor then
    // finds nothing to remove.
    WeakHashSet<LiveNodeList> m_listsInvalidatedAtDocument;
    WeakHashCountedSet<HTMLCollection> m_collectionsInvalidatedAtDocument;
    std::array<unsigned, numNodeListInvalidationTypes> m_nodeListAndCollectionCounts = { };

    const RefPtr<XPathEvaluator> m_xpathEvaluator;

    const std::unique_ptr<SVGDocumentExtensions> m_svgExtensions;

    // Collection of canvas contexts that need periodic work in "PrepareCanvasesForDisplayOrFlush" phase of
    // render update. Hold canvases via rendering context, since there is no common base class that
    // would be managed.
    WeakHashSet<CanvasRenderingContext> m_canvasContextsToPrepare;

    WeakHashSet<HTMLCanvasElement, WeakPtrImplWithEventTargetData> m_canvasesNeedingPaintEvent;

    NodeMemberMap<String, HTMLCanvasElement> m_cssCanvasElements; // Not in the tree: owned by the document.

    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_documentSuspensionCallbackElements;

#if ENABLE(VIDEO)
    WeakHashSet<HTMLMediaElement> m_mediaElements;
#endif

#if ENABLE(VIDEO)
    WeakHashSet<HTMLMediaElement> m_captionPreferencesChangedElements;
    WeakPtr<HTMLMediaElement> m_mediaElementShowingTextTrack;
#endif

    WeakPtr<Element, WeakPtrImplWithEventTargetData> m_mainArticleElement;
    HashSet<WeakRef<Element, WeakPtrImplWithEventTargetData>> m_articleElements;

    WeakHashSet<VisibilityChangeClient> m_visibilityStateCallbackClients;
    bool m_deferResizeEventForVisibilityChange { false };

    std::optional<HashMap<String, WeakPtr<Element, WeakPtrImplWithEventTargetData>, ASCIICaseInsensitiveHash>> m_accessKeyCache;

    RenderPtr<RenderView> m_renderView;
    float m_deviceScaleFactor { 1 };
    std::unique_ptr<Style::ComputedStyle> m_initialContainingBlockStyle;

    // The `initial style` is used to resolve CSS values used outside of element contexts
    // such as in media queries.
    mutable std::unique_ptr<Style::ComputedStyle> m_cachedInitialStyle;

    WeakHashSet<MediaCanStartListener> m_mediaCanStartListeners;
    WeakHashSet<DisplayChangedObserver> m_displayChangedObservers;
    WeakHashSet<ScreenPropertiesChangedObserver> m_screenPropertiesChangedObservers;

#if HAVE(SPATIAL_TRACKING_LABEL)
    WeakHashSet<DefaultSpatialTrackingLabelChangedObserver> m_defaultSpatialTrackingLabelChangedObservers;
#endif

#if ENABLE(FULLSCREEN_API)
    const std::unique_ptr<DocumentFullscreen> m_fullscreen;
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    const std::unique_ptr<DocumentImmersive> m_immersive;
#endif

    WeakHashSet<HTMLImageElement, WeakPtrImplWithEventTargetData> m_dynamicMediaQueryDependentImages;

    // Intersection observers in which the root is local to this document.
    Vector<WeakPtr<IntersectionObserver>> m_localIntersectionObservers;

    // Intersection observers in which the root is remote (in a different process)
    // With the way Intersection Observers is designed, the only possible scenario
    // is if the observer has the root as the main frame's document, and the main
    // frame is in another process.
    Vector<WeakPtr<IntersectionObserver>> m_remoteIntersectionObservers;

    Timer m_intersectionObserversInitialUpdateTimer;
    // This is only non-null when this document is an explicit root.
    const std::unique_ptr<IntersectionObserverData> m_intersectionObserverData;

    Vector<WeakPtr<ResizeObserver>> m_resizeObservers;

    RefPtr<ViewTransition> m_activeViewTransition;
    Vector<Ref<ViewTransition>> m_viewTransitionUpdateCallbackQueue;

    std::optional<std::pair<QualifiedName, WeakPtr<Element, WeakPtrImplWithEventTargetData>>> m_cachedFirstElementWithAttribute;

    Timer m_loadEventDelayTimer;

    CompletionHandler<void()> m_whenWindowLoadEventOrDestroyed;

    WeakHashMap<Node, std::unique_ptr<QuerySelectorResults>, WeakPtrImplWithEventTargetData> m_querySelectorResults;

    ViewportArguments m_viewportArguments;
    SafeAreaInsetOptIn m_safeAreaInsetOptIn { SafeAreaInsetOptIn::Undetermined };

    DocumentEventTiming m_eventTiming;
    mutable std::unique_ptr<LargestContentfulPaintData> m_largestContentfulPaintData;

    const RefPtr<MediaQueryMatcher> m_mediaQueryMatcher;

#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
    EventTargetSet m_touchEventTargets;
#endif

    EventTargetSet m_wheelEventTargets;

    MonotonicTime m_lastHandledUserGestureTimestamp;
    MonotonicTime m_userActivatedMediaFinishedPlayingTimestamp;
    Markable<MonotonicTime> m_mostRecentAudiblePlaybackEndedTime;

    void clearScriptedAnimationController();
    RefPtr<ScriptedAnimationController> m_scriptedAnimationController;

    const std::unique_ptr<IdleCallbackController> m_idleCallbackController;

#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    const std::unique_ptr<DeviceMotionClient> m_deviceMotionClient;
    const std::unique_ptr<DeviceMotionController> m_deviceMotionController;
    const std::unique_ptr<DeviceOrientationClient> m_deviceOrientationClient;
    const std::unique_ptr<DeviceOrientationController> m_deviceOrientationController;
#endif

    Timer m_pendingTasksTimer;
    Vector<Task> m_pendingTasks;

    std::unique_ptr<TextAutoSizing> m_textAutoSizing;

    const RefPtr<HighlightRegistry> m_highlightRegistry;
    const RefPtr<HighlightRegistry> m_fragmentHighlightRegistry;
    const RefPtr<HighlightRegistry> m_textExtractionHighlightRegistry;
#if ENABLE(APP_HIGHLIGHTS)
    const RefPtr<HighlightRegistry> m_appHighlightRegistry;
    const std::unique_ptr<AppHighlightStorage> m_appHighlightStorage;
#endif

    Timer m_visualUpdatesSuppressionTimer;

    void clearSharedObjectPool();
    Timer m_sharedObjectPoolClearTimer;

    std::unique_ptr<DocumentSharedObjectPool> m_sharedObjectPool;

    using LocaleIdentifierToLocaleMap = HashMap<AtomString, std::unique_ptr<Locale>>;
    LocaleIdentifierToLocaleMap m_localeCache;

    GCMember<Document> m_templateDocument; // Set once.
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_templateDocumentHost; // Manually managed weakref (backpointer from m_templateDocument).

    GCMember<DocumentFragment> m_documentFragmentForInnerOuterHTML;

    const RefPtr<CSSFontSelector> m_fontSelector;
    const std::unique_ptr<DocumentFontLoader> m_fontLoader;

    WeakHashSet<MediaProducer> m_audioProducers;
    WeakPtr<SpeechRecognition> m_activeSpeechRecognition;

    WeakListHashSet<ShadowRoot, WeakPtrImplWithEventTargetData> m_inDocumentShadowRoots;

    HashSet<AtomString> m_customElementUpgradeCandidateLocalNames;

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
    using TargetIdToClientMap = HashMap<PlaybackTargetClientContextIdentifier, WeakPtr<MediaPlaybackTargetClient>>;
    TargetIdToClientMap m_idToClientMap;
    using TargetClientToIdMap = WeakHashMap<MediaPlaybackTargetClient, PlaybackTargetClientContextIdentifier>;
    TargetClientToIdMap m_clientToIDMap;
#endif

    RefPtr<IDBClient::IDBConnectionProxy> m_idbConnectionProxy;

#if ENABLE(ATTACHMENT_ELEMENT)
    NodeMemberMap<String, HTMLAttachmentElement> m_attachmentIdentifierToElementMap;
#endif

    Timer m_didAssociateFormControlsTimer;
    Timer m_cookieCacheExpiryTimer;

    const RefPtr<SocketProvider> m_socketProvider;

    String m_cachedDOMCookies;

    std::unique_ptr<ViewTransitionParams> m_inboundViewTransitionParams;

    Markable<WallTime> m_overrideLastModified;

    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_associatedFormControls;
#if ENABLE(ADAPTIVE_DARK_MODE)
    std::unique_ptr<AXCustomColorModeController> m_axCustomColorModeController;
#endif

#if __has_include(<WebKitAdditions/DocumentAdditions.h>)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnon-modular-include-in-module"
#include <WebKitAdditions/DocumentAdditions.h>
#pragma clang diagnostic pop
#endif

    const std::unique_ptr<OrientationNotifier> m_orientationNotifier;
    const RefPtr<Logger> m_logger;

    RefPtr<DocumentTimeline> m_timeline;
    const std::unique_ptr<AnimationTimelinesController> m_timelinesController;
    const std::unique_ptr<StyleOriginatedTimelinesController> m_styleOriginatedTimelinesController;

    RefPtr<WindowEventLoop> m_eventLoop;
    const std::unique_ptr<EventLoopTaskGroup> m_documentTaskGroup;

    RefPtr<SWClientConnection> m_serviceWorkerConnection;

    RegistrableDomain m_registrableDomainRequestedPageSpecificStorageAccessWithUserInteraction { };
    String m_referrerOverride;
    
    std::optional<FixedVector<CSSPropertyID>> m_exposedComputedCSSPropertyIDs;

    const RefPtr<PaintWorklet> m_paintWorklet;
    HashMap<String, Ref<PaintWorkletGlobalScope>> m_paintWorkletGlobalScopes;

#if ENABLE(CONTENT_CHANGE_OBSERVER)
    const std::unique_ptr<ContentChangeObserver> m_contentChangeObserver;
    const std::unique_ptr<DOMTimerHoldingTank> m_domTimerHoldingTank;
#endif

#if ENABLE(PICTURE_IN_PICTURE_API)
    WeakPtr<HTMLVideoElement> m_pictureInPictureElement;
#endif

    std::unique_ptr<TextManipulationController> m_textManipulationController;

    const RefPtr<UndoManager> m_undoManager;
    const std::unique_ptr<Editor> m_editor;
    const UniqueRef<FrameSelection> m_selection;

    String m_fragmentDirective;

    const Ref<FragmentDirective> m_fragmentDirectiveForBindings;

    // This document's own elements (each list holds connected elements only). NodeMemberOrderedSets: the
    // document traces them; pins would keep a document that has an open popover or dialog alive forever.
    NodeMemberOrderedSet<Element> m_topLayerElements;
    NodeMemberOrderedSet<HTMLElement> m_autoPopoverList;
    NodeMemberOrderedSet<HTMLElement> m_hintPopoverList;
    NodeMemberOrderedSet<HTMLDialogElement> m_openDialogsList;
    unsigned m_popoverShowOrHideDepth { 0 };

    WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData> m_popoverPointerDownTarget;
    WeakPtr<HTMLElement, WeakPtrImplWithEventTargetData> m_popoverHintPointerDownTarget;
    WeakPtr<HTMLDialogElement, WeakPtrImplWithEventTargetData> m_dialogPointerDownTarget;

#if ENABLE(WEB_RTC)
    RefPtr<RTCNetworkManager> m_rtcNetworkManager;
#endif

    Vector<Function<void()>> m_whenIsVisibleHandlers;

    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_elementsWithPendingUserAgentShadowTreeUpdates;

    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_renderBlockingElements;

    const RefPtr<DeferredFetchRegistry> m_deferredFetchRegistry;
    const RefPtr<ReportingScope> m_reportingScope;

    const std::unique_ptr<WakeLockManager> m_wakeLockManager;
    std::unique_ptr<SleepDisabler> m_sleepDisabler;

#if ENABLE(MEDIA_STREAM)
    size_t m_activeMediaElementsWithMediaStreamCount { 0 };
    HashSet<Ref<RealtimeMediaSource>> m_captureSources;
    bool m_isUpdatingCaptureAccordingToMutedState { false };
    bool m_shouldListenToVoiceActivity { false };
#endif

    struct PendingScrollEventTargetList;
    std::unique_ptr<PendingScrollEventTargetList> m_pendingScrollEventTargetList;

    WeakHashSet<ValidationMessage> m_validationMessagesToPosition;

    MediaProducerMediaStateFlags m_mediaState;

    unsigned m_writeRecursionDepth { 0 };
    unsigned m_numberOfRejectedSyncXHRs { 0 };
    unsigned m_parserYieldTokenCount { 0 };

    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_disabledFieldsetElements;
    unsigned m_connectedDisabledFieldsetElementsCount { 0 };
    WeakHashSet<Element, WeakPtrImplWithEventTargetData> m_dataListElements;
    unsigned m_deferredLifecycleEventCount { 0 };

    OptionSet<ListenerType> m_listenerTypes;
    MemoryCompactRobinHoodHashMap<AtomString, EventListenerCounts> m_eventListenerCounts;
    unsigned m_connectedPluginElementCount { 0 };

    int m_loadEventDelayCount { 0 };
    unsigned m_lastStyleUpdateSizeForTesting { 0 };
    RefPtr<SecurityOrigin> m_loadSourceOriginOverrideForTesting;
    size_t m_styleInvalidationTraversalCountForTesting { 0 };

    // https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#throw-on-dynamic-markup-insertion-counter
    unsigned m_throwOnDynamicMarkupInsertionCount { 0 };

    // https://html.spec.whatwg.org/multipage/document-lifecycle.html#unload-counter
    unsigned m_unloadCounter { 0 };

    // https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#ignore-destructive-writes-counter
    unsigned m_ignoreDestructiveWriteCount { 0 };

    unsigned m_activeParserCount { 0 };
    unsigned m_styleRecalcCount { 0 };

    enum class PageStatus : uint8_t { None, Shown, Hidden };
    PageStatus m_lastPageStatus { PageStatus::None };

    // Because the CSS JIT needs an offset to this data member, we have to store it both here and in DocumentSyncData.
    DocumentClasses m_documentClasses;

    TextDirection m_documentElementTextDirection;

    DesignMode m_designMode { DesignMode::Off };
    BackForwardCacheState m_backForwardCacheState { NotInBackForwardCache };
    ReadyState m_readyState { ReadyState::Complete };

    MutationObserverOptions m_mutationObserverTypes;

    OptionSet<DisabledAdaptations> m_disabledAdaptations;

    OptionSet<VisualUpdatesPreventedReason> m_visualUpdatesPreventedReasons;

    FocusTrigger m_latestFocusTrigger { };

    OptionSet<ContentRelevancy> m_contentRelevancyUpdate;

    StandaloneStatus m_xmlStandalone { StandaloneStatus::Unspecified };

#if ENABLE(DARK_MODE_CSS)
    OptionSet<ColorScheme> m_colorScheme;
    bool m_allowsColorSchemeTransformations { true };
#endif

    TextScaleMeta m_textScaleMeta { TextScaleMeta::Legacy };

    DocumentCompatibilityMode m_compatibilityMode { DocumentCompatibilityMode::NoQuirksMode };

    Vector<Function<void()>> m_pendingCompressionDictionaryLoads;

    RenderTreeState m_renderTreeState { RenderTreeState::NotBuilt };

    OriginKeyed m_isOriginKeyed { OriginKeyed::No };
    Markable<AgentClusterIdentifier> m_agentClusterIdentifier;

    // These flags are kept as full bool members rather than joining the bitfield block below
    // because they are bound by reference (via SetForScope or std::exchange), which a bitfield
    // cannot be.
    // But sometimes you need to ignore pending stylesheet count to
    // force an immediate layout when requested by JS.
    bool m_ignorePendingStylesheets { false };
    bool m_inRenderTreeUpdate { false };
    bool m_isInStyleInterleavedLayout { false };
    bool m_renderingIsSuppressedForViewTransition { false };
    bool m_enableRenderingIsSuppressedForViewTransitionAfterUpdateRendering { false };
#if ASSERT_ENABLED
    bool m_inHitTesting { false };
#endif

    // Consolidated boolean flags. Keep these together so the compiler packs them into a few
    // bytes instead of one byte-plus-padding each.
    bool m_hasXMLDeclaration : 1 { false };
    bool m_constructionDidFinish : 1 { false };
    bool m_activeParserWasAborted : 1 { false };
    bool m_writeRecursionIsTooDeep : 1 { false };
    bool m_wellFormed : 1 { false };
    bool m_createRenderers : 1 { true };
    bool m_hasNodesWithMissingStyle : 1 { false };
    bool m_hasElementUsingStyleBasedEditability : 1 { false };
    bool m_focusNavigationStartingNodeIsRemoved : 1 { false };
    bool m_printing : 1 { false };
    bool m_paginatedForScreen : 1 { false };
    bool m_compatibilityModeLocked : 1 { false }; // This is cheaper than making setCompatibilityMode virtual.

    // FIXME: Merge these 2 variables into an enum. Also, FrameLoader::m_didCallImplicitClose
    // is almost a duplication of this data, so that should probably get merged in too.
    // FIXME: Document::m_processingLoadEvent and DocumentLoader::m_wasOnloadDispatched are roughly the same
    // and should be merged.
    bool m_processingLoadEvent : 1 { false };
    bool m_loadEventFinished : 1 { false };
    bool m_visuallyOrdered : 1 { false };
    bool m_bParsing : 1 { false }; // FIXME: rename
    bool m_needsFullStyleRebuild : 1 { false };
    bool m_inStyleRecalc : 1 { false };
    bool m_isResolvingTreeStyle : 1 { false };
    bool m_gotoAnchorNeededAfterStylesheetsLoad : 1 { false };
    bool m_isSynthesized : 1 { false };
    bool m_isNonRenderedPlaceholder : 1 { false };
    bool m_sawElementsInKnownNamespaces : 1 { false };
    bool m_isSrcdocDocument : 1 { false };
    bool m_isSecureContext : 1 { true };
    bool m_hasUnpartitionedStorageAccess : 1 { false };
    bool m_hasPreparedForDestruction : 1 { false };
    bool m_hasStyleWithViewportUnits : 1 { false };
    bool m_needsDOMWindowResizeEvent : 1 { false };
    bool m_needsVisualViewportResizeEvent : 1 { false };
    bool m_needsVisualViewportScrollEvent : 1 { false };
    bool m_isTimerThrottlingEnabled : 1 { false };
    bool m_isSuspended : 1 { false };
    bool m_scheduledTasksAreSuspended : 1 { false };
    bool m_areDeviceMotionAndOrientationUpdatesSuspended : 1 { false };
    bool m_didEnqueueFirstContentfulPaint : 1 { false };
    bool m_mayHaveRenderedSVGForeignObjects : 1 { false };
    bool m_mayHaveRenderedSVGRootElements : 1 { false };
    bool m_userHasInteractedWithMediaElement : 1 { false };
    bool m_hasEverHadSelectionInsideTextFormControl : 1 { false };
    bool m_updateTitleTaskScheduled : 1 { false };
    bool m_shouldPreventEnteringBackForwardCacheForTesting : 1 { false };
    bool m_hasLoadedThirdPartyScript : 1 { false };
    bool m_hasLoadedThirdPartyFrame : 1 { false };
    bool m_hasVisuallyNonEmptyCustomContent : 1 { false };
    bool m_visibilityHiddenDueToDismissal : 1 { false };
    bool m_shouldNotFireMutationEvents : 1 { false };
    bool m_hasViewTransitionPseudoElementTree : 1 { false };
    bool m_isDirAttributeDirty : 1 { false };
    bool m_usesHeadingOffsetAttribute : 1 { false };
    bool m_scheduledDeferredAXObjectCacheUpdate : 1 { false };
    bool m_wasRemovedLastRefCalled : 1 { false };
    bool m_hasBeenRevealed : 1 { false };
    bool m_visualUpdatesAllowedChangeRequiresLayoutMilestones : 1 { false };
    bool m_visualUpdatesAllowedChangeCompletesPageTransition : 1 { false };
    bool m_requiresTrustedTypes : 1 { false };
#if ENABLE(XSLT)
    bool m_hasPendingXSLTransforms : 1 { false };
    bool m_hasLoggedXSLTDeprecationWarning : 1 { false };
#endif
    bool m_hasLoggedXMLExternalEntityDeprecationWarning : 1 { false };
#if ENABLE(MEDIA_STREAM)
    bool m_hasHadCaptureMediaStreamTrack : 1 { false };
#endif
#if HAVE(SUPPORT_HDR_DISPLAY)
    bool m_hasHDRContent : 1 { false };
#endif
#if ENABLE(TOUCH_ACTION_REGIONS)
    bool m_mayHaveElementsWithNonAutoTouchAction : 1 { false };
#endif
#if ENABLE(EDITABLE_REGION)
    bool m_mayHaveEditableElements : 1 { false };
#endif
    bool m_mayHaveListBoxes : 1 { false };
#if ENABLE(TELEPHONE_NUMBER_DETECTION)
    bool m_isTelephoneNumberParsingAllowed : 1 { true };
#endif

    static bool hasEverCreatedAnAXObjectCache;

    const RefPtr<ResizeObserver> m_resizeObserverForContainIntrinsicSize;

    const std::optional<FrameIdentifier> m_frameIdentifier;
    std::optional<bool> m_cachedCookiesEnabled;

    mutable std::unique_ptr<CSSParserContext> m_cachedCSSParserContext;
    mutable std::unique_ptr<PermissionsPolicy> m_permissionsPolicy;

    mutable std::unique_ptr<AXObjectCache> m_axObjectCache;
#if !ENABLE_ACCESSIBILITY_LOCAL_FRAME
    mutable WeakPtr<AXObjectCache> m_topAXObjectCache;
#endif
    RefPtr<FrameMemoryMonitor> m_frameMemoryMonitor;

#if ENABLE(CONTENT_EXTENSIONS)
    const RefPtr<ResourceMonitor> m_resourceMonitor;
#endif

    const RefPtr<CSSCalc::RandomCachingKeyMap> m_randomCachingKeyMap;

    const Ref<DocumentSyncData> m_syncData;

    Vector<Ref<LoadableSpeculationRules>> m_loadableSpeculationRules;

    CachedSetInnerHTML m_cachedSetInnerHTML;
}; // class Document

// The live documents of Document::allDocumentsMap(). Like iterating the map's values when they were WeakRefs,
// but entries that a GC has cleared are skipped. The iterator owns the WeakRef it yields, so
// `for (auto& document : Document::allDocuments())` binds to it for the duration of the loop body.
class Document::AllDocumentsRange {
public:
    using WeakDocument = WeakRef<Document, WeakPtrImplWithEventTargetData>;

    class iterator {
    public:
        iterator(DocumentsMap::iterator position, DocumentsMap::iterator end)
            : m_position(position)
            , m_end(end)
        {
            skipClearedEntries();
        }

        const WeakDocument& operator*() const { return *m_current; }
        const WeakDocument* operator->() const { return &*m_current; }
        iterator& operator++()
        {
            ++m_position;
            skipClearedEntries();
            return *this;
        }
        bool operator==(const iterator& other) const { return m_position == other.m_position; }

    private:
        void skipClearedEntries()
        {
            m_current = std::nullopt;
            while (m_position != m_end && !m_position->value)
                ++m_position;
            if (m_position != m_end)
                m_current.emplace(*m_position->value);
        }

        DocumentsMap::iterator m_position;
        DocumentsMap::iterator m_end;
        std::optional<WeakDocument> m_current;
    };

    explicit AllDocumentsRange(DocumentsMap& map)
        : m_map(map)
    {
    }

    iterator begin() const { return { m_map.begin(), m_map.end() }; }
    iterator end() const { return { m_map.end(), m_map.end() }; }

    unsigned computeSize() const
    {
        unsigned size = 0;
        for (auto& document : m_map.values()) {
            if (document)
                ++size;
        }
        return size;
    }
    bool computeIsEmpty() const { return begin() == end(); }

private:
    DocumentsMap& m_map;
};

inline AXObjectCache* Document::existingAXObjectCache() const
{
    if (!hasEverCreatedAnAXObjectCache)
        return nullptr;
    return existingAXObjectCacheSlow();
}

inline bool Document::hasBrowsingContext() const
{
    return hasFrame();
}

RefPtr<Element> eventTargetElementForDocument(Document*);

WTF::TextStream& operator<<(WTF::TextStream&, const Document&);
WTF::TextStream& operator<<(WTF::TextStream&, const Document::VisualUpdatesPreventedReason&);

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::Document)
    static bool isType(const WebCore::ScriptExecutionContext& context) { return context.isDocument(); }
    static bool isType(const WebCore::Node& node) { return node.isDocumentNode(); }
    static bool isType(const WebCore::EventTarget& target)
    {
        auto* node = dynamicDowncast<WebCore::Node>(target);
        return node && isType(*node);
    }
SPECIALIZE_TYPE_TRAITS_END()
