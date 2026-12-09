/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 *           (C) 2006 Alexey Proskuryakov (ap@webkit.org)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) 2008-2014 Google Inc. All rights reserved.
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) Research In Motion Limited 2010-2011. All rights reserved.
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

#include "config.h"
#include "Document.h"

#include "AXIsolatedTree.h"
#include "AXObjectCacheInlines.h"
#include "AnimationTimelinesController.h"
#include "AnimationTriggersController.h"
#include "ApplicationManifest.h"
#include "AriaNotifyOptions.h"
#include "Attr.h"
#include "BeforeUnloadEvent.h"
#include "CDATASection.h"
#include "CSSAnimation.h"
#include "CSSCalcRandomCachingKeyMap.h"
#include "CSSFontSelector.h"
#include "CSSKeywordColor.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParserConsumer+ColorAdjust.h"
#include "CSSSerializationContext.h"
#include "CSSStyleProperties.h"
#include "CSSStyleSheet.h"
#include "CSSViewTransitionRule.h"
#include "CachedCSSStyleSheet.h"
#include "CachedFontLoadRequest.h"
#include "CachedFrame.h"
#include "CachedResourceLoader.h"
#include "CanvasRenderingContext2D.h"
#include "CaretPosition.h"
#include "CaretPositionFromPointOptions.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "Comment.h"
#include "CommonAtomStrings.h"
#include "CommonVM.h"
#include "ComposedTreeAncestorIterator.h"
#include "ComposedTreeIterator.h"
#include "CompositionEvent.h"
#include "ContentSecurityPolicy.h"
#include "ContentVisibilityDocumentState.h"
#include "ContentfulPaintChecker.h"
#include "Cookie.h"
#include "CookieJar.h"
#include "CrossOriginMode.h"
#include "CryptoClient.h"
#include "ContainerNodeInlines.h"
#include "CustomEffect.h"
#include "CustomElementReactionQueue.h"
#include "CustomElementRegistry.h"
#include "CustomEvent.h"
#include "DOMAudioSession.h"
#include "DOMCSSPaintWorklet.h"
#include "DOMImplementation.h"
#include "DOMRect.h"
#include "DOMTimer.h"
#include "DateComponents.h"
#include "DebugPageOverlays.h"
#include "DebuggerSuspensionController.h"
#include "DeferredFetchRegistry.h"
#include "DeprecatedGlobalSettings.h"
#include "DocumentFontLoader.h"
#include "DocumentFragment.h"
#include "DocumentFullscreen.h"
#include "DocumentInlines.h"
#include "DocumentLoader.h"
#include "DocumentMarkerController.h"
#include "DocumentQuirks.h"
#include "DocumentResourceLoader.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentSharedObjectPool.h"
#include "DocumentStorageAccess.h"
#include "DocumentSyncData.h"
#include "DocumentTimeline.h"
#include "DocumentType.h"
#include "DocumentView.h"
#include "DocumentWindow.h"
#include "DragEvent.h"
#include "Editing.h"
#include "Editor.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementChildIteratorInlines.h"
#include "ElementCreationOptions.h"
#include "ElementIterator.h"
#include "ElementRareData.h"
#include "ElementTraversal.h"
#include "EmptyHTMLCollection.h"
#include "EventHandler.h"
#include "ExtensionStyleSheets.h"
#include "FocusController.h"
#include "FocusEvent.h"
#include "FocusOptions.h"
#include "FontCascadeInlines.h"
#include "FontFaceSet.h"
#include "FormController.h"
#include "FragmentDirective.h"
#include "FrameConsoleClient.h"
#include "FrameInlines.h"
#include "FrameLoader.h"
#include "FrameMemoryMonitor.h"
#include "GCFinalization.h"
#include "GPUCanvasContext.h"
#include "GarbageCollectionController.h"
#include "GenericCachedHTMLCollection.h"
#include "GraphicsTypes.h"
#include "HTMLAllCollection.h"
#include "HTMLAnchorElement.h"
#include "HTMLAttachmentElement.h"
#include "HTMLBaseElement.h"
#include "HTMLBodyElement.h"
#include "HTMLButtonElement.h"
#include "HTMLCanvasElement.h"
#include "HTMLCollectionInlines.h"
#include "HTMLConstructionSite.h"
#include "HTMLDialogElement.h"
#include "HTMLDocument.h"
#include "HTMLDocumentParserFastPath.h"
#include "HTMLElementFactory.h"
#include "HTMLFormControlElement.h"
#include "HTMLFrameElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLFrameSetElement.h"
#include "HTMLHeadElement.h"
#include "HTMLHtmlElement.h"
#include "HTMLIFrameElement.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HTMLLinkElement.h"
#include "HTMLMaybeFormAssociatedCustomElement.h"
#include "HTMLMediaElement.h"
#include "HTMLMetaElement.h"
#include "HTMLNameCollection.h"
#include "HTMLPictureElement.h"
#include "HTMLPlugInElement.h"
#include "HTMLScriptElement.h"
#include "HTMLSelectElement.h"
#include "HTMLStyleElement.h"
#include "HTMLTitleElement.h"
#include "HTMLUnknownElement.h"
#include "HTMLVideoElement.h"
#include "HTTPHeaderNames.h"
#include "HTTPParsers.h"
#include "HashChangeEvent.h"
#include "HighlightRegistry.h"
#include "History.h"
#include "HistoryController.h"
#include "HistoryItem.h"
#include "HitTestResult.h"
#include "IDBConnectionProxy.h"
#include "IDBOpenDBRequest.h"
#include "IdleCallbackController.h"
#include "ImageBitmapRenderingContext.h"
#include "ImageLoader.h"
#include "ImageOverlayController.h"
#include "ImportNodeOptions.h"
#include "InspectorInstrumentation.h"
#include "IntDegrees.h"
#include "IntersectionObserver.h"
#include "JSCustomElementInterface.h"
#include "JSDOMWindowBase.h"
#include "JSDOMWindowCustom.h"
#include "JSDocument.h"
#include "JSLazyEventListener.h"
#include "JSViewTransitionUpdateCallback.h"
#include "KeyboardEvent.h"
#include "KeyframeEffect.h"
#include "LargestContentfulPaint.h"
#include "LargestContentfulPaintData.h"
#include "LayoutDisallowedScope.h"
#include "LazyLoadElementObserver.h"
#include "LegacySchemeRegistry.h"
#include "LinkLoader.h"
#include "LoadableSpeculationRules.h"
#include "LoaderStrategy.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "LocalFrameViewLayoutContext.h"
#include "Logging.h"
#include "MediaCanStartListener.h"
#include "MediaProducer.h"
#include "MediaQueryList.h"
#include "MediaQueryMatcher.h"
#include "MediaSession.h"
#include "MediaStream.h"
#include "MessageEvent.h"
#include "MouseEventWithHitTestResults.h"
#include "MutationEvent.h"
#include "NameNodeList.h"
#include "NameValidation.h"
#include "Navigation.h"
#include "NavigationActivation.h"
#include "NavigationDisabler.h"
#include "NavigationRequester.h"
#include "NavigationScheduler.h"
#include "Navigator.h"
#include "NavigatorMediaSession.h"
#include "NestingLevelIncrementer.h"
#include "NetworkLoadPolicy.h"
#include "NodeIterator.h"
#include "NodeRareData.h"
#include "NodeWithIndex.h"
#include "NoiseInjectionPolicy.h"
#include "NotificationController.h"
#include "OpportunisticTaskScheduler.h"
#include "OrientationNotifier.h"
#include "OwnerPermissionsPolicyData.h"
#include "Page.h"
#include "PageGroup.h"
#include "PageInspectorController.h"
#include "PageRevealEvent.h"
#include "PageSwapEvent.h"
#include "PageTransitionEvent.h"
#include "PaintWorkletGlobalScope.h"
#include "Performance.h"
#include "PerformanceNavigationTiming.h"
#include "PingLoader.h"
#include "PlatformLocale.h"
#include "PlatformMediaSessionManager.h"
#include "PlatformScreen.h"
#include "PlatformStrategies.h"
#include "PluginDocument.h"
#include "PointerCaptureController.h"
#include "PointerEvent.h"
#include "PointerLockController.h"
#include "PolicyChecker.h"
#include "PopStateEvent.h"
#include "Position.h"
#include "ProcessingInstruction.h"
#include "PseudoClassChangeInvalidation.h"
#include "PublicSuffixStore.h"
#include "Quirks.h"
#include "RFC8941.h"
#include "RTCController.h"
#include "RTCNetworkManager.h"
#include "Range.h"
#include "RealtimeMediaSourceCenter.h"
#include "RenderBoxInlines.h"
#include "RenderChildIterator.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerModelObject.h"
#include "RenderLayoutState.h"
#include "RenderLineBreak.h"
#include "RenderObjectInlines.h"
#include "RenderTreeUpdater.h"
#include "RenderView.h"
#include "RenderWidgetInlines.h"
#include "ReportingScope.h"
#include "RequestAnimationFrameCallback.h"
#include "ResizeObserver.h"
#include "ResizeObserverEntry.h"
#include "ResolvedStyle.h"
#include "ResourceLoadObserver.h"
#include "ResourceMonitor.h"
#include "SVGDocument.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementFactory.h"
#include "SVGElementTypeHelpers.h"
#include "SVGNames.h"
#include "SVGSVGElement.h"
#include "SVGTitleElement.h"
#include "SVGUseElement.h"
#include "SWClientConnection.h"
#include "ScopedEventQueue.h"
#include "ScriptController.h"
#include "ScriptDisallowedScope.h"
#include "ScriptExecutionContextInlines.h"
#include "ScriptModuleLoader.h"
#include "ScriptRunner.h"
#include "ScriptSourceCode.h"
#include "ScriptTrackingPrivacyCategory.h"
#include "ScriptedAnimationController.h"
#include "ScrollAnimator.h"
#include "ScrollbarTheme.h"
#include "ScrollingCoordinator.h"
#include "SecurityOrigin.h"
#include "SecurityOriginData.h"
#include "SecurityOriginPolicy.h"
#include "SecurityPolicy.h"
#include "SegmentedString.h"
#include "SelectPopoverElement.h"
#include "SelectorQuery.h"
#include "SerializedNode.h"
#include "ServiceWorkerClientData.h"
#include "ServiceWorkerContainer.h"
#include "ServiceWorkerProvider.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "Site.h"
#include "SleepDisabler.h"
#include "SocketProvider.h"
#if ENABLE(SPATIAL_PORTAL)
#include "SpatialPortalController.h"
#endif
#include "SpeculationRules.h"
#include "SpeculationRulesMatcher.h"
#include "SpeechRecognition.h"
#include "StartViewTransitionOptions.h"
#include "StaticNodeList.h"
#include "StorageEvent.h"
#include "StringCallback.h"
#include "StyleAdjuster.h"
#include "StyleColorOptions.h"
#include "StyleColorScheme.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleDocumentScope.h"
#include "StyleFontSizeFunctions.h"
#include "StyleOriginatedTimelinesController.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleProperties.h"
#include "StyleResolveForDocument.h"
#include "StyleResolver.h"
#include "StyleSheetContents.h"
#include "StyleSheetList.h"
#include "StyleTreeResolverInlines.h"
#include "StyleUpdate.h"
#include "StyleZoomPrimitivesInlines.h"
#include "SubresourceLoader.h"
#include "SystemPreviewInfo.h"
#include "TextAutoSizing.h"
#include "TextEvent.h"
#include "TextIterator.h"
#include "TextManipulationController.h"
#include "TextNodeTraversal.h"
#include "TextResourceDecoder.h"
#include "TextTrack.h"
#include "TextTrackCueList.h"
#include "TextTrackList.h"
#include "TouchAction.h"
#include "TransformSource.h"
#include "TreeScopeInlines.h"
#include "TreeWalker.h"
#include "TrustedType.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "UndoManager.h"
#include "UserGestureIndicator.h"
#include "UserMediaController.h"
#include "UserScript.h"
#include "VTTCue.h"
#include "ValidationMessage.h"
#include "ValidationMessageClient.h"
#include "ViewTransition.h"
#include "ViewTransitionUpdateCallback.h"
#include "ViolationReportType.h"
#include "VisibilityChangeClient.h"
#include "VisibilityState.h"
#include "VisitedLinkState.h"
#include "VisualViewport.h"
#include "WakeLockManager.h"
#include "WebAnimation.h"
#include "WebAnimationUtilities.h"
#include "WebCoreOpaqueRootInlines.h"
#include "WebRTCProvider.h"
#include "WheelEvent.h"
#include "WindowEventLoop.h"
#include "WindowFeatures.h"
#include "XMLDocument.h"
#include "XMLDocumentParser.h"
#include "XMLNSNames.h"
#include "XMLNames.h"
#include "XPathEvaluator.h"
#include "XPathExpression.h"
#include "XPathNSResolver.h"
#include "XPathResult.h"
#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/RegularExpression.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/SlotVisitorInlines.h>
#include <JavaScriptCore/VM.h>
#include <JavaScriptCore/WeakInlines.h>
#include <algorithm>
#include <ctime>
#include <ranges>
#include <wtf/ASCIICType.h>
#include <wtf/Assertions.h>
#include <wtf/Borrow.h>
#include <wtf/CryptographicallyRandomNumber.h>
#include <wtf/HexNumber.h>
#include <wtf/Language.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/SetForScope.h>
#include <wtf/SystemTracing.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UUID.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuffer.h>
#include <wtf/text/TextPosition.h>
#include <wtf/text/TextStream.h>

#if ENABLE(APP_HIGHLIGHTS)
#include "AppHighlightStorage.h"
#endif

#if ENABLE(DEVICE_ORIENTATION)
#include "DeviceMotionData.h"
#include "DeviceMotionEvent.h"
#include "DeviceOrientationData.h"
#include "DeviceOrientationEvent.h"
#endif

#if ENABLE(CONTENT_CHANGE_OBSERVER)
#include "ContentChangeObserver.h"
#include "DOMTimerHoldingTank.h"
#endif

#if PLATFORM(COCOA)
#include "FontCacheCoreText.h"
#endif

#if PLATFORM(IOS_FAMILY)
#include "DeviceMotionClientIOS.h"
#include "DeviceMotionController.h"
#include "DeviceOrientationClientIOS.h"
#include "DeviceOrientationController.h"
#include "Geolocation.h"
#include "NavigatorGeolocation.h"
#endif

#if ENABLE(IOS_GESTURE_EVENTS)
#include "GestureEvent.h"
#endif

#if ENABLE(MATHML)
#include "MathMLElement.h"
#include "MathMLElementFactory.h"
#include "MathMLNames.h"
#endif

#if ENABLE(MEDIA_STREAM)
#include "MediaStreamTrack.h"
#endif

#if ENABLE(PICTURE_IN_PICTURE_API)
#include "HTMLVideoElementPictureInPicture.h"
#endif

#if USE(QUICK_LOOK)
#include "QuickLook.h"
#endif

#if ENABLE(TOUCH_EVENTS)
#include "TouchEvent.h"
#endif

#if ENABLE(VIDEO)
#include "CaptionUserPreferences.h"
#include "CueMatch.h"
#endif

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
#include "MediaPlaybackTargetClient.h"
#endif

#if ENABLE(XSLT)
#include "XSLTProcessor.h"
#endif

#if ENABLE(WEBGL)
#include "WebGLRenderingContext.h"
#include "WebGL2RenderingContext.h"
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
#include "DocumentImmersive.h"
#endif

#if ENABLE(THREADED_ANIMATIONS)
#include "AcceleratedEffectStackUpdater.h"
#endif

#if __has_include(<WebKitAdditions/AXCustomColorModeController.h>)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

#define DOCUMENT_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [pageID=%" PRIu64 ", frameID=%" PRIu64 ", isMainFrame=%d] Document::" fmt, this, pageID() ? pageID()->toUInt64() : 0, frameID() ? frameID()->toUInt64() : 0, this->isTopDocument(), ##__VA_ARGS__)
#define DOCUMENT_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [pageID=%" PRIu64 ", frameID=%" PRIu64 ", isMainFrame=%d] Document::" fmt, this, pageID() ? pageID()->toUInt64() : 0, frameID() ? frameID()->toUInt64() : 0, this->isTopDocument(), ##__VA_ARGS__)

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(Document);

static_assert(gcWeakPtrBasesAreValid<Document>());
WTF_MAKE_TZONE_ALLOCATED_IMPL(DocumentParserYieldToken);

using namespace HTMLNames;
using namespace WTF::Unicode;

static const unsigned cMaxWriteRecursionDepth = 21;
bool Document::hasEverCreatedAnAXObjectCache = false;
static const Seconds maxIntervalForUserGestureForwardingAfterMediaFinishesPlaying { 1_s };

struct Document::PendingScrollEventTargetList {
    WTF_MAKE_TZONE_ALLOCATED(PendingScrollEventTargetList);

public:
    GCMemberVector<ContainerNode> targets;
    Vector<ScrollEventType> eventTypes;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(Document::PendingScrollEventTargetList);

static const Seconds intersectionObserversInitialUpdateDelay { 2000_ms };

static void CallbackForContainIntrinsicSize(const Vector<GCPersistent<ResizeObserverEntry>>& entries, ResizeObserver& observer)
{
    for (auto& entry : entries) {
        auto& target = entry->target();
        if (!target.isConnected()) {
            observer.unobserve(target);
            target.clearLastRememberedLogicalWidth();
            target.clearLastRememberedLogicalHeight();
            continue;
        }

        CheckedPtr box = target.renderBox();
        if (!box) {
            observer.unobserve(target);
            continue;
        }
        ASSERT(!isSkippedContentRoot(*box));
        ASSERT(box->style().containIntrinsicWidth().hasAuto() || box->style().containIntrinsicHeight().hasAuto());

        auto contentBoxSize = entry->contentBoxSize().at(0);
        if (box->style().logicalContainIntrinsicWidth().hasAuto()) {
            auto adjustedWidth = LayoutUnit { Style::applyingZoom<float>(contentBoxSize->inlineSize(), box->style()) };
            target.setLastRememberedLogicalWidth(adjustedWidth);
        }

        if (box->style().logicalContainIntrinsicHeight().hasAuto()) {
            auto adjustedHeight = LayoutUnit { Style::applyingZoom<float>(contentBoxSize->blockSize(), box->style()) };
            target.setLastRememberedLogicalHeight(adjustedHeight);
        }
    }
}

NODELETE static Widget* widgetForElement(Element* focusedElement)
{
    auto* renderer = focusedElement ? dynamicDowncast<RenderWidget>(focusedElement->renderer()) : nullptr;
    return renderer ? renderer->widget() : nullptr;
}

static bool acceptsEditingFocus(const Element& element)
{
    ASSERT(element.hasEditableStyle());

    auto* root = element.rootEditableElement();
    RefPtr frame = element.document().frame();
    if (!frame || !root)
        return false;

    return protect(frame->editor())->shouldBeginEditing(makeRangeSelectingNodeContents(*root));
}

static bool canAccessAncestor(const SecurityOrigin& activeSecurityOrigin, Frame* targetFrame)
{
    // targetFrame can be 0 when we're trying to navigate a top-level frame
    // that has a 0 opener.
    if (!targetFrame)
        return false;

    const bool isLocalActiveOrigin = activeSecurityOrigin.isLocal();
    for (Ref ancestor : inclusiveAncestorFrames(*targetFrame)) {
        // FIXME: Should be an ASSERT? Frames should alway have documents.
        if (auto* localAncestor = dynamicDowncast<LocalFrame>(ancestor); localAncestor && !localAncestor->document())
            return true;

        // Same-origin documents can be in different processes, such as when only one of them has a Document-Isolation-Policy.
        RefPtr ancestorSecurityOrigin = ancestor->frameDocumentSecurityOrigin();
        if (!ancestorSecurityOrigin)
            continue;
        if (activeSecurityOrigin.isSameOriginDomain(*ancestorSecurityOrigin))
            return true;

        // Allow file URL descendant navigation even when allowFileAccessFromFileURLs is false.
        // FIXME: It's a bit strange to special-case local origins here. Should we be doing
        // something more general instead?
        if (isLocalActiveOrigin && ancestorSecurityOrigin->isLocal())
            return true;
    }

    return false;
}

static void printNavigationErrorMessage(Document& document, Frame& frame, const URL& activeURL, ASCIILiteral reason)
{
    auto documentURL = frame.urlForConsoleLog();
    protect(document.window())->printErrorMessage(makeString("Unsafe JavaScript attempt to initiate navigation for frame with URL '"_s, protect(documentURL.string()), "' from frame with URL '"_s, protect(activeURL.string()), "'. "_s, reason, '\n'), MessageSource::Security);
}

uint64_t Document::s_globalTreeVersion = 0;

static const void* sharedLoggerOwner()
{
    static uint64_t owner = cryptographicallyRandomNumber<uint32_t>();
    return reinterpret_cast<const void*>(owner);
}

NODELETE static Logger*& staticSharedLogger()
{
    static Logger* logger;
    return logger;
}

const Logger& Document::sharedLogger()
{
    if (!staticSharedLogger()) {
        staticSharedLogger() = &Logger::create(sharedLoggerOwner()).leakRef();
        configureSharedLogger();
    }

    return *staticSharedLogger();
}

void Document::configureSharedLogger()
{
    RefPtr logger = staticSharedLogger();
    if (!logger)
        return;

    bool alwaysOnLoggingAllowed = !allDocumentsMap().isEmpty() && std::ranges::all_of(allDocumentsMap().values(), [](auto& weakDocument) {
        auto* document = weakDocument.get();
        return !document || document->isAlwaysOnLoggingAllowed();
    });
    logger->setEnabled(sharedLoggerOwner(), alwaysOnLoggingAllowed);
    bool hasFrontends = InspectorInstrumentationPublic::hasFrontends();
    logger->setHasEnabledInspector(hasFrontends);
}

void Document::addToDocumentsMap()
{
    auto addResult = allDocumentsMap().add(identifier(), *this);
    ASSERT_UNUSED(addResult, addResult.isNewEntry);

    configureSharedLogger();

    runAfterDeath(*this, [] {
        allDocumentsMap().removeIf([](auto& entry) {
            return !entry.value;
        });
        configureSharedLogger();
        ScriptExecutionContext::removeClearedEntriesFromContextsMap();
    });
}

void Document::removeFromDocumentsMap()
{
    ASSERT(allDocumentsMap().contains(identifier()));
    allDocumentsMap().remove(identifier());
    configureSharedLogger();
}

auto Document::allDocumentsMap() -> DocumentsMap&
{
    static MainThreadNeverDestroyed<DocumentsMap> documents;
    return documents;
}

auto Document::allDocuments() -> AllDocumentsRange
{
    return AllDocumentsRange { allDocumentsMap() };
}

static inline IntDegrees currentOrientation(LocalFrame* frame)
{
#if ENABLE(ORIENTATION_EVENTS)
    if (frame)
        return frame->orientation();
#else
    UNUSED_PARAM(frame);
#endif
    return 0;
}

Document::Document(LocalFrame* frame, const Settings& settings, const URL& url, DocumentClasses documentClasses, OptionSet<ConstructionFlag> constructionFlags, std::optional<ScriptExecutionContextIdentifier> identifier)
    : Document(frame, nullptr, nullptr, settings, url, documentClasses, constructionFlags, identifier)
{
}

Document::Document(Document& contextDocument, const URL& url, RefPtr<SecurityOriginPolicy>&& securityOriginPolicy, DocumentClasses documentClasses)
    : Document(nullptr, &contextDocument, WTF::move(securityOriginPolicy), contextDocument.m_settings, url, documentClasses, { }, std::nullopt)
{
}

Document::Document(LocalFrame* frame, Document* contextDocument, RefPtr<SecurityOriginPolicy>&& securityOriginPolicy, const Settings& settings, const URL& url, DocumentClasses documentClasses, OptionSet<ConstructionFlag> constructionFlags, std::optional<ScriptExecutionContextIdentifier> identifier)
    : ContainerNode(*this, NodeType::Document)
    , TreeScope(*this)
    , ScriptExecutionContext(Type::Document, identifier)
    , FrameDestructionObserver(frame)
    , m_settings(settings)
    , m_speculationRules(SpeculationRules::create())
    , m_contextDocument(contextDocument)
    , m_parserContentPolicy(DefaultParserContentPolicy)
    , m_creationURL(url)
    , m_domTreeVersion(++s_globalTreeVersion)
    , m_styleScope(makeUniqueRef<Style::DocumentScope>(*this))
    , m_styleRecalcTimer(*this, &Document::styleRecalcTimerFired)
#if !LOG_DISABLED
    , m_documentCreationTime(MonotonicTime::now())
#endif
#if ENABLE(XSLT)
    , m_applyPendingXSLTransformsTimer(*this, &Document::applyPendingXSLTransformsTimerFired)
#endif
    , m_xmlVersion("1.0"_s)
    , m_intersectionObserversInitialUpdateTimer(*this, &Document::intersectionObserversInitialUpdateTimerFired)
    , m_loadEventDelayTimer(*this, &Document::loadEventDelayTimerFired)
#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
    , m_deviceMotionClient(makeUnique<DeviceMotionClientIOS>(page() ? page()->deviceOrientationUpdateProvider() : nullptr))
    , m_deviceMotionController(makeUnique<DeviceMotionController>(*m_deviceMotionClient))
    , m_deviceOrientationClient(makeUnique<DeviceOrientationClientIOS>(page() ? page()->deviceOrientationUpdateProvider() : nullptr))
    , m_deviceOrientationController(makeUnique<DeviceOrientationController>(*m_deviceOrientationClient))
#endif
    , m_pendingTasksTimer(*this, &Document::pendingTasksTimerFired)
    , m_visualUpdatesSuppressionTimer(*this, &Document::visualUpdatesSuppressionTimerFired)
    , m_sharedObjectPoolClearTimer(*this, &Document::clearSharedObjectPool)
    , m_didAssociateFormControlsTimer(*this, &Document::didAssociateFormControlsTimerFired)
    , m_cookieCacheExpiryTimer(*this, &Document::invalidateDOMCookieCache)
    , m_socketProvider(page() ? &page()->socketProvider() : nullptr)
    , m_selection(makeUniqueRef<FrameSelection>(this))
    , m_fragmentDirectiveForBindings(FragmentDirective::create())
    , m_documentClasses(documentClasses)
    , m_latestFocusTrigger { FocusTrigger::Other }
    , m_isSynthesized(constructionFlags.contains(ConstructionFlag::Synthesized))
    , m_isNonRenderedPlaceholder(constructionFlags.contains(ConstructionFlag::NonRenderedPlaceholder))
    , m_frameIdentifier(frame ? std::optional(frame->frameID()) : std::nullopt)
    , m_syncData(DocumentSyncData::create())
{
    setEventTargetFlag(EventTargetFlag::IsConnected);
    addToDocumentsMap();

    // We depend on the url getting immediately set in subframes, but we
    // also depend on the url NOT getting immediately set in opened windows.
    // See fast/dom/early-frame-url.html
    // and fast/dom/location-new-window-no-crash.html, respectively.
    // FIXME: Can/should we unify this behavior?
    if ((frame && frame->ownerElement()) || !url.isEmpty())
        setURL(URL { url });

    if (!frame)
        setUsesNullCustomElementRegistry();

    initSecurityContext(WTF::move(securityOriginPolicy));

    InspectorInstrumentation::addEventListenersToNode(*this);
    setStorageBlockingPolicy(m_settings->storageBlockingPolicy());

    ASSERT(!m_quirks);
    ASSERT(!m_cachedResourceLoader);
    ASSERT(!m_extensionStyleSheets);
    ASSERT(!m_visitedLinkState);
    ASSERT(!m_markers);
    ASSERT(!m_scriptRunner);
    ASSERT(!m_moduleLoader);
#if ENABLE(FULLSCREEN_API)
    ASSERT(!m_fullscreen);
#endif
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    ASSERT(!m_immersive);
#endif
    ASSERT(!m_fontSelector);
    ASSERT(!m_fontLoader);
    ASSERT(!m_undoManager);
    ASSERT(!m_editor);
    ASSERT(!m_reportingScope);
    ASSERT(!hasEmptySecurityOriginPolicyAndContentSecurityPolicy() || !hasInitializedSecurityOriginPolicyOrContentSecurityPolicy());
    m_constructionDidFinish = true;

    // We walk all of the relevant enums to popular one at a time in a switch statement to make sure
    // that an engineer writes the relevant manual code whenever a new generated type is added.
    for (const DocumentSyncDataType dataType : allDocumentSyncDataTypes)
        populateDocumentSyncDataForNewlyConstructedDocument(dataType);

    if (!settings.mutationEventsEnabled())
        m_shouldNotFireMutationEvents = true;
}

void Document::populateDocumentSyncDataForNewlyConstructedDocument(DocumentSyncDataType dataType)
{
    switch (dataType) {
    case DocumentSyncDataType::DocumentClasses:
        m_syncData->documentClasses = m_documentClasses;
        break;
#if ENABLE(DOM_AUDIO_SESSION)
    case DocumentSyncDataType::AudioSessionType:
        m_syncData->audioSessionType = DOMAudioSession::Type::Auto;
        break;
    case DocumentSyncDataType::AudioSessionState:
        m_syncData->audioSessionState = DOMAudioSession::State::Inactive;
        break;
#endif
    case DocumentSyncDataType::LastNavigationWasAppInitiated:
        if (RefPtr frame = m_frame) {
            if (RefPtr documentLoader = frame->loader().documentLoader())
                m_syncData->lastNavigationWasAppInitiated = documentLoader->lastNavigationWasAppInitiated();
        }
        break;
    // The following either have default values that match a newly constructed document
    // or are populated other ways even on newly constructed documents.
    case DocumentSyncDataType::DocumentSecurityOrigin:
    case DocumentSyncDataType::DocumentURL:
    case DocumentSyncDataType::HasHadUserInteraction:
    case DocumentSyncDataType::HasInjectedUserScript:
    case DocumentSyncDataType::InitialScaleIgnoringContentSize:
    case DocumentSyncDataType::IsClosing:
    case DocumentSyncDataType::IsAutofocusProcessed:
    case DocumentSyncDataType::UserDidInteractWithPage:
    case DocumentSyncDataType::ViewportScaleLimits:
        break;
    }
}

void Document::createNewIdentifier()
{
    removeFromDocumentsMap();
    regenerateIdentifier();
    addToDocumentsMap();
}

Document& Document::create(Document& contextDocument)
{
    return create(contextDocument, URL(), contextDocument.securityOriginPolicy());
}

Document& Document::create(Document& contextDocument, const URL& url, RefPtr<SecurityOriginPolicy>&& securityOriginPolicy)
{
    auto& document = *new Document(contextDocument, url, WTF::move(securityOriginPolicy));
    document.addToContextsMap();
    return document;
}

Document& Document::createNonRenderedPlaceholder(LocalFrame& frame, const URL& url)
{
    auto& document = *new Document(&frame, frame.settings(), url, { }, { ConstructionFlag::NonRenderedPlaceholder });
    document.addToContextsMap();
    return document;
}

template<typename Visitor>
void Document::visitGCMembers(Visitor& visitor) const
{
    ContainerNode::visitGCMembers(visitor);
    visitTreeScopeGCMembers(visitor);

    m_focusNavigationStartingNode.visit(visitor, *this);
    m_focusedElement.visit(visitor, *this);
    m_hoveredElement.visit(visitor, *this);
    m_activeElement.visit(visitor, *this);
    m_documentElement.visit(visitor, *this);
    m_titleElement.visit(visitor, *this);
    m_transformSourceDocument.visit(visitor, *this);
    m_templateDocument.visit(visitor, *this);
    m_documentFragmentForInnerOuterHTML.visit(visitor, *this);
    m_cssCanvasElements.visit(visitor, *this);
    m_topLayerElements.visit(visitor, *this);
    m_autoPopoverList.visit(visitor, *this);
    m_hintPopoverList.visit(visitor, *this);
    m_openDialogsList.visit(visitor, *this);
#if ENABLE(ATTACHMENT_ELEMENT)
    m_attachmentIdentifierToElementMap.visit(visitor, *this);
#endif
    m_implementation.visit(visitor, *this);
    m_styleSheetList.visit(visitor, *this);
    m_currentScriptStack.visit(visitor, *this);

    auto visitPublished = [&](const auto& pointer, auto&& visit) {
        if (auto* object = pointer.get())
            visit(*Dependency::fence(object).consume(object));
    };
    visitPublished(m_editor, [&](const Editor& editor) {
        editor.visitGCMembers(visitor, *this);
    });
    visitPublished(m_pendingScrollEventTargetList, [&](const PendingScrollEventTargetList& list) {
        list.targets.visit(visitor, *this);
    });
    auto visitRegistry = [&](const HighlightRegistry& registry) {
        registry.visitHighlightsInGCThread(visitor);
    };
    visitPublished(m_highlightRegistry, visitRegistry);
    visitPublished(m_fragmentHighlightRegistry, visitRegistry);
    visitPublished(m_textExtractionHighlightRegistry, visitRegistry);
#if ENABLE(APP_HIGHLIGHTS)
    visitPublished(m_appHighlightRegistry, visitRegistry);
#endif

    addWebCoreOpaqueRoot(visitor, const_cast<ScriptExecutionContext*>(static_cast<const ScriptExecutionContext*>(this)));
}

template void Document::visitGCMembers(JSC::SlotVisitor&) const;
template void Document::visitGCMembers(JSC::AbstractSlotVisitor&) const;

void Document::gcClearWeakPointersOfOwnedObjects() const
{
#if ENABLE(FULLSCREEN_API)
    if (auto* fullscreen = m_fullscreen.get())
        gcClearWeakPtrFactories<CanMakeWeakPtr<DocumentFullscreen>>(*fullscreen);
#endif
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    if (auto* immersive = m_immersive.get())
        gcClearWeakPtrFactories<CanMakeWeakPtr<DocumentImmersive>>(*immersive);
#endif
    if (auto* fontLoader = m_fontLoader.get())
        gcClearWeakPtrFactories<CanMakeWeakPtr<DocumentFontLoader>>(*fontLoader);
    if (auto* storageAccess = m_documentStorageAccess.get())
        gcClearWeakPtrFactories<CanMakeWeakPtr<DocumentStorageAccess>>(*storageAccess);
#if ENABLE(CONTENT_CHANGE_OBSERVER)
    if (auto* contentChangeObserver = m_contentChangeObserver.get())
        contentChangeObserver->gcClearWeakPointersBecauseDocumentDied();
#endif
    if (auto* editor = m_editor.get())
        editor->gcClearWeakPointersBecauseDocumentDied();
    gcClearWeakPtrFactories<CanMakeWeakPtr<Style::Scope>>(m_styleScope.get());
    if (auto* wakeLockManager = m_wakeLockManager.get())
        gcClearWeakPtrFactories<VisibilityChangeClient>(*wakeLockManager);
}

Document::~Document()
{
    m_wasRemovedLastRefCalled = true;

    auto highlightRegistry = std::exchange(m_highlightRegistry, nullptr);
    auto fragmentHighlightRegistry = std::exchange(m_fragmentHighlightRegistry, nullptr);
    auto textExtractionHighlightRegistry = std::exchange(m_textExtractionHighlightRegistry, nullptr);
#if ENABLE(APP_HIGHLIGHTS)
    auto appHighlightRegistry = std::exchange(m_appHighlightRegistry, nullptr);
#endif
    if (CheckedPtr markers = m_markers)
        markers->detach();

    removeRejectedPromiseTracker();

    Vector<WeakPtr<IntersectionObserver>> intersectionObservers;
    if (m_intersectionObserverData) {
        // Document cannot be a target.
        ASSERT(m_intersectionObserverData->registrations.isEmpty());
        intersectionObservers = WTF::move(m_intersectionObserverData->observers);
    }

    m_localIntersectionObservers.clear();
    m_remoteIntersectionObservers.clear();

    RELEASE_ASSERT(!m_renderView);
    ASSERT(m_backForwardCacheState != InBackForwardCache);
    ASSERT(!m_parentTreeScope);
    ASSERT(m_disabledFieldsetElements.computeIsEmpty());
    ASSERT(m_ranges.computeIsEmpty());
    ASSERT(m_inDocumentShadowRoots.computeIsEmpty());

#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    auto deviceMotionController = std::exchange(m_deviceMotionController, nullptr);
    auto deviceMotionClient = std::exchange(m_deviceMotionClient, nullptr);
    auto deviceOrientationController = std::exchange(m_deviceOrientationController, nullptr);
    auto deviceOrientationClient = std::exchange(m_deviceOrientationClient, nullptr);
#endif

    // FIXME: Should we reset m_domWindow when we detach from the Frame?
    auto domWindow = std::exchange(m_domWindow, nullptr);

    m_moduleLoader = nullptr;

    auto deferredFetchRegistry = std::exchange(m_deferredFetchRegistry, nullptr);
    auto reportingScope = std::exchange(m_reportingScope, nullptr);
    auto sleepDisabler = std::exchange(m_sleepDisabler, nullptr);
    auto loadableSpeculationRules = std::exchange(m_loadableSpeculationRules, { });
    auto eventLoop = std::exchange(m_eventLoop, nullptr);
    auto documentTaskGroup = std::exchange(m_documentTaskGroup, nullptr);

    // Currently we believe that Document can never outlive the parser.
    // Although the Document may be replaced synchronously, DocumentParsers
    // generally keep at least one reference to an Element which would in turn
    // has a reference to the Document.  If you hit this ASSERT, then that
    // assumption is wrong. DocumentParser::detach() should ensure that even
    // if the DocumentParser outlives the Document it won't cause badness.
    ASSERT(!m_parser || m_parser->refCount() == 1);
    auto parser = std::exchange(m_parser, nullptr);

    auto axObjectCache = std::exchange(m_axObjectCache, nullptr);
#if !ENABLE_ACCESSIBILITY_LOCAL_FRAME
    m_topAXObjectCache = nullptr;
#endif

    auto decoder = std::exchange(m_decoder, nullptr);

    auto extensionStyleSheets = m_extensionStyleSheets ? m_extensionStyleSheets->takeStyleSheetsForDocumentDestruction() : Vector<Ref<CSSStyleSheet>> { };

    auto pendingFonts = m_fontLoader ? m_fontLoader->takeFontsToBeginLoadingAndStop() : Vector<CachedResourceHandle<CachedFont>> { };
    auto fontSelector = std::exchange(m_fontSelector, nullptr);
    auto cachedResourceLoader = std::exchange(m_cachedResourceLoader, nullptr);

    styleScope().clearResolver();

    // We must call clearRareData() here since a Document class inherits TreeScope
    // as well as Node. See a comment on TreeScope.h for the reason.
    if (hasRareData())
        clearRareData();

    auto whenWindowLoadEventOrDestroyed = std::exchange(m_whenWindowLoadEventOrDestroyed, { });

    auto lazyLoadElementObserver = std::exchange(m_lazyLoadElementObserver, nullptr);
    auto resizeObserverForContainIntrinsicSize = std::exchange(m_resizeObserverForContainIntrinsicSize, nullptr);
    auto contentVisibilityDocumentState = std::exchange(m_contentVisibilityDocumentState, nullptr);

    bool hasDeferredTeardown = highlightRegistry || fragmentHighlightRegistry || textExtractionHighlightRegistry
#if ENABLE(APP_HIGHLIGHTS)
        || appHighlightRegistry
#endif
        || !intersectionObservers.isEmpty()
#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
        || deviceMotionController || deviceMotionClient || deviceOrientationController || deviceOrientationClient
#endif
        || domWindow || deferredFetchRegistry || reportingScope || sleepDisabler || !loadableSpeculationRules.isEmpty() || eventLoop || documentTaskGroup || parser || axObjectCache || decoder
        || !extensionStyleSheets.isEmpty() || !pendingFonts.isEmpty() || fontSelector || cachedResourceLoader
        || whenWindowLoadEventOrDestroyed || lazyLoadElementObserver || resizeObserverForContainIntrinsicSize || contentVisibilityDocumentState;

    if (hasDeferredTeardown) {
        deferUntilAfterSweep([
            highlightRegistry = WTF::move(highlightRegistry),
            fragmentHighlightRegistry = WTF::move(fragmentHighlightRegistry),
            textExtractionHighlightRegistry = WTF::move(textExtractionHighlightRegistry),
#if ENABLE(APP_HIGHLIGHTS)
            appHighlightRegistry = WTF::move(appHighlightRegistry),
#endif
            intersectionObservers = WTF::move(intersectionObservers),
#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
            deviceMotionController = WTF::move(deviceMotionController),
            deviceMotionClient = WTF::move(deviceMotionClient),
            deviceOrientationController = WTF::move(deviceOrientationController),
            deviceOrientationClient = WTF::move(deviceOrientationClient),
#endif
            domWindow = WTF::move(domWindow),
            deferredFetchRegistry = WTF::move(deferredFetchRegistry),
            reportingScope = WTF::move(reportingScope),
            sleepDisabler = WTF::move(sleepDisabler),
            loadableSpeculationRules = WTF::move(loadableSpeculationRules),
            eventLoop = WTF::move(eventLoop),
            documentTaskGroup = WTF::move(documentTaskGroup),
            parser = WTF::move(parser),
            axObjectCache = WTF::move(axObjectCache),
            decoder = WTF::move(decoder),
            extensionStyleSheets = WTF::move(extensionStyleSheets),
            pendingFonts = WTF::move(pendingFonts),
            fontSelector = WTF::move(fontSelector),
            cachedResourceLoader = WTF::move(cachedResourceLoader),
            whenWindowLoadEventOrDestroyed = WTF::move(whenWindowLoadEventOrDestroyed),
            lazyLoadElementObserver = WTF::move(lazyLoadElementObserver),
            resizeObserverForContainIntrinsicSize = WTF::move(resizeObserverForContainIntrinsicSize),
            contentVisibilityDocumentState = WTF::move(contentVisibilityDocumentState)
        ]() mutable {
            for (auto* registry : { highlightRegistry.get(), fragmentHighlightRegistry.get(), textExtractionHighlightRegistry.get() }) {
                if (registry)
                    registry->clearForDocumentDestruction();
            }
#if ENABLE(APP_HIGHLIGHTS)
            if (appHighlightRegistry)
                appHighlightRegistry->clearForDocumentDestruction();
#endif

            for (auto& weakObserver : intersectionObservers) {
                if (RefPtr observer = weakObserver)
                    observer->rootDestroyed();
            }

#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
            if (deviceMotionClient)
                deviceMotionClient->deviceMotionControllerDestroyed();
            if (deviceOrientationClient)
                deviceOrientationClient->deviceOrientationControllerDestroyed();
            deviceMotionController = nullptr;
            deviceMotionClient = nullptr;
            deviceOrientationController = nullptr;
            deviceOrientationClient = nullptr;
#endif

            if (domWindow) {
                domWindow->resetUnlessSuspendedForDocumentSuspension();
                domWindow->removeAllEventListeners();
            }
            if (reportingScope)
                reportingScope->removeAllObservers();
            deferredFetchRegistry = nullptr;
            sleepDisabler = nullptr;
            loadableSpeculationRules.clear();
            documentTaskGroup = nullptr;
            if (eventLoop)
                eventLoop->removeClearedAssociatedContexts();
            if (parser)
                parser->detach();
            axObjectCache = nullptr;
            decoder = nullptr;
            for (auto& sheet : extensionStyleSheets)
                sheet->detachFromDocument();
            extensionStyleSheets.clear();
            if (cachedResourceLoader) {
                for (auto& fontHandle : pendingFonts)
                    cachedResourceLoader->decrementRequestCount(*fontHandle);
            }
            pendingFonts.clear();
            if (fontSelector)
                fontSelector->clearFonts();
            fontSelector = nullptr;
            cachedResourceLoader = nullptr;
            if (whenWindowLoadEventOrDestroyed)
                whenWindowLoadEventOrDestroyed();
        });
    }

    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(m_listsInvalidatedAtDocument.computeIsEmpty());
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(m_collectionsInvalidatedAtDocument.isEmptyIgnoringNullReferences());

    WTFEndSignpost(this, NavigationAndPaintTiming);

    markInDestructor();
}

void Document::commonTeardown()
{
    stopActiveDOMObjects();
    clearMicrotaskGlobalObjects();

#if ENABLE(FULLSCREEN_API)
    if (RefPtr fullscreen = m_fullscreen.get())
        fullscreen->clearPendingEvents();
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    if (RefPtr immersive = m_immersive.get())
        immersive->clearPendingEvents();
#endif

    if (CheckedPtr svgExtensions = svgExtensionsIfExists())
        svgExtensions->pauseAnimations();

    clearScriptedAnimationController();
    stopCanvasRecordingsForPrinting();

    m_documentFragmentForInnerOuterHTML.clear(*this);
    m_frameMemoryMonitor = nullptr;

    auto localIntersectionObservers = m_localIntersectionObservers;
    for (auto& weakLocalIntersectionObserver : localIntersectionObservers) {
        if (RefPtr localIntersectionObserver = weakLocalIntersectionObserver.get())
            localIntersectionObserver->disconnect();
    }

    auto remoteIntersectionObservers = m_remoteIntersectionObservers;
    for (auto& weakRemoteIntersectionObserver : remoteIntersectionObservers) {
        if (RefPtr remoteIntersectionObserver = weakRemoteIntersectionObserver.get())
            remoteIntersectionObserver->disconnect();
    }
    ASSERT(m_localIntersectionObservers.isEmpty());
    ASSERT(m_remoteIntersectionObservers.isEmpty());

    auto resizeObservers = m_resizeObservers;
    for (auto& weakResizeObserver : resizeObservers) {
        if (RefPtr resizeObserver = weakResizeObserver.get())
            resizeObserver->disconnect();
    }

    protect(scriptRunner())->clearPendingScripts();

    if (m_highlightRegistry)
        m_highlightRegistry->clear();
    if (m_fragmentHighlightRegistry)
        m_fragmentHighlightRegistry->clear();
    if (m_textExtractionHighlightRegistry)
        m_textExtractionHighlightRegistry->clear();
#if ENABLE(APP_HIGHLIGHTS)
    if (m_appHighlightRegistry)
        m_appHighlightRegistry->clear();
#endif
    if (m_pendingScrollEventTargetList) {
        m_pendingScrollEventTargetList->targets.clear(*this);
        m_pendingScrollEventTargetList->eventTypes.clear();
    }

    if (m_timelinesController)
        m_timelinesController->detachFromDocument();

    m_timeline = nullptr;
    m_associatedFormControls.clear();
    m_didAssociateFormControlsTimer.stop();

#if ENABLE(MEDIA_STREAM)
    auto captureSources = std::exchange(m_captureSources, { });
    for (auto& source : captureSources)
        source->endImmediatly();
#endif

#if ENABLE(WEB_RTC)
    if (RefPtr rtcNetworkManager = std::exchange(m_rtcNetworkManager, nullptr))
        rtcNetworkManager->close();
#endif

    m_lazyLoadElementObserver = nullptr;

    if (CheckedPtr markers = m_markers)
        markers->detach();
}

SUPPRESS_NODELETE Quirks& Document::ensureQuirks()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_quirks, makeUnique<Quirks>(*this));
    return *m_quirks;
}

void Document::urlsAffectingQuirksDidChange()
{
    if (m_quirks)
        m_quirks->urlsDidChange();
}

CachedResourceLoader& Document::ensureCachedResourceLoader()
{
    ASSERT(m_constructionDidFinish);
    ASSERT(!m_cachedResourceLoader);
    lazyInitialize(m_cachedResourceLoader, [&]() -> Ref<CachedResourceLoader> {
        if (auto* frame = this->frame()) {
            if (auto* loader = frame->loader().activeDocumentLoader())
                return loader->cachedResourceLoader();
        }
        return CachedResourceLoader::create(nullptr);
    }());
    m_cachedResourceLoader->setDocument(this);
    return *m_cachedResourceLoader;
}

bool Document::recordInjectedUserScript(const DOMWrapperWorld& world, const UserScript& script)
{
    // Most documents never run a user script, so only create this when one does.
    if (!m_injectedUserScripts)
        m_injectedUserScripts = makeUnique<SingleThreadWeakHashMap<DOMWrapperWorld, HashSet<std::pair<String, String>>>>();

    // The URL alone is not enough, since clients can give several scripts the same one (e.g. about:blank).
    // A client can pass a null source, and a null String can't be hashed.
    auto source = script.source().isNull() ? emptyString() : script.source();

    return m_injectedUserScripts->ensure(world, [] {
        return HashSet<std::pair<String, String>> { };
    }).iterator->value.add({ script.url().string(), WTF::move(source) }).isNewEntry;
}

ExtensionStyleSheets& Document::ensureExtensionStyleSheets()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_extensionStyleSheets, makeUnique<ExtensionStyleSheets>(*this));
    return *m_extensionStyleSheets;
}

DocumentMarkerController& Document::ensureMarkers()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_markers, makeUnique<DocumentMarkerController>(*this));
    return *m_markers;
}

VisitedLinkState& Document::ensureVisitedLinkState()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_visitedLinkState, makeUnique<VisitedLinkState>(*this));
    return *m_visitedLinkState;
}

#if ENABLE(FULLSCREEN_API)
DocumentFullscreen& Document::ensureFullscreen()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_fullscreen, makeUniqueWithoutRefCountedCheck<DocumentFullscreen>(*this));
    return *m_fullscreen;
}
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
DocumentImmersive& Document::ensureImmersive()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_immersive, makeUniqueWithoutRefCountedCheck<DocumentImmersive>(*this));
    return *m_immersive;
}
#endif

URL Document::topURL() const
{
    if (isTopDocument())
        return url();

    if (auto* page = this->page())
        return page->mainFrameURL();

    return { };
}

SecurityOrigin& Document::topOrigin() const
{
    // Keep exact pre-site-isolation behavior to avoid risking changing behavior when site isolation is not enabled.
    if (!settings().siteIsolationEnabled()) {
        ASSERT(mainFrameDocument());
        return mainFrameDocument()->securityOrigin();
    }

    if (isTopDocument())
        return securityOrigin();

    if (RefPtr frame = this->frame())
        return frame->topOrigin();

    return SecurityOrigin::opaqueOrigin();
}

void Document::updateHasUnpartitionedStorageAccess(const DocumentLoader* loader)
{
    m_hasUnpartitionedStorageAccess = computeHasUnpartitionedStorageAccess(loader);
}

bool Document::computeHasUnpartitionedStorageAccess(const DocumentLoader* loader) const
{
    RefPtr frame = m_frame.get();
    if (!frame || frame->isMainFrame())
        return false;

    RefPtr origin = SecurityContext::securityOrigin();
    if (!origin || origin->isOpaque())
        return false;

    if (SecurityPolicy::shouldInheritSecurityOriginFromOwner(m_url)) {
        auto* parentDocument = this->parentDocument();
        return parentDocument && parentDocument->hasUnpartitionedStorageAccess() && protect(parentDocument->securityOrigin())->isSameOriginAs(*origin);
    }

    return loader && loader->hasUnpartitionedStorageAccess(origin->toURL());
}

inline DocumentFontLoader& Document::fontLoader()
{
    ASSERT(m_constructionDidFinish);
    if (!m_fontLoader)
        lazyInitialize(m_fontLoader, makeUniqueWithoutRefCountedCheck<DocumentFontLoader>(*this));
    return *m_fontLoader;
}

DocumentFontLoader& Document::ensureFontLoader()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_fontLoader, makeUniqueWithoutRefCountedCheck<DocumentFontLoader>(*this));
    return *m_fontLoader;
}

DocumentStorageAccess& Document::ensureDocumentStorageAccess()
{
    ASSERT(m_constructionDidFinish);
    if (!m_documentStorageAccess)
        lazyInitialize(m_documentStorageAccess, makeUniqueWithoutRefCountedCheck<DocumentStorageAccess>(*this));
    return *m_documentStorageAccess;
}

CSSFontSelector* Document::cssFontSelector()
{
    return &fontSelector();
}

class Document::FontSelectorClientImpl final : public FontSelectorClient {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(FontSelectorClientImpl);
public:
    FontSelectorClientImpl(Document& document, FontSelector& fontSelector)
        : m_document(document)
        , m_fontSelector(fontSelector)
    {
        fontSelector.registerForInvalidationCallbacks(*this);
    }

    ~FontSelectorClientImpl() final
    {
        if (RefPtr fontSelector = m_fontSelector)
            fontSelector->unregisterForInvalidationCallbacks(*this);
    }

    void fontsNeedUpdate(FontSelector& fontSelector) final
    {
        if (auto* document = m_document.get())
            document->fontsNeedUpdate(fontSelector);
    }

private:
    GCWeak<Document, WeakPtrImplWithEventTargetData> m_document;
    WeakPtr<FontSelector> m_fontSelector;
};

CSSFontSelector& Document::ensureFontSelector()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_fontSelector, CSSFontSelector::create(*this));
    runAfterDeath(*this, [client = makeUnique<FontSelectorClientImpl>(*this, *m_fontSelector)] { });
    return *m_fontSelector;
}

UndoManager& Document::ensureUndoManager()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_undoManager, UndoManager::create(*this));
    return *m_undoManager;
}

Editor& Document::editor()
{
    if (!m_editor)
        return ensureEditor();
    return *m_editor;
}

const Editor& Document::editor() const
{
    if (!m_editor) {
        return const_cast<Document&>(*this).ensureEditor();
    }
    return *m_editor;
}

Editor& Document::ensureEditor()
{
    ASSERT(m_constructionDidFinish);
    auto editor = makeUniqueWithoutRefCountedCheck<Editor>(*this);
    WTF::storeStoreFence();
    lazyInitialize(m_editor, WTF::move(editor));
    return *m_editor;
}

DeferredFetchRegistry& Document::ensureDeferredFetchRegistry()
{
    if (!m_deferredFetchRegistry)
        lazyInitialize(m_deferredFetchRegistry, DeferredFetchRegistry::create(*this));
    return *m_deferredFetchRegistry;
}

ReportingScope& Document::ensureReportingScope()
{
    ASSERT(m_constructionDidFinish);
    lazyInitialize(m_reportingScope, ReportingScope::create(*this));
    return *m_reportingScope;
}

void Document::setMarkupUnsafe(const String& markup, OptionSet<ParserContentPolicy> parserContentPolicy)
{
    ASSERT(!hasChildNodes());
    auto policy = OptionSet<ParserContentPolicy> { ParserContentPolicy::AllowScriptingContent } | parserContentPolicy;
    setParserContentPolicy(policy);
    if (this->contentType() == textHTMLContentTypeAtom()) {
        // The fast path fails on a DOCTYPE, so it only succeeds in quirks mode.
        // Nothing depends on a new document's mode yet, so skip setCompatibilityMode().
        m_compatibilityMode = DocumentCompatibilityMode::QuirksMode;
        auto& html = HTMLHtmlElement::create(*this);
        auto& body = HTMLBodyElement::create(*this);
        html.appendChild(body);
        body.beginParsingChildren();
        if (tryFastParsingHTMLFragment(StringView { markup }.substring(markup.find(isNotASCIIWhitespace<char16_t>)), *this, body, body, policy)) [[likely]] {
            body.finishParsingChildren();
            auto& head = HTMLHeadElement::create(*this);
            html.insertBefore(head, &body);
            appendChild(html);
            return;
        }
        // Undo the mode, and any CSS parser context a style attribute cached with it.
        m_compatibilityMode = DocumentCompatibilityMode::NoQuirksMode;
        invalidateCachedCSSParserContext();
    }
    open();
    protect(parser())->appendSynchronously(markup.impl());
    close();
}

ExceptionOr<Document&> Document::parseHTMLUnsafe(Document& context, Variant<Ref<TrustedHTML>, String>&& html)
{
    auto stringValueHolder = trustedTypeCompliantString(context.contextDocument(), WTF::move(html), "Document parseHTMLUnsafe"_s);
    if (stringValueHolder.hasException())
        return stringValueHolder.releaseException();

    auto& document = HTMLDocument::create(context.contextDocument(), URL { }, context.securityOriginPolicy());
    document.setMarkupUnsafe(stringValueHolder.releaseReturnValue(), { ParserContentPolicy::AllowDeclarativeShadowRoots });
    return document;
}

Element* Document::elementForAccessKey(const String& key)
{
    if (key.isEmpty())
        return nullptr;
    if (!m_accessKeyCache)
        buildAccessKeyCache();
    return m_accessKeyCache->get(key);
}

void Document::buildAccessKeyCache()
{
    m_accessKeyCache = [this] {
        HashMap<String, GCWeak<Element, WeakPtrImplWithEventTargetData>, ASCIICaseInsensitiveHash> map;
        for (auto& node : composedTreeDescendants(*this)) {
            auto* element = dynamicDowncast<Element>(node);
            if (!element)
                continue;
            auto& key = element->attributeWithoutSynchronization(accesskeyAttr);
            if (key.isEmpty())
                continue;
            map.add(key, *element);
        }
        return map;
    }();
}

void Document::invalidateAccessKeyCacheSlowCase()
{
    m_accessKeyCache = std::nullopt;
}

inline auto QuerySelectorResults::find(const String& selector) -> Entry*
{
    auto index = entries.findIf([&](auto& entry) {
        return entry.selector == selector;
    });
    return index == notFound ? nullptr : &entries[index];
}

inline void QuerySelectorResults::add(Entry&& entry)
{
    if (entries.size() >= maxSize)
        entries.removeAt(weakRandomNumber<uint32_t>() % entries.size());
    entries.append(WTF::move(entry));
}

QuerySelectorResults* Document::querySelectorResults(ContainerNode& context)
{
    ASSERT(context.hasValidQuerySelectorResults() == m_querySelectorResults.contains(context));
    if (!context.hasValidQuerySelectorResults())
        return nullptr;
    return m_querySelectorResults.get(context);
}

QuerySelectorResults& Document::ensureQuerySelectorResults(ContainerNode& context)
{
    return *m_querySelectorResults.ensure(context, [&] {
        context.setHasValidQuerySelectorResults(true);
        return makeUnique<QuerySelectorResults>();
    }).iterator->value;
}

NodeList* Document::resultForSelectorAll(ContainerNode& context, const String& selectorString)
{
    auto* results = querySelectorResults(context);
    if (!results)
        return nullptr;
    auto* entry = results->find(selectorString);
    if (!entry)
        return nullptr;
    if (auto* nodeList = std::get_if<GCWeak<NodeList>>(&entry->result))
        return nodeList->get();
    return nullptr;
}

void Document::addResultForSelectorAll(ContainerNode& context, const String& selectorString, NodeList& nodeList, const AtomString& classNameToMatch)
{
    auto& results = ensureQuerySelectorResults(context);
    if (auto* entry = results.find(selectorString)) {
        entry->result = GCWeak<NodeList> { nodeList };
        entry->hasFirstElement = false;
        return;
    }
    results.add({ selectorString, GCWeak<NodeList> { nodeList }, false, classNameToMatch });
}

std::optional<Element*> Document::resultForSelector(ContainerNode& context, const String& selectorString)
{
    auto* results = querySelectorResults(context);
    if (!results)
        return std::nullopt;
    auto* entry = results->find(selectorString);
    if (!entry)
        return std::nullopt;
    bool wasCollected = WTF::switchOn(entry->result, [](const GCWeak<NodeList>& nodeList) {
        return !nodeList;
    }, [&](const GCWeak<Element, WeakPtrImplWithEventTargetData>& firstElement) {
        return entry->hasFirstElement && !firstElement;
    });
    if (wasCollected) {
        results->entries.removeFirstMatching([&](auto& candidate) {
            return &candidate == entry;
        });
        if (results->entries.isEmpty())
            removeQuerySelectorResults(context);
        return std::nullopt;
    }
    return WTF::switchOn(entry->result, [](const GCWeak<NodeList>& nodeList) -> Element* {
        if (auto* list = nodeList.get())
            return downcast<Element>(list->item(0));
        return nullptr;
    }, [](const GCWeak<Element, WeakPtrImplWithEventTargetData>& firstElement) {
        return firstElement.get();
    });
}

void Document::addResultForSelector(ContainerNode& context, const String& selectorString, Element* firstElement, const AtomString& classNameToMatch)
{
    auto& results = ensureQuerySelectorResults(context);
    ASSERT(!results.find(selectorString));
    results.add({ selectorString, GCWeak<Element, WeakPtrImplWithEventTargetData> { firstElement }, !!firstElement, classNameToMatch });
}

void Document::invalidateQuerySelectorResults(Node& startingNode)
{
    if (m_querySelectorResults.computeIsEmpty())
        return;
    for (Node* currentNode = &startingNode; currentNode; currentNode = currentNode->parentNode()) {
        if (!currentNode->hasValidQuerySelectorResults())
            continue;
        m_querySelectorResults.remove(*currentNode);
        currentNode->setHasValidQuerySelectorResults(false);
    }
}

void Document::invalidateQuerySelectorResultsForClassAttributeChange(Node& startingNode, const SpaceSplitString& oldClasses, const SpaceSplitString& newClasses)
{
    if (m_querySelectorResults.computeIsEmpty())
        return;
    for (Node* currentNode = &startingNode; currentNode; currentNode = currentNode->parentNode()) {
        if (!currentNode->hasValidQuerySelectorResults())
            continue;
        auto it = m_querySelectorResults.find(*currentNode);
        ASSERT(it != m_querySelectorResults.end());
        if (it == m_querySelectorResults.end())
            continue;
        auto& entries = it->value->entries;
        unsigned index = 0;
        while (index < entries.size()) {
            auto& entry = entries[index];
            if (!entry.classNameToMatch.isNull() && oldClasses.contains(entry.classNameToMatch) != newClasses.contains(entry.classNameToMatch))
                entries.removeAt(index);
            else
                ++index;
        }
        if (!entries.size()) {
            m_querySelectorResults.remove(it);
            currentNode->setHasValidQuerySelectorResults(false);
        }
    }
}

void Document::removeQuerySelectorResults(Node& node)
{
    ASSERT(m_querySelectorResults.contains(node));
    m_querySelectorResults.remove(node);
    node.setHasValidQuerySelectorResults(false);
}

void Document::clearQuerySelectorResults()
{
    // The map holds only weak references, so its keyed nodes outlive this clear. Reset their per-node flag too, or a
    // surviving node keeps claiming valid cached results after its entry is gone, asserting in the invalidation path
    // (invalidateQuerySelectorResultsForClassAttributeChange) when it looks up an entry the clear already removed.
    for (auto entry : m_querySelectorResults) {
        if (auto* node = entry.key.get())
            node->setHasValidQuerySelectorResults(false);
    }
    m_querySelectorResults.clear();
}

ExceptionOr<SelectorQuery&> Document::selectorQueryForString(const String& selectorString)
{
    if (selectorString.isEmpty())
        return Exception { ExceptionCode::SyntaxError, makeString('\'', selectorString, "' is not a valid selector."_s) };

    auto* query = SelectorQueryCache::singleton().add(selectorString, *this);
    if (!query)
        return Exception { ExceptionCode::SyntaxError, makeString('\'', selectorString, "' is not a valid selector."_s) };

    return *query;
}

MediaQueryMatcher& Document::mediaQueryMatcher()
{
    if (!m_mediaQueryMatcher)
        lazyInitialize(m_mediaQueryMatcher, MediaQueryMatcher::create(*this));
    return *m_mediaQueryMatcher;
}

void Document::setCompatibilityMode(DocumentCompatibilityMode mode)
{
    if (m_compatibilityModeLocked || mode == m_compatibilityMode)
        return;
    bool wasInQuirksMode = inQuirksMode();
    m_compatibilityMode = mode;

    if (inQuirksMode() != wasInQuirksMode) {
        // All user stylesheets have to reparse using the different mode.
        if (auto* extensionStyleSheets = extensionStyleSheetsIfExists()) {
            extensionStyleSheets->clearPageUserSheet();
            extensionStyleSheets->invalidateInjectedStyleSheetCache();
        }
        styleScope().didChangeStyleSheetEnvironment();
    }

    // RenderTreeUpdater transfers the mode to RenderView.
    if (renderTreeState() == RenderTreeState::Built)
        protect(ensurePendingRenderTreeUpdate())->addRenderViewStateUpdate();

    invalidateCachedCSSParserContext();
}

String Document::compatMode() const
{
    return inQuirksMode() ? "BackCompat"_s : "CSS1Compat"_s;
}

const Color& Document::themeColor()
{
    if (!m_cachedThemeColor.isValid()) {
        if (!m_activeThemeColorMetaElement)
            m_activeThemeColorMetaElement = determineActiveThemeColorMetaElement();
        if (auto* activeThemeColorMetaElement = m_activeThemeColorMetaElement.get())
            m_cachedThemeColor = activeThemeColorMetaElement->contentColor();

        if (!m_cachedThemeColor.isValid()) {
            if (RefPtr page = this->page(); page && page->useDarkAppearance())
                m_cachedThemeColor = m_applicationManifestThemeColorDark;

            if (!m_cachedThemeColor.isValid())
                m_cachedThemeColor = m_applicationManifestThemeColor;
        }
    }
    return m_cachedThemeColor;
}

Color Document::linkColor(const Style::ComputedStyle& style, StyleColorOptionsPurpose purpose) const
{
    if (m_linkColor.isValid())
        return m_linkColor;
    return CSS::colorFromKeyword(CSSValueID::WebkitLink, styleColorOptions(&style, purpose));
}

Color Document::visitedLinkColor(const Style::ComputedStyle& style, StyleColorOptionsPurpose purpose) const
{
    if (m_visitedLinkColor.isValid())
        return m_visitedLinkColor;
    return CSS::colorFromKeyword(CSSValueID::WebkitLink, styleColorOptions(&style, purpose) | StyleColorOptions::ForVisitedLink);
}

Color Document::activeLinkColor(const Style::ComputedStyle& style, StyleColorOptionsPurpose purpose) const
{
    if (m_activeLinkColor.isValid())
        return m_activeLinkColor;
    return CSS::colorFromKeyword(CSSValueID::WebkitActivelink, styleColorOptions(&style, purpose));
}

void Document::resetLinkColor()
{
    m_linkColor = { };
}

void Document::resetVisitedLinkColor()
{
    m_visitedLinkColor = { };
}

void Document::resetActiveLinkColor()
{
    m_activeLinkColor = { };
}

DOMImplementation& Document::implementation()
{
    if (!m_implementation)
        m_implementation.set(*this, DOMImplementation::create(*this));
    return *m_implementation;
}

DocumentType* Document::doctype() const
{
    for (Node* node = firstChild(); node; node = node->nextSibling()) {
        if (auto* documentType = dynamicDowncast<DocumentType>(node))
            return documentType;
    }
    return nullptr;
}

void Document::childrenChanged(const ChildChange& change)
{
    ContainerNode::childrenChanged(change);

#if PLATFORM(IOS_FAMILY)
    updateViewportDefaultConfiguration();
#endif

    auto* newDocumentElement = childrenOfType<Element>(*this).first();
    if (newDocumentElement == m_documentElement.get())
        return;
    m_documentElement.set(*this, newDocumentElement);
    setDocumentElementLanguage(m_documentElement ? m_documentElement.get()->langFromAttribute() : nullAtom());
    auto* htmlDocumentElement = dynamicDowncast<HTMLElement>(documentElement());
    setDocumentElementTextDirection(htmlDocumentElement && htmlDocumentElement->usesEffectiveTextDirection()
        ? htmlDocumentElement->effectiveTextDirection() : TextDirection::LTR);
    // The root style used for media query matching depends on the document element.
    styleScope().clearResolver();
}

NODELETE static ALWAYS_INLINE NameValidation::ElementNameKind classifyUnknownElementName(const AtomString& localName)
{
    return NameValidation::classifyElementName(localName);
}

NODELETE static ALWAYS_INLINE NameValidation::ElementNameKind classifyUnknownElementName(const QualifiedName& name)
{
    return NameValidation::classifyElementName(name.localName());
}

static ALWAYS_INLINE HTMLElement& createUpgradeCandidateElement(Document& document, const QualifiedName& name, NameValidation::ElementNameKind kind)
{
    // HTMLTagNames.in lists builtin SVG/MathML elements with "-" in their names explicitly as HTMLUnknownElement.
    ASSERT(NameValidation::validateCustomElementName(name.localName()) != CustomElementNameValidationStatus::ConflictsWithStandardElementName);

    if (kind != NameValidation::ElementNameKind::CustomElementName)
        return HTMLUnknownElement::create(name, document);

    auto& element = HTMLMaybeFormAssociatedCustomElement::create(name, document);
    element.setIsCustomElementUpgradeCandidate();

    return element;
}

static ALWAYS_INLINE HTMLElement& createUpgradeCandidateElement(Document& document, const AtomString& localName, NameValidation::ElementNameKind kind)
{
    return createUpgradeCandidateElement(document, QualifiedName { nullAtom(), localName, xhtmlNamespaceURI }, kind);
}

template<typename NameType>
static ExceptionOr<Element&> createHTMLElementWithNameValidation(Document& document, const NameType& name, CustomElementRegistry* registry)
{
    if (auto* element = HTMLElementFactory::createKnownElement(name, document)) [[likely]]
        return *element;

    if (!registry)
        registry = document.customElementRegistry();

    if (registry) {
        if (RefPtr elementInterface = registry->findInterface(name))
            return elementInterface->constructElementWithFallback(document, *registry, name);
    }

    auto kind = classifyUnknownElementName(name);
    if (kind == NameValidation::ElementNameKind::Invalid) [[unlikely]]
        return Exception { ExceptionCode::InvalidCharacterError };

    return createUpgradeCandidateElement(document, name, kind);
}

ExceptionOr<Element&> Document::createElementForBindings(const AtomString& name, Variant<String, ElementCreationOptions>&& argument)
{
    auto& document = *this;
    RefPtr<CustomElementRegistry> registry;
    bool shouldUseNullRegistry = false;
    if (auto* options = std::get_if<ElementCreationOptions>(&argument)) {
        auto optionalRegistry = options->customElementRegistry;
        if (optionalRegistry) [[unlikely]] {
            registry = *optionalRegistry;
            shouldUseNullRegistry = !registry;
            if (registry && !registry->isScoped() && registry != document.customElementRegistry())
                return Exception { ExceptionCode::NotSupportedError };
        }
    }

    auto result = [&] -> ExceptionOr<Element&> {
        if (document.isHTMLDocument())
            return createHTMLElementWithNameValidation(document, name.convertToASCIILowercase(), registry.get());

        if (document.isXHTMLDocument())
            return createHTMLElementWithNameValidation(document, name, registry.get());

        if (!NameValidation::isValidElementName(name))
            return Exception { ExceptionCode::InvalidCharacterError, makeString("Invalid qualified name: '"_s, name, '\'') };

        return createElement(QualifiedName(nullAtom(), name, nullAtom()), false, registry.get());
    }();

    if (result.hasException())
        return result;
    auto& element = result.releaseReturnValue();
    if (registry && registry->isScoped()) [[unlikely]] {
        CustomElementRegistry::addToScopedCustomElementRegistryMap(element, *registry);
        return element;
    }
    if (shouldUseNullRegistry) [[unlikely]]
        element.setUsesNullCustomElementRegistry();
    return element;
}

ExceptionOr<Element&> Document::createElementForBindings(const AtomString& name)
{
    return createElementForBindings(name, { });
}

DocumentFragment& Document::createDocumentFragment()
{
    return DocumentFragment::create(*this);
}

Text& Document::createTextNode(String&& data)
{
    return Text::create(*this, WTF::move(data));
}

Comment& Document::createComment(String&& data)
{
    return Comment::create(*this, WTF::move(data));
}

ExceptionOr<CDATASection&> Document::createCDATASection(String&& data)
{
    if (isHTMLDocument())
        return Exception { ExceptionCode::NotSupportedError };

    if (data.contains("]]>"_s))
        return Exception { ExceptionCode::InvalidCharacterError };

    return CDATASection::create(*this, WTF::move(data));
}

ExceptionOr<ProcessingInstruction&> Document::createProcessingInstruction(String&& target, String&& data)
{
    return ProcessingInstruction::create(*this, AtomString { WTF::move(target) }, WTF::move(data));
}

Text& Document::createEditingTextNode(String&& text)
{
    return Text::createEditingText(*this, WTF::move(text));
}

CSSStyleProperties& Document::createCSSStyleDeclaration()
{
    Ref propertySet = MutableStyleProperties::create();
    return propertySet->ensureCSSStyleProperties();
}

ExceptionOr<Node&> Document::importNode(Node& nodeToImport, Variant<bool, ImportNodeOptions>&& argument)
{
    bool subtree = false;
    RefPtr<CustomElementRegistry> registry;
    if (std::holds_alternative<ImportNodeOptions>(argument)) {
        auto options = std::get<ImportNodeOptions>(argument);
        subtree = !options.selfOnly;
        registry = WTF::move(options.customElementRegistry);
        if (registry && !registry->isScoped() && registry != customElementRegistry())
            return Exception { ExceptionCode::NotSupportedError };
    } else if (std::get<bool>(argument))
        subtree = true;
    if (!registry)
        registry = customElementRegistry();
    switch (nodeToImport.nodeType()) {
    case NodeType::DocumentFragment:
        if (nodeToImport.isShadowRoot())
            break;
        [[fallthrough]];
    case NodeType::Element:
    case NodeType::Text:
    case NodeType::CDATASection:
    case NodeType::ProcessingInstruction:
    case NodeType::Comment:
    case NodeType::DocumentType:
        return nodeToImport.cloneNodeInternal(*this, subtree ? Node::CloningOperation::Everything : Node::CloningOperation::SelfWithShadowTree, registry.get());

    case NodeType::Attribute: {
        auto& attribute = uncheckedDowncast<Attr>(nodeToImport);
        return Attr::create(documentScope(), attribute.qualifiedName(), attribute.value());
    }
    case NodeType::Document: // Can't import a document into another document.
        break;
    }
    return Exception { ExceptionCode::NotSupportedError };
}

ExceptionOr<Node&> Document::adoptNode(Node& source)
{
    EventQueueScope scope;

    switch (source.nodeType()) {
    case NodeType::Document:
        return Exception { ExceptionCode::NotSupportedError };
    case NodeType::Attribute: {
        auto& attr = uncheckedDowncast<Attr>(source);
        if (auto* element = attr.ownerElement()) {
            auto result = element->removeAttributeNode(attr);
            if (result.hasException())
                return result.releaseException();
        }
        break;
    }
    default:
        if (source.isShadowRoot()) {
            // ShadowRoot cannot disconnect itself from the host node.
            return Exception { ExceptionCode::HierarchyRequestError };
        }
        if (auto* frameOwnerElement = dynamicDowncast<HTMLFrameOwnerElement>(source)) {
            if (frame() && frame()->tree().isDescendantOf(frameOwnerElement->contentFrame()))
                return Exception { ExceptionCode::HierarchyRequestError };
        }
        auto result = source.remove();
        if (result.hasException())
            return result.releaseException();
        RELEASE_ASSERT(!source.isConnected());
        RELEASE_ASSERT(!source.parentNode());
    }

    source.setTreeScopeRecursively(*this);

    return source;
}

static HTMLElement& createFallbackHTMLElement(Document& document, CustomElementRegistry* registry, const QualifiedName& name)
{
    if (registry) {
        if (RefPtr elementInterface = registry->findInterface(name)) {
            auto& element = elementInterface->createElement(document);
            if (!name.prefix().isEmpty())
                element.setPrefixForCustomElementUpgrade(name.prefix());
            element.setIsCustomElementUpgradeCandidate();
            element.enqueueToUpgrade(*elementInterface);
            return element;
        }
    }
    return createUpgradeCandidateElement(document, name, classifyUnknownElementName(name));
}

// FIXME: This should really be in a possible ElementFactory class.
Element& Document::createElement(const QualifiedName& name, bool createdByParser, CustomElementRegistry* registry)
{
    Element* element = nullptr;

    // FIXME: Use registered namespaces and look up in a hash to find the right factory.
    if (name.namespaceURI() == xhtmlNamespaceURI) {
        element = HTMLElementFactory::createKnownElement(name, *this, createdByParser);
        if (!element) [[unlikely]]
            element = &createFallbackHTMLElement(*this, registry, name);
    } else if (name.namespaceURI() == SVGNames::svgNamespaceURI)
        element = &SVGElementFactory::createElement(name, *this, createdByParser);
#if ENABLE(MATHML)
    else if (settings().mathMLEnabled() && name.namespaceURI() == MathMLNames::mathmlNamespaceURI)
        element = &MathMLElementFactory::createElement(name, *this, createdByParser);
#endif

    if (element)
        m_sawElementsInKnownNamespaces = true;
    else
        element = &Element::create(name, *this);

    if (registry && registry->isScoped()) [[unlikely]]
        CustomElementRegistry::addToScopedCustomElementRegistryMap(*element, *registry);

    // <image> uses imgTag so we need a special rule.
    ASSERT((name.matches(imageTag) && element->tagQName().matches(imgTag) && element->tagQName().prefix() == name.prefix()) || name == element->tagQName());

    return *element;
}

CustomElementRegistry* Document::effectiveGlobalCustomElementRegistry()
{
    if (!customElementRegistry() || customElementRegistry()->isScoped())
        return nullptr;
    return customElementRegistry();
}

ExceptionOr<Element&> Document::createElementNS(const AtomString& namespaceURI, const AtomString& qualifiedName, Variant<String, ElementCreationOptions>&& argument)
{
    auto& document = *this;
    RefPtr<CustomElementRegistry> registry;
    bool shouldUseNullRegistry = false;
    if (auto* options = std::get_if<ElementCreationOptions>(&argument)) {
        auto optionalRegistry = options->customElementRegistry;
        if (optionalRegistry) [[unlikely]] {
            registry = *optionalRegistry;
            shouldUseNullRegistry = !registry;
            if (registry && !registry->isScoped() && registry != document.customElementRegistry())
                return Exception { ExceptionCode::NotSupportedError };
        }
    }

    auto* opportunisticallyMatchedBuiltinElement = ([&] -> Element* {
        if (namespaceURI == xhtmlNamespaceURI)
            return HTMLElementFactory::createKnownElement(qualifiedName, document, /* createdByParser */ false);
        if (namespaceURI == SVGNames::svgNamespaceURI)
            return SVGElementFactory::createKnownElement(qualifiedName, document, /* createdByParser */ false);
#if ENABLE(MATHML)
        if (document.settings().mathMLEnabled() && namespaceURI == MathMLNames::mathmlNamespaceURI)
            return MathMLElementFactory::createKnownElement(qualifiedName, document, /* createdByParser */ false);
#endif
        return nullptr;
    })();

    auto result = [&] -> ExceptionOr<Element&> {
        if (opportunisticallyMatchedBuiltinElement) [[likely]]
            return *opportunisticallyMatchedBuiltinElement;

        auto parseResult = NameValidation::parseQualifiedElementName(namespaceURI, qualifiedName);
        if (parseResult.hasException())
            return parseResult.releaseException();
        QualifiedName parsedName { parseResult.releaseReturnValue() };
        if (!NameValidation::hasValidNamespaceForElements(parsedName))
            return Exception { ExceptionCode::NamespaceError };

        if (parsedName.namespaceURI() == xhtmlNamespaceURI)
            return createHTMLElementWithNameValidation(document, parsedName, registry.get());

        return createElement(parsedName, false, registry.get());
    }();

    if (result.hasException())
        return result;
    auto& element = result.releaseReturnValue();
    if (registry && registry->isScoped()) [[unlikely]] {
        CustomElementRegistry::addToScopedCustomElementRegistryMap(element, *registry);
        return element;
    }
    if (shouldUseNullRegistry) [[unlikely]]
        element.setUsesNullCustomElementRegistry();
    return element;
}

ExceptionOr<Element&> Document::createElementNS(const AtomString& namespaceURI, const AtomString& qualifiedName)
{
    return createElementNS(namespaceURI, qualifiedName, { });
}

DocumentEventTiming* Document::documentEventTimingFromNavigationTiming()
{
    RefPtr window = this->window();
    if (!window)
        return nullptr;
    if (auto* navigationTiming = window->performance().navigationTiming())
        return &navigationTiming->documentEventTiming();
    return nullptr;
}

void Document::setReadyState(ReadyState readyState)
{
    if (readyState == m_readyState)
        return;

    switch (readyState) {
    case ReadyState::Loading:
        if (!m_eventTiming.domLoading) {
            auto now = MonotonicTime::now();
            m_eventTiming.domLoading = now;
            if (auto* eventTiming = documentEventTimingFromNavigationTiming())
                eventTiming->domLoading = now;
            // We do this here instead of in the Document constructor because monotonicTimestamp() is 0 when the Document constructor is running.
            if (!url().isEmpty())
                WTFBeginSignpostWithTimeDelta(this, NavigationAndPaintTiming, -Seconds(monotonicTimestamp()), "Loading %" PRIVATE_LOG_STRING " | isMainFrame: %d", makeUTF8CString(url().string()), frame() && frame()->isMainFrame());
            WTFEmitSignpost(this, NavigationAndPaintTiming, "domLoading");
        }
        break;
    case ReadyState::Complete:
        if (!m_eventTiming.domComplete) {
            auto now = MonotonicTime::now();
            m_eventTiming.domComplete = now;
            if (auto* eventTiming = documentEventTimingFromNavigationTiming())
                eventTiming->domComplete = now;
            WTFEmitSignpost(this, NavigationAndPaintTiming, "domComplete");
        }
        [[fallthrough]];
    case ReadyState::Interactive:
        if (!m_eventTiming.domInteractive) {
            auto now = MonotonicTime::now();
            m_eventTiming.domInteractive = now;
            if (auto* eventTiming = documentEventTimingFromNavigationTiming())
                eventTiming->domInteractive = now;
            WTFEmitSignpost(this, NavigationAndPaintTiming, "domInteractive");
        }
        break;
    }

    m_readyState = readyState;

    if (m_frame)
        dispatchEvent(Event::create(eventNames().readystatechangeEvent, Event::CanBubble::No, Event::IsCancelable::No));

    setVisualUpdatesAllowed(readyState);
}

void Document::setVisualUpdatesAllowed(ReadyState readyState)
{
    switch (readyState) {
    case ReadyState::Loading:
        if (settings().suppressesIncrementalRendering())
            addVisualUpdatePreventedReason(VisualUpdatesPreventedReason::ReadyState);
        break;
    case ReadyState::Interactive:
        break;
    case ReadyState::Complete:
        removeVisualUpdatePreventedReasons(VisualUpdatesPreventedReason::ReadyState);
        break;
    }
}

void Document::addVisualUpdatePreventedReason(VisualUpdatesPreventedReason reason, CompletePageTransition completePageTransition)
{
    if (m_visualUpdatesPreventedReasons.isEmpty()) {
        if (RefPtr frame = this->frame(); frame && frame->document() == this)
            frame->loader().setDocumentVisualUpdatesAllowed(false);
    }

    m_visualUpdatesPreventedReasons.add(reason);
    LOG_WITH_STREAM(RenderBlocking, stream << "Document " << this << " addVisualUpdatePreventedReason " << reason << " m_visualUpdatesPreventedReasons: " << m_visualUpdatesPreventedReasons);

    if (visualUpdatePreventRequiresLayoutMilestones().contains(reason))
        m_visualUpdatesAllowedChangeRequiresLayoutMilestones = true;

    if (completePageTransition == CompletePageTransition::Yes)
        m_visualUpdatesAllowedChangeCompletesPageTransition = true;

    if (!m_visualUpdatesSuppressionTimer.isActive() && visualUpdatePreventReasonsClearedByTimer().contains(reason))
        m_visualUpdatesSuppressionTimer.startOneShot(1_s * settings().incrementalRenderingSuppressionTimeoutInSeconds());
}

void Document::removeVisualUpdatePreventedReasons(OptionSet<VisualUpdatesPreventedReason> reasons)
{
    bool wasPrevented = !m_visualUpdatesPreventedReasons.isEmpty();
    m_visualUpdatesPreventedReasons.remove(reasons);
    LOG_WITH_STREAM(RenderBlocking, stream << "Document " << this << " removeVisualUpdatePreventedReasons " << reasons << " m_visualUpdatesPreventedReasons: " << m_visualUpdatesPreventedReasons);

    if (!wasPrevented || !m_visualUpdatesPreventedReasons.isEmpty())
        return;

    m_visualUpdatesSuppressionTimer.stop();

    if (RefPtr frame = this->frame(); frame && frame->document() == this)
        frame->loader().setDocumentVisualUpdatesAllowed(true);

    if (m_visualUpdatesAllowedChangeRequiresLayoutMilestones) {
        RefPtr frameView = view();
        if (RefPtr page = this->page()) {
            if (frame()->isMainFrame()) {
                frameView->addPaintPendingMilestones(LayoutMilestone::DidFirstPaintAfterSuppressedIncrementalRendering);
                if (page->requestedLayoutMilestones() & LayoutMilestone::DidFirstLayoutAfterSuppressedIncrementalRendering)
                    protect(frame()->loader())->didReachLayoutMilestone(LayoutMilestone::DidFirstLayoutAfterSuppressedIncrementalRendering);
            }
        }
        m_visualUpdatesAllowedChangeRequiresLayoutMilestones = false;
    }

    if (CheckedPtr renderView = this->renderView())
        renderView->repaintViewAndCompositedLayers();

    if (RefPtr frame = this->frame(); frame && m_visualUpdatesAllowedChangeCompletesPageTransition)
        frame->loader().completePageTransitionIfNeeded();
    m_visualUpdatesAllowedChangeCompletesPageTransition = false;
    scheduleRenderingUpdate({ });
}

void Document::visualUpdatesSuppressionTimerFired()
{
    removeVisualUpdatePreventedReasons(visualUpdatePreventReasonsClearedByTimer());
}

ASCIILiteral Document::characterSetWithUTF8Fallback() const
{
    auto name = encoding();
    if (!name.isNull())
        return name;
    return "UTF-8"_s;
}

String Document::defaultCharsetForLegacyBindings() const
{
    if (!frame())
        return "UTF-8"_s;
    return settings().defaultTextEncodingName();
}

void Document::setCharset(const String& charset)
{
    if (RefPtr decoder = this->decoder())
        decoder->setEncoding(charset, TextResourceDecoder::EncodingSource::UserChosen);
}

void Document::setContentLanguage(const AtomString& language)
{
    if (m_contentLanguage == language)
        return;
    m_contentLanguage = language;

    // Recalculate style so language is used when selecting the initial font.
    m_styleScope->didChangeStyleSheetEnvironment();
}

const AtomString& Document::effectiveDocumentElementLanguage() const
{
    if (!m_documentElementLanguage.isNull())
        return m_documentElementLanguage;
    return m_contentLanguage;
}

void Document::setDocumentElementLanguage(const AtomString& language)
{
    if (m_documentElementLanguage == language)
        return;

    auto oldEffectiveDocumentElementLangauge = effectiveDocumentElementLanguage();
    m_documentElementLanguage = language;

    if (oldEffectiveDocumentElementLangauge != effectiveDocumentElementLanguage()) {
        for (auto& weakElement : std::exchange(m_elementsWithLangAttrMatchingDocumentElement, { })) {
            if (auto* element = weakElement.get())
                element->updateEffectiveLangStateAndPropagateToDescendants();
        }
    }

    if (m_contentLanguage == language)
        return;

    // Recalculate style so language is used when selecting the initial font.
    m_styleScope->didChangeStyleSheetEnvironment();
}

ExceptionOr<void> Document::setXMLVersion(const String& version)
{
    if (!XMLDocumentParser::supportsXMLVersion(version))
        return Exception { ExceptionCode::NotSupportedError };

    m_xmlVersion = version;
    return { };
}

void Document::setXMLStandalone(bool standalone)
{
    m_xmlStandalone = standalone ? StandaloneStatus::Standalone : StandaloneStatus::NotStandalone;
}

void Document::setDocumentURI(const String& uri)
{
    // This property is read-only from JavaScript, but writable from Objective-C.
    m_documentURI = uri;
    updateBaseURL();
}

String Document::suggestedMIMEType() const
{
    if (isXHTMLDocument())
        return applicationXHTMLContentTypeAtom();
    if (isSVGDocument())
        return imageSVGContentTypeAtom();
    if (xmlStandalone())
        return textXMLContentTypeAtom();
    if (isHTMLDocument())
        return textHTMLContentTypeAtom();
    if (RefPtr loader = this->loader())
        return loader->responseMIMEType();
    return String();
}

void Document::overrideMIMEType(const String& mimeType)
{
    m_overriddenMIMEType = mimeType;
}

String Document::contentType() const
{
    if (!m_overriddenMIMEType.isNull())
        return m_overriddenMIMEType;

    if (auto* documentLoader = loader())
        return documentLoader->currentContentType();

    String mimeType = suggestedMIMEType();
    if (!mimeType.isNull())
        return mimeType;

    return "application/xml"_s;
}

Range* Document::caretRangeFromPoint(int x, int y, HitTestSource source)
{
    auto boundary = caretPositionFromPoint(LayoutPoint(x, y), source);
    if (!boundary)
        return nullptr;
    return &createLiveRange({ *boundary, *boundary });
}

std::optional<BoundaryPoint> Document::caretPositionFromPoint(const LayoutPoint& clientPoint, HitTestSource source)
{
    if (renderTreeState() != RenderTreeState::Built)
        return std::nullopt;

    LayoutPoint localPoint;
    auto* node = nodeFromPoint(clientPoint, &localPoint, source);
    if (!node)
        return std::nullopt;

    updateLayoutIgnorePendingStylesheets();

    CheckedPtr renderer = node->renderer();
    if (!renderer)
        return std::nullopt;

    if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(*renderer); renderBox && isSkippedContentRoot(*renderBox))
        return { { *node, 0 } };

#if ENABLE(VIDEO)
    // A hit in built media controls is retargeted to the media element at offset 0, so deferred controls must resolve the same way.
    if (auto* mediaElement = dynamicDowncast<HTMLMediaElement>(*node); mediaElement && mediaElement->hasDeferredMediaControls())
        return { { *node, 0 } };
#endif

    auto rangeCompliantPosition = renderer->positionForPoint(localPoint, source).parentAnchoredEquivalent();
    if (rangeCompliantPosition.isNull())
        return std::nullopt;

    unsigned offset = rangeCompliantPosition.offsetInContainerNode();
    node = &retargetToScope(*rangeCompliantPosition.containerNode());
    if (node != rangeCompliantPosition.containerNode())
        offset = 0;

    return { { *node, offset } };
}

CaretPosition* Document::caretPositionFromPoint(double x, double y, CaretPositionFromPointOptions options)
{
    if (renderTreeState() != RenderTreeState::Built)
        return nullptr;

    LayoutPoint localPoint;
    auto* node = nodeFromPoint(LayoutPoint { x, y }, &localPoint, HitTestSource::Script);
    if (!node)
        return nullptr;

    updateLayoutIgnorePendingStylesheets();

    CheckedPtr renderer = node->renderer();
    if (!renderer)
        return nullptr;

    if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(*renderer); renderBox && isSkippedContentRoot(*renderBox))
        return &CaretPosition::create(node, 0);

    auto position = renderer->positionForPoint(localPoint, HitTestSource::Script);
    if (position.isNull())
        return nullptr;

    auto* anchorNode = position.anchorNode();
    auto containsRootNode = [&](const ContainerNode& rootNode) {
        return options.shadowRoots.containsIf([&](const auto& shadowRoot) {
            return shadowRoot.get() == &rootNode;
        });
    };
    if (auto* textFormControl = dynamicDowncast<HTMLTextFormControlElement>(anchorNode->shadowHost())) {
        anchorNode = textFormControl;
        if ((!anchorNode->isInShadowTree() && !options.shadowRoots.size()) || (anchorNode->isInShadowTree() && containsRootNode(anchorNode->treeScope().rootNode())))
            return &CaretPosition::create(anchorNode, position.offsetInContainerNode());
    }

    bool adjustPosition = false;
#if ENABLE(VIDEO)
    // A media element with deferred controls has no shadow content to climb out of, but should resolve like one with built controls.
    if (auto* mediaElement = dynamicDowncast<HTMLMediaElement>(anchorNode))
        adjustPosition = mediaElement->hasDeferredMediaControls();
#endif
    while (anchorNode->isInShadowTree() && !(options.shadowRoots.size() && containsRootNode(anchorNode->treeScope().rootNode()))) {
        anchorNode = anchorNode->shadowHost();
        adjustPosition = true;
    }
    if (adjustPosition)
        position = positionInParentBeforeNode(*anchorNode);

    position = position.parentAnchoredEquivalent();

    return &CaretPosition::create(position.anchorNode(), position.offsetInContainerNode());
}

bool Document::isBodyPotentiallyScrollable(HTMLBodyElement& body)
{
    // See https://www.w3.org/TR/cssom-view-1/#potentially-scrollable.
    // An element is potentially scrollable if all of the following conditions are true:
    // - The element has an associated CSS layout box.
    // - The element is not the HTML body element, or it is and the root element's used value of the
    //   overflow-x or overflow-y properties is not visible.
    // - The element's used value of the overflow-x or overflow-y properties is not visible.
    //
    // FIXME: We should use RenderObject::hasNonVisibleOverflow() instead of Element::computedStyle() but
    // the used values are currently not correctly updated. See https://webkit.org/b/182292.
    if (!body.renderer())
        return false;
    auto* documentElement = this->documentElement();
    return documentElement->computedStyle()
        && !documentElement->computedStyle()->isOverflowVisible()
        && body.computedStyle()
        && !body.computedStyle()->isOverflowVisible();
}

Element* Document::scrollingElementForAPI()
{
    if (inQuirksMode())
        updateLayoutIgnorePendingStylesheets();
    return scrollingElement();
}

Element* Document::scrollingElement()
{
    // See https://drafts.csswg.org/cssom-view/#dom-document-scrollingelement.
    // The scrollingElement attribute, on getting, must run these steps:
    // 1. If the Document is in quirks mode, follow these substeps:
    if (inQuirksMode()) {
        // 1. If the HTML body element exists, and it is not potentially scrollable, return the
        // HTML body element and abort these steps.
        if (auto* firstBody = body(); firstBody && !isBodyPotentiallyScrollable(*firstBody))
            return firstBody;

        // 2. Return null and abort these steps.
        return nullptr;
    }

    // 2. If there is a root element, return the root element and abort these steps.
    // 3. Return null.
    return documentElement();
}

static String canonicalizedTitle(Document& document, const String& title)
{
    // Collapse runs of HTML spaces into single space characters.
    // Strip leading and trailing spaces.
    // Replace backslashes with currency symbols.

    StringBuilder builder;

    RefPtr decoder = document.decoder();
    auto backslashAsCurrencySymbol = decoder ? decoder->encoding().backslashAsCurrencySymbol() : '\\';

    bool previousCharacterWasHTMLSpace = false;
    for (auto character : StringView { title }.codeUnits()) {
        if (isASCIIWhitespace(character))
            previousCharacterWasHTMLSpace = true;
        else {
            if (character == '\\')
                character = backslashAsCurrencySymbol;
            if (previousCharacterWasHTMLSpace && !builder.isEmpty())
                builder.append(' ');
            builder.append(character);
            previousCharacterWasHTMLSpace = false;
        }
    }

    return builder == title ? title : builder.toString();
}

void Document::updateTitle(const StringWithDirection& title)
{
    if (m_rawTitle == title)
        return;

    m_rawTitle = title;

    m_title.string = canonicalizedTitle(*this, title.string);
    m_title.direction = title.direction;

    if (!m_updateTitleTaskScheduled && m_frame) {
        queueTask(TaskSource::DOMManipulation, [protectedThis = GCPersistent { this }, this] mutable {
            m_updateTitleTaskScheduled = false;
            if (RefPtr documentLoader = loader())
                documentLoader->setTitle(m_title);
        });
        m_updateTitleTaskScheduled = true;
    }

    if (CheckedPtr cache = existingAXObjectCache())
        cache->onTitleChange(*this);
}

void Document::updateTitleFromTitleElement()
{
    if (!m_titleElement) {
        updateTitle({ });
        return;
    }

    if (auto* htmlTitle = dynamicDowncast<HTMLTitleElement>(*m_titleElement))
        updateTitle(htmlTitle->textWithDirection());
    else if (auto* svgTitle = dynamicDowncast<SVGTitleElement>(*m_titleElement)) {
        // FIXME: Does the SVG title element have a text direction?
        updateTitle({ svgTitle->textContent(), TextDirection::LTR });
    }
}

void Document::setTitle(String&& title)
{
    auto* element = documentElement();
    if (auto* svgElement = dynamicDowncast<SVGSVGElement>(element)) {
        if (!m_titleElement) {
            auto& titleElement = SVGTitleElement::create(SVGNames::titleTag, *this);
            m_titleElement.set(*this, &titleElement);
            svgElement->insertBefore(titleElement, svgElement->firstChild());
        }
        // insertBefore above may have ran scripts which removed m_titleElement.
        if (auto* titleElement = m_titleElement.get())
            titleElement->setTextContent(WTF::move(title));
    } else if (is<HTMLElement>(element)) {
        std::optional<String> oldTitle;
        if (!m_titleElement) {
            auto* headElement = head();
            if (!headElement)
                return;
            auto& titleElement = HTMLTitleElement::create(HTMLNames::titleTag, *this);
            m_titleElement.set(*this, &titleElement);
            headElement->appendChild(titleElement);
        } else
            oldTitle = m_titleElement.get()->textContent();

        // appendChild above may have run scripts which removed m_titleElement.
        if (!m_titleElement)
            return;

        auto& titleElement = *m_titleElement;
        titleElement.setTextContent(String { title });
        CheckedPtr textManipulationController = textManipulationControllerIfExists();
        if (textManipulationController) [[unlikely]] {
            if (!oldTitle)
                textManipulationController->didAddOrCreateRendererForNode(titleElement);
            else if (*oldTitle != title)
                textManipulationController->didUpdateContentForNode(titleElement);
        }
    }
}

template<typename> struct TitleTraits;

template<> struct TitleTraits<HTMLTitleElement> {
    NODELETE static bool isInEligibleLocation(HTMLTitleElement& element) { return element.isConnected() && !element.isInShadowTree(); }
    NODELETE static HTMLTitleElement* findTitleElement(Document& document) { return descendantsOfType<HTMLTitleElement>(document).first(); }
};

template<> struct TitleTraits<SVGTitleElement> {
    NODELETE static bool isInEligibleLocation(SVGTitleElement& element) { return element.parentNode() == element.document().documentElement(); }
    NODELETE static SVGTitleElement* findTitleElement(Document& document) { return childrenOfType<SVGTitleElement>(*document.documentElement()).first(); }
};

template<typename TitleElement> NODELETE Element* selectNewTitleElement(Document& document, Element* oldTitleElement, Element& changingElement)
{
    using Traits = TitleTraits<TitleElement>;

    auto* changingTitleElement = dynamicDowncast<TitleElement>(changingElement);
    if (!changingTitleElement) {
        ASSERT(oldTitleElement == Traits::findTitleElement(document));
        return oldTitleElement;
    }

    if (oldTitleElement)
        return Traits::findTitleElement(document);

    // Optimized common case: We have no title element yet.
    // We can figure out which title element should be used without searching.
    bool isEligible = Traits::isInEligibleLocation(*changingTitleElement);
    auto* newTitleElement = isEligible ? changingTitleElement : nullptr;
    ASSERT(newTitleElement == Traits::findTitleElement(document));
    return newTitleElement;
}

void Document::updateTitleElement(Element& changingTitleElement)
{
    // Most documents use HTML title rules.
    // Documents with SVG document elements use SVG title rules.
    auto selectTitleElement = is<SVGSVGElement>(documentElement())
        ? selectNewTitleElement<SVGTitleElement> : selectNewTitleElement<HTMLTitleElement>;
    auto* newTitleElement = selectTitleElement(*this, m_titleElement.get(), changingTitleElement);
    if (m_titleElement.get() == newTitleElement)
        return;
    m_titleElement.set(*this, newTitleElement);
    updateTitleFromTitleElement();
}

void Document::titleElementAdded(Element& titleElement)
{
    if (m_titleElement.get() == &titleElement)
        return;

    updateTitleElement(titleElement);
}

void Document::titleElementRemoved(Element& titleElement)
{
    if (m_titleElement.get() != &titleElement)
        return;

    updateTitleElement(titleElement);
}

void Document::titleElementTextChanged(Element& titleElement)
{
    if (m_titleElement.get() != &titleElement)
        return;

    updateTitleFromTitleElement();
}

void Document::registerForVisibilityStateChangedCallbacks(VisibilityChangeClient& client)
{
    m_visibilityStateCallbackClients.add(client);
}

void Document::unregisterForVisibilityStateChangedCallbacks(VisibilityChangeClient& client)
{
    m_visibilityStateCallbackClients.remove(client);
}

void Document::visibilityStateChanged()
{
    // https://w3c.github.io/page-visibility/#reacting-to-visibilitychange-changes
    if (bool pageIsVisible = page() && page()->isVisible(); !pageIsVisible)
        m_deferResizeEventForVisibilityChange = true;

    queueTaskKeepingNodeAlive(*this, TaskSource::UserInteraction, [](auto& document) {
        document.dispatchEvent(Event::create(eventNames().visibilitychangeEvent, Event::CanBubble::Yes, Event::IsCancelable::No));

        if (bool pageIsVisible = document.page() && document.page()->isVisible(); !pageIsVisible)
            return;

        document.m_deferResizeEventForVisibilityChange = false;
        if (document.m_needsDOMWindowResizeEvent || document.m_needsVisualViewportResizeEvent)
            document.scheduleRenderingUpdate(RenderingUpdateStep::Resize);
    });

    m_visibilityStateCallbackClients.forEach([](auto& client) {
        client.visibilityStateChanged();
    });

#if ENABLE(MEDIA_STREAM) && PLATFORM(IOS_FAMILY)
    if (RefPtr page = this->page()) {
        if (RefPtr mediaSessionManager = page->mediaSessionManagerIfExists()) {
            if (!mediaSessionManager->isInterrupted())
                updateCaptureAccordingToMutedState();
        }
    }
#endif

    if (!hidden()) {
        auto callbacks = std::exchange(m_whenIsVisibleHandlers, { });
        for (auto& callback : callbacks)
            callback();
    }
    updateServiceWorkerClientData();

    // https://drafts.csswg.org/css-view-transitions/#page-visibility-change-steps
    if (hidden())
        m_inboundViewTransitionParams = nullptr;
}

VisibilityState Document::visibilityState() const
{
    // The visibility of the document is inherited from the visibility of the
    // page. If there is no page associated with the document, we will assume
    // that the page is hidden, as specified by the spec:
    // https://w3c.github.io/page-visibility/#visibilitystate-attribute
    if (!m_frame || !m_frame->page() || m_visibilityHiddenDueToDismissal)
        return VisibilityState::Hidden;
#if ENABLE(PICTURE_IN_PICTURE_API)
    if (quirks().shouldReportVisibleDueToActivePictureInPictureContent() && pictureInPictureElement())
        return VisibilityState::Visible;
#endif
    return m_frame->page()->visibilityState();
}

bool Document::hidden() const
{
    return visibilityState() != VisibilityState::Visible;
}

#if ENABLE(VIDEO)

void Document::registerMediaElement(HTMLMediaElement& element)
{
    m_mediaElements.add(element);
}

void Document::unregisterMediaElement(HTMLMediaElement& element)
{
    m_mediaElements.remove(element);
}

void Document::forEachMediaElement(NOESCAPE const Function<void(HTMLMediaElement&)>& function)
{
    m_mediaElements.forEach([&](auto& element) {
        function(element);
    });
}

Vector<CueMatch> Document::findCueMatches(const String& target, FindOptions options)
{
    Vector<CueMatch> results;
    if (!settings().findInVideoEnabled())
        return results;
    if (target.isEmpty())
        return results;

    GCRootedVector<HTMLMediaElement*> elements;
    forEachMediaElement([&](HTMLMediaElement& element) {
        if (element.isConnected())
            elements.append(&element);
    });
    std::sort(elements.begin(), elements.end(), [](auto* a, auto* b) {
        return is_lt(treeOrder<ComposedTree>(*a, *b));
    });

    for (auto* element : elements) {
        for (auto& seekTime : element->findCueMatches(target, options))
            results.append({ *element, seekTime });
    }

    return results;
}

#endif

String Document::nodeName() const
{
    return "#document"_s;
}

WakeLockManager& Document::wakeLockManager()
{
    if (!m_wakeLockManager)
        lazyInitialize(m_wakeLockManager, makeUniqueWithoutRefCountedCheck<WakeLockManager>(*this));
    return *m_wakeLockManager;
}

FormController& Document::formController()
{
    if (!m_formController)
        m_formController = makeUnique<FormController>();
    return *m_formController;
}

Vector<AtomString> Document::formElementsState() const
{
    if (!m_formController)
        return { };
    return m_formController->formElementsState(*this);
}

void Document::setStateForNewFormElements(const Vector<AtomString>& stateVector)
{
    if (!stateVector.size() && !m_formController)
        return;
    formController().setStateForNewFormElements(stateVector);
}

Range& Document::createRange()
{
    return Range::create(*this);
}

NodeIterator& Document::createNodeIterator(Node& root, unsigned long whatToShow, RefPtr<NodeFilter>&& filter, bool)
{
    return NodeIterator::create(root, whatToShow, WTF::move(filter));
}

TreeWalker& Document::createTreeWalker(Node& root, unsigned long whatToShow, RefPtr<NodeFilter>&& filter, bool)
{
    return TreeWalker::create(root, whatToShow, WTF::move(filter));
}

void Document::scheduleFullStyleRebuild()
{
    m_needsFullStyleRebuild = true;
    scheduleStyleRecalc();
}

void Document::scheduleStyleRecalc()
{
    ASSERT(!m_renderView || !inHitTesting());

    if (m_styleRecalcTimer.isActive() || backForwardCacheState() != NotInBackForwardCache)
        return;

    ASSERT(childNeedsStyleRecalc() || m_needsFullStyleRebuild);

    m_styleRecalcTimer.startOneShot(0_s);

    InspectorInstrumentation::didScheduleStyleRecalculation(*this);
}

void Document::unscheduleStyleRecalc()
{
    ASSERT(!childNeedsStyleRecalc());

    m_styleRecalcTimer.stop();
    m_needsFullStyleRebuild = false;
}

bool Document::hasPendingStyleRecalc() const
{
    return needsStyleRecalc() && !m_inStyleRecalc;
}

bool Document::hasPendingFullStyleRebuild() const
{
    return hasPendingStyleRecalc() && m_needsFullStyleRebuild;
}

void Document::updateRenderTree(std::unique_ptr<Style::Update> styleUpdate)
{
    ASSERT_WITH_SECURITY_IMPLICATION(!inRenderTreeUpdate());

    Style::PostResolutionCallbackDisabler callbackDisabler(*this);
    {
        SetForScope inRenderTreeUpdate(m_inRenderTreeUpdate, true);
        {
            RenderTreeUpdater updater(*this, callbackDisabler);
            updater.commit(WTF::move(styleUpdate));
        }
        if (m_contentVisibilityDocumentState)
            m_contentVisibilityDocumentState->finishRenderTreeUpdate();
    }
}

void Document::resolveStyle(ResolveStyleType type)
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    ASSERT_WITH_SECURITY_IMPLICATION(!view() || !view()->isPainting());

    // NOTE: XSL code seems to be the only client stumbling in here without a RenderView.
    if (!m_renderView)
        return;

    Ref frameView = m_renderView->frameView();

    if (isInWebProcess()) {
        RELEASE_ASSERT(!frameView->isPainting());
        RELEASE_ASSERT(!m_inStyleRecalc);
    } else {
        if (frameView->isPainting())
            return;
        if (m_inStyleRecalc)
            return;
    }

    TraceScope tracingScope(StyleRecalcStart, StyleRecalcEnd);

    RenderView::RepaintRegionAccumulator repaintRegionAccumulator(protect(renderView()));

    // FIXME: We should update style on our ancestor chain before proceeding, however doing so at
    // the time this comment was originally written caused several tests to crash.

    // FIXME: Do this user agent shadow tree update per tree scope.
    m_elementsWithPendingUserAgentShadowTreeUpdates.forEach([](Element& element) {
        element.updateUserAgentShadowTree();
    });

    styleScope().flushPendingUpdate();
    frameView->willRecalcStyle();

    InspectorInstrumentation::willRecalculateStyle(*this);

    CheckedRef layoutContext = frameView->layoutContext();
    bool updatedCompositingLayers = false;
    {
        Style::PostResolutionCallbackDisabler disabler(*this);
        WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;

        m_inStyleRecalc = true;

        if (m_needsFullStyleRebuild)
            type = ResolveStyleType::Rebuild;

        if (type == ResolveStyleType::Rebuild) {
            // This may get set again during style resolve.
            m_hasNodesWithMissingStyle = false;

            auto newStyle = Style::resolveForDocument(*this);

            auto documentChanges = m_initialContainingBlockStyle ? Style::determineChanges(newStyle, *protect(m_initialContainingBlockStyle)) : Style::Change::Renderer;
            if (documentChanges) {
                m_initialContainingBlockStyle = Style::ComputedStyle::clonePtr(newStyle);
                // The used style may end up differing from the computed style due to propagation of properties from elements.
                protect(renderView())->setStyle(WTF::move(newStyle));
            }

            if (auto* documentElement = this->documentElement())
                documentElement->invalidateStyleForSubtree();
        }

        // Size media queries are affected by zoom which is read from root style set in resolveForDocument above.
        styleScope().evaluateMediaQueriesForViewportChange();

        {
            Style::TreeResolver resolver(*this, WTF::move(m_pendingRenderTreeUpdate));
            auto styleUpdate = resolver.resolve();

            while (resolver.needsInterleavedLayout()) {
                if (styleUpdate) {
                    SetForScope interleavedLayoutScope(m_isInStyleInterleavedLayout, true);

                    updateRenderTree(WTF::move(styleUpdate));

                    if (layoutContext->needsLayout())
                        layoutContext->interleavedLayout();
                }

                styleUpdate = resolver.resolve();
            }

            m_lastStyleUpdateSizeForTesting = styleUpdate ? styleUpdate->size() : 0;

            setHasValidStyle();
            clearChildNeedsStyleRecalc();
            unscheduleStyleRecalc();

            m_inStyleRecalc = false;

            if (RefPtr fontLoader = m_fontLoader.get())
                fontLoader->loadPendingFonts();

            if (styleUpdate) {
                updateRenderTree(WTF::move(styleUpdate));
                frameView->styleAndRenderTreeDidChange();
            }
        }

        updatedCompositingLayers = layoutContext->updateCompositingLayersAfterStyleChange();

        if (m_renderView->needsLayout())
            layoutContext->scheduleLayout();

        ++m_styleRecalcCount;
        // FIXME: Assert ASSERT(!needsStyleRecalc()) here. fast/events/media-element-focus-tab.html hits this assertion.
    }

    InspectorInstrumentation::didRecalculateStyle(*this);

    // Some animated images may now be inside the viewport due to style recalc,
    // resume them if necessary if there is no layout pending. Otherwise, we'll
    // check if they need to be resumed after layout.
    if (updatedCompositingLayers && !frameView->needsLayout())
        frameView->viewportContentsChanged();

#if ENABLE(DARK_MODE_CSS)
    frameView->updateBaseBackgroundColorIfNecessary();
#endif

    if (CheckedPtr styleOriginatedTimelinesController = this->styleOriginatedTimelinesController())
        styleOriginatedTimelinesController->documentDidResolveStyle();

    if (CheckedPtr animationTriggersController = this->animationTriggersController())
        animationTriggersController->documentDidResolveStyle();

    // Re-evaluate speculation rules after DOM changes that trigger style recalculation.
    // That helps ensure CSS selector matching works correctly.
    considerSpeculationRules();
}

void Document::updateTextRenderer(Text& text, unsigned offsetOfReplacedText, unsigned lengthOfReplacedText)
{
    if (renderTreeState() != RenderTreeState::Built)
        return;

    protect(ensurePendingRenderTreeUpdate())->addText(text, { offsetOfReplacedText, lengthOfReplacedText, std::nullopt });
}

void Document::updateSVGRenderer(SVGElement& element, Style::SVGRendererUpdateType kind)
{
    if (renderTreeState() != RenderTreeState::Built)
        return;

    // TransformAttributeOnly bypasses Style::Update so it does not flip needsStyleRecalc()
    // true and force a resolveStyle pass every animation frame.
    if (kind == Style::SVGRendererUpdateType::TransformAttributeOnly) {
        if (CheckedPtr layerRenderer = dynamicDowncast<RenderLayerModelObject>(element.renderer())) {
            // A transform attribute crossing the identity boundary flips requiresLayer() for a
            // transformable container, and layers are only created or destroyed on a style change, so
            // route the crossing through a style recalc, but only when really necessary.
            if (layerRenderer->svgTransformAttributeChangeInducesLayerComposition()) {
                element.invalidateStyleAndLayerComposition();
                return;
            }
            if (RefPtr frameView = view())
                protect(frameView->layoutContext())->addPendingSVGTransformAttributeUpdate(*layerRenderer);
        }
        return;
    }

    updateRendererState(element);
}

void Document::updateRendererState(Element& element)
{
    if (renderTreeState() != RenderTreeState::Built)
        return;

    protect(ensurePendingRenderTreeUpdate())->addRendererStateUpdate(element);
}

Style::Update& Document::ensurePendingRenderTreeUpdate()
{
    ASSERT(renderTreeState() == RenderTreeState::Built);

    if (!m_pendingRenderTreeUpdate)
        m_pendingRenderTreeUpdate = makeUnique<Style::Update>(*this);

    scheduleRenderingUpdate({ });

    return *m_pendingRenderTreeUpdate;
}

bool Document::needsStyleRecalc() const
{
    if (backForwardCacheState() != NotInBackForwardCache)
        return false;

    if (renderTreeState() != RenderTreeState::Built)
        return false;

    if (m_needsFullStyleRebuild)
        return true;

    if (childNeedsStyleRecalc())
        return true;

    if (m_pendingRenderTreeUpdate)
        return true;

    if (styleScope().hasPendingUpdate())
        return true;

    return false;
}

void Document::styleRecalcTimerFired()
{
    updateStyleIfNeeded();
}

bool Document::updateStyleIfNeeded()
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (isInStyleInterleavedLayoutForSelfOrAncestor())
        return false;

    RefPtr frameView = view();
    {
        ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());
        ASSERT_WITH_SECURITY_IMPLICATION(!frameView || !frameView->isPainting());

        if (!frameView || frameView->layoutContext().isInRenderTreeLayout())
            return false;

        styleScope().flushPendingUpdate();

        if (!needsStyleRecalc())
            return false;
    }

#if ENABLE(CONTENT_CHANGE_OBSERVER)
    ContentChangeObserver::StyleRecalcScope observingScope(*this);
#endif

    if (!renderView()) {
        // needsStyleRecalc() is what keeps this true, and resolveStyle() resolves nothing without it.
        ASSERT_NOT_REACHED();
        return false;
    }

    resolveStyle();

    updateRenderTreesForDescendantFrames();

    return true;
}

bool Document::updateStyleIfNeededIgnoringPendingStylesheets()
{
    bool oldIgnore = m_ignorePendingStylesheets;
    m_ignorePendingStylesheets = true;
    // FIXME: This should just invalidate elements with missing styles.
    if (m_hasNodesWithMissingStyle)
        scheduleFullStyleRebuild();

    updateRelevancyOfContentVisibilityElements();

    bool result = updateStyleIfNeeded();

    m_ignorePendingStylesheets = oldIgnore;
    return result;
}

auto Document::updateLayoutIgnorePendingStylesheets(OptionSet<LayoutOptions> layoutOptions, const Element* context) -> UpdateLayoutResult
{
    layoutOptions.add(LayoutOptions::IgnorePendingStylesheets);
    return updateLayout(layoutOptions, context);
}

static CheckedPtr<RenderElement> rootForSkippedLayout(RenderElement& rootCandidate)
{
    auto skippedSubtreeRoot = [&](RenderElement& skippedRootOrSkippedContent) -> CheckedPtr<RenderElement> {
        if (auto* renderBox = dynamicDowncast<RenderBox>(skippedRootOrSkippedContent); renderBox && isSkippedContentRoot(*renderBox))
            return renderBox;
        for (CheckedPtr<RenderBoxModelObject> ancestor = skippedRootOrSkippedContent.containingBlock(); ancestor; ancestor = ancestor->containingBlock()) {
            if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(*ancestor); renderBox && isSkippedContentRoot(*renderBox))
                return renderBox;
        }
        return &skippedRootOrSkippedContent.view();
    };
    return skippedSubtreeRoot(rootCandidate);
}

#if ASSERT_ENABLED
static bool renderViewStateIsCurrent(const Document& document)
{
    // Code that changes the state the render tree copies must schedule a render tree update with updateRenderViewState().
    CheckedPtr renderView = document.renderView();
    if (!renderView || document.needsStyleRecalc() || document.renderTreeState() != Document::RenderTreeState::Built || document.backForwardCacheState() != Document::NotInBackForwardCache)
        return true;
    return renderView->documentState() == RenderTreeUpdater::documentState(document)
        && renderView->pageSettings() == RenderTreeUpdater::pageSettings(document);
}
#endif

auto Document::updateLayout(OptionSet<LayoutOptions> layoutOptions, const Element* context) -> UpdateLayoutResult
{
    bool oldIgnore = m_ignorePendingStylesheets;

    if (layoutOptions.contains(LayoutOptions::IgnorePendingStylesheets)) {
        if (!haveStylesheetsLoaded()) {
            m_ignorePendingStylesheets = true;
            // FIXME: This should just invalidate elements with missing styles.
            if (m_hasNodesWithMissingStyle)
                scheduleFullStyleRebuild();
        }

        if (!layoutOptions.containsAny({ LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::TreatRevealedWhenFoundAsVisible })
            && updateRelevancyOfContentVisibilityElements(UpdateLayoutIfContentVisibilityChanged::No) == DidUpdateAnyContentRelevancy::Yes) {
            m_ignorePendingStylesheets = oldIgnore;
            return updateLayout(layoutOptions, context);
        }
    }

    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

    RefPtr frameView = view();
    if (frameView && frameView->layoutContext().isInRenderTreeLayout()) {
        // View layout should not be re-entrant.
        ASSERT_NOT_REACHED();
        return UpdateLayoutResult::NoChange;
    }

    UpdateLayoutResult result = UpdateLayoutResult::NoChange;

    {
        RenderView::RepaintRegionAccumulator repaintRegionAccumulator(protect(renderView()));
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;

        if (!layoutOptions.contains(LayoutOptions::DoNotLayoutAncestorDocuments)) {
            if (ownerElement() && ownerElement()->document().updateLayout(layoutOptions, context) == UpdateLayoutResult::ChangesDone)
                result = UpdateLayoutResult::ChangesDone;
        }

        if (updateStyleIfNeeded())
            result = UpdateLayoutResult::ChangesDone;

        // FIXME: This settings().siteIsolationEnabled() indicates a bug when laying out with site isolation.
        ASSERT(isInStyleInterleavedLayoutForSelfOrAncestor() || renderViewStateIsCurrent(*this) || settings().siteIsolationEnabled());

        // LBSE: drain queued transform-attribute updates after style recalc so updateLayerTransform
        // sees post-style geometry and re-enqueues from style callbacks land in this pass.
        if (frameView)
            protect(frameView->layoutContext())->flushPendingSVGTransformAttributeUpdatesIfNeeded();

        StackStats::LayoutCheckPoint layoutCheckPoint;

        if (frameView && renderView()) {

            CheckedRef layoutContext = frameView->layoutContext();
            auto runForcedLayoutOnSkippedContentIfNeeded = [&] {
                if (!layoutOptions.containsAny({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::TreatRevealedWhenFoundAsVisible }))
                    return false;

                if (context && (!context->renderer() || !context->renderer()->style().isSkippedRootOrSkippedContent()))
                    return false;

                if (CheckedPtr rootForLayout = rootForSkippedLayout(protect(context ? *context->renderer() : *renderView()))) {

                    auto markRendererDirtyIfNeeded = [&](auto& renderer) {
                        auto everhadLayoutAndWasSkippedDuringLast = renderer.wasSkippedDuringLastLayoutDueToContentVisibility();
                        // Never had layout or was skipped at the last one (or marked dirty since the last layout, but not self needs layout which is required to "refresh" stale content).
                        if (!everhadLayoutAndWasSkippedDuringLast || *everhadLayoutAndWasSkippedDuringLast || (renderer.needsLayout() && !renderer.selfNeedsLayout()))
                            renderer.setNeedsLayout();
                        return renderer.needsLayout();
                    };

                    auto isSkippedContentStale = markRendererDirtyIfNeeded(*rootForLayout);
                    if (layoutOptions.contains(LayoutOptions::TreatContentVisibilityHiddenAsVisible)) {
                        for (CheckedRef descendant : descendantsOfType<RenderObject>(*rootForLayout))
                            isSkippedContentStale |= markRendererDirtyIfNeeded(descendant.get());
                    } else if (layoutOptions.contains(LayoutOptions::TreatContentVisibilityAutoAsVisible) || layoutOptions.contains(LayoutOptions::TreatRevealedWhenFoundAsVisible)) {
                        for (CheckedRef descendant : descendantsOfType<RenderObject>(*rootForLayout)) {
                            // FIXME: While 'c-v: auto' is used 'hidden' inside 'c-v: hidden' we could entirly skip hidden subtrees here.
                            auto shouldLayoutSkippedContent = (layoutOptions.contains(LayoutOptions::TreatContentVisibilityAutoAsVisible) && descendant->style().usedContentVisibility() == ContentVisibility::Auto)
                                || (layoutOptions.contains(LayoutOptions::TreatRevealedWhenFoundAsVisible) && descendant->style().autoRevealsWhenFound());

                            if (shouldLayoutSkippedContent)
                                isSkippedContentStale |= markRendererDirtyIfNeeded(descendant.get());
                        }
                    }

                    if (!isSkippedContentStale)
                        return false;
                } else {
                    ASSERT_NOT_REACHED();
                    return false;
                }

                auto overrideTypes = [&] {
                    auto types = OptionSet<ContentVisibilityOverrideScope::OverrideType> { };

                    if (layoutOptions.contains(LayoutOptions::TreatContentVisibilityHiddenAsVisible))
                        types.add(ContentVisibilityOverrideScope::OverrideType::Hidden);
                    if (layoutOptions.contains(LayoutOptions::TreatContentVisibilityAutoAsVisible))
                        types.add(ContentVisibilityOverrideScope::OverrideType::Auto);
                    if (layoutOptions.contains(LayoutOptions::TreatRevealedWhenFoundAsVisible))
                        types.add(ContentVisibilityOverrideScope::OverrideType::RevealedWhenFound);
                    return types;
                };
                auto contentVisibilityOverrideScope = ContentVisibilityOverrideScope { layoutContext, overrideTypes() };
                layoutContext->layout(layoutOptions.contains(LayoutOptions::CanDeferUpdateLayerPositions));
                return true;
            };

            auto didRunLayout = runForcedLayoutOnSkippedContentIfNeeded();
            if (!didRunLayout && layoutContext->needsLayout(layoutOptions)) {
                layoutContext->layout(layoutOptions.contains(LayoutOptions::CanDeferUpdateLayerPositions));
                didRunLayout = true;
            }

            result = didRunLayout ? UpdateLayoutResult::ChangesDone : result;

            if (layoutOptions.contains(LayoutOptions::UpdateCompositingLayers) && layoutContext->updateCompositingLayersAfterLayoutIfNeeded())
                result = UpdateLayoutResult::ChangesDone;
        }
    }

    if (layoutOptions.contains(LayoutOptions::RunPostLayoutTasksSynchronously) && view())
        protect(view())->flushAnyPendingPostLayoutTasks();

    m_ignorePendingStylesheets = oldIgnore;
    return result;
}

std::unique_ptr<Style::ComputedStyle> Document::styleForElementIgnoringPendingStylesheets(Element& element, const Style::ComputedStyle* parentStyleArg, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    ASSERT(&element.document() == this);
    ASSERT(!element.isPseudoElement() || !pseudoElementIdentifier);
    ASSERT(!pseudoElementIdentifier || parentStyleArg);
    ASSERT(Style::postResolutionCallbacksAreSuspended());

    std::unique_ptr<Style::ComputedStyle> updatedDocumentStyle;
    CheckedPtr parentStyle = parentStyleArg;
    if (!parentStyle && m_needsFullStyleRebuild && renderTreeState() == RenderTreeState::Built) {
        updatedDocumentStyle = Style::resolveForDocument(*this).moveToUniquePtr();
        parentStyle = updatedDocumentStyle.get();
    }

    SetForScope change(m_ignorePendingStylesheets, true);
    Ref resolver = element.styleResolver();

    auto elementStyle = resolver->styleForElement(element, { parentStyle.get() });
    if (pseudoElementIdentifier) {
        auto style = resolver->styleForPseudoElement(element, { *pseudoElementIdentifier }, { parentStyle.get() });
        if (!style)
            return nullptr;
        return WTF::move(style->style);
    }

    if (elementStyle.relations)
        Style::commitRelations(WTF::move(elementStyle.relations));

    return WTF::move(elementStyle.style);
}

bool Document::updateLayoutIfDimensionsOutOfDate(Element& element, OptionSet<DimensionsCheck> dimensionsCheck, OptionSet<LayoutOptions> layoutOptions)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

    // If the stylesheets haven't loaded, just give up and do a full layout ignoring pending stylesheets.
    if (!haveStylesheetsLoaded()) {
        updateLayoutIgnorePendingStylesheets(layoutOptions, &element);
        return true;
    }

    // Check for re-entrancy and assert (same code that is in updateLayout()).
    RefPtr frameView = view();
    CheckedPtr layoutContext = frameView ? &frameView->layoutContext() : nullptr;

    // LBSE: drain before the re-entrancy early-return so re-entrant geometry queries see
    // the fresh layer transform.
    if (layoutContext)
        layoutContext->flushPendingSVGTransformAttributeUpdatesIfNeeded();

    if (layoutContext && layoutContext->isInRenderTreeLayout()) {
        // View layout should not be re-entrant.
        ASSERT_NOT_REACHED();
        return true;
    }

    RenderView::RepaintRegionAccumulator repaintRegionAccumulator(protect(renderView()));

    // Mimic the structure of updateLayout(), but at each step, see if we have been forced into doing a full layout.
    if (auto* owner = ownerElement()) {
        if (owner->document().updateLayoutIfDimensionsOutOfDate(*owner)) {
            updateLayout(layoutOptions, &element);
            return true;
        }
    }

    updateRelevancyOfContentVisibilityElements();

    updateStyleIfNeeded();

    // LBSE: drain queued transform-attribute updates after style recalc so updateLayerTransform
    // sees post-style geometry, and re-enqueues from style callbacks land here.
    if (layoutContext)
        layoutContext->flushPendingSVGTransformAttributeUpdatesIfNeeded();

    if (layoutOptions.containsAll({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible })) {
        if (CheckedPtr renderer = element.renderer(); renderer &&  renderer->style().isSkippedRootOrSkippedContent()) {
            if (auto wasSkippedDuringLastLayout = renderer->wasSkippedDuringLastLayoutDueToContentVisibility()) {
                if (*wasSkippedDuringLastLayout)
                    renderer->setNeedsLayout();
            }
        }
    }

    if (!element.renderer() || !frameView->layoutContext().needsLayout()) {
        // Tree is clean, we don't need to walk the ancestor chain to figure out whether we have a sufficiently clean subtree.
        return false;
    }

    // If the renderer needs layout for any reason other than simplified (updating overflow), give up.
    // Also, turn off this optimization for input elements with shadow content.
    bool requireFullLayout = is<HTMLInputElement>(element);
    {
        CheckedPtr renderer = element.renderer();
        if (renderer->selfNeedsLayout() || renderer->normalChildNeedsLayout() || renderer->outOfFlowChildNeedsLayout() || renderer->needsOutOfFlowMovementLayout())
            requireFullLayout = true;
        if (renderer->needsSimplifiedNormalFlowLayout()) {
            if (!dimensionsCheck.contains(DimensionsCheck::IgnoreOverflow))
                requireFullLayout = true;
            else if (CheckedPtr block = dynamicDowncast<RenderBlock>(*renderer); !dimensionsCheck.contains(DimensionsCheck::IgnoreOverflow) || !block || !block->canPerformSimplifiedLayout())
                requireFullLayout = true;
        }
    }

    if (!requireFullLayout) {
        CheckedPtr<RenderBox> previousBox;
        CheckedPtr<RenderBox> currentBox;

        CheckedPtr renderer = element.renderer();

        bool isVertical = !renderer->isHorizontalWritingMode();
        bool checkingLogicalWidth = (dimensionsCheck.contains(DimensionsCheck::Width) && !isVertical) || (dimensionsCheck.contains(DimensionsCheck::Height) && isVertical);
        bool checkingLogicalHeight = (dimensionsCheck.contains(DimensionsCheck::Height) && !isVertical) || (dimensionsCheck.contains(DimensionsCheck::Width) && isVertical);

        // Check our containing block chain. If anything in the chain needs a layout, then require a full layout.
        for (CheckedPtr currentRenderer = renderer; currentRenderer && !currentRenderer->isRenderView(); currentRenderer = currentRenderer->container()) {

            if (currentRenderer->style().containerType().hasSizeContainment()) {
                requireFullLayout = true;
                break;
            }

            if (dimensionsCheck.containsAny({ DimensionsCheck::Left, DimensionsCheck::Top }) && currentRenderer->needsOutOfFlowMovementLayout()) {
                requireFullLayout = true;
                break;
            }

            // If a renderer needs layout for itself then require a full layout.
            if (currentRenderer->selfNeedsLayout()) {
                requireFullLayout = true;
                break;
            }

            // Require the entire container chain to be boxes or SVG or inline box in block-inline-inline case.
            if (currentRenderer->isInlineBox() && currentBox && currentBox->isBlockLevelBox())
                continue;

            if (!currentRenderer->isSVGRenderer()) {
                CheckedPtr currentRendererBox = dynamicDowncast<RenderBox>(*currentRenderer);
                if (!currentRendererBox) {
                    requireFullLayout = true;
                    break;
                }

                previousBox = std::exchange(currentBox, WTF::move(currentRendererBox));

                if (dimensionsCheck.containsAny({ DimensionsCheck::Left, DimensionsCheck::Top }) && currentRenderer->normalChildNeedsLayout()) {
                    requireFullLayout = true;
                    break;
                }

                // If a box has changed children and sizes its width to
                // its content, then require a full layout.
                if (checkingLogicalWidth && currentBox->needsLayout() && currentBox->sizesLogicalWidthToFitContent()) {
                    requireFullLayout = true;
                    break;
                }

                // If a block contains floats and the child's height isn't specified, then
                // give up also, since our height could end up being influenced by the floats.
                if (checkingLogicalHeight) {
                    if (CheckedPtr currentBlockFlow = dynamicDowncast<RenderBlockFlow>(*currentBox)) {
                        if (currentBlockFlow->containsFloats() && previousBox && !previousBox->isFloatingOrOutOfFlowPositioned()) {
                            requireFullLayout = true;
                            break;
                        }
                    }
                }

                if (!currentBox->isRenderBlockFlow() || currentBox->enclosingFragmentedFlow() || currentBox->isWritingModeRoot()) {
                    // FIXME: For now require only block flows all the way back to the root. This limits the optimization
                    // for now, and we'll expand it in future patches to apply to more and more scenarios.
                    // Disallow columns from having the optimization.
                    // Give up if the writing mode changes at all in the containing block chain.
                    requireFullLayout = true;
                    break;
                }
            }

            if (currentRenderer == frameView->layoutContext().subtreeLayoutRoot())
                break;
        }
    }

    StackStats::LayoutCheckPoint layoutCheckPoint;

    // Only do a layout if changes have occurred that make it necessary.
    if (requireFullLayout)
        updateLayout(layoutOptions, &element);

    return requireFullLayout;
}

bool Document::isPageBoxVisible(int pageIndex)
{
    updateStyleIfNeeded();
    std::unique_ptr<Style::ComputedStyle> pageStyle(protect(styleScope().resolver())->styleForPage(pageIndex));
    return pageStyle->visibility() != Visibility::Hidden; // display property doesn't apply to @page.
}

// Percentages use the page box left and right its width, top and bottom its height.
// https://drafts.csswg.org/css-page-3/#page-properties
static RectEdges<std::optional<float>> pageMarginForStyle(const Style::ComputedStyle& pageStyle, FloatSize pageBoxSize)
{
    const auto& zoomFactor = pageStyle.usedZoomForLength();
    auto resolve = [&zoomFactor](const Style::MarginEdge& margin, float percentageBasis) -> std::optional<float> {
        if (margin.isAuto())
            return std::nullopt;
        return Style::evaluate<float>(margin, percentageBasis, zoomFactor);
    };
    return {
        resolve(pageStyle.marginTop(), pageBoxSize.height()),
        resolve(pageStyle.marginRight(), pageBoxSize.width()),
        resolve(pageStyle.marginBottom(), pageBoxSize.height()),
        resolve(pageStyle.marginLeft(), pageBoxSize.width()),
    };
}

void Document::pageSizeAndMarginsInPixels(int pageIndex, IntSize& pageSize, int& marginTop, int& marginRight, int& marginBottom, int& marginLeft)
{
    updateStyleIfNeeded();
    auto style = protect(styleScope().resolver())->styleForPage(pageIndex);

    pageSize = WTF::switchOn(style->pageSize(),
        [&](const CSS::Keyword::Auto&) {
            return pageSize;
        },
        [&](const CSS::Keyword::Landscape&) {
            if (pageSize.width() < pageSize.height())
                return pageSize.transposedSize();
            return pageSize;
        },
        [&](const CSS::Keyword::Portrait&) {
            if (pageSize.width() > pageSize.height())
                return pageSize.transposedSize();
            return pageSize;
        },
        [&](const Style::PageSize::Lengths& lengths) -> IntSize {
            // FIXME: Document why <length> `page-size` ignores `zoom`.
            return {
                Style::evaluate<int>(lengths.width(), Style::ZoomFactor::none()),
                Style::evaluate<int>(lengths.height(), Style::ZoomFactor::none()),
            };
        }
    );

    auto margin = pageMarginForStyle(*style, pageSize);
    auto toPixels = [](std::optional<float> side, int& value) {
        if (side)
            value = static_cast<int>(*side);
    };
    toPixels(margin.top(), marginTop);
    toPixels(margin.right(), marginRight);
    toPixels(margin.bottom(), marginBottom);
    toPixels(margin.left(), marginLeft);
}

RectEdges<std::optional<float>> Document::pageMarginInPixels(int pageIndex, FloatSize pageBoxSizeInPixels)
{
    updateStyleIfNeeded();
    auto style = protect(styleScope().resolver())->styleForPage(pageIndex);
    return pageMarginForStyle(*style, pageBoxSizeInPixels);
}

void Document::fontsNeedUpdate(FontSelector&)
{
    invalidateMatchedPropertiesCacheAndForceStyleRecalc();
    InspectorInstrumentation::fontDataChanged(*this);
}

void Document::invalidateMatchedPropertiesCacheAndForceStyleRecalc()
{
    styleScope().invalidateMatchedDeclarationsCache();

    if (backForwardCacheState() != NotInBackForwardCache || !renderView())
        return;
    scheduleFullStyleRebuild();
}

void Document::setIsResolvingTreeStyle(bool value)
{
    RELEASE_ASSERT(value != m_isResolvingTreeStyle);
    m_isResolvingTreeStyle = value;
}

bool Document::isInStyleInterleavedLayoutForSelfOrAncestor() const
{
    if (isInStyleInterleavedLayout())
        return true;
    if (auto* owner = ownerElement())
        return owner->document().isInStyleInterleavedLayoutForSelfOrAncestor();
    return false;
}

bool Document::ownerElementGeneratesBox() const
{
    auto* ownerElement = this->ownerElement();
    if (!ownerElement) {
        ASSERT_NOT_REACHED();
        return false;
    }

    if (ownerElement->renderer())
        return true;

    if (ownerElement->needsStyleRecalc())
        return true;

    auto& ownerElementDocument = ownerElement->document();

    if (ownerElementDocument.renderTreeState() != RenderTreeState::Built)
        return !ownerElementDocument.ownerElement() || ownerElementDocument.ownerElementGeneratesBox();

    return false;
}

void Document::updateRenderTreeForOwnerElementBox()
{
    if (!ownerElement())
        return;

    auto needsRenderTree = ownerElementGeneratesBox() || printing() || isPluginDocument();
    if (needsRenderTree && renderTreeState() == RenderTreeState::NotBuilt) {
        createRenderTree();
        return;
    }

    if (!needsRenderTree && renderTreeState() == RenderTreeState::Built)
        destroyRenderTree(DocumentIsGoingAway::No);
}

void Document::updateRenderTreesForDescendantFrames()
{
    RefPtr frame = m_frame;
    if (!frame) {
        ASSERT_NOT_REACHED();
        return;
    }

    GCRootedVector<Document*> contentDocuments;
    for (RefPtr descendant = frame->tree().firstChild(); descendant; descendant = descendant->tree().traverseNext(frame.get())) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(descendant);
        if (auto* contentDocument = localFrame ? localFrame->document() : nullptr)
            contentDocuments.append(contentDocument);
    }

    for (auto* contentDocument : contentDocuments) {
        if (contentDocument->frame() && contentDocument->frame()->document() == contentDocument)
            contentDocument->updateRenderTreeForOwnerElementBox();
    }
}

void Document::createRenderTree()
{
    ASSERT(!renderView());
    ASSERT(m_backForwardCacheState != InBackForwardCache);

    if (m_isNonRenderedPlaceholder)
        return;

    auto needsRenderTree = !ownerElement() || ownerElementGeneratesBox() || printing() || isPluginDocument();
    if (!needsRenderTree)
        return;

    // FIXME: It would be better if we could pass the resolved document style directly here.
    auto style = Style::ComputedStyle::create();
    m_renderView = createRenderer<RenderView>(*this, WTF::move(style), RenderTreeUpdater::documentState(*this), RenderTreeUpdater::pageSettings(*this));
    m_renderTreeState = RenderTreeState::Built;
    CheckedPtr renderView = m_renderView;
    Node::setRenderer(renderView);

    renderView->setIsInWindow(true);

    resolveStyle(ResolveStyleType::Rebuild);

#if PLATFORM(MAC)
    if (CheckedPtr cache = existingAXObjectCache())
        cache->onDocumentRenderTreeCreation(*this);
#endif // PLATFORM(MAC)
}

void Document::didBecomeCurrentDocumentInFrame()
{
    // FIXME: Set these when the document is created.
    if (!isTopDocument())
        setCrossOriginOpenerPolicy(crossOriginOpenerPolicy());
    if (!m_permissionsPolicy)
        m_permissionsPolicy.emplace(*this);

    protect(frame()->script())->updateDocument();

    // Many of these functions have event handlers which can detach the frame synchronously, so we must check repeatedly in this function.
    if (!m_frame)
        return;

    if (renderTreeState() != RenderTreeState::Built)
        createRenderTree();
    if (!m_frame)
        return;

    dispatchDisabledAdaptationsDidChangeForMainFrame();
    if (!m_frame)
        return;

    updateViewportArguments();
    if (!m_frame)
        return;

    // FIXME: Doing this only for the main frame is insufficient.
    // Changing a subframe can also change the wheel event handler count.
    // FIXME: Doing this only when a document goes into the frame is insufficient.
    // Removing a document can also change the wheel event handler count.
    // FIXME: Doing this every time is a waste. If the current document and its
    // subframes' documents have no wheel event handlers, then the count did not change,
    // unless the documents they are replacing had wheel event handlers.
    if (page() && m_frame->isMainFrame())
        wheelEventHandlersChanged();
    if (!m_frame)
        return;

    // Ensure that the scheduled task state of the document matches the DOM suspension state of the frame. It can
    // be out of sync if the DOM suspension state changed while the document was not in the frame (possibly in the
    // back/forward cache, or simply newly created).
    if (m_frame->activeDOMObjectsAndAnimationsSuspended()) {
        if (m_timelinesController)
            m_timelinesController->suspendAnimations();
        suspendScheduledTasks(ReasonForSuspension::PageWillBeSuspended);
    } else {
        resumeScheduledTasks(ReasonForSuspension::PageWillBeSuspended);
        if (m_timelinesController)
            m_timelinesController->resumeAnimations();
    }

    if (RefPtr page = this->page())
        CheckedRef { page->inspectorController().debuggerSuspensionController() }->documentDidBecomeCurrent(*this);

    if (isTopDocument() && m_quirks)
        m_quirks->determineRelevantQuirks();

    if (m_frame && settings().needsSiteSpecificQuirks())
        quirks().updateInjectedStyleSheets();
}

void Document::frameDestroyed()
{
    if (m_frame && m_frame->document() != this)
        detachFromFrame();
    // detachFromFrame() must be called before destroying the Frame.
    RELEASE_ASSERT(!m_frame);

    if (RefPtr window = this->window())
        window->frameDestroyed();

    FrameDestructionObserver::frameDestroyed();
}

void Document::willDetachPage()
{
    FrameDestructionObserver::willDetachPage();
#if ENABLE(CONTENT_CHANGE_OBSERVER)
    contentChangeObserver().willDetachPage();
#endif
    if (window() && frame())
        InspectorInstrumentation::frameWindowDiscarded(protect(frame()).releaseNonNull(), protect(window()).get());
}

void Document::attachToCachedFrame(CachedFrameBase& cachedFrame)
{
    RELEASE_ASSERT(cachedFrame.document() == this);
    ASSERT(cachedFrame.view());
    ASSERT(m_backForwardCacheState == Document::InBackForwardCache);
    if (CheckedPtr localFrameView = dynamicDowncast<LocalFrameView>(cachedFrame.view()))
        observeFrame(protect(localFrameView->frame()).ptr());
    updateRenderViewState();
}

void Document::detachFromCachedFrame(CachedFrameBase& cachedFrame)
{
    ASSERT_UNUSED(cachedFrame, cachedFrame.view());
    RELEASE_ASSERT(cachedFrame.document() == this);
    ASSERT(m_frame == &cachedFrame.view()->frame());
    ASSERT(m_backForwardCacheState == Document::InBackForwardCache);
    detachFromFrame();
}

void Document::destroyRenderTree()
{
    ASSERT(frame());
    ASSERT(frame()->document() == this);
    ASSERT(page());

    destroyRenderTree(DocumentIsGoingAway::Yes);
}

void Document::destroyRenderTree(DocumentIsGoingAway documentIsGoingAway)
{
    ASSERT(renderTreeState() == RenderTreeState::Built);

    // Prevent Widget tree changes from committing until the RenderView is dead and gone.
    WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;

    auto scope = SetForScope { m_renderTreeState, RenderTreeState::BeingDestroyed, RenderTreeState::NotBuilt };

    if (documentIsGoingAway == DocumentIsGoingAway::Yes) {
        if (isTopDocument())
            clearAXObjectCache();

        documentWillBecomeInactive();
    } else
        CheckedRef { *m_renderView }->setIsInWindow(false);

    if (RefPtr view = this->view())
        view->willDestroyRenderTree();

    m_pendingRenderTreeUpdate = { };
    m_initialContainingBlockStyle = { };

    if (auto* documentElement = m_documentElement.get()) {
        if (documentIsGoingAway == DocumentIsGoingAway::Yes)
            RenderTreeUpdater::tearDownRenderers(*documentElement);
        else
            RenderTreeUpdater::tearDownRenderersForDisplayNoneFrame(*documentElement);
    }

    clearChildNeedsStyleRecalc();

    unscheduleStyleRecalc();

    // FIXME: RenderObject::view() uses m_renderView and we can't null it before destruction is completed
    {
        {
            // The builder refers to the RenderView, so it must go away before the RenderView is destroyed.
            RenderTreeBuilder builder(protect(*m_renderView));
            // FIXME: This is a workaround for leftover content (see webkit.org/b/182547).
            while (WeakPtr child = m_renderView->firstChild()) {
                // destroy() deletes the renderer, so it cannot be protected.
                SUPPRESS_UNCHECKED_ARG builder.destroy(*child);
            }

            if (RefPtr view = this->view()) {
                CheckedRef layoutContext = view->layoutContext();
                layoutContext->deleteDetachedRenderersNow();
                layoutContext->deleteDetachedInlineContentNow();
            }
        }

        // The RenderView is anonymous so RenderObject::willBeDestroyed() doesn't clear the
        // Document's renderer. Clear it before destroying the RenderView.
        Node::setRenderer(nullptr);

        // destroy() deletes the RenderView, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG m_renderView->destroy();
    }
    m_renderView.release();

    m_textAutoSizing = nullptr;

    if (auto* view = this->view())
        view->didDestroyRenderTree();
}

void Document::willBeRemovedFromFrame(LocalFrame* backForwardCacheFrame)
{
    if (m_hasPreparedForDestruction)
        return;

    GarbageCollectionController::singleton().garbageCollectSoon();

    // Activate any pending fetchLater() requests before the document goes away.
    // Must happen before we start tearing down subsystems the load path relies on
    // (e.g. the CachedResourceLoader / DocumentLoader below).
    if (m_deferredFetchRegistry)
        m_deferredFetchRegistry->documentIsBeingDestroyed();

#if ENABLE(WEB_RTC)
    if (RefPtr rtcNetworkManager = m_rtcNetworkManager)
        rtcNetworkManager->unregisterMDNSNames();
#endif

    if (RefPtr frame = this->frame() ? this->frame() : backForwardCacheFrame)
        protect(frame->loader().client())->documentDestroyed(identifier());

    setActiveServiceWorker(nullptr);
    setServiceWorkerConnection(nullptr);

#if ENABLE(IOS_TOUCH_EVENTS)
    clearTouchEventHandlersAndListeners();
#endif

    if (m_undoManager)
        m_undoManager->removeAllItems();

    m_textManipulationController = nullptr; // Free nodes kept alive by TextManipulationController.

    if (!isTopDocument()) {
        // Let the ax cache know that this subframe goes out of scope.
        if (CheckedPtr cache = existingAXObjectCache())
            cache->prepareForDocumentDestruction(*this);
    }

    {
        NavigationDisabler navigationDisabler(m_frame.get());
        disconnectDescendantFrames();
    }
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(!m_frame || !m_frame->tree().childCount());

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (m_domWindow && m_frame)
        protect(window())->willDetachDocumentFromFrame();

    styleScope().clearResolver();

    if (renderTreeState() == RenderTreeState::Built)
        destroyRenderTree();

    if (auto* pluginDocument = dynamicDowncast<PluginDocument>(*this))
        pluginDocument->detachFromPluginElement();

    if (RefPtr<Page> page = this->page()) {
#if ENABLE(POINTER_LOCK)
        page->pointerLockController().documentDetached(*this);
#endif
        if (RefPtr imageOverlayController = page->imageOverlayControllerIfExists())
            imageOverlayController->documentDetached(*this);
        if (auto* validationMessageClient = page->validationMessageClient())
            validationMessageClient->documentDetached(*this);
    }

    InspectorInstrumentation::documentDetached(*this);

    commonTeardown();

#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
    if (!m_touchEventTargets.computeIsEmpty() && parentDocument())
        parentDocument()->didRemoveEventTargetNode(*this);
#endif

    if (!m_wheelEventTargets.computeIsEmpty() && parentDocument())
        parentDocument()->didRemoveEventTargetNode(*this);

    if (RefPtr mediaQueryMatcher = m_mediaQueryMatcher)
        mediaQueryMatcher->documentDestroyed();

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
    if (!m_idToClientMap.isEmpty() && page()) {
        for (WeakPtr weakClient : copyToVector(m_idToClientMap.values())) {
            if (RefPtr client = weakClient.get())
                removePlaybackTargetPickerClient(*client);
        }
    }
#endif

#if ENABLE(PICTURE_IN_PICTURE_API)
    if (auto* pictureInPictureElement = m_pictureInPictureElement.get())
        protect(HTMLVideoElementPictureInPicture::from(*pictureInPictureElement))->didExitPictureInPicture();
#endif

    protect(cachedResourceLoader())->stopUnusedPreloadsTimer();

    if (page() && !m_mediaState.isEmpty()) {
        m_mediaState = MediaProducer::IsNotPlaying;
        protect(page())->updateIsPlayingMedia();
    }

    selection().willBeRemovedFromFrame();
    if (RefPtr editor = m_editor.get())
        editor->clear();
    detachFromFrame();

    for (Ref scope : m_paintWorkletGlobalScopes.values())
        scope->prepareForDestruction();
    m_paintWorkletGlobalScopes.clear();

    m_hasPreparedForDestruction = true;

    // Note that m_backForwardCacheState can be Document::AboutToEnterBackForwardCache if our frame
    // was removed in an onpagehide event handler fired when the top-level frame is
    // about to enter the back/forward cache.
    RELEASE_ASSERT(m_backForwardCacheState != Document::InBackForwardCache);
}

void Document::removeAllEventListeners()
{
    EventTarget::removeAllEventListeners();

    if (RefPtr window = m_domWindow)
        window->removeAllEventListeners();

    protect(reportingScope())->removeAllObservers();

    // FIXME: What about disconnected nodes.
    for (auto* node = firstChild(); node; node = NodeTraversal::next(*node))
        node->removeAllEventListeners();
}

void Document::suspendDeviceMotionAndOrientationUpdates()
{
    if (m_areDeviceMotionAndOrientationUpdatesSuspended)
        return;
    m_areDeviceMotionAndOrientationUpdatesSuspended = true;
#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    if (m_deviceMotionController)
        m_deviceMotionController->suspendUpdates();
    if (m_deviceOrientationController)
        m_deviceOrientationController->suspendUpdates();
#endif
}

void Document::resumeDeviceMotionAndOrientationUpdates()
{
    if (!m_areDeviceMotionAndOrientationUpdatesSuspended)
        return;
    m_areDeviceMotionAndOrientationUpdatesSuspended = false;
#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    if (m_deviceMotionController)
        m_deviceMotionController->resumeUpdates();
    if (m_deviceOrientationController)
        m_deviceOrientationController->resumeUpdates();
#endif
}

void Document::suspendFontLoading()
{
    if (RefPtr fontLoader = m_fontLoader.get())
        fontLoader->suspendFontLoading();
}

bool Document::shouldBypassMainWorldContentSecurityPolicy() const
{
    // Bypass this policy when the world is known, and it not the normal world.
    JSC::VM& vm = commonVM();
    auto* callFrame = vm.topCallFrame;
    return callFrame && callFrame != JSC::CallFrame::noCaller() && !currentWorld(*callFrame->lexicalGlobalObject(vm)).isNormal();
}

void Document::platformSuspendOrStopActiveDOMObjects()
{
#if ENABLE(CONTENT_CHANGE_OBSERVER)
    contentChangeObserver().didSuspendActiveDOMObjects();
#endif
}

void Document::suspendActiveDOMObjects(ReasonForSuspension why)
{
    // https://fetch.spec.whatwg.org/#deferred-fetching asks that deferred fetches be sent
    // when the user agent expects to lose the chance to run script. A suspended page cannot
    // run script again until it is resumed, which may never happen.
    if (why == ReasonForSuspension::PageWillBeSuspended) {
        if (RefPtr registry = deferredFetchRegistryIfExists())
            registry->activateAllDeferredFetches();
    }

    if (m_documentTaskGroup)
        m_documentTaskGroup->suspend();
    ScriptExecutionContext::suspendActiveDOMObjects(why);
    suspendDeviceMotionAndOrientationUpdates();
    platformSuspendOrStopActiveDOMObjects();
}

void Document::resumeActiveDOMObjects(ReasonForSuspension why)
{
    if (m_documentTaskGroup)
        m_documentTaskGroup->resume();
    ScriptExecutionContext::resumeActiveDOMObjects(why);
    resumeDeviceMotionAndOrientationUpdates();
    // Idle callbacks don't stay pending while suspended, so the idle timer may have stopped.
    if (hasPendingIdleCallback())
        protect(windowEventLoop())->scheduleIdlePeriod();
    // FIXME: For iOS, do we need to add content change observers that were removed in Document::suspendActiveDOMObjects()?
}

void Document::stopActiveDOMObjects()
{
    if (m_documentTaskGroup)
        m_documentTaskGroup->markAsReadyToStop();
    ScriptExecutionContext::stopActiveDOMObjects();
    platformSuspendOrStopActiveDOMObjects();

    if (RefPtr eventLoop = m_eventLoop)
        eventLoop->removeMutationObserversForContext(*this);

    // https://www.w3.org/TR/screen-wake-lock/#handling-document-loss-of-full-activity
    if (m_wakeLockManager)
        m_wakeLockManager->releaseAllLocks(WakeLockType::Screen);
}

bool Document::isEventLoopGroupStoppedPermanently() const
{
    return m_documentTaskGroup && m_documentTaskGroup->isStoppedPermanently();
}

void Document::clearAXObjectCache()
{
    // Clear the cache member variable before calling delete because attempts
    // are made to access it during destruction.
    m_axObjectCache = nullptr;

#if !ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (m_topAXObjectCache || !isTopDocument()) {
        if (RefPtr mainFrameDocument = this->mainFrameDocument()) {
            if (mainFrameDocument.get() != this)
                mainFrameDocument->clearAXObjectCache();
        }
    }

    m_topAXObjectCache = nullptr;
#endif
}

AXObjectCache* Document::existingAXObjectCacheSlow() const
{
    ASSERT(hasEverCreatedAnAXObjectCache);

#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
    return m_axObjectCache.get();
#else
    if (m_axObjectCache)
        return m_axObjectCache.get();

    if (!isTopDocument() && !m_topAXObjectCache) {
        if (RefPtr mainFrameDocument = this->mainFrameDocument()) {
            if (mainFrameDocument.get() != this)
                m_topAXObjectCache = mainFrameDocument->existingAXObjectCacheSlow();
        }
    }

    return m_topAXObjectCache.get();
#endif // !ENABLE_ACCESSIBILITY_LOCAL_FRAME
}

AXObjectCache* Document::axObjectCache() const
{
    if (!AXObjectCache::accessibilityEnabled())
        return nullptr;

    if (m_axObjectCache)
        return m_axObjectCache.get();

    if (!m_frame)
        return nullptr;

#if !ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (!isTopDocument()) {
        if (RefPtr mainFrameDocument = this->mainFrameDocument()) {
            if (mainFrameDocument.get() != this)
                m_topAXObjectCache = mainFrameDocument->axObjectCache();
        }
    }

    if (m_topAXObjectCache)
        return m_topAXObjectCache.get();
#endif // !ENABLE_ACCESSIBILITY_LOCAL_FRAME

    m_axObjectCache = makeUnique<AXObjectCache>(*protect(m_frame), const_cast<Document*>(this));
    Document::hasEverCreatedAnAXObjectCache = true;
    return m_axObjectCache.get();
}

void Document::setVisuallyOrdered()
{
    m_visuallyOrdered = true;
    scheduleFullStyleRebuild();
}

Ref<DocumentParser> Document::createParser()
{
    // FIXME: this should probably pass the frame instead
    return XMLDocumentParser::create(*this, view() ? XMLDocumentParser::IsInFrameView::Yes : XMLDocumentParser::IsInFrameView::No, m_parserContentPolicy);
}

bool Document::hasHighlight() const
{
    return (m_highlightRegistry && !m_highlightRegistry->isEmpty())
        || (m_fragmentHighlightRegistry && !m_fragmentHighlightRegistry->isEmpty())
        || (m_textExtractionHighlightRegistry && !m_textExtractionHighlightRegistry->isEmpty())
#if ENABLE(APP_HIGHLIGHTS)
        || (m_appHighlightRegistry && !m_appHighlightRegistry->isEmpty())
#endif
    ;
}

Ref<HighlightRegistry> Document::createHighlightRegistry()
{
    Ref registry = HighlightRegistry::create(*this);
    WTF::storeStoreFence();
    return registry;
}

HighlightRegistry& Document::highlightRegistry()
{
    if (!m_highlightRegistry)
        lazyInitialize(m_highlightRegistry, createHighlightRegistry());
    return *m_highlightRegistry;
}

HighlightRegistry& Document::fragmentHighlightRegistry()
{
    if (!m_fragmentHighlightRegistry)
        lazyInitialize(m_fragmentHighlightRegistry, createHighlightRegistry());
    return *m_fragmentHighlightRegistry;
}

HighlightRegistry& Document::textExtractionHighlightRegistry()
{
    if (!m_textExtractionHighlightRegistry)
        lazyInitialize(m_textExtractionHighlightRegistry, createHighlightRegistry());
    return *m_textExtractionHighlightRegistry;
}

#if ENABLE(APP_HIGHLIGHTS)
HighlightRegistry& Document::appHighlightRegistry()
{
    if (!m_appHighlightRegistry) {
        lazyInitialize(m_appHighlightRegistry, createHighlightRegistry());
        if (RefPtr currentPage = page())
            m_appHighlightRegistry->setHighlightVisibility(currentPage->chrome().client().appHighlightsVisiblility());
    }
    return *m_appHighlightRegistry;
}

AppHighlightStorage& Document::appHighlightStorage()
{
    if (!m_appHighlightStorage)
        lazyInitialize(m_appHighlightStorage, makeUnique<AppHighlightStorage>(*this));
    return *m_appHighlightStorage;
}
#endif
void Document::collectHighlightRangesFromRegister(Vector<WeakPtr<HighlightRange>>& highlightRanges, const HighlightRegistry& highlightRegistry)
{
    for (auto& highlight : highlightRegistry.map()) {
        for (Ref highlightRange : highlight.value->highlightRanges()) {
            auto* abstractRange = highlightRange->range();
            if (!abstractRange)
                continue;

            if (highlightRange->startPosition().isNotNull() && highlightRange->endPosition().isNotNull() && !abstractRange->isLiveRange())
                continue;

            if (auto* liveRange = dynamicDowncast<Range>(*abstractRange); liveRange && !liveRange->didChangeForHighlight() && !highlightRange->needsPositionUpdate())
                continue;

            auto simpleRange = makeSimpleRange(*abstractRange);
            if (&simpleRange.startContainer().treeScope() != &simpleRange.endContainer().treeScope())
                continue;
            highlightRanges.append(highlightRange.get());
            // This range's positions are about to be updated, which can change the renderers it highlights.
            highlight.value->invalidateHighlightRangesForRenderer();
        }
    }

    // One range can belong to multiple highlights so resetting a range's flag cannot be done in the loops above.
    for (auto& highlight : highlightRegistry.map()) {
        for (auto& highlightRange : highlight.value->highlightRanges()) {
            if (auto* liveRange = dynamicDowncast<Range>(highlightRange->range()); liveRange && liveRange->didChangeForHighlight())
                liveRange->resetDidChangeForHighlight();
        }
    }
}

void Document::updateHighlightPositions()
{
    Vector<Ref<HighlightRegistry>, 4> highlightRegistries;
    if (m_highlightRegistry)
        highlightRegistries.append(*m_highlightRegistry);
    if (m_fragmentHighlightRegistry)
        highlightRegistries.append(*m_fragmentHighlightRegistry);
    if (m_textExtractionHighlightRegistry)
        highlightRegistries.append(*m_textExtractionHighlightRegistry);
#if ENABLE(APP_HIGHLIGHTS)
    if (m_appHighlightRegistry)
        highlightRegistries.append(*m_appHighlightRegistry);
#endif

    Vector<WeakPtr<HighlightRange>> highlightRanges;
    for (auto& highlightRegistry : highlightRegistries)
        collectHighlightRangesFromRegister(highlightRanges, highlightRegistry);

    for (auto& weakRangeData : highlightRanges) {
        if (RefPtr highlightRange = weakRangeData) {
            auto* abstractRange = highlightRange->range();
            if (!abstractRange)
                continue;

            VisibleSelection visibleSelection(makeSimpleRange(*abstractRange));

            auto startPosition = visibleSelection.visibleStart().deepEquivalent();
            auto endPosition = visibleSelection.visibleEnd().deepEquivalent();
            if (!weakRangeData.get())
                continue;

            if (auto simpleRange = makeSimpleRange(highlightRange->startPosition(), highlightRange->endPosition()))
                Highlight::repaintRange(StaticRange::create(*simpleRange));

            if (!startPosition.isNull())
                highlightRange->setStartPosition(WTF::move(startPosition));
            if (!endPosition.isNull())
                highlightRange->setEndPosition(WTF::move(endPosition));
            highlightRange->didUpdatePositions();

            Highlight::repaintRange(*abstractRange);
        }
    }

    for (auto& highlightRegistry : highlightRegistries) {
        for (auto& entry : highlightRegistry->map())
            highlightFromMapValue(entry.value).updateHighlightRangesForRendererIfNeeded(*this);
    }
}

#if ENABLE(APP_HIGHLIGHTS)
void Document::restoreUnrestoredAppHighlights(MonotonicTime renderingUpdateTime)
{
    auto appHighlightStorage = appHighlightStorageIfExists();
    if (!appHighlightStorage)
        return;

    if (!appHighlightStorage->hasUnrestoredHighlights())
        return;

    if (appHighlightStorage->shouldRestoreHighlights(renderingUpdateTime)) {
        queueTask(TaskSource::InternalAsyncTask, [weakDocument = GCWeak { *this }] {
            auto* document = weakDocument.get();
            if (!document)
                return;

            if (auto* appHighlightStorage = document->appHighlightStorageIfExists())
                appHighlightStorage->restoreUnrestoredAppHighlights();
        });
    }
}
#endif

ScriptableDocumentParser* Document::scriptableDocumentParser() const
{
    RefPtr parser = this->parser();
    return parser ? parser->asScriptableDocumentParser() : nullptr;
}

HTMLDocumentParser* Document::htmlDocumentParser() const
{
    RefPtr parser = this->parser();
    return parser ? parser->asHTMLDocumentParser() : nullptr;
}

ExceptionOr<RefPtr<WindowProxy>> Document::openForBindings(LocalDOMWindow& activeWindow, LocalDOMWindow& firstWindow, const String& url, const AtomString& name, const String& features)
{
    if (!m_domWindow)
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(window())->open(activeWindow, firstWindow, url, name, features);
}

ExceptionOr<Document&> Document::openForBindings(Document* entryDocument, const String&, const String&)
{
    if (!isHTMLDocument() || m_throwOnDynamicMarkupInsertionCount)
        return Exception { ExceptionCode::InvalidStateError };

    auto result = open(entryDocument);
    if (result.hasException()) [[unlikely]]
        return result.releaseException();

    return *this;
}

ExceptionOr<void> Document::open(Document* entryDocument)
{
    if (entryDocument && !protect(entryDocument->securityOrigin())->isSameOriginAs(protect(securityOrigin())))
        return Exception { ExceptionCode::SecurityError };

    if (m_unloadCounter)
        return { };

    if (m_activeParserWasAborted)
        return { };

    if (RefPtr frame = this->frame()) {
        if (RefPtr parser = scriptableDocumentParser()) {
            if (parser->isParsing()) {
                // FIXME: HTML5 doesn't tell us to check this, it might not be correct.
                if (parser->isExecutingScript())
                    return { };

                if (!parser->wasCreatedByScript() && parser->hasInsertionPoint())
                    return { };
            }
        }

        bool isNavigating = frame->loader().policyChecker().delegateIsDecidingNavigationPolicy() || frame->loader().state() == FrameState::Provisional || frame->navigationScheduler().hasQueuedNavigation();
        if (frame->loader().policyChecker().delegateIsDecidingNavigationPolicy())
            frame->loader().policyChecker().stopCheck();
        // Null-checking m_frame again as `policyChecker().stopCheck()` may have cleared it.
        if (isNavigating && m_frame)
            protect(this->frame()->loader())->stopAllLoaders();
    }

    removeAllEventListeners();

    if (entryDocument && isFullyActive()) {
        auto newURL = entryDocument->url();
        if (entryDocument != this) {
            newURL.removeFragmentIdentifier();
            // The URL and history update steps also give the session history entry the new URL. Otherwise, traversing
            // back to this entry within the document would set the document's URL back to its old one, e.g. about:blank.
            RefPtr frame = this->frame();
            if (RefPtr currentItem = frame ? frame->loader().history().currentItem() : nullptr; currentItem && currentItem->url() != newURL)
                currentItem->setURLString(newURL.string());
        }
        setURL(WTF::move(newURL));
        auto newCookieURL = entryDocument->cookieURL();
        if (entryDocument != this)
            newCookieURL.removeFragmentIdentifier();
        setCookieURL(newCookieURL);
    }

    implicitOpen();
    if (RefPtr parser = scriptableDocumentParser())
        parser->setWasCreatedByScript(true);

    if (RefPtr frame = this->frame()) {
        // Set document's is initial about:blank to false.
        // https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#document-open-steps (step 13)
        Ref frameLoader = frame->loader();
        frameLoader->advanceStatePastInitialEmptyDocument();
        frameLoader->didExplicitOpen();
    }

    return { };
}

// https://html.spec.whatwg.org/#fully-active
// FIXME (webkit.org/b/323253): cache the result and invalidate when frame tree changes.
bool Document::isFullyActive() const
{
    RefPtr frame = this->frame();
    if (!frame || frame->document() != this)
        return false;

    // The document is fully active only if the ancestor chain reaches the main frame. A
    // RemoteFrame ancestor lives in another process, but if it became parentless without
    // being the main frame, its iframe was removed there and the chain was severed.
    for (Ref ancestor : ancestorFrames(*frame)) {
        if (auto* localAncestor = dynamicDowncast<LocalFrame>(ancestor)) {
            if (!localAncestor->document() || localAncestor->document()->frame() != localAncestor)
                return false;
        }

        if (!ancestor->tree().parent())
            return ancestor->isMainFrame();
    }

    // A provisional frame for a cross-process navigation is parentless by construction until its
    // load commits, so parentlessness alone does not mean the chain was severed.
    return frame->isMainFrame() || frame->loader().client().isProvisionalFrame();
}

bool Document::isSameOriginWithAncestors() const
{
    Ref origin = securityOrigin();
    for (Ref ancestor : ancestorFrames(frame())) {
        RefPtr ancestorOrigin = ancestor->frameDocumentSecurityOrigin();
        if (ancestorOrigin && !origin->isSameOriginAs(*ancestorOrigin))
            return false;
    }
    return true;
}

bool Document::canEverRender() const
{
    return isFullyActive() && !m_isNonRenderedPlaceholder;
}

// https://html.spec.whatwg.org/multipage/interaction.html#fully-active-descendant-of-a-top-level-traversable-with-user-attention
// "System focus" here is a property of the top-level traversable (the window), not of this
// frame's subtree, so it checks FocusController window state rather than Document::hasFocus().
// FIXME: the spec also grants user attention while UA widgets (e.g. the URL bar) hold keyboard
// input; that disjunct is not yet modeled here (webkit.org/b/256299).
bool Document::isFullyActiveAndHasUserAttention() const
{
    if (!isFullyActive() || visibilityState() != VisibilityState::Visible)
        return false;
    RefPtr page = this->page();
    if (!page)
        return false;
    return page->focusController().isActive() && page->focusController().isFocused();
}

void Document::detachParser()
{
    if (RefPtr parser = std::exchange(m_parser, nullptr))
        parser->detach();
}

void Document::cancelParsing()
{
    if (!m_parser)
        return;

    if (protect(parser())->processingData())
        m_activeParserWasAborted = true;

    // We have to clear the parser to avoid possibly triggering
    // the onload handler when closing as a side effect of a cancel-style
    // change, such as opening a new document or closing the window while
    // still parsing
    detachParser();
    explicitClose();
}

void Document::implicitOpen()
{
    removeChildren();

    setCompatibilityMode(DocumentCompatibilityMode::NoQuirksMode);

    detachParser();
    m_parser = createParser();

    if (hasActiveParserYieldToken())
        protect(parser())->didBeginYieldingParser();

    setParsing(true);
    setReadyState(ReadyState::Loading);
}

RefPtr<FontLoadRequest> Document::fontLoadRequest(const CSS::URL& location, bool isSVG, bool isInitiatingElementInUserAgentShadowTree)
{
    RefPtr cachedFont = protect(fontLoader())->cachedFont(location, isSVG, isInitiatingElementInUserAgentShadowTree);
    if (!cachedFont)
        return nullptr;
    return CachedFontLoadRequest::create(*cachedFont, *this);
}

void Document::beginLoadingFontSoon(FontLoadRequest& request)
{
    RefPtr font = downcast<CachedFontLoadRequest>(request).cachedFont();
    protect(fontLoader())->beginLoadingFontSoon(*font);
}

HTMLBodyElement* Document::body() const
{
    auto* element = documentElement();
    if (!is<HTMLHtmlElement>(element))
        return nullptr;
    return childrenOfType<HTMLBodyElement>(*element).first();
}

HTMLElement* Document::bodyOrFrameset() const
{
    // Return the first body or frameset child of the html element.
    SUPPRESS_UNCHECKED_LOCAL auto* element = documentElement();
    if (!is<HTMLHtmlElement>(element))
        return nullptr;
    for (SUPPRESS_UNCHECKED_LOCAL auto& child : childrenOfType<HTMLElement>(*element)) {
        if (isAnyOf<HTMLBodyElement, HTMLFrameSetElement>(child))
            return &child;
    }
    return nullptr;
}

ExceptionOr<void> Document::setBodyOrFrameset(HTMLElement* newBody)
{
    if (!is<HTMLBodyElement>(newBody) && !is<HTMLFrameSetElement>(newBody))
        return Exception { ExceptionCode::HierarchyRequestError };

    auto* currentBody = bodyOrFrameset();
    if (newBody == currentBody)
        return { };

    if (!m_documentElement)
        return Exception { ExceptionCode::HierarchyRequestError };

    if (currentBody)
        return documentElement()->replaceChild(*newBody, *currentBody);
    return documentElement()->appendChild(*newBody);
}

Location* Document::location() const
{
    RefPtr window = this->window();
    return window ? &window->location() : nullptr;
}

HTMLHeadElement* Document::head()
{
    if (auto element = documentElement())
        return childrenOfType<HTMLHeadElement>(*element).first();
    return nullptr;
}

ExceptionOr<void> Document::closeForBindings()
{
    // FIXME: We should follow the specification more closely:
    //        http://www.whatwg.org/specs/web-apps/current-work/#dom-document-close

    if (!isHTMLDocument() || m_throwOnDynamicMarkupInsertionCount)
        return Exception { ExceptionCode::InvalidStateError };

    close();
    return { };
}

void Document::close()
{
    if (!scriptableDocumentParser() || !scriptableDocumentParser()->wasCreatedByScript() || !scriptableDocumentParser()->isParsing())
        return;

    explicitClose();
}

void Document::explicitClose()
{
    if (RefPtr parser = m_parser)
        parser->finish();

    if (!m_frame) {
        // Because we have no frame, we don't know if all loading has completed,
        // so we just call implicitClose() immediately. FIXME: This might fire
        // the load event prematurely <http://bugs.webkit.org/show_bug.cgi?id=14568>.
        setReadyState(ReadyState::Complete);
        implicitClose();
        return;
    }

    checkCompleted();
}

void Document::implicitClose()
{
    RELEASE_ASSERT(!m_inStyleRecalc);
    bool wasLocationChangePending = frame() && protect(frame()->navigationScheduler())->locationChangePending();
    bool doload = !parsing() && m_parser && !m_processingLoadEvent && !wasLocationChangePending;

    if (!doload)
        return;

    // Call to dispatchWindowLoadEvent can blow us from underneath.

    m_processingLoadEvent = true;

    RefPtr parser = scriptableDocumentParser();
    m_wellFormed = parser && parser->wellFormed();
    auto wasOpenedByScript = parser && parser->wasCreatedByScript() ? DocumentWasOpenedByScript::Yes : DocumentWasOpenedByScript::No;

    // We have to clear the parser, in case someone document.write()s from the
    // onLoad event handler, as in Radar 3206524.
    detachParser();

    // FIXME: We kick off the icon loader when the Document is done parsing.
    // There are earlier opportunities we could start it:
    //  -When the <head> finishes parsing
    //  -When any new HTMLLinkElement is inserted into the document
    // But those add a dynamic component to the favicon that has UI
    // ramifications, and we need to decide what is the Right Thing To Do(tm)
    RefPtr frame = this->frame();
    if (frame) {
#if ENABLE(XSLT)
        // Apply XSL transforms before load events so that event handlers can access the transformed DOM tree.
        applyPendingXSLTransformsNowIfScheduled();
#endif

        if (RefPtr documentLoader = loader())
            documentLoader->startIconLoading();

        // FIXME: We shouldn't be dispatching pending events globally on all Documents here.
        // For now, only do this when there is a Frame, otherwise this could cause JS reentrancy
        // below SVG font parsing, for example. <https://webkit.org/b/136269>
        if (RefPtr currentPage = page()) {
            ImageLoader::dispatchPendingLoadEvents(currentPage.get());
            HTMLLinkElement::dispatchPendingLoadEvents(currentPage.get());
            HTMLStyleElement::dispatchPendingLoadEvents(currentPage.get());
        }

        if (CheckedPtr svgExtensions = svgExtensionsIfExists())
            svgExtensions->dispatchLoadEventToOutermostSVGElements();
    }

    dispatchWindowLoadEvent();
    dispatchPageshowEvent(PageshowEventPersistence::NotPersisted);
    if (m_whenWindowLoadEventOrDestroyed)
        m_whenWindowLoadEventOrDestroyed();

    if (frame)
        frame->loader().dispatchOnloadEvents(wasOpenedByScript);

    // An event handler may have removed the frame
    frame = this->frame();
    if (!frame) {
        m_processingLoadEvent = false;
        return;
    }

    frame->loader().checkCallImplicitClose();

    // We used to force a synchronous display and flush here. This really isn't
    // necessary and can in fact be actively harmful if pages are loading at a rate of > 60fps
    // (if your platform is syncing flushes and limiting them to 60fps).
    auto* owner = ownerElement();
    auto shouldUpdateStyleAndLayout = [&] {
        if (!owner)
            return true;
        auto* ownerRenderer = owner->renderer();
        return ownerRenderer && !ownerRenderer->needsLayout();
    }();
    if (shouldUpdateStyleAndLayout) {
        updateStyleIfNeeded();

        // Always do a layout after loading if needed.
        if (view() && renderView() && (!renderView()->firstChild() || renderView()->needsLayout())) {
            CheckedRef layoutContext = view()->layoutContext();
            layoutContext->layout();
            layoutContext->updateCompositingLayersAfterLayoutIfNeeded();
        }
    }

    m_processingLoadEvent = false;

    if (RefPtr fontSelector = fontSelectorIfExists()) {
        if (RefPtr fontFaceSet = fontSelector->fontFaceSetIfExists())
            fontFaceSet->documentDidFinishLoading();
    }

#if PLATFORM(COCOA) || PLATFORM(WIN) || PLATFORM(GTK)
    if (frame && renderTreeState() == RenderTreeState::Built && AXObjectCache::accessibilityEnabled()) {
        // The AX cache may have been cleared at this point, but we need to make sure it contains an
        // AX object to send the notification to. getOrCreate will make sure that an valid AX object
        // exists in the cache (we ignore the return value because we don't need it here). This is
        // only safe to call when a layout is not in progress, so it can not be used in postNotification.
        //
        // This notification is now called AXNewDocumentLoadComplete because there are other handlers that will
        // catch new AND page history loads, and that uses AXLoadComplete

        CheckedPtr cache = axObjectCache();
        CheckedRef renderView = *this->renderView();
        if (isTopDocument())
            cache->onTopDocumentLoaded(renderView);
        else
            cache->onNonTopDocumentLoaded(renderView);
    }
#endif

    if (CheckedPtr svgExtensions = svgExtensionsIfExists())
        svgExtensions->startAnimations();

    if (RefPtr window = m_domWindow)
        window->runPrintWhenLoadedSteps();
}

void Document::setParsing(bool b)
{
    m_bParsing = b;

    if (m_bParsing && !m_sharedObjectPool)
        m_sharedObjectPool = makeUnique<DocumentSharedObjectPool>(protect(securityOrigin()));

    if (RefPtr view = this->view(); !m_bParsing && view && !view->needsLayout())
        view->fireLayoutRelatedMilestonesIfNeeded();
}

bool Document::shouldScheduleLayout() const
{
    if (!documentElement())
        return false;
    if (!is<HTMLHtmlElement>(*documentElement()))
        return true;
    if (!bodyOrFrameset())
        return false;
    if (styleScope().hasPendingSheetsBeforeBody())
        return false;
    if (view() && !view()->isVisuallyNonEmpty())
        return false;
    return true;
}

bool Document::isLayoutPending() const
{
    return view() && view()->layoutContext().isLayoutPending();
}

bool Document::supportsPaintTiming() const
{
    return protect(securityOrigin())->isSameOriginDomain(protect(topOrigin()));
}

bool Document::supportsLargestContentfulPaint() const
{
    return settings().largestContentfulPaintEnabled();
}

// https://w3c.github.io/paint-timing/#ref-for-mark-paint-timing
void Document::enqueuePaintTimingEntryIfNeeded()
{
    if (!supportsPaintTiming())
        return;

    RefPtr window = this->window();
    RefPtr view = this->view();
    if (!window || !view)
        return;

    if (renderTreeState() != RenderTreeState::Built)
        return;

    // To make sure we don't report paint while the layer tree is still frozen.
    if (!view->isVisuallyNonEmpty() || view->needsLayout())
        return;

    Ref performance = window->performance();

    // Should this use frozenNowTimestamp()?
    auto nowTime = performance->now();

    auto enqueuePaintTimingIfNecessary = [&]() {
        if (!view->hasContentfulDescendants())
            return;

        if (m_didEnqueueFirstContentfulPaint)
            return;

        if (!Paint::ContentfulPaintChecker::qualifiesForContentfulPaint(*view))
            return;

        WTFEmitSignpost(this, NavigationAndPaintTiming, "firstContentfulPaint");

        performance->reportFirstContentfulPaint(nowTime);
        m_didEnqueueFirstContentfulPaint = true;
    };

    auto enqueueLargestContentfulPaintIfNecessary = [&]() {
        if (RefPtr entry = largestContentfulPaintData().generateLargestContentfulPaintEntry(nowTime)) {
            WTFEmitSignpost(this, NavigationAndPaintTiming, "largestContentfulPaint");
            Ref entryRef = entry.releaseNonNull();
            performance->enqueueLargestContentfulPaint(WTF::move(entryRef));
        }
    };

    enqueuePaintTimingIfNecessary();
    enqueueLargestContentfulPaintIfNecessary();
}

void Document::enqueueEventTimingEntriesIfNeeded()
{
    if (!window())
        return;

    protect(window())->finalizeAndQueueEventTimingEntries();
}

ExceptionOr<void> Document::write(Document* entryDocument, SegmentedString&& text)
{
    if (!isHTMLDocument() || m_throwOnDynamicMarkupInsertionCount)
        return Exception { ExceptionCode::InvalidStateError };

    if (m_activeParserWasAborted)
        return { };

    NestingLevelIncrementer nestingLevelIncrementer(m_writeRecursionDepth);

    m_writeRecursionIsTooDeep = (m_writeRecursionDepth > 1) && m_writeRecursionIsTooDeep;
    m_writeRecursionIsTooDeep = (m_writeRecursionDepth > cMaxWriteRecursionDepth) || m_writeRecursionIsTooDeep;

    if (m_writeRecursionIsTooDeep)
        return { };

    bool hasInsertionPoint = m_parser && m_parser->hasInsertionPoint();
    if (!hasInsertionPoint && (m_unloadCounter || m_ignoreDestructiveWriteCount))
        return { };

    if (!hasInsertionPoint) {
        auto result = open(entryDocument);
        if (result.hasException()) [[unlikely]]
            return result.releaseException();
    }

    ASSERT(m_parser);
    protect(parser())->insert(WTF::move(text));
    return { };
}

ExceptionOr<void> Document::write(Document* entryDocument, FixedVector<Variant<Ref<TrustedHTML>, String>>&& strings, ASCIILiteral lineFeed)
{
    auto isTrusted = true;
    SegmentedString text;
    for (auto& entry : strings) {
        text.append(WTF::switchOn(WTF::move(entry),
            [&isTrusted](const String& string) {
                isTrusted = false;
                return string;
            },
            [](const Ref<TrustedHTML>& html) {
                return html->toString();
            }
        ));
    }

    if (isTrusted || !settings().trustedTypesEnabled()) {
        text.append(lineFeed);
        return write(entryDocument, WTF::move(text));
    }

    String textString = text.toString();
    auto stringValueHolder = trustedTypeCompliantString(TrustedType::TrustedHTML, contextDocument(), textString, lineFeed.isEmpty() ? "Document write"_s : "Document writeln"_s);
    if (stringValueHolder.hasException())
        return stringValueHolder.releaseException();
    SegmentedString trustedText(stringValueHolder.releaseReturnValue());
    trustedText.append(lineFeed);
    return write(entryDocument, WTF::move(trustedText));
}

ExceptionOr<void> Document::write(Document* entryDocument, FixedVector<Variant<Ref<TrustedHTML>, String>>&& strings)
{
    return write(entryDocument, WTF::move(strings), ""_s);
}

ExceptionOr<void> Document::write(Document* entryDocument, FixedVector<String>&& strings)
{
    SegmentedString text;
    for (auto& string : strings)
        text.append(WTF::move(string));
    return write(entryDocument, WTF::move(text));
}

ExceptionOr<void> Document::writeln(Document* entryDocument, FixedVector<Variant<Ref<TrustedHTML>, String>>&& strings)
{
    return write(entryDocument, WTF::move(strings), "\n"_s);
}

ExceptionOr<void> Document::writeln(Document* entryDocument, FixedVector<String>&& strings)
{
    SegmentedString text;
    for (auto& string : strings)
        text.append(WTF::move(string));
    text.append("\n"_s);
    return write(entryDocument, WTF::move(text));
}

Seconds Document::minimumDOMTimerInterval() const
{
    RefPtr page = this->page();
    if (!page)
        return ScriptExecutionContext::minimumDOMTimerInterval();
    return page->settings().minimumDOMTimerInterval();
}

void Document::setTimerThrottlingEnabled(bool shouldThrottle)
{
    if (m_isTimerThrottlingEnabled == shouldThrottle)
        return;

    m_isTimerThrottlingEnabled = shouldThrottle;
    didChangeTimerAlignmentInterval();
}

// https://html.spec.whatwg.org/#updating-the-document:fire-a-page-transition-event
void Document::clearRevealForReactivation()
{
    m_hasBeenRevealed = false;
}

void Document::setVisibilityHiddenDueToDismissal(bool hiddenDueToDismissal)
{
    if (m_visibilityHiddenDueToDismissal == hiddenDueToDismissal)
        return;

    m_visibilityHiddenDueToDismissal = hiddenDueToDismissal;
    dispatchEvent(Event::create(eventNames().visibilitychangeEvent, Event::CanBubble::Yes, Event::IsCancelable::No));
}

Seconds Document::domTimerAlignmentInterval(bool hasReachedMaxNestingLevel) const
{
    auto alignmentInterval = ScriptExecutionContext::domTimerAlignmentInterval(hasReachedMaxNestingLevel);
    if (!hasReachedMaxNestingLevel)
        return alignmentInterval;

    // Apply Document-level DOMTimer throttling only if timers have reached their maximum nesting level as the Page may still be visible.
    alignmentInterval = std::max(alignmentInterval, DOMTimer::minimumAlignmentForMaximallyNestedTimers());

    if (m_isTimerThrottlingEnabled)
        alignmentInterval = std::max(alignmentInterval, DOMTimer::hiddenPageAlignmentInterval());

    if (auto* page = this->page())
        alignmentInterval = std::max(alignmentInterval, page->domTimerAlignmentInterval());

    if (!protect(topOrigin())->isSameOriginDomain(protect(securityOrigin())) && !hasHadUserInteraction())
        alignmentInterval = std::max(alignmentInterval, DOMTimer::nonInteractedCrossOriginFrameAlignmentInterval());

    return alignmentInterval;
}

EventTarget* Document::errorEventTarget()
{
    return m_domWindow.get();
}

void Document::logExceptionToConsole(const String& errorMessage, const String& sourceURL, int lineNumber, int columnNumber, RefPtr<Inspector::ScriptCallStack>&& callStack)
{
    addMessage(MessageSource::JS, MessageLevel::Error, errorMessage, sourceURL, lineNumber, columnNumber, WTF::move(callStack));
}

String Document::documentURI() const
{
    return switchOn(m_documentURI,
        [](const String& string) { return string; },
        [](const URL& url) -> String { return url.string(); }
    );
}

void Document::setURL(URL&& url)
{
    URL newURL = url.isEmpty() ? aboutBlankURL() : WTF::move(url);
    if (newURL == m_url)
        return;

    if (RefPtr page = this->page())
        m_fragmentDirective = page->mainFrameURLFragment();

    if (m_fragmentDirective.isEmpty())
        m_fragmentDirective = newURL.consumeFragmentDirective();

    if (SecurityOrigin::shouldIgnoreHost(newURL))
        newURL.removeHostAndPort();
    // SecurityContext::securityOrigin may not be initialized at this time if setURL() is called in the constructor, therefore calling topOrigin() is not always safe.
    auto topOrigin = isTopDocument() && !SecurityContext::securityOrigin() ? SecurityOrigin::create(newURL)->data() : this->topOrigin().data();
    m_syncData->documentURL = newURL;
    m_url = { WTF::move(newURL), topOrigin };
    if (RefPtr frame = m_frame; frame && frame->document() == this)
        frame->documentURLOrOriginDidChange();

    m_documentURI = m_url.url();
    // Computed on first use: the document loader, and so the navigation source, isn't available until the frame adopts this document.
    m_adjustedURL = std::nullopt;
    m_consistentQueryParameterFilteringLevelForBindings = std::nullopt;
    updateBaseURL();

    urlsAffectingQuirksDidChange();
    if (RefPtr page = this->page(); page && isTopDocument())
        page->topDocumentURLDidChange();
}

static bool areSameSiteIgnoringPublicSuffix(StringView domain, StringView otherDomain)
{
    auto& publicSuffixStore = PublicSuffixStore::singleton();
    auto domainString = publicSuffixStore.topPrivatelyControlledDomain(domain);
    auto otherDomainString = publicSuffixStore.topPrivatelyControlledDomain(otherDomain);
    auto substringToSeparator = [](const String& string) -> String {
        auto indexOfFirstSeparator = string.find('.');
        if (indexOfFirstSeparator == notFound)
            return { };
        return string.left(indexOfFirstSeparator);
    };
    auto firstSubstring = substringToSeparator(domainString);
    return !firstSubstring.isEmpty() && firstSubstring == substringToSeparator(otherDomainString);
}

URL Document::navigationSourceURL() const
{
    RefPtr documentLoader = loader();
    if (!documentLoader)
        return { };

    URL referrer { documentLoader->originalRequest().httpReferrer().releaseImpl() };

    // These loads record the frame's current document as their requester, including across a process swap, but that
    // document didn't navigate to this one, so only the referrer can identify the source:
    // - A load from the client (such as a typed URL) or from user input (such as a drop or a reload).
    // - A load of a history item, where the requester is the page being navigated away from. The referrer comes from the
    //   history item, so it's the page that originally navigated here. This includes resubmitting a history item's form
    //   data, which isn't a NavigationType::BackForward load.
    if (documentLoader->isRequestFromClientOrUserInput() || documentLoader->triggeringAction().targetBackForwardItemIdentifier())
        return referrer;

    // Otherwise, prefer the requester over the referrer, which may be stripped by referrer policy.
    if (auto& requester = documentLoader->crossSiteRequester())
        return requester->url;
    if (auto& requester = documentLoader->triggeringAction().requester())
        return requester->url;
    return referrer;
}

ConsistentQueryParameterFilteringLevel Document::consistentQueryParameterFilteringLevelForBindings()
{
    if (m_consistentQueryParameterFilteringLevelForBindings)
        return *m_consistentQueryParameterFilteringLevelForBindings;

    auto level = [&] {
        RefPtr documentLoader = loader();
        if (!documentLoader)
            return ConsistentQueryParameterFilteringLevel::Disabled;

        auto navigationSourceURL = this->navigationSourceURL();

        // Only apply following a cross-site navigation.
        if (navigationSourceURL.isEmpty()
            || RegistrableDomain { navigationSourceURL }.matches(securityOrigin().data())
            || areSameSiteIgnoringPublicSuffix(navigationSourceURL.host(), securityOrigin().data().host()))
            return ConsistentQueryParameterFilteringLevel::Disabled;

        return quirks().consistentQueryParameterFilteringLevel(navigationSourceURL, m_url.url());
    }();

    m_consistentQueryParameterFilteringLevelForBindings = level;
    return level;
}

// Whether a script at sourceURL counts as cross-site to `site` for document URL mutation.
// A call stack with no source URL counts as cross-site.
static bool isCrossSiteSourceURLForDocumentURLMutation(const URL& sourceURL, const SecurityOriginData& site)
{
    if (sourceURL.isEmpty())
        return true;

    if (RegistrableDomain { sourceURL }.matches(site))
        return false;

    return !areSameSiteIgnoringPublicSuffix(sourceURL.host(), site.host());
}

bool Document::isCrossSiteScript()
{
    if (!m_hasLoadedThirdPartyScript)
        return false;

    if (!isCrossSiteSourceURLForDocumentURLMutation(currentSourceURL(), securityOrigin().data()))
        return false;

    addConsoleMessage(MessageSource::Security, MessageLevel::Info, makeLogMessage(m_url, ScriptTrackingPrivacyCategory::QueryParameters));
    return true;
}

bool Document::isKnownTrackingScript()
{
    if (requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::QueryParameters))
        return true;

    // Scripts are only tainted at load time when script tracking privacy protections are enabled,
    // so also check the calling script against the known tracking scripts directly.
    RefPtr page = this->page();
    auto sourceURL = currentSourceURL();
    return page && !sourceURL.isEmpty() && page->chrome().client().requiresScriptTrackingPrivacyProtections(sourceURL, protect(topOrigin()));
}

// The page-level conditions under which this document hides its URL from some scripts.
struct DocumentURLMutationPolicy {
    ConsistentQueryParameterFilteringLevel level { ConsistentQueryParameterFilteringLevel::Disabled };
    bool appliesBaselineProtections { false };
    bool appliesScriptTrackingPrivacy { false };
};

DocumentURLMutationPolicy Document::documentURLMutationPolicy()
{
    if (m_url.url().isEmpty() || !loader() || !isTopDocument() || !frame())
        return { };

    RefPtr documentLoader = loader();
    if (!documentLoader)
        return { };

    DocumentURLMutationPolicy policy;
    policy.level = consistentQueryParameterFilteringLevelForBindings();

    auto navigationalProtections = documentLoader->navigationalAdvancedPrivacyProtections();
    if (navigationalProtections.isEmpty())
        return policy;

    // Only apply navigational protections following a cross-origin navigation.
    auto preNavigationURL = URL { documentLoader->originalRequest().httpReferrer().releaseImpl() };
    if (preNavigationURL.isEmpty() || RegistrableDomain { preNavigationURL }.matches(securityOrigin().data()))
        return policy;

    policy.appliesBaselineProtections = navigationalProtections.contains(AdvancedPrivacyProtections::BaselineProtections)
        && !areSameSiteIgnoringPublicSuffix(preNavigationURL.host(), securityOrigin().data().host());
    policy.appliesScriptTrackingPrivacy = navigationalProtections.contains(AdvancedPrivacyProtections::ScriptTrackingPrivacy);
    return policy;
}

OptionSet<DocumentURLMutationAudience> Document::documentURLMutationAudience()
{
    auto policy = documentURLMutationPolicy();

    OptionSet<DocumentURLMutationAudience> audience;
    switch (policy.level) {
    case ConsistentQueryParameterFilteringLevel::Disabled:
        break;
    case ConsistentQueryParameterFilteringLevel::Low:
        audience.add(DocumentURLMutationAudience::KnownTrackingScripts);
        break;
    case ConsistentQueryParameterFilteringLevel::Medium:
        audience.add({ DocumentURLMutationAudience::CrossSiteScripts, DocumentURLMutationAudience::KnownTrackingScripts });
        break;
    case ConsistentQueryParameterFilteringLevel::High:
        audience.add(DocumentURLMutationAudience::AllScripts);
        break;
    }

    if (policy.appliesBaselineProtections)
        audience.add(DocumentURLMutationAudience::CrossSiteScripts);
    if (policy.appliesScriptTrackingPrivacy)
        audience.add(DocumentURLMutationAudience::TaintedScripts);
    return audience;
}

bool Document::shouldAdjustURLForBindings()
{
    auto policy = documentURLMutationPolicy();

    switch (policy.level) {
    case ConsistentQueryParameterFilteringLevel::Disabled:
        break;
    case ConsistentQueryParameterFilteringLevel::Low:
        if (isKnownTrackingScript())
            return true;
        break;
    case ConsistentQueryParameterFilteringLevel::Medium:
        if (isCrossSiteScript() || isKnownTrackingScript())
            return true;
        break;
    case ConsistentQueryParameterFilteringLevel::High:
        return true;
    }

    if (policy.appliesBaselineProtections && isCrossSiteScript())
        return true;

    return policy.appliesScriptTrackingPrivacy && requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::QueryParameters);
}

bool Document::shouldAdjustOriginForBindings()
{
    // Compare hosts first: only a subdomain rule changes the host.
    if (adjustedURLForBindings().host() == m_url.url().host() || securityOrigin().isOpaque())
        return false;

    return shouldAdjustURLForBindings();
}

const URL& Document::urlForBindings()
{
    if (shouldAdjustURLForBindings())
        return adjustedURLForBindings();

    return m_url.url().isEmpty() ? aboutBlankURL() : m_url.url();
}

String Document::originForBindings()
{
    if (shouldAdjustOriginForBindings())
        return SecurityOrigin::create(adjustedURLForBindings())->toString();

    return protect(securityOrigin())->toString();
}

const URL& Document::adjustedURLForBindings()
{
    // Computed on first use rather than in setURL(): the navigation source comes from the document loader, which isn't
    // available until the frame adopts this document.
    if (!m_adjustedURL)
        m_adjustedURL = adjustedURL();
    return *m_adjustedURL;
}

URL Document::adjustedURL() const
{
    return page() ? page()->chrome().client().adjustedLinkComponentsParametersForAdvancedPrivacyProtections(m_url.url(), navigationSourceURL()) : m_url.url();
}

// https://html.spec.whatwg.org/#fallback-base-url
URL Document::fallbackBaseURL() const
{
    // The documentURI attribute is read-only from JavaScript, but writable from Objective C, so we need to retain
    // this fallback behavior. We use a null base URL, since the documentURI attribute is an arbitrary string
    // and DOM 3 Core does not specify how it should be resolved.
    auto documentURL = switchOn(m_documentURI,
        [](const String& string) { return URL({ }, string.impl()); },
        [](const URL& url) { return url; }
    );

    if ((documentURL.isAboutBlank() || documentURL.isAboutSrcDoc()) && !m_aboutBaseURL.isNull())
        return m_aboutBaseURL;

    return documentURL;
}

void Document::updateBaseURL()
{
    // DOM 3 Core: When the Document supports the feature "HTML" [DOM Level 2 HTML], the base URI is computed using
    // first the value of the href attribute of the HTML BASE element if any, and the value of the documentURI attribute
    // from the Document interface otherwise.
    if (!m_baseElementURL.isEmpty())
        m_baseURL = m_baseElementURL;
    else if (!m_baseURLOverride.isEmpty())
        m_baseURL = m_baseURLOverride;
    else
        m_baseURL = fallbackBaseURL();

    if (!m_baseURL.isValid())
        m_baseURL = URL();

    invalidateCachedCSSParserContext();
    considerSpeculationRules();
}

// https://html.spec.whatwg.org/C#consider-speculative-loads
void Document::considerSpeculationRules()
{
    if (!settings().speculationRulesPrefetchEnabled())
        return;

    // 1. If document's node navigable is not a top-level traversable, then return.
    RefPtr frame = this->frame();
    if (!frame ||  !frame->isMainFrame() || frame->documentIsBeingReplaced() || !frame->window() || !isHTMLDocument() || !m_domWindow)
        return;

    // 2. If document's consider speculative loads microtask queued is true, then return.
    if (m_speculationRulesConsiderationScheduled)
        return;

    // 3. Set document's consider speculative loads microtask queued to true.
    m_speculationRulesConsiderationScheduled = true;
    // 4. Queue a microtask given document to run the following steps:
    queueMicrotask([weakThis = GCWeak { *this }] {
        auto* protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        // 4.1. Set document's consider speculative loads microtask queued to false.
        protectedThis->m_speculationRulesConsiderationScheduled = false;
        // 4.2 Run the inner consider speculative loads steps for document.
        protectedThis->processSpeculationRules();
    });
}

// https://html.spec.whatwg.org/C#inner-consider-speculative-loads-steps
void Document::processSpeculationRules()
{
    // 1. If document is not fully active, then return.
    if (!isFullyActive() || !isHTMLDocument())
        return;

    RefPtr frame = this->frame();
    ASSERT(frame);

    // Only scan all anchors if there are rules requiring eager matching
    // (Immediate/Eager/Moderate). Conservative rules are matched lazily
    // on user interaction in HTMLAnchorElement::defaultEventHandler().
    if (speculationRules().hasNonConservativePrefetchRules()) {
        auto& anchors = links();
        auto iterator = anchors.createIterator(this);
        for (auto* element = iterator.next(); element; element = iterator.next()) {
            if (auto* anchorElement = dynamicDowncast<HTMLAnchorElement>(element)) {
                if (auto prefetchRule = SpeculationRulesMatcher::hasMatchingRule(*this, *anchorElement))
                    anchorElement->setShouldBePrefetched(prefetchRule->eagerness, WTF::move(prefetchRule->tags), WTF::move(prefetchRule->referrerPolicy));
            }
        }
    }
    // Prefetch all the URL lists that need to be prefetched immediately
    // https://html.spec.whatwg.org/C#prefetch-candidate-grouping
    constexpr bool lowPriority { true };

    struct PrefetchCandidate {
        Vector<Vector<String>> tagSets;
        std::optional<ReferrerPolicy> referrerPolicy;
    };

    HashMap<URL, PrefetchCandidate> urlGroups;

    for (auto [node, rules] : speculationRules().prefetchRules()) {
        for (const auto& rule : rules) {
            for (const auto& url : rule.urls) {
                auto& group = urlGroups.ensure(url, [] {
                    return PrefetchCandidate { };
                }).iterator->value;

                group.tagSets.append(rule.tags);

                // Use the first referrer policy encountered for each URL
                if (!group.referrerPolicy)
                    group.referrerPolicy = rule.referrerPolicy;
            }
        }
    }

    for (auto& [url, group] : urlGroups) {
        // 7.2 Let tagsToSend be the result of collecting tags from speculative load candidates given group.
        // https://html.spec.whatwg.org/C#collect-tags-from-speculative-load-candidates
        HashSet<String> uniqueTags;
        bool hasNullTag = false;
        for (const auto& tags : group.tagSets) {
            for (const auto& tag : tags) {
                if (tag.isNull()) {
                    hasNullTag = true;
                    continue;
                }
                uniqueTags.add(tag);
            }
        }

        Vector<String> tagsToSend;
        tagsToSend.reserveCapacity(uniqueTags.size() + (hasNullTag ? 1 : 0));
        if (hasNullTag)
            tagsToSend.append(nullAtom());
        for (const auto& tag : uniqueTags)
            tagsToSend.append(tag);
        std::sort(tagsToSend.begin(), tagsToSend.end(), codePointCompareLessThan);

        // 7.4. Start a referrer-initiated navigational prefetch given document and prefetchRecord.
        frame->loader().prefetch(url, tagsToSend, group.referrerPolicy, lowPriority);
    }
}

SpeculationRules& Document::speculationRules() const
{
    return m_speculationRules;
}

void Document::setBaseURLOverride(const URL& url)
{
    m_baseURLOverride = url;
    updateBaseURL();
}

HTMLBaseElement* Document::firstBaseElement() const
{
    return m_firstBaseElement.get();
}

void Document::processBaseElement()
{
    // Find the first href attribute in a base element and the first target attribute in a base element.
    AtomString href;
    AtomString target;
    HTMLBaseElement* baseElement = nullptr;
    auto baseDescendants = descendantsOfType<HTMLBaseElement>(*this);
    for (auto& base : baseDescendants) {
        if (!baseElement)
            baseElement = &base;

        if (href.isNull()) {
            auto& value = base.attributeWithoutSynchronization(hrefAttr);
            if (!value.isNull()) {
                href = value;
                if (!target.isNull())
                    break;
            }
        }
        if (target.isNull()) {
            auto& value = base.attributeWithoutSynchronization(targetAttr);
            if (!value.isNull()) {
                target = value;
                if (!href.isNull())
                    break;
            }
        }
    }

    URL baseElementURL;
    if (!href.isNull())
        baseElementURL = encodingParseURL(href, fallbackBaseURL());
    if (m_baseElementURL != baseElementURL) {
        if (settings().shouldRestrictBaseURLSchemes() && !baseElementURL.isEmpty() && !baseElementURL.isValid()) {
            m_baseElementURL = fallbackBaseURL();
            addConsoleMessage(MessageSource::Security, MessageLevel::Error, makeString("Blocked setting "_s, baseElementURL.stringCenterEllipsizedToLength(), " as the base URL because it is not a valid URL."_s));
        } else if (!protect(contentSecurityPolicy())->allowBaseURI(baseElementURL))
            m_baseElementURL = baseElementURL.isEmpty() ? URL { } : fallbackBaseURL();
        else if (settings().shouldRestrictBaseURLSchemes() && !baseElementURL.isEmpty() && !SecurityPolicy::isBaseURLSchemeAllowed(baseElementURL)) {
            m_baseElementURL = fallbackBaseURL();
            addConsoleMessage(MessageSource::Security, MessageLevel::Error, makeString("Blocked setting "_s, baseElementURL.stringCenterEllipsizedToLength(), " as the base URL because it does not have an allowed scheme."_s));
        } else
            m_baseElementURL = WTF::move(baseElementURL);
        updateBaseURL();
    }

    m_baseTarget = WTF::move(target);
    m_firstBaseElement = baseElement;
}

String Document::userAgent(const URL& url) const
{
    RefPtr frame = this->frame();
    return frame ? frame->loader().userAgent(url) : String();
}

String Document::navigatorPlatform() const
{
    RefPtr frame = this->frame();
    return frame ? frame->loader().navigatorPlatform() : String();
}

void Document::disableEval(const String& errorMessage)
{
    RefPtr frame = this->frame();
    if (!frame || frame->document() != this)
        return;

    protect(frame->script())->setEvalEnabled(false, errorMessage);
}

void Document::disableWebAssembly(const String& errorMessage)
{
    RefPtr frame = this->frame();
    if (!frame || frame->document() != this)
        return;

    protect(frame->script())->setWebAssemblyEnabled(false, errorMessage);
}

void Document::setTrustedTypesEnforcement(JSC::TrustedTypesEnforcement enforcement)
{
    if (!settings().trustedTypesEnabled())
        return;

    RefPtr frame = this->frame();
    if (!frame)
        return;

    if (frame->document() == this)
        protect(frame->script())->setTrustedTypesEnforcement(enforcement);
    m_requiresTrustedTypes = enforcement != JSC::TrustedTypesEnforcement::None;
}

IDBClient::IDBConnectionProxy* Document::idbConnectionProxy()
{
    if (RefPtr connectionProxy = m_idbConnectionProxy; connectionProxy && !connectionProxy->isValid())
        m_idbConnectionProxy = nullptr;
    if (!m_idbConnectionProxy) {
        RefPtr currentPage = page();
        if (!currentPage)
            return nullptr;
        m_idbConnectionProxy = currentPage->idbConnection().proxy();
    }
    return m_idbConnectionProxy.get();
}

StorageConnection* Document::storageConnection()
{
    RefPtr page = this->page();
    return page ? &page->storageConnection() : nullptr;
}

SocketProvider* Document::socketProvider()
{
    return m_socketProvider.get();
}

RefPtr<RTCDataChannelRemoteHandlerConnection> Document::createRTCDataChannelRemoteHandlerConnection()
{
    RELEASE_ASSERT(isMainThread());
    RefPtr page = this->page();
    if (!page)
        return nullptr;
    return page->webRTCProvider().createRTCDataChannelRemoteHandlerConnection();
}

#if ENABLE(WEB_RTC)
void Document::setRTCNetworkManager(Ref<RTCNetworkManager>&& rtcNetworkManager)
{
    m_rtcNetworkManager = WTF::move(rtcNetworkManager);
}

void Document::startGatheringRTCLogs(RTCController::LogCallback&& callback)
{
    if (RefPtr page = this->page())
        page->rtcController().startGatheringLogs(*this, WTF::move(callback));
}

void Document::stopGatheringRTCLogs()
{
    if (RefPtr page = this->page())
        page->rtcController().stopGatheringLogs();
}
#endif

CanNavigateState Document::canNavigate(Frame* targetFrame, const URL& destinationURL)
{
    if (!m_frame)
        return CanNavigateState::Unable;

    // FIXME: We shouldn't call this function without a target frame, but
    // fast/forms/submit-to-blank-multiple-times.html depends on this function
    // returning true when supplied with a 0 targetFrame.
    if (!targetFrame)
        return CanNavigateState::Able;

    if (!canNavigateInternal(*targetFrame))
        return CanNavigateState::Unable;

    if (isNavigationBlockedByThirdPartyIFrameRedirectBlocking(NavigationRequester::from(*this), *targetFrame, destinationURL)) {
        printNavigationErrorMessage(*this, *targetFrame, url(), "The frame attempting navigation of the top-level window is cross-origin or untrusted and the user has never interacted with the frame."_s);
        DOCUMENT_RELEASE_LOG_ERROR(Loading, "Navigation was prevented because it was triggered by a cross-origin or untrusted iframe");
        return CanNavigateState::Unable;
    }

    return CanNavigateState::Able;
}

bool Document::canNavigateInternal(Frame& targetFrame)
{
    ASSERT(m_frame);

    // Cases (i), (ii) and (iii) pass the tests from the specifications but might not pass the "security origin" tests.

    // i. A frame can navigate its top ancestor when its 'allow-top-navigation' flag is set (sometimes known as 'frame-busting').
    if (!isSandboxed(SandboxFlag::TopNavigation) && &targetFrame == &m_frame->tree().top())
        return true;

    // The user gesture only relaxes permissions for the purpose of navigating if its impacts the current document.
    bool isProcessingUserGestureForDocument = UserGestureIndicator::processingUserGesture(m_frame->document());

    // ii. A frame can navigate its top ancestor when its 'allow-top-navigation-by-user-activation' flag is set and navigation is triggered by user activation.
    if (!isSandboxed(SandboxFlag::TopNavigationByUserActivation) && isProcessingUserGestureForDocument && &targetFrame == &m_frame->tree().top())
        return true;

    // iii. A sandboxed frame can always navigate its descendants.
    if (isSandboxed(SandboxFlag::Navigation) && targetFrame.tree().isDescendantOf(m_frame.get()))
        return true;

    // From https://html.spec.whatwg.org/multipage/browsers.html#allowed-to-navigate.
    // 1. If A is not the same browsing context as B, and A is not one of the ancestor browsing contexts of B, and B is not a top-level browsing context, and A's active document's active sandboxing
    // flag set has its sandboxed navigation browsing context flag set, then abort these steps negatively.
    if (m_frame != &targetFrame && isSandboxed(SandboxFlag::Navigation) && targetFrame.tree().parent() && !targetFrame.tree().isDescendantOf(m_frame.get())) {
        printNavigationErrorMessage(*this, targetFrame, url(), "The frame attempting navigation is sandboxed, and is therefore disallowed from navigating its ancestors."_s);
        return false;
    }

    // 2. Otherwise, if B is a top-level browsing context, and is one of the ancestor browsing contexts of A, then:
    if (m_frame != &targetFrame && &targetFrame == &m_frame->tree().top()) {
        // 1. If this algorithm is triggered by user activation and A's active document's active sandboxing flag set has its sandboxed top-level navigation with user activation browsing context flag set, then abort these steps negatively.
        if (isProcessingUserGestureForDocument && isSandboxed(SandboxFlag::TopNavigationByUserActivation)) {
            printNavigationErrorMessage(*this, targetFrame, url(), "The frame attempting navigation of the top-level window is sandboxed, but the 'allow-top-navigation-by-user-activation' flag is not set and navigation is not triggered by user activation."_s);
            return false;
        }
        // 2. Otherwise, If this algorithm is not triggered by user activation and A's active document's active sandboxing flag set has its sandboxed top-level navigation without user activation browsing context flag set, then abort these steps negatively.
        if (!isProcessingUserGestureForDocument && isSandboxed(SandboxFlag::TopNavigation)) {
            printNavigationErrorMessage(*this, targetFrame, url(), "The frame attempting navigation of the top-level window is sandboxed, but the 'allow-top-navigation' flag is not set."_s);
            return false;
        }
    }

    // 3. Otherwise, if B is a top-level browsing context, and is neither A nor one of the ancestor browsing contexts of A, and A's Document's active sandboxing flag set has its
    // sandboxed navigation browsing context flag set, and A is not the one permitted sandboxed navigator of B, then abort these steps negatively.
    if (!targetFrame.tree().parent() && m_frame != &targetFrame && &targetFrame != &m_frame->tree().top() && isSandboxed(SandboxFlag::Navigation) && targetFrame.opener() != m_frame) {
        printNavigationErrorMessage(*this, targetFrame, url(), "The frame attempting navigation is sandboxed, and is not allowed to navigate this popup."_s);
        return false;
    }

    // 4. Otherwise, terminate positively!

    // This is the normal case. A document can navigate its descendant frames,
    // or, more generally, a document can navigate a frame if the document is
    // in the same origin as any of that frame's ancestors (in the frame
    // hierarchy).
    //
    // See http://www.adambarth.com/papers/2008/barth-jackson-mitchell.pdf for
    // historical information about this security check.
    Ref securityOrigin = this->securityOrigin();
    if (canAccessAncestor(securityOrigin, &targetFrame))
        return true;

    // Top-level frames are easier to navigate than other frames because they
    // display their URLs in the address bar (in most browsers). However, there
    // are still some restrictions on navigation to avoid nuisance attacks.
    // Specifically, a document can navigate a top-level frame if that frame
    // opened the document or if the document is the same-origin with any of
    // the top-level frame's opener's ancestors (in the frame hierarchy).
    //
    // In both of these cases, the document performing the navigation is in
    // some way related to the frame being navigate (e.g., by the "opener"
    // and/or "parent" relation). Requiring some sort of relation prevents a
    // document from navigating arbitrary, unrelated top-level frames.
    if (!targetFrame.tree().parent()) {
        if (&targetFrame == m_frame->opener())
            return true;

        if (RefPtr localOpener = dynamicDowncast<LocalFrame>(targetFrame.opener())) {
            if (canAccessAncestor(securityOrigin, localOpener.get()))
                return true;
        }
    }

    printNavigationErrorMessage(*this, targetFrame, url(), "The frame attempting navigation is neither same-origin with the target, nor is it the target's parent or opener."_s);
    return false;
}

void Document::willLoadScriptElement(const URL& scriptURL)
{
    m_hasLoadedThirdPartyScript = m_hasLoadedThirdPartyScript || !protect(securityOrigin())->isSameOriginAs(SecurityOrigin::create(scriptURL));
}

void Document::willLoadFrameElement(const URL& frameURL)
{
    m_hasLoadedThirdPartyFrame = m_hasLoadedThirdPartyFrame || !protect(securityOrigin())->isSameOriginAs(SecurityOrigin::create(frameURL));
}

// Prevent cross-site top-level redirects from third-party iframes unless the user has ever interacted with the frame.
bool Document::isNavigationBlockedByThirdPartyIFrameRedirectBlocking(const NavigationRequester& requester, Frame& targetFrame, const URL& destinationURL)
{
    // Only prevent top frame navigations by subframes.
    if (requester.frameID == targetFrame.frameID() || requester.topFrameID != targetFrame.frameID())
        return false;

    // Only prevent navigations by subframes that the user has not interacted with.
    if (requester.hasHadUserInteraction)
        return false;

    // Only prevent navigations by unsandboxed iframes. Sandboxed iframes would have already been blocked
    // unless "allow-top-navigation" was explicitly set via the element's sandbox attribute (not CSP).
    // Also require the parent that set the sandbox to be same-origin with the target.
    bool sandboxIsFromElementAttribute = !requester.sandboxFlags.isEmpty() && requester.frameSandboxFlags == requester.sandboxFlags;
    if (sandboxIsFromElementAttribute) {
        if (requester.parentOriginIsSameAsTopOrigin)
            return false;
    }

    // A provisional frame only has an initial empty document until it commits, so the document being
    // navigated away from is in the frame it replaces.
    Ref<Frame> frameWithTargetDocument = targetFrame;
    if (auto* localTargetFrame = dynamicDowncast<LocalFrame>(targetFrame)) {
        if (RefPtr frameBeingReplaced = localTargetFrame->frameBeingReplaced())
            frameWithTargetDocument = frameBeingReplaced.releaseNonNull();
    }

    // Only prevent navigations by third-party iframes or untrusted first-party iframes.
    bool isUntrustedIframe = requester.hasLoadedThirdPartyScript && requester.hasLoadedThirdPartyFrame;
    if (canAccessAncestor(protect(requester.securityOrigin), frameWithTargetDocument.ptr()) && !isUntrustedIframe)
        return false;

    // Only prevent cross-site navigations.
    RefPtr targetSecurityOrigin = frameWithTargetDocument->frameDocumentSecurityOrigin();
    if (!targetSecurityOrigin)
        return true;

    if (targetSecurityOrigin->protocol() != destinationURL.protocol())
        return true;

    return !(targetSecurityOrigin->isSameOriginDomain(SecurityOrigin::create(destinationURL)) || RegistrableDomain(targetSecurityOrigin->data()).matches(destinationURL));
}

void Document::didRemoveAllPendingStylesheet()
{
    if (RefPtr parser = scriptableDocumentParser())
        parser->executeScriptsWaitingForStylesheetsSoon();

    if (m_gotoAnchorNeededAfterStylesheetsLoad && view()) {
        // https://html.spec.whatwg.org/multipage/browsing-the-web.html#try-to-scroll-to-the-fragment
        queueTask(TaskSource::Networking, [protectedThis = GCPersistent { this }, this] {
            RefPtr frameView = view();
            if (!frameView)
                return;
            if (!haveStylesheetsLoaded()) {
                m_gotoAnchorNeededAfterStylesheetsLoad = true;
                return;
            }
            frameView->scrollToFragment(m_url);
        });
    }
}

bool Document::usesStyleBasedEditability() const
{
    if (m_hasElementUsingStyleBasedEditability)
        return true;

    ASSERT_WITH_SECURITY_IMPLICATION(!m_renderView || !m_renderView->frameView().isPainting());
    ASSERT_WITH_SECURITY_IMPLICATION(!m_inStyleRecalc);

    auto& styleScope = const_cast<Style::DocumentScope&>(this->styleScope());
    styleScope.flushPendingUpdate();
    return styleScope.usesStyleBasedEditability();
}

void Document::setHasElementUsingStyleBasedEditability()
{
    m_hasElementUsingStyleBasedEditability = true;
}

void Document::processMetaHttpEquiv(const String& equiv, const AtomString& content, bool isInDocumentHead)
{
    ASSERT(!equiv.isNull());
    ASSERT(!content.isNull());

    HttpEquivPolicy policy = httpEquivPolicy();
    if (policy != HttpEquivPolicy::Enabled) {
        ASCIILiteral reason = ""_s;
        switch (policy) {
        case HttpEquivPolicy::Enabled:
            ASSERT_NOT_REACHED();
            break;
        case HttpEquivPolicy::DisabledBySettings:
            reason = "by the embedder."_s;
            break;
        case HttpEquivPolicy::DisabledByContentDispositionAttachmentSandbox:
            reason = "for documents with Content-Disposition: attachment."_s;
            break;
        }
        String message = makeString("http-equiv '"_s, equiv, "' is disabled "_s, reason);
        addConsoleMessage(MessageSource::Security, MessageLevel::Error, message);
        return;
    }

    RefPtr frame = this->frame();
    RefPtr documentLoader = frame ? frame->loader().documentLoader() : nullptr;
    auto httpStatusCode = documentLoader ? documentLoader->response().httpStatusCode() : 0;
    auto responseURL = documentLoader ? documentLoader->response().url() : URL();

    HTTPHeaderName headerName;
    if (!findHTTPHeaderName(equiv, headerName))
        return;

    switch (headerName) {
    case HTTPHeaderName::DefaultStyle:
        // The preferred style set has been overridden as per section
        // 14.3.2 of the HTML4.0 specification.  We need to update the
        // sheet used variable and then update our style selector.
        // For more info, see the test at:
        // http://www.hixie.ch/tests/evil/css/import/main/preferred.html
        // -dwh
        styleScope().setPreferredStylesheetSetName(content);
        break;

    case HTTPHeaderName::Refresh:
        if (frame)
            frame->loader().scheduleRefreshIfNeeded(*this, content, IsMetaRefresh::Yes);
        break;

    case HTTPHeaderName::SetCookie:
        if (isHTMLDocument())
            addConsoleMessage(MessageSource::Storage, MessageLevel::Error, "The Set-Cookie meta tag is obsolete and was ignored. Use the HTTP header Set-Cookie or document.cookie instead."_s);
        break;

    case HTTPHeaderName::ContentLanguage:
        setContentLanguage(content);
        break;

    case HTTPHeaderName::XFrameOptions:
        if (frame) {
            Ref frameLoader = frame->loader();
            std::optional<ResourceLoaderIdentifier> requestIdentifier;
            if (frameLoader->activeDocumentLoader() && frameLoader->activeDocumentLoader()->mainResourceLoader())
                requestIdentifier = frameLoader->activeDocumentLoader()->mainResourceLoader()->identifier();

            auto message = makeString("The X-Frame-Option '"_s, content, "' supplied in a <meta> element was ignored. X-Frame-Options may only be provided by an HTTP header sent with the document."_s);
            addConsoleMessage(MessageSource::Security, MessageLevel::Error, message, requestIdentifier ? requestIdentifier->toUInt64() : 0);
        }
        break;

    case HTTPHeaderName::ContentSecurityPolicy:
        if (isInDocumentHead)
            protect(contentSecurityPolicy())->didReceiveHeader(content, ContentSecurityPolicyHeaderType::Enforce, ContentSecurityPolicy::PolicyFrom::HTTPEquivMeta, referrer(), httpStatusCode);
        break;

    case HTTPHeaderName::ReportingEndpoints:
        protect(reportingScope())->parseReportingEndpoints(content, responseURL);
        break;

    default:
        break;
    }
}

void Document::processDisabledAdaptations(const String& disabledAdaptationsString)
{
    auto disabledAdaptations = parseDisabledAdaptations(disabledAdaptationsString);
    if (m_disabledAdaptations == disabledAdaptations)
        return;

    m_disabledAdaptations = disabledAdaptations;
    dispatchDisabledAdaptationsDidChangeForMainFrame();
}

void Document::dispatchDisabledAdaptationsDidChangeForMainFrame()
{
    if (!frame()->isMainFrame())
        return;

    RefPtr page = this->page();
    if (!page)
        return;

    page->chrome().dispatchDisabledAdaptationsDidChange(m_disabledAdaptations);
}

void Document::processViewport(const String& features, ViewportArguments::Type origin)
{
    ASSERT(!features.isNull());

    LOG_WITH_STREAM(Viewports, stream << "Document::processViewport " << features);

    if (origin < m_viewportArguments.type)
        return;

    m_viewportArguments = ViewportArguments(origin);

    LOG_WITH_STREAM(Viewports, stream  << " resolved to " << m_viewportArguments);

    processFeaturesString(features, FeatureMode::Viewport, [this](StringView key, StringView value) {
        setViewportFeature(m_viewportArguments, *this, key, value);
    });

    updateViewportArguments();

    // Follow viewport-fit for as long as the document is still parsing, and stop afterwards: a page
    // rewriting its own meta tag once loaded does not make the platform start honoring the safe area
    // insets. HTMLPreloadScanner calls us during tokenization, ahead of the main parser and ahead of
    // script, so on a typical page this settles before Element.prototype even exists.
    if (parsing())
        updateSafeAreaInsetOptIn();
}

ViewportArguments Document::viewportArguments() const
{
    auto* page = this->page();
    if (!page)
        return m_viewportArguments;
    return page->overrideViewportArguments() ? *page->overrideViewportArguments() : m_viewportArguments;
}

bool Document::isViewportDocument() const
{
    RefPtr page = this->page();
    if (!page)
        return false;

#if ENABLE(FULLSCREEN_API)
    if (auto* outermostFullscreenDocument = page->outermostFullscreenDocument())
        return outermostFullscreenDocument == this;
#endif

    if (auto* frame = this->frame())
        return frame->isMainFrame();

    return false;
}

void Document::updateViewportArguments()
{
    RefPtr page = this->page();
    if (!page)
        return;

    if (!isViewportDocument())
        return;

    page->chrome().dispatchViewportPropertiesDidChange(viewportArguments());
#if PLATFORM(IOS_FAMILY)
    updateViewportDefaultConfiguration();
#endif
}

#if PLATFORM(IOS_FAMILY)
void Document::updateViewportDefaultConfiguration()
{
    RefPtr page = this->page();
    if (!page || !m_frame->isMainFrame() || m_frame->document() != this)
        return;

    // FIXME: The doctype only needs checking when the parser inserts it, but the client also relies on these calls to
    // recompute the rest of its default viewport configuration, such as after a back/forward cache restore.
    auto* doctype = this->doctype();
    page->chrome().client().updateViewportDefaultConfiguration(doctype && doctype->publicId().containsIgnoringASCIICase("xhtml mobile"_s));
}
#endif

void Document::updateSafeAreaInsetOptIn()
{
    auto optIn = viewportArguments().viewportFit == ViewportFit::Cover
        ? SafeAreaInsetOptIn::OptedIn
        : SafeAreaInsetOptIn::NotOptedIn;
    if (optIn == m_safeAreaInsetOptIn)
        return;

    m_safeAreaInsetOptIn = optIn;

    if (m_quirks)
        m_quirks->determineRelevantQuirks();
    if (RefPtr frame = this->frame())
        protect(frame->script())->reevaluateQuirkDependentProperties();
}

void Document::metaElementThemeColorChanged(HTMLMetaElement& metaElement)
{
    // If the current content color isn't valid and it wasn't previously in the list of elements
    // with a valid content color, don't bother recalculating `m_metaThemeColorElements`.
    if (!metaElement.contentColor().isValid() && m_metaThemeColorElements && !m_metaThemeColorElements->contains(&metaElement))
        return;

    auto oldThemeColor = std::exchange(m_cachedThemeColor, Color());
    m_metaThemeColorElements = std::nullopt;
    m_activeThemeColorMetaElement = nullptr;
    if (themeColor() == oldThemeColor)
        return;

    themeColorChanged();
}

HTMLMetaElement* Document::determineActiveThemeColorMetaElement()
{
    if (!m_metaThemeColorElements) {
        Vector<GCWeak<HTMLMetaElement, WeakPtrImplWithEventTargetData>> metaThemeColorElements;
        for (auto& metaElement : descendantsOfType<HTMLMetaElement>(*this)) {
            if (equalLettersIgnoringASCIICase(metaElement.name(), "theme-color"_s) && metaElement.contentColor().isValid())
                metaThemeColorElements.append(metaElement);
        }
        m_metaThemeColorElements = WTF::move(metaThemeColorElements);
    }

    for (auto& weakMetaElement : *m_metaThemeColorElements) {
        if (auto* metaElement = weakMetaElement.get(); metaElement && metaElement->contentColor().isValid() && metaElement->mediaAttributeMatches())
            return metaElement;
    }
    return nullptr;
}

void Document::themeColorChanged()
{
    scheduleRenderingUpdate({ });

    if (RefPtr page = this->page())
        page->chrome().client().themeColorChanged();
}

#if ENABLE(DARK_MODE_CSS)
static void processColorSchemeString(StringView colorScheme, NOESCAPE const Function<void(StringView key)>& callback)
{
    unsigned length = colorScheme.length();
    for (unsigned i = 0; i < length; ) {
        // Skip to first non-separator.
        while (i < length && isASCIIWhitespace(colorScheme[i]))
            ++i;
        unsigned keyBegin = i;

        // Skip to first separator.
        while (i < length && !isASCIIWhitespace(colorScheme[i]))
            ++i;
        unsigned keyEnd = i;

        if (keyBegin == keyEnd)
            continue;

        callback(colorScheme.substring(keyBegin, keyEnd - keyBegin));
    }
}

void Document::processColorScheme(const String& colorSchemeString)
{
    OptionSet<ColorScheme> colorScheme;
    bool allowsTransformations = true;
    bool autoEncountered = false;

    processColorSchemeString(colorSchemeString, [&] (StringView key) {
        if (equalLettersIgnoringASCIICase(key, "auto"_s)) {
            colorScheme = { };
            allowsTransformations = true;
            autoEncountered = true;
            return;
        }

        if (autoEncountered)
            return;

        if (equalLettersIgnoringASCIICase(key, "light"_s))
            colorScheme.add(ColorScheme::Light);
        else if (equalLettersIgnoringASCIICase(key, "dark"_s))
            colorScheme.add(ColorScheme::Dark);
        else if (equalLettersIgnoringASCIICase(key, "only"_s))
            allowsTransformations = false;
    });

    // If the value was just "only", that is synonymous for "only light".
    if (colorScheme.isEmpty() && !allowsTransformations)
        colorScheme.add(ColorScheme::Light);

    m_colorScheme = colorScheme;
    m_allowsColorSchemeTransformations = allowsTransformations;

    if (RefPtr page = this->page())
        page->updateStyleAfterChangeInEnvironment();
}

void Document::metaElementColorSchemeChanged()
{
    auto& context = this->cssParserContext();

    auto parseColorScheme = [&](const HTMLMetaElement& metaElement) -> std::optional<CSS::ColorScheme> {
        const AtomString& nameValue = metaElement.attributeWithoutSynchronization(nameAttr);
        if (!equalLettersIgnoringASCIICase(nameValue, "color-scheme"_s) && !equalLettersIgnoringASCIICase(nameValue, "supported-color-schemes"_s))
            return { };
        return CSSPropertyParserHelpers::parseUnresolvedColorScheme(metaElement.attributeWithoutSynchronization(contentAttr), context);
    };

    auto colorSchemeString = emptyString();
    for (auto& metaElement : descendantsOfType<HTMLMetaElement>(rootNode())) {
        if (auto colorScheme = parseColorScheme(metaElement)) {
            colorSchemeString = CSS::serializationForCSS(CSS::defaultSerializationContext(), *colorScheme);
            break;
        }
    }
    processColorScheme(colorSchemeString);
}
#endif

void Document::metaElementTextScaleChanged()
{
    auto textScaleMeta = TextScaleMeta::Legacy;
    for (auto& metaElement : descendantsOfType<HTMLMetaElement>(rootNode())) {
        if (!equalLettersIgnoringASCIICase(metaElement.attributeWithoutSynchronization(nameAttr), "text-scale"_s))
            continue;
        if (equalLettersIgnoringASCIICase(metaElement.attributeWithoutSynchronization(contentAttr), "scale"_s))
            textScaleMeta = TextScaleMeta::Scale;
        break;
    }
    auto oldTextScaleMeta = this->textScaleMeta();
    m_textScaleMeta = textScaleMeta;
    auto newTextScaleMeta = this->textScaleMeta();
    if (newTextScaleMeta == oldTextScaleMeta)
        return;

    // Non-idempotent text autosizing runs during layout. The meta change may not change any style, so force a layout.
    if (settings().textAutosizingEnabled() && !settings().textAutosizingUsesIdempotentMode()) {
        if (CheckedPtr renderView = this->renderView()) {
            if (newTextScaleMeta == TextScaleMeta::Scale)
                renderView->setTextAutosizingState(RenderView::TextAutosizingState::ResetScheduled);
            renderView->setNeedsLayout();
        }
    }
    updateStyleAfterChangeInEnvironment();
}

TextScaleMeta Document::textScaleMeta() const
{
    if (!settings().cssTextScaleMetaEnabled())
        return TextScaleMeta::Legacy;
    return m_textScaleMeta;
}

bool Document::shouldUseTextScaleFactor() const
{
#if HAVE(TEXT_SCALE_FACTOR)
    return textScaleMeta() == TextScaleMeta::Scale
        && settings().contentSizeCategoryTextScaleEnabled()
        && !advancedPrivacyProtections().contains(AdvancedPrivacyProtections::FingerprintingProtections)
        && WebCore::textScaleFactor().has_value();
#else
    return false;
#endif
}

float Document::textScaleFactor() const
{
    if (!shouldUseTextScaleFactor())
        return 1;
#if HAVE(TEXT_SCALE_FACTOR)
    return *WebCore::textScaleFactor();
#else
    return 1;
#endif
}

bool Document::textAutosizingEnabled() const
{
    return settings().textAutosizingEnabled() && textScaleMeta() != TextScaleMeta::Scale;
}

void Document::updateStyleAfterChangeInEnvironment()
{
    if (RefPtr styleResolver = styleScope().resolverIfExists())
        styleResolver->invalidateMatchedDeclarationsCache();
    scheduleFullStyleRebuild();
    styleScope().didChangeStyleSheetEnvironment();
    updateElementsAffectedByMediaQueries();
    scheduleRenderingUpdate(RenderingUpdateStep::MediaQueryEvaluation);
}

#if PLATFORM(IOS_FAMILY)

void Document::processFormatDetection(const String& features)
{
    // FIXME: Find a better place for this function.
    processFeaturesString(features, FeatureMode::Viewport, [this](StringView key, StringView value) {
        if (equalLettersIgnoringASCIICase(key, "telephone"_s) && equalLettersIgnoringASCIICase(value, "no"_s))
            m_isTelephoneNumberParsingAllowed = false;
    });
}

void Document::processWebAppOrientations()
{
    if (RefPtr page = this->page())
        page->chrome().client().webAppOrientationsUpdated();
}

#endif

void Document::processReferrerPolicy(const String& policy, ReferrerPolicySource source)
{
    ASSERT(!policy.isNull());

    // Documents in a Content-Disposition: attachment sandbox should never send a Referer header,
    // even if the document has a meta tag saying otherwise.
    if (shouldEnforceContentDispositionAttachmentSandbox())
        return;

#if USE(QUICK_LOOK)
    if (shouldEnforceQuickLookSandbox())
        return;
#endif

    auto referrerPolicy = parseReferrerPolicy(policy, source);
    if (!referrerPolicy) {
        // Unknown policy values are ignored (https://w3c.github.io/webappsec-referrer-policy/#unknown-policy-values).
        addConsoleMessage(MessageSource::Network, MessageLevel::Error, makeString("Failed to set referrer policy: The value '"_s, policy, "' is not one of 'no-referrer', 'no-referrer-when-downgrade', 'same-origin', 'origin', 'strict-origin', 'origin-when-cross-origin', 'strict-origin-when-cross-origin' or 'unsafe-url'."_s));
        return;
    }
    setReferrerPolicy(referrerPolicy.value());
}

#if ENABLE(APPLICATION_MANIFEST)

void Document::processApplicationManifest(const ApplicationManifest& applicationManifest)
{
    auto oldThemeColor = std::exchange(m_cachedThemeColor, Color());
    m_applicationManifestThemeColor = applicationManifest.themeColor;
    m_applicationManifestThemeColorDark = applicationManifest.themeColorDark;
    if (themeColor() == oldThemeColor)
        return;

    themeColorChanged();
}

#endif // ENABLE(APPLICATION_MANIFEST)

MouseEventWithHitTestResults Document::prepareMouseEvent(const HitTestRequest& request, const DoublePoint& documentPoint, const PlatformMouseEvent& event, HoverFollowsMouseCapture hoverFollowsMouseCapture)
{
    if (renderTreeState() != RenderTreeState::Built)
        return MouseEventWithHitTestResults(event, HitTestResult(DoublePoint()));

    HitTestResult result(documentPoint);
    hitTest(request, result);

    auto captureElementChanged = CaptureChange::No;
    if (!request.readOnly()) {
        auto* targetElement = result.targetElement();
        if (RefPtr page = this->page()) {
            // Before we dispatch a new mouse event, we must run the Process Pending Capture Element steps as defined
            // in https://w3c.github.io/pointerevents/#process-pending-pointer-capture.
            auto& pointerCaptureController = page->pointerCaptureController();
            auto* previousCaptureElement = pointerCaptureController.pointerCaptureElement(this, event.pointerId());
            pointerCaptureController.processPendingPointerCapture(event.pointerId());
            auto* captureElement = pointerCaptureController.pointerCaptureElement(this, event.pointerId());
            // If the capture element has changed while running the Process Pending Capture Element steps then
            // we need to indicate that when calling updateHoverActiveState to be sure that the :active and :hover
            // element chains are updated.
            if (previousCaptureElement != captureElement)
                captureElementChanged = CaptureChange::Yes;
            // If we have a capture element, we must target it instead of what would normally hit-test for this event.
            if (captureElement)
                targetElement = captureElement;
            // Likewise for an element capturing the mouse for the duration of a drag (e.g. a slider thumb): the
            // :hover chain follows it rather than whatever is under the pointer, so that containers of the control
            // stay hovered until the drag ends.
            else if (hoverFollowsMouseCapture == HoverFollowsMouseCapture::Yes && request.active()) {
                // If the captured element is inside a frame, don't latch hover in this document to that frame.
                if (RefPtr frame = this->frame()) {
                    if (auto* mouseCaptureElement = frame->eventHandler().capturingMouseEventsElement(); mouseCaptureElement && !is<HTMLFrameOwnerElement>(*mouseCaptureElement))
                        targetElement = mouseCaptureElement;
                }
            }
        }
        updateHoverActiveState(request, targetElement, captureElementChanged);
    }

    return MouseEventWithHitTestResults(event, result);
}

// DOM Section 1.1.1
bool Document::childTypeAllowed(NodeType type) const
{
    switch (type) {
    case NodeType::Attribute:
    case NodeType::CDATASection:
    case NodeType::DocumentFragment:
    case NodeType::Document:
    case NodeType::Text:
        return false;
    case NodeType::Comment:
    case NodeType::ProcessingInstruction:
        return true;
    case NodeType::DocumentType:
    case NodeType::Element:
        // Documents may contain no more than one of each of these.
        // (One Element and one DocumentType.)
        for (Node* c = firstChild(); c; c = c->nextSibling())
            if (c->nodeType() == type)
                return false;
        return true;
    }
    return false;
}

bool Document::canAcceptChild(const Node& newChild, const Node* refChild, AcceptChildOperation operation) const
{
    if (operation == AcceptChildOperation::Replace && refChild->parentNode() == this && refChild->nodeType() == newChild.nodeType())
        return true;

    switch (newChild.nodeType()) {
    case NodeType::Attribute:
    case NodeType::CDATASection:
    case NodeType::Document:
    case NodeType::Text:
        return false;
    case NodeType::Comment:
    case NodeType::ProcessingInstruction:
        return true;
    case NodeType::DocumentFragment: {
        bool hasSeenElementChild = false;
        for (auto* node = uncheckedDowncast<DocumentFragment>(newChild).firstChild(); node; node = node->nextSibling()) {
            if (is<Element>(*node)) {
                if (hasSeenElementChild)
                    return false;
                hasSeenElementChild = true;
            }
            if (!canAcceptChild(*node, refChild, operation))
                return false;
        }
        break;
    }
    case NodeType::DocumentType: {
        auto* existingDocType = childrenOfType<DocumentType>(*this).first();
        if (operation == AcceptChildOperation::ReplaceAll)
            break;
        if (operation == AcceptChildOperation::Replace) {
            //  parent has a doctype child that is not child, or an element is preceding child.
            if (existingDocType && existingDocType != refChild)
                return false;
            if (refChild->previousElementSibling())
                return false;
            break;
        }
        ASSERT(operation == AcceptChildOperation::InsertOrAdd);
        if (existingDocType)
            return false;
        if ((refChild && refChild->previousElementSibling()) || (!refChild && firstElementChild()))
            return false;
        break;
    }
    case NodeType::Element: {
        auto* existingElementChild = firstElementChild();
        if (operation == AcceptChildOperation::ReplaceAll)
            break;
        if (operation == AcceptChildOperation::Replace) {
            if (existingElementChild && existingElementChild != refChild)
                return false;
            for (auto* child = refChild->nextSibling(); child; child = child->nextSibling()) {
                if (is<DocumentType>(*child))
                    return false;
            }
            break;
        }
        ASSERT(operation == AcceptChildOperation::InsertOrAdd);
        if (existingElementChild)
            return false;
        for (auto* child = refChild; child; child = child->nextSibling()) {
            if (is<DocumentType>(*child))
                return false;
        }
        break;
    }
    }
    return true;
}

ClonedDocumentType Document::clonedDocumentType() const
{
    if (isXMLDocument()) {
        if (isXHTMLDocument())
            return ClonedDocumentType::XHTMLDocument;
        if (isSVGDocument())
            return ClonedDocumentType::SVGDocument;
        return ClonedDocumentType::XMLDocument;
    }
    if (isHTMLDocument())
        return ClonedDocumentType::HTMLDocument;
    return ClonedDocumentType::Document;
}

Node& Document::cloneNodeInternal(Document&, CloningOperation type, CustomElementRegistry*) const
{
    auto& clone = createCloned(clonedDocumentType(), url(), baseURL(), m_aboutBaseURL, m_documentURI, m_compatibilityMode, m_parserContentPolicy, contextDocument(), protect(securityOriginPolicy()), contentType(), protect(decoder()));
    switch (type) {
    case CloningOperation::SelfWithShadowTree:
    case CloningOperation::SelfWithTemplateContent:
        break;
    case CloningOperation::Everything:
        cloneChildNodes(clone, nullptr, clone);
        break;
    }
    return clone;
}

SerializedNode Document::serializeNode(CloningOperation type) const
{
    Vector<SerializedNode> children;
    switch (type) {
    case CloningOperation::SelfWithShadowTree:
    case CloningOperation::SelfWithTemplateContent:
        break;
    case CloningOperation::Everything:
        children = serializeChildNodes();
        break;
    }
    return {
        SerializedNode::Document { { WTF::move(children) },
            clonedDocumentType(),
            url(),
            m_baseURL,
            m_aboutBaseURL,
            m_documentURI,
            contentType(),
        }
    };
}

Document& Document::createCloned(ClonedDocumentType clonedDocumentType, const URL& url, const URL& baseURL, const URL& aboutBaseURL, const Variant<String, URL>& documentURI, DocumentCompatibilityMode compatibilityMode, OptionSet<ParserContentPolicy> parserContentPolicy, Document& contextDocument, SecurityOriginPolicy* securityOriginPolicy, const String& contentType, TextResourceDecoder* decoder)
{
    auto& clone = [&] -> Document& {
        switch (clonedDocumentType) {
        case ClonedDocumentType::XMLDocument:
            return XMLDocument::create(contextDocument, url, securityOriginPolicy);
        case ClonedDocumentType::XHTMLDocument:
            return XMLDocument::createXHTML(contextDocument, url, securityOriginPolicy);
        case ClonedDocumentType::HTMLDocument:
            return HTMLDocument::create(contextDocument, url, securityOriginPolicy);
        case ClonedDocumentType::SVGDocument:
            return SVGDocument::create(contextDocument, url, securityOriginPolicy);
        case ClonedDocumentType::Document:
            return create(contextDocument, url, securityOriginPolicy);
        }
        RELEASE_ASSERT_NOT_REACHED();
    } ();

    ASSERT(clone.m_url == url);
    clone.m_baseURL = baseURL;
    clone.m_baseURLOverride = baseURL;
    clone.m_aboutBaseURL = aboutBaseURL;
    clone.m_documentURI = documentURI;
    clone.setCompatibilityMode(compatibilityMode);
    clone.setParserContentPolicy(parserContentPolicy);
    clone.overrideMIMEType(contentType);
    clone.setDecoder(decoder);
    return clone;
}

StyleSheetList& Document::styleSheets()
{
    if (!m_styleSheetList)
        m_styleSheetList.set(*this, StyleSheetList::create(*this));
    return *m_styleSheetList;
}

void Document::updateElementsAffectedByMediaQueries()
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (auto* activeThemeColorElement = determineActiveThemeColorMetaElement(); m_activeThemeColorMetaElement != activeThemeColorElement) {
        auto oldThemeColor = std::exchange(m_cachedThemeColor, Color());
        m_activeThemeColorMetaElement = activeThemeColorElement;
        if (themeColor() != oldThemeColor)
            themeColorChanged();
    }

    m_dynamicMediaQueryDependentImages.forEach([](HTMLImageElement& image) {
        image.evaluateDynamicMediaQueryDependencies();
    });
}

void Document::evaluateMediaQueriesAndReportChanges()
{
    if (!m_mediaQueryMatcher)
        return;

    m_mediaQueryMatcher->evaluateAll(MediaQueryMatcher::EventMode::DispatchNow);
}

void Document::updateViewportUnitsOnResize()
{
    styleScope().didChangeViewportSize();
}

void Document::setNeedsDOMWindowResizeEvent()
{
    m_needsDOMWindowResizeEvent = true;
    scheduleRenderingUpdate(RenderingUpdateStep::Resize);
}

void Document::setNeedsVisualViewportResize()
{
    m_needsVisualViewportResizeEvent = true;
    scheduleRenderingUpdate(RenderingUpdateStep::Resize);
}

// https://drafts.csswg.org/cssom-view/#run-the-resize-steps
void Document::runResizeSteps()
{
    if (auto page = this->page(); page && page->shouldDeferResizeEvents())
        return;

    if (m_deferResizeEventForVisibilityChange)
        return;

    // FIXME: The order of dispatching is not specified: https://github.com/WICG/visual-viewport/issues/65.
    if (m_needsDOMWindowResizeEvent) {
        LOG_WITH_STREAM(Events, stream << "Document " << this << " sending resize events to window");
        m_needsDOMWindowResizeEvent = false;
        dispatchWindowEvent(Event::create(eventNames().resizeEvent, Event::CanBubble::No, Event::IsCancelable::No));
    }
    if (m_needsVisualViewportResizeEvent) {
        LOG_WITH_STREAM(Events, stream << "Document " << this << " sending resize events to visualViewport");
        m_needsVisualViewportResizeEvent = false;
        if (RefPtr window = this->window())
            protect(window->visualViewport())->dispatchEvent(Event::create(eventNames().resizeEvent, Event::CanBubble::No, Event::IsCancelable::No));
    }
}

void Document::flushDeferredResizeEvents()
{
    runResizeSteps();
}

void Document::addPendingScrollEventTarget(ContainerNode& originalTarget, ScrollEventType eventType)
{
    if (!m_pendingScrollEventTargetList) {
        auto list = makeUnique<PendingScrollEventTargetList>();
        WTF::storeStoreFence();
        m_pendingScrollEventTargetList = WTF::move(list);
    }

    auto& target = [&] -> ContainerNode& {
        if (auto* element = dynamicDowncast<HTMLElement>(originalTarget); element && element->isTextControlInnerTextElement()) {
            if (auto* shadowHost = element->shadowHost())
                return *shadowHost;
        }
        return originalTarget;
    }();

    auto& targets = m_pendingScrollEventTargetList->targets;
    auto& eventTypes = m_pendingScrollEventTargetList->eventTypes;
    ASSERT(targets.size() == eventTypes.size());
    for (size_t i = 0; i < targets.size(); ++i) {
        if (targets.at(i) == &target && eventTypes[i] == eventType)
            return;
    }

    if (targets.isEmpty())
        scheduleRenderingUpdate(RenderingUpdateStep::Scroll);

    targets.append(*this, target);
    eventTypes.append(eventType);
}

void Document::setNeedsVisualViewportScrollEvent()
{
    if (!m_needsVisualViewportScrollEvent)
        scheduleRenderingUpdate(RenderingUpdateStep::Scroll);
    m_needsVisualViewportScrollEvent = true;
}

static bool serviceScrollAnimationForScrollableArea(const ScrollableArea* scrollableArea, MonotonicTime time)
{
    if (!scrollableArea)
        return false;

    if (auto* animator = scrollableArea->existingScrollAnimator())
        return animator->serviceScrollAnimation(time) == ScrollAnimationStatus::Animating;

    return false;
}

// https://drafts.csswg.org/cssom-view/#run-the-scroll-steps
void Document::runScrollSteps()
{
    if (auto page = this->page(); page && page->shouldDeferScrollEvents())
        return;

    // Service user scroll animations before scroll event dispatch.
    if (RefPtr frameView = view()) {
        MonotonicTime now = MonotonicTime::now();
        bool scrollAnimationsInProgress = serviceScrollAnimationForScrollableArea(frameView.get(), now);
        HashSet<CheckedPtr<ScrollableArea>> scrollableAreasToUpdate;
        if (auto userScrollableAreas = frameView->scrollableAreas()) {
            for (CheckedRef area : *userScrollableAreas)
                scrollableAreasToUpdate.add(CheckedPtr<ScrollableArea>(area));
        }

        if (auto nonUserScrollableAreas = frameView->scrollableAreasForAnimatedScroll()) {
            for (CheckedRef area : *nonUserScrollableAreas)
                scrollableAreasToUpdate.add(CheckedPtr<ScrollableArea>(area));
        }
        for (auto& scrollableArea : scrollableAreasToUpdate) {
            if (serviceScrollAnimationForScrollableArea(scrollableArea.get(), now))
                scrollAnimationsInProgress = true;
        }
        if (scrollAnimationsInProgress)
            protect(page())->scheduleRenderingUpdate({ RenderingUpdateStep::Scroll });

        frameView->adjustScrollAnchoringPositionForScrollableAreas();
    }

    // FIXME: The order of dispatching is not specified: https://github.com/WICG/visual-viewport/issues/66.
    if (m_pendingScrollEventTargetList && !m_pendingScrollEventTargetList->targets.isEmpty()) {
        LOG_WITH_STREAM(Events, stream << "Document " << this << " sending scroll events to pending scroll event targets");
        auto& list = *m_pendingScrollEventTargetList;
        ASSERT(list.targets.size() == list.eventTypes.size());
        Vector<std::pair<GCPersistent<ContainerNode>, ScrollEventType>> currentTargets;
        currentTargets.reserveInitialCapacity(list.targets.size());
        for (size_t i = 0; i < list.targets.size(); ++i)
            currentTargets.append({ list.targets.at(i), list.eventTypes[i] });
        list.targets.clear(*this);
        list.eventTypes.clear();
        for (auto& [reachableTarget, type] : currentTargets) {
            auto& target = *reachableTarget;
            auto bubbles = target.isDocumentNode() ? Event::CanBubble::Yes : Event::CanBubble::No;
            auto eventName = [&] {
                switch (type) {
                case ScrollEventType::Scroll:
                    return eventNames().scrollEvent;
                case ScrollEventType::Scrollend:
                    return eventNames().scrollendEvent;
                }
            }();

            WeakPtr<ScrollableArea> targetScrollableArea = [&]() -> ScrollableArea* {
                if (type != ScrollEventType::Scroll)
                    return nullptr;

                RefPtr frameView = view();
                if (!frameView)
                    return nullptr;

                return frameView->scrollableAreaForNode(target);
            }();

            if (CheckedPtr scrollableArea = targetScrollableArea)
                scrollableArea->willDispatchScrollEvent();

            target.dispatchEvent(Event::create(eventName, bubbles, Event::IsCancelable::No));

            if (CheckedPtr scrollableArea = targetScrollableArea)
                scrollableArea->didDispatchScrollEvent();
        }
    }
    if (m_needsVisualViewportScrollEvent) {
        LOG_WITH_STREAM(Events, stream << "Document " << this << " sending scroll events to visualViewport");
        m_needsVisualViewportScrollEvent = false;
        if (RefPtr window = this->window())
            protect(window->visualViewport())->dispatchEvent(Event::create(eventNames().scrollEvent, Event::CanBubble::No, Event::IsCancelable::No));
    }
}

void Document::flushDeferredScrollEvents()
{
    runScrollSteps();
}

void Document::flushDeferredIntersectionObservations()
{
    scheduleRenderingUpdate(RenderingUpdateStep::IntersectionObservations);
}

void Document::invalidateScrollbars()
{
    if (RefPtr frameView = view())
        frameView->invalidateScrollbarsForAllScrollableAreas();
}

void Document::scheduleToAdjustValidationMessagePosition(ValidationMessage& validationMessage)
{
    m_validationMessagesToPosition.add(validationMessage);
    scheduleRenderingUpdate(RenderingUpdateStep::UpdateValidationMessagePositions);
}

void Document::adjustValidationMessagePositions()
{
    for (Ref message : std::exchange(m_validationMessagesToPosition, { }))
        message->adjustBubblePosition();
}

void Document::addAudioProducer(MediaProducer& audioProducer)
{
    m_audioProducers.add(audioProducer);
    updateIsPlayingMedia();
}

void Document::removeAudioProducer(MediaProducer& audioProducer)
{
    RELEASE_ASSERT(isMainThread());
    m_audioProducers.remove(audioProducer);
    updateIsPlayingMedia();
}

void Document::setActiveSpeechRecognition(SpeechRecognition* speechRecognition)
{
    if (m_activeSpeechRecognition == speechRecognition)
        return;

    m_activeSpeechRecognition = speechRecognition;
    updateIsPlayingMedia();
}

void Document::noteUserInteractionWithMediaElement()
{
    if (m_userHasInteractedWithMediaElement)
        return;

    RefPtr page = this->page();
    if (!page || !page->userDidInteractWithPage())
        return;

    m_userHasInteractedWithMediaElement = true;
    updateIsPlayingMedia();
}

void Document::noteUserDidEnableMediaElementAudio(const Document& unmutingDocument)
{
    RefPtr page = this->page();
    if (!page || !page->userDidInteractWithPage())
        return;

    if (!quirks().allowsAutoplayToCarryForwardAcrossNavigation())
        return;

    auto origin = securityOrigin().data();
    if (unmutingDocument.securityOrigin().data() != origin)
        return;

    page->noteMediaUserInteractionToCarryForwardAcrossNavigation(origin);
}

bool Document::isCapturing() const
{
    return MediaProducer::isCapturing(m_mediaState);
}

#if ENABLE(MEDIA_STREAM)
MediaProducerMediaStateFlags Document::computeCaptureState() const
{
    MediaProducerMediaStateFlags state;
    for (Ref source : m_captureSources)
        state.add(MediaStreamTrack::captureState(source.get()));
    return state;
}
#endif // ENABLE(MEDIA_STREAM)

void Document::updateIsPlayingMedia()
{
    MediaProducerMediaStateFlags state;
    for (Ref audioProducer : m_audioProducers)
        state.add(audioProducer->mediaState());

#if ENABLE(MEDIA_STREAM)
    state.add(computeCaptureState());
    if (m_activeSpeechRecognition)
        state.add(MediaProducerMediaState::HasActiveAudioCaptureDevice);

    m_activeMediaElementsWithMediaStreamCount = 0;
    forEachMediaElement([&](auto& element) {
        if (element.hasMediaStreamSrcObject() && element.isPlaying())
            ++m_activeMediaElementsWithMediaStreamCount;
    });
#endif

    if (m_userHasInteractedWithMediaElement)
        state.add(MediaProducerMediaState::HasUserInteractedWithMediaElement);

    if (state == m_mediaState)
        return;

#if ENABLE(MEDIA_STREAM)
    bool captureStateChanged = MediaProducer::isCapturing(m_mediaState) != MediaProducer::isCapturing(state);
    bool microphoneMutedStateChanged = m_mediaState.containsAny(MediaProducer::IsCapturingAudioMask) != state.containsAny(MediaProducer::IsCapturingAudioMask);
#endif

    m_mediaState = state;

    if (RefPtr page = this->page())
        page->updateIsPlayingMedia();

#if ENABLE(MEDIA_STREAM)
    if (captureStateChanged)
        mediaStreamCaptureStateChanged();

    if (microphoneMutedStateChanged) {
        if (auto* controller = UserMediaController::from(protect(page())))
            controller->checkDocumentForVoiceActivity(this);
    }
#endif
}

void Document::visibilityAdjustmentStateDidChange()
{
    for (Ref audioProducer : m_audioProducers)
        audioProducer->visibilityAdjustmentStateDidChange();
}

#if PLATFORM(IOS_FAMILY)
void Document::sceneIdentifierDidChange()
{
    for (Ref audioProducer : m_audioProducers)
        audioProducer->sceneIdentifierDidChange();
}
#endif

#if ENABLE(MEDIA_STREAM) && ENABLE(MEDIA_SESSION)
static bool hasRealtimeMediaSource(const HashSet<Ref<RealtimeMediaSource>>& sources, NOESCAPE const Function<bool(const RealtimeMediaSource&)>& filterSource)
{
    for (Ref source : sources) {
        if (!source->isEnded() && filterSource(source.get()))
            return true;
    }
    return false;
}

void Document::processCaptureStateDidChange(Function<bool(const Page&)>&& isPageMutedCallback, Function<bool(const RealtimeMediaSource&)>&& filterSource, MediaSessionAction action)
{
    RefPtr page = this->page();
    if (!page)
        return;

    RefPtr window = this->window();
    RefPtr mediaSession = window ? NavigatorMediaSession::mediaSessionIfExists(protect(window->navigator())) : nullptr;
    if (!mediaSession)
        return;

    if (!hasRealtimeMediaSource(m_captureSources, filterSource))
        return;

    bool isPageMuted = isPageMutedCallback(*page);
    queueTask(TaskSource::MediaElement, [weakDocument = GCWeak { *this }, weakSession = WeakPtr { *mediaSession }, isPageMuted, filterSource = WTF::move(filterSource), isPageMutedCallback = WTF::move(isPageMutedCallback), action] {
        auto* protecteDocument = weakDocument.get();
        if (!protecteDocument)
            return;

        RefPtr page = protecteDocument->page();
        if (!page || isPageMuted != isPageMutedCallback(*page) || !hasRealtimeMediaSource(protecteDocument->m_captureSources, filterSource))
            return;

        if (RefPtr protectedSession = weakSession.get()) {
            MediaSessionActionDetails details;
            details.action = action;
            details.isActivating = !isPageMuted;
            protectedSession->callActionHandler(details);
        }
    });
}

void Document::cameraCaptureStateDidChange()
{
    processCaptureStateDidChange([] (auto& page) {
        return page.mutedState().contains(MediaProducerMutedState::VideoCaptureIsMuted);
    }, [] (auto& source) {
        return source.deviceType() == CaptureDevice::DeviceType::Camera;
    }, MediaSessionAction::Togglecamera);
}

void Document::microphoneCaptureStateDidChange()
{
    processCaptureStateDidChange([] (auto& page) {
        return page.mutedState().contains(MediaProducerMutedState::AudioCaptureIsMuted);
    }, [] (auto& source) {
        return source.deviceType() == CaptureDevice::DeviceType::Microphone;
    }, MediaSessionAction::Togglemicrophone);
}

void Document::screenshareCaptureStateDidChange()
{
    processCaptureStateDidChange([] (auto& page) {
        return page.mutedState().contains(MediaProducerMutedState::ScreenCaptureIsMuted) || page.mutedState().contains(MediaProducerMutedState::WindowCaptureIsMuted);
    }, [](auto& source) {
        return CaptureDevice::isVideoScreenShare(source.deviceType());
    }, MediaSessionAction::Togglescreenshare);
}

bool Document::hasMutedAudioCaptureDevice() const
{
    return mediaState().contains(MediaProducerMediaState::HasMutedAudioCaptureDevice);
}

void Document::setShouldListenToVoiceActivity(bool shouldListen)
{
    if (m_shouldListenToVoiceActivity == shouldListen)
        return;

    m_shouldListenToVoiceActivity = shouldListen;

    if (auto* controller = UserMediaController::from(protect(page())))
        controller->setShouldListenToVoiceActivity(*this, m_shouldListenToVoiceActivity);
}

void Document::voiceActivityDetected()
{
    if (!isFullyActive() || hidden() || !hasMutedAudioCaptureDevice())
        return;

    RefPtr window = this->window();
    RefPtr mediaSession = window ? NavigatorMediaSession::mediaSessionIfExists(protect(window->navigator())) : nullptr;
    if (!mediaSession)
        return;

    queueTask(TaskSource::MediaElement, [weakDocument = GCWeak { *this }, weakSession = WeakPtr { *mediaSession }] {
        auto* protecteDocument = weakDocument.get();
        if (!protecteDocument || !protecteDocument->hasMutedAudioCaptureDevice())
            return;

        if (RefPtr protectedSession = weakSession.get())
            protectedSession->callActionHandler({ .action = MediaSessionAction:: Voiceactivity });
    });
}
#endif

void Document::pageMutedStateDidChange()
{
    for (Ref audioProducer : m_audioProducers)
        audioProducer->pageMutedStateDidChange();

#if ENABLE(MEDIA_STREAM)
    updateCaptureAccordingToMutedState();
#endif
}

#if ENABLE(MEDIA_STREAM)
static void updateCaptureSourceToPageMutedState(Document& document, Page& page, RealtimeMediaSource& source)
{
    ASSERT(source.isCaptureSource());
    switch (source.deviceType()) {
    case CaptureDevice::DeviceType::Microphone:
#if PLATFORM(IOS_FAMILY)
        if (document.settings().manageCaptureStatusBarInGPUProcessEnabled() && !document.settings().interruptAudioOnPageVisibilityChangeEnabled())
            source.setIsInBackground(document.hidden());
#endif
        source.setMuted(page.mutedState().contains(MediaProducerMutedState::AudioCaptureIsMuted) || (document.hidden() && document.settings().interruptAudioOnPageVisibilityChangeEnabled()));
        break;
    case CaptureDevice::DeviceType::Camera:
    case CaptureDevice::DeviceType::Canvas:
        source.setMuted(page.mutedState().contains(MediaProducerMutedState::VideoCaptureIsMuted) || (document.hidden() && document.settings().interruptVideoOnPageVisibilityChangeEnabled()));
        break;
    case CaptureDevice::DeviceType::Screen:
        source.setMuted(page.mutedState().contains(MediaProducerMutedState::ScreenCaptureIsMuted));
        break;
    case CaptureDevice::DeviceType::Window:
    case CaptureDevice::DeviceType::BrowserTab:
        source.setMuted(page.mutedState().contains(MediaProducerMutedState::WindowCaptureIsMuted));
        break;
    case CaptureDevice::DeviceType::SystemAudio:
    case CaptureDevice::DeviceType::Speaker:
    case CaptureDevice::DeviceType::Unknown:
        ASSERT_NOT_REACHED();
        break;
    }
}

void Document::addCaptureSource(Ref<RealtimeMediaSource>&& sourceMoveIn)
{
    Ref source = WTF::move(sourceMoveIn);
    ASSERT(!source->isEnded());

    RefPtr page = this->page();
    if (!page)
        return;

    updateCaptureSourceToPageMutedState(*this, *page, source.get());
    source->registerOwnerCallback([document = GCWeak { *this }](auto& source, bool isNewClonedSource) {
        auto* protectedDocument = document.get();
        if (!protectedDocument || protectedDocument->m_isUpdatingCaptureAccordingToMutedState)
            return;
        if (source.isEnded())
            protectedDocument->m_captureSources.remove(source);
        else if (isNewClonedSource)
            protectedDocument->m_captureSources.add(source);
        protectedDocument->updateIsPlayingMedia();
    });

    m_captureSources.add(WTF::move(source));
}

void Document::updateCaptureAccordingToMutedState()
{
    RefPtr page = this->page();
    if (!page)
        return;

    m_isUpdatingCaptureAccordingToMutedState = true;
    for (Ref source : m_captureSources)
        updateCaptureSourceToPageMutedState(*this, *page, source.get());
    m_isUpdatingCaptureAccordingToMutedState = false;

    updateIsPlayingMedia();
}
#endif // ENABLE(MEDIA_STREAM)

NODELETE static bool isNodeInSubtree(Node& node, Node& container, Document::NodeRemoval nodeRemoval)
{
    if (nodeRemoval == Document::NodeRemoval::ChildrenOfNode)
        return node.isDescendantOf(container);

    return &node == &container || node.isDescendantOf(container);
}

void Document::adjustFocusedNodeOnNodeRemoval(Node& node, NodeRemoval nodeRemoval)
{
    if (!m_focusedElement || backForwardCacheState() != NotInBackForwardCache) // If the document is in the back/forward cache, then we don't need to clear out the focused node.
        return;

    auto* focusedElement = node.treeScope().focusedElementInScope();
    if (!focusedElement)
        return;

    if (isNodeInSubtree(*focusedElement, node, nodeRemoval)) {
        // FIXME: We should avoid synchronously updating the style inside setFocusedElement.
        // FIXME: Object elements should avoid loading a frame synchronously in a post style recalc callback.
        SubframeLoadingDisabler disabler(dynamicDowncast<ContainerNode>(node));
        focusedElement->enqueueFocusedElementDisconnectedEvent();
        setFocusedElement(nullptr, { { }, { }, { }, { }, FocusRemovalEventsMode::DoNotDispatch, { }, { } });
        // Set the focus navigation starting node to the previous focused element so that
        // we can fallback to the siblings or parent node for the next search.
        // Also we need to call removeFocusNavigationNodeOfSubtree after this function because
        // setFocusedElement(nullptr) will reset m_focusNavigationStartingNode.
        setFocusNavigationStartingNode(focusedElement);

        if (settings().navigationAPIEnabled())
            window()->navigation().setFocusChanged(FocusDidChange::No);
    }
}

void Document::appendAutofocusCandidate(Element& candidate)
{
    ASSERT(isTopDocument());

    RefPtr page = this->page();
    if (!page)
        return;
    ASSERT(!page->autofocusProcessed());

    auto it = m_autofocusCandidates.findIf([&candidate](auto& c) {
        return c == &candidate;
    });
    if (it != m_autofocusCandidates.end())
        m_autofocusCandidates.remove(it);
    m_autofocusCandidates.append(candidate);
}

void Document::clearAutofocusCandidates()
{
    m_autofocusCandidates.clear();
}

// https://html.spec.whatwg.org/multipage/interaction.html#flush-autofocus-candidates
void Document::flushAutofocusCandidates()
{
    ASSERT(isTopDocument());
    RefPtr page = this->page();
    if (!page || page->autofocusProcessed())
        return;

    if (m_autofocusCandidates.isEmpty())
        return;

    if (cssTarget()) {
        m_autofocusCandidates.clear();
        page->setAutofocusProcessed();
        return;
    }

    while (!m_autofocusCandidates.isEmpty()) {
        auto* element = m_autofocusCandidates.first().get();
        auto* elementDocument = element ? &element->document() : nullptr;
        Document* elementMainFrameDocument = elementDocument ? elementDocument->mainFrameDocument() : nullptr;

        if (!element || !elementDocument->isFullyActive() || (elementMainFrameDocument && elementMainFrameDocument != this)) {
            m_autofocusCandidates.removeFirst();
            continue;
        }

        if (RefPtr parser = scriptableDocumentParser(); parser && parser->hasScriptsWaitingForStylesheets())
            break;
        m_autofocusCandidates.removeFirst();

        bool hasAncestorWithCSSTarget = [&] {
            for (auto* document = &element->document(); document && document != this; document = document->parentDocument()) {
                if (document->cssTarget())
                    return true;
            }
            return false;
        }();
        if (hasAncestorWithCSSTarget)
            continue;

        // FIXME: Need to ignore if the inclusive ancestor documents has a target element.
        bool isFocusableArea = element->isFocusable();
        if (!isFocusableArea) {
            if (auto* root = element->shadowRoot(); root && root->delegatesFocus())
                isFocusableArea = !!Element::findFocusDelegateForTarget(*root, FocusTrigger::Other);
        }
        if (isFocusableArea) {
            clearAutofocusCandidates();
            page->setAutofocusProcessed();
            element->runFocusingStepsForAutofocus();
            return;
        }
    }
}

void Document::hoveredElementDidDetach(Element& element)
{
    if (!m_hoveredElement || &element != m_hoveredElement.get())
        return;

    m_hoveredElement.set(*this, element.parentElementInComposedTree());
    while (m_hoveredElement && !m_hoveredElement->renderer())
        m_hoveredElement.set(*this, m_hoveredElement->parentElementInComposedTree());
    if (RefPtr frame = this->frame())
        frame->eventHandler().scheduleHoverStateUpdate();
}

void Document::elementInActiveChainDidDetach(Element& element)
{
    if (!m_activeElement || &element != m_activeElement.get())
        return;

    m_activeElement.set(*this, element.parentElementInComposedTree());
    while (m_activeElement && !m_activeElement->renderer())
        m_activeElement.set(*this, m_activeElement->parentElementInComposedTree());
}

#if ENABLE(ADAPTIVE_DARK_MODE)

void Document::updateAXCustomColorModeTextBackdrops()
{
    if (!isAXCustomColorModeActive())
        return;

    if (CheckedPtr view = renderView())
        axCustomColorModeController().updateTextBackdrops(view->frameView());
}

#endif // ENABLE(ADAPTIVE_DARK_MODE)

void Document::updateEventRegions()
{
    // FIXME: Move updateTouchEventRegions() here, but it should only happen for the top document.
    if (CheckedPtr view = renderView()) {
        if (view->usesCompositing())
            protect(view->compositor())->updateEventRegions();
    }
}

void Document::scheduleDeferredAXObjectCacheUpdate()
{
    if (m_scheduledDeferredAXObjectCacheUpdate)
        return;

    m_scheduledDeferredAXObjectCacheUpdate = true;
    queueTask(TaskSource::InternalAsyncTask, [weakThis = GCWeak { *this }] {
        if (auto* protectedThis = weakThis.get())
            protectedThis->flushDeferredAXObjectCacheUpdate();
    });
}

void Document::flushDeferredAXObjectCacheUpdate()
{
    if (!m_scheduledDeferredAXObjectCacheUpdate)
        return;

    m_scheduledDeferredAXObjectCacheUpdate = false;

    if (CheckedPtr cache = existingAXObjectCache())
        cache->performDeferredCacheUpdate(ForceLayout::No);
}

void Document::updateAccessibilityObjectRegions()
{
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    if (CheckedPtr cache = existingAXObjectCache())
        cache->willUpdateObjectRegions();

    if (CheckedPtr view = renderView())
        view->frameView().updateAccessibilityObjectRegions();
#endif
}

void Document::invalidateEventRegionsForFrame(HTMLFrameOwnerElement& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return;
    if (CheckedPtr layer = renderer->enclosingLayer()) {
        if (layer->invalidateEventRegion(RenderLayer::EventRegionInvalidationReason::NonCompositedFrame))
            return;
    }
    if (auto* ownerElement = this->ownerElement())
        ownerElement->document().invalidateEventRegionsForFrame(*ownerElement);
}

void Document::invalidateEventListenerRegions()
{
    if (!renderView() || !documentElement())
        return;

    // We don't track style validity for Document and full rebuild is too big of a hammer.
    // Instead just mutate the style directly and trigger a minimal style update.
    CheckedPtr renderView = this->renderView();
    CheckedRef rootStyle = renderView->mutableStyle();
    auto changed = Style::Adjuster::adjustEventListenerRegionTypesForRootStyle(rootStyle, *this);

    if (changed)
        scheduleFullStyleRebuild();
    else
        documentElement()->invalidateStyle();
}

void Document::invalidateRenderingDependentRegions()
{
#if ENABLE(IOS_TOUCH_EVENTS)
    setTouchEventRegionsNeedUpdate();
#endif

#if PLATFORM(IOS_FAMILY)
    if (RefPtr page = this->page()) {
        if (RefPtr frameView = view()) {
            if (RefPtr scrollingCoordinator = page->scrollingCoordinator())
                scrollingCoordinator->frameViewEventTrackingRegionsChanged(*frameView);
        }
    }
#endif
}

bool Document::canDispatchFocusOrBlurEvents() const
{
    RefPtr page = this->page();
    bool isExtensionPageOrFocused = page && (page->focusController().isFocused() || page->isWebExtensionPage());

    // Focus events are always dispatched for both extension pages and user gestures.
    return isExtensionPageOrFocused || UserGestureIndicator::processingUserGesture();
}

bool Document::setFocusedElement(Element* newFocusedElement, const FocusOptions& options)
{
    // Make sure newFocusedElement is actually in this document
    if (newFocusedElement && (&newFocusedElement->document() != this))
        return true;

    if (m_focusedElement.get() == newFocusedElement)
        return true;

    if (backForwardCacheState() != NotInBackForwardCache)
        return false;

    auto* oldFocusedElement = focusedElement();
    m_focusedElement.clear(*this);

    // Remove focus from the existing focus node (if any)
    if (oldFocusedElement) {
        bool focusChangeBlocked = false;

        oldFocusedElement->setFocus(false);
        setFocusNavigationStartingNode(nullptr);

        scheduleContentRelevancyUpdate(ContentRelevancy::Focused);

        if (options.removalEventsMode == FocusRemovalEventsMode::Dispatch) {
            // Dispatch a change event for form control elements that have been edited.
            if (auto* formControlElement = dynamicDowncast<HTMLFormControlElement>(*oldFocusedElement)) {
                if (formControlElement->wasChangedSinceLastFormControlChangeEvent())
                    formControlElement->dispatchFormControlChangeEvent();
            }

            // Dispatch the blur or focusout events and let the node do any other blur related activities (important for text fields)
            if (canDispatchFocusOrBlurEvents()) {
                oldFocusedElement->dispatchBlurEvent(newFocusedElement);

                if (m_focusedElement) {
                    // handler shifted focus
                    focusChangeBlocked = true;
                    newFocusedElement = nullptr;
                }

                oldFocusedElement->dispatchFocusOutEventIfNeeded(newFocusedElement); // DOM level 3 bubbling blur event.
            }

            if (m_focusedElement) {
                // handler shifted focus
                focusChangeBlocked = true;
                newFocusedElement = nullptr;
            }
        } else {
            // Match the order in HTMLTextFormControlElement::dispatchBlurEvent.
            if (auto* inputElement = dynamicDowncast<HTMLInputElement>(*oldFocusedElement))
                inputElement->endEditing();
            if (RefPtr page = this->page())
                page->chrome().client().elementDidBlur(*oldFocusedElement);
            ASSERT(!m_focusedElement);
        }

        if (oldFocusedElement->isRootEditableElement())
            protect(editor())->didEndEditing();

        if (RefPtr view = this->view()) {
            if (RefPtr oldWidget = widgetForElement(oldFocusedElement))
                oldWidget->setFocus(false);
            else
                view->setFocus(false);
        }

        if (auto* inputElement = dynamicDowncast<HTMLInputElement>(*oldFocusedElement)) {
            // HTMLInputElement::didBlur just scrolls text fields back to the beginning.
            // FIXME: This could be done asynchronusly.
            inputElement->didBlur();
        }

        if (focusChangeBlocked)
            return false;
    }

    auto isNewElementFocusable = [&] {
        if (!newFocusedElement || !newFocusedElement->isConnected())
            return false;
        // Resolving isFocusable() may require matching :focus-within as if the focus was already on the new element.
        newFocusedElement->setHasTentativeFocus(true);
        bool isFocusable = newFocusedElement->isFocusable();
        newFocusedElement->setHasTentativeFocus(false);
        return isFocusable;
    }();

    if (isNewElementFocusable) {
        if (&newFocusedElement->document() != this) {
            // Bluring oldFocusedElement may have moved newFocusedElement across documents.
            return false;
        }
        if (newFocusedElement->isRootEditableElement() && !acceptsEditingFocus(*newFocusedElement)) {
            // delegate blocks focus change
            return false;
        }
        // Set focus on the new node
        m_focusedElement.set(*this, newFocusedElement);
        auto* focusedElement = m_focusedElement.get();
        setFocusNavigationStartingNode(focusedElement);
        focusedElement->setFocus(true, options.visibility);
        if (options.trigger != FocusTrigger::Bindings)
            m_latestFocusTrigger = options.trigger;

        scheduleContentRelevancyUpdate(ContentRelevancy::Focused);

        // The setFocus call triggers a blur and a focus event. Event handlers could cause the focused element to be cleared.
        if (m_focusedElement.get() != focusedElement) {
            // handler shifted focus
            return false;
        }

        // Dispatch the focus or focusin events and let the node do any other focus related activities (important for text fields)
        if (canDispatchFocusOrBlurEvents()) {
            focusedElement->dispatchFocusEvent(oldFocusedElement, options);

            if (m_focusedElement.get() != focusedElement) {
                // handler shifted focus
                return false;
            }

            focusedElement->dispatchFocusInEventIfNeeded(oldFocusedElement); // DOM level 3 bubbling focus event.
        }

        if (m_focusedElement.get() != focusedElement) {
            // handler shifted focus
            return false;
        }

        if (focusedElement->isRootEditableElement())
            protect(editor())->didBeginEditing();

        // eww, I suck. set the qt focus correctly
        // ### find a better place in the code for this
        if (view()) {
            RefPtr focusWidget = widgetForElement(focusedElement);
            if (focusWidget) {
                // Make sure a widget has the right size before giving it focus.
                // Otherwise, we are testing edge cases of the Widget code.
                // Specifically, in WebCore this does not work well for text fields.
                updateLayout();
                // Re-get the widget in case updating the layout changed things.
                focusWidget = widgetForElement(focusedElement);
            }
            if (focusWidget)
                focusWidget->setFocus(true);
            else if (RefPtr frameView = view())
                frameView->setFocus(true);
        }
    }

    if (m_focusedElement) {
        if (settings().navigationAPIEnabled())
            window()->navigation().setFocusChanged(FocusDidChange::Yes);
    }

#if PLATFORM(GTK) || PLATFORM(WPE)
    // GTK relies on creating the AXObjectCache when a focus change happens.
    if (CheckedPtr cache = axObjectCache())
#else
    if (CheckedPtr cache = existingAXObjectCache())
#endif
        cache->onFocusChange(oldFocusedElement, newFocusedElement);

    if (RefPtr page = this->page())
        page->chrome().focusedElementChanged(focusedElement(), protect(page->focusController().localFocusedFrame()), options);

    return true;
}

NODELETE static bool shouldResetFocusNavigationStartingNode(Node& node)
{
    // Setting focus navigation starting node to the following nodes means that we should start
    // the search from the beginning of the document.
    return isAnyOf<HTMLHtmlElement, HTMLDocument>(node);
}

void Document::setFocusNavigationStartingNode(Node* node)
{
    if (!m_frame)
        return;

    m_focusNavigationStartingNodeIsRemoved = false;
    if (!node || shouldResetFocusNavigationStartingNode(*node)) {
        m_focusNavigationStartingNode.clear(*this);
        return;
    }

    ASSERT(!node || node != this);
    m_focusNavigationStartingNode.set(*this, node);
}

Element* Document::focusNavigationStartingNode(FocusDirection direction) const
{
    if (auto* focusedElement = m_focusedElement.get()) {
        if (!m_focusNavigationStartingNode || !m_focusNavigationStartingNode->isDescendantOf(focusedElement))
            return m_focusedElement.get();
        if (focusedElement->isRootEditableElement() && focusedElement->contains(m_focusNavigationStartingNode.get()))
            return m_focusedElement.get();
    }

    if (!m_focusNavigationStartingNode)
        return nullptr;

    auto* node = m_focusNavigationStartingNode.get();

    // When the node was removed from the document tree. This case is not specified in the spec:
    // https://html.spec.whatwg.org/multipage/interaction.html#sequential-focus-navigation-starting-point
    // Current behaivor is to move the sequential navigation node to / after (based on the focus direction)
    // the previous sibling of the removed node.
    if (m_focusNavigationStartingNodeIsRemoved) {
        auto* nextNode = NodeTraversal::next(*node);
        if (!nextNode)
            nextNode = node;
        if (direction == FocusDirection::Forward)
            return ElementTraversal::previous(*nextNode);
        if (auto* nextElement = dynamicDowncast<Element>(*nextNode))
            return nextElement;
        return ElementTraversal::next(*nextNode);
    }

    if (auto* element = dynamicDowncast<Element>(*node))
        return element;
    if (Element* elementBeforeNextFocusableElement = direction == FocusDirection::Forward ? ElementTraversal::previous(*node) : ElementTraversal::next(*node))
        return elementBeforeNextFocusableElement;
    return node->parentOrShadowHostElement();
}

void Document::setCSSTarget(Element* newTarget)
{
    if (m_cssTarget == newTarget)
        return;

    std::optional<Style::PseudoClassChangeInvalidation> oldInvalidation;
    if (auto* cssTarget = m_cssTarget.get())
        emplace(oldInvalidation, *cssTarget, { { CSSSelector::PseudoClass::Target, false } });

    std::optional<Style::PseudoClassChangeInvalidation> newInvalidation;
    if (newTarget)
        emplace(newInvalidation, *newTarget, { { CSSSelector::PseudoClass::Target, true } });
    m_cssTarget = newTarget;
}

void Document::registerNodeListForInvalidation(LiveNodeList& list)
{
    m_nodeListAndCollectionCounts[static_cast<unsigned>(list.invalidationType())]++;
    if (!list.isRootedAtTreeScope())
        return;
    ASSERT(!list.isRegisteredForInvalidationAtDocument());
    list.setRegisteredForInvalidationAtDocument(true);
    m_listsInvalidatedAtDocument.add(list);
}

void Document::unregisterNodeListForInvalidation(LiveNodeList& list)
{
    m_nodeListAndCollectionCounts[static_cast<unsigned>(list.invalidationType())]--;
    if (!list.isRegisteredForInvalidationAtDocument())
        return;

    list.setRegisteredForInvalidationAtDocument(false);
    m_listsInvalidatedAtDocument.remove(list);
}

void Document::registerCollection(HTMLCollection& collection)
{
    m_nodeListAndCollectionCounts[static_cast<unsigned>(collection.invalidationType())]++;
    if (collection.isRootedAtTreeScope())
        m_collectionsInvalidatedAtDocument.add(collection);
}

void Document::unregisterCollection(HTMLCollection& collection)
{
    ASSERT(m_nodeListAndCollectionCounts[static_cast<unsigned>(collection.invalidationType())]);
    m_nodeListAndCollectionCounts[static_cast<unsigned>(collection.invalidationType())]--;
    if (!collection.isRootedAtTreeScope())
        return;

    m_collectionsInvalidatedAtDocument.remove(collection);
}

SUPPRESS_NODELETE void Document::collectionCachedIdNameMap(const HTMLCollection& collection)
{
    ASSERT(collection.hasNamedElementCache());
    m_nodeListAndCollectionCounts[static_cast<unsigned>(NodeListInvalidationType::InvalidateOnIdNameAttrChange)]++;
    if (collection.isRootedAtTreeScope())
        m_collectionsInvalidatedAtDocument.add(const_cast<HTMLCollection&>(collection));
}

SUPPRESS_NODELETE void Document::collectionWillClearIdNameMap(const HTMLCollection& collection)
{
    ASSERT(collection.hasNamedElementCache());
    ASSERT(m_nodeListAndCollectionCounts[static_cast<unsigned>(NodeListInvalidationType::InvalidateOnIdNameAttrChange)]);
    m_nodeListAndCollectionCounts[static_cast<unsigned>(NodeListInvalidationType::InvalidateOnIdNameAttrChange)]--;
    if (!collection.isRootedAtTreeScope())
        return;

    m_collectionsInvalidatedAtDocument.remove(const_cast<HTMLCollection&>(collection));
}

void Document::attachNodeIterator(NodeIterator& iterator)
{
    m_nodeIterators.add(iterator);
}

void Document::detachNodeIterator(NodeIterator& iterator)
{
    // The node iterator can be detached without having been attached if its root node didn't have a document
    // when the iterator was created, but has it now.
    m_nodeIterators.remove(iterator);
}

void Document::moveNodeIteratorsToNewDocument(Node& node, Document& newDocument)
{
    m_nodeIterators.forEach([&](NodeIterator& it) {
        if (&it.root() == &node) {
            detachNodeIterator(it);
            newDocument.attachNodeIterator(it);
        }
    });
}

void Document::updateRangesAfterChildrenChanged(ContainerNode& container)
{
    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get())
            range->nodeChildrenChanged(container);
    }
}

void Document::nodeChildrenWillBeRemoved(ContainerNode& container)
{
    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::hasDisallowedScope());

    adjustFocusedNodeOnNodeRemoval(container, NodeRemoval::ChildrenOfNode);
    adjustFocusNavigationNodeOnNodeRemoval(container, NodeRemoval::ChildrenOfNode);

    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get())
            range->nodeChildrenWillBeRemoved(container);
    }

    for (auto& weakIt : m_nodeIterators) {
        if (auto* it = weakIt.get()) {
            for (auto* n = container.firstChild(); n; n = n->nextSibling())
                it->nodeWillBeRemoved(*n);
        }
    }

    if (RefPtr frame = this->frame()) {
        CheckedRef selection = frame->selection();
        for (auto* n = container.firstChild(); n; n = n->nextSibling()) {
            frame->eventHandler().nodeWillBeRemoved(*n);
            selection->nodeWillBeRemoved(*n);
            frame->page()->dragCaretController().nodeWillBeRemoved(*n);
        }
    }

    if (m_markers && m_markers->hasMarkers()) {
        for (auto* textNode = TextNodeTraversal::firstChild(container); textNode; textNode = TextNodeTraversal::nextSibling(*textNode))
            m_markers->removeMarkers(*textNode);
    }
}

void Document::nodeWillBeRemoved(Node& node)
{
    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::hasDisallowedScope());

    adjustFocusedNodeOnNodeRemoval(node);
    adjustFocusNavigationNodeOnNodeRemoval(node);

    for (auto& weakNodeIterator : m_nodeIterators) {
        if (auto* nodeIterator = weakNodeIterator.get())
            nodeIterator->nodeWillBeRemoved(node);
    }

    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get())
            range->nodeWillBeRemoved(node);
    }

    if (RefPtr frame = this->frame()) {
        frame->eventHandler().nodeWillBeRemoved(node);
        protect(frame->selection())->nodeWillBeRemoved(node);
        if (RefPtr page = frame->page())
            page->dragCaretController().nodeWillBeRemoved(node);
    }

    if (is<Text>(node) && m_markers)
        m_markers->removeMarkers(node);
}

void Document::nodeWillBeMoved(Node& node)
{
    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::hasDisallowedScope());

    if (auto* element = dynamicDowncast<Element>(node)) {
        if (element->isComposedTreeInclusiveAncestorOf(m_hoveredElement.get())) {
            for (auto& hoveredElement : composedTreeLineage(*m_hoveredElement)) {
                hoveredElement.setHovered(false);
                if (&hoveredElement == element)
                    break;
            }
            m_hoveredElement.set(*this, element);
            hoveredElementDidDetach(*element);
        }

        if (element->isComposedTreeInclusiveAncestorOf(m_activeElement.get())) {
            for (auto& activeElement : composedTreeLineage(*m_activeElement)) {
                activeElement.setActive(false);
                m_userActionElements.setInActiveChain(activeElement, false);
                if (&activeElement == element)
                    break;
            }
            m_activeElement.set(*this, element);
            elementInActiveChainDidDetach(*element);
        }
    }

    for (auto& weakNodeIterator : m_nodeIterators) {
        if (auto* nodeIterator = weakNodeIterator.get())
            nodeIterator->nodeWillBeRemoved(node);
    }

    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get())
            range->nodeWillBeRemoved(node);
    }

    if (RefPtr frame = this->frame())
        protect(frame->selection())->nodeWillBeRemoved(node);
}

void Document::parentlessNodeMovedToNewDocument(Node& node)
{
    GCRootedVector<Range*, 5> rangesAffected;

    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get(); range && range->parentlessNodeMovedToNewDocumentAffectsRange(node))
            rangesAffected.append(range);
    }

    for (auto* range : rangesAffected)
        range->updateRangeForParentlessNodeMovedToNewDocument(node);
}

NODELETE static Node* fallbackFocusNavigationStartingNodeAfterRemoval(Node& node)
{
    return node.previousSibling() ? node.previousSibling() : node.parentNode();
}

void Document::adjustFocusNavigationNodeOnNodeRemoval(Node& node, NodeRemoval nodeRemoval)
{
    if (!m_focusNavigationStartingNode)
        return;

    if (isNodeInSubtree(*m_focusNavigationStartingNode, node, nodeRemoval)) {
        auto* newNode = nodeRemoval == NodeRemoval::ChildrenOfNode ? &node : fallbackFocusNavigationStartingNodeAfterRemoval(node);
        m_focusNavigationStartingNode.set(*this, (newNode != this) ? newNode : nullptr);
        m_focusNavigationStartingNodeIsRemoved = true;
    }
}

void Document::textInserted(Node& text, unsigned offset, unsigned length)
{
    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get())
            range->textInserted(text, offset, length);
    }

    if (!m_markers)
        return;

    // Update the markers for spelling and grammar checking.
    m_markers->shiftMarkers(text, offset, length);

#if ENABLE(PLATFORM_DRIVEN_TEXT_CHECKING)
    // Freshly inserted text is expected to not inherit PlatformTextChecking markers.
    m_markers->removeMarkers(text, { offset, offset + length }, DocumentMarkerType::PlatformTextChecking);
#endif
}

void Document::textRemoved(Node& text, unsigned offset, unsigned length)
{
    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get())
            range->textRemoved(text, offset, length);
    }

    if (!m_markers)
        return;

    // Update the markers for spelling and grammar checking.
    m_markers->removeMarkers(text, { offset, offset + length });
    m_markers->shiftMarkers(text, offset + length, 0 - length);
}

void Document::textNodesMerged(Text& oldNode, unsigned offset)
{
    if (!m_ranges.computeIsEmpty()) {
        NodeWithIndex oldNodeWithIndex(oldNode);
        for (auto& weakRange : m_ranges) {
            if (auto* range = weakRange.get())
                range->textNodesMerged(oldNodeWithIndex, offset);
        }
    }

    // FIXME: This should update markers for spelling and grammar checking.
}

void Document::textNodeSplit(Text& oldNode)
{
    for (auto& weakRange : m_ranges) {
        if (auto* range = weakRange.get())
            range->textNodeSplit(oldNode);
    }

    // FIXME: This should update markers for spelling and grammar checking.
}

void Document::createDOMWindow()
{
    ASSERT(m_frame);
    ASSERT(!m_domWindow);

    m_domWindow = LocalDOMWindow::create(*this);
    setCustomElementRegistry(CustomElementRegistry::createGlobal(*this));

    ASSERT(m_domWindow->document() == this);
    ASSERT(m_domWindow->frame() == m_frame);
}

void Document::takeDOMWindowFrom(Document& document)
{
    ASSERT(m_frame);
    ASSERT(!m_domWindow);
    ASSERT(document.m_domWindow);
    // A valid LocalDOMWindow is needed by CachedFrame for its documents.
    ASSERT(backForwardCacheState() == NotInBackForwardCache);

    m_domWindow = WTF::move(document.m_domWindow);
    protect(window())->didSecureTransitionTo(*this);
    setCustomElementRegistry(CustomElementRegistry::createGlobal(*this));

    ASSERT(m_domWindow->document() == this);
    ASSERT(m_domWindow->frame() == m_frame);
}

WindowProxy* Document::windowProxy() const
{
    if (!m_frame)
        return nullptr;
    return &m_frame->windowProxy();
}

Document& Document::contextDocument() const
{
    if (auto* contextDocument = m_contextDocument.get())
        return *contextDocument;
    return const_cast<Document&>(*this);
}

void Document::setAttributeEventListener(const AtomString& eventType, const QualifiedName& attributeName, const AtomString& attributeValue, DOMWrapperWorld& isolatedWorld)
{
    setAttributeEventListener(eventType, JSLazyEventListener::create(*this, attributeName, attributeValue), isolatedWorld);
}

void Document::setWindowAttributeEventListener(const AtomString& eventType, const QualifiedName& attributeName, const AtomString& attributeValue, DOMWrapperWorld& isolatedWorld)
{
    RefPtr window = m_domWindow;
    if (!window)
        return;
    if (!window->frame())
        return;
    window->setAttributeEventListener(eventType, JSLazyEventListener::create(*window, attributeName, attributeValue), isolatedWorld);
}

void Document::dispatchWindowEvent(Event& event, EventTarget* target)
{
    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::isScriptAllowed());
    if (RefPtr window = m_domWindow)
        window->dispatchEvent(event, target);
}

void Document::dispatchWindowLoadEvent()
{
    RELEASE_ASSERT(ScriptDisallowedScope::InMainThread::isScriptAllowed());
    if (!m_domWindow)
        return;
    protect(window())->dispatchLoadEvent();
    m_loadEventFinished = true;

    flushPendingCompressionDictionaryLoads();

    // A subframe that finished loading without ever being laid out was hidden (e.g. parent had
    // display:none); note that so the first layout can fire resize for the 0x0 to actual size change.
    if (auto* frameView = view()) {
        if (!frameView->layoutContext().didFirstLayout()) {
            if (auto* owner = ownerElement(); owner && !owner->renderer())
                frameView->setLoadedWhileHidden();
        }
    }

    protect(cachedResourceLoader())->documentDidFinishLoadEvent();
}

void Document::whenWindowLoadEventOrDestroyed(CompletionHandler<void()>&& completionHandler)
{
    if (loadEventFinished()) {
        completionHandler();
        return;
    }
    if (!m_whenWindowLoadEventOrDestroyed) {
        m_whenWindowLoadEventOrDestroyed = WTF::move(completionHandler);
        return;
    }
    m_whenWindowLoadEventOrDestroyed = [oldCompletionHandler = std::exchange(m_whenWindowLoadEventOrDestroyed, { }), newCompletionHandler = WTF::move(completionHandler)]() mutable {
        oldCompletionHandler();
        newCompletionHandler();
    };
}

void Document::queueTaskToDispatchEventOnWindow(LocalDOMWindow& window, TaskSource source, Event& event)
{
    queueTask(source, [protectedWindow = Ref { window }, event = GCPersistent { event }] {
        protectedWindow->dispatchEvent(*event);
    });
}

bool Document::isDeferrableLifecycleEventForDebugger(const Event& event) const
{
    if (!event.isTrusted())
        return false;

    auto& eventNames = WebCore::eventNames();
    auto& type = event.type();
    // pagehide is left out because a deferred one would be dispatched after a back/forward cache restore.
    bool isDeferrable = type == eventNames.pageshowEvent
        || (!event.cancelable() && (type == eventNames.loadEvent || type == eventNames.errorEvent || type == eventNames.DOMContentLoadedEvent || type == eventNames.readystatechangeEvent));
    if (!isDeferrable)
        return false;

    // A task queued after the event loop group is stopped is discarded, and the count would never come back down.
    if (isEventLoopGroupStoppedPermanently())
        return false;

    // A lifecycle event dispatched after the release must not overtake the deferred ones that are still queued.
    if (m_deferredLifecycleEventCount)
        return true;

    RefPtr frame = this->frame();
    return frame && CheckedRef { frame->script() }->isPaused();
}

void Document::queueTaskToDispatchDeferredLifecycleEvent(Node& node, Function<void(Node&)>&& dispatch)
{
    ASSERT(&node.document() == this);
    ++m_deferredLifecycleEventCount;
    Node::queueTaskKeepingNodeAlive(node, TaskSource::DOMManipulation, [protectedThis = GCPersistent { this }, dispatch = WTF::move(dispatch)](Node& queuedNode) {
        ASSERT(protectedThis->m_deferredLifecycleEventCount);
        --protectedThis->m_deferredLifecycleEventCount;
        dispatch(queuedNode);
    });
}

ExceptionOr<Event&> Document::createEvent(const String& type)
{
    // Please do *not* add new event classes to this function unless they are required
    // for compatibility with the DOM specification or some actual legacy web content.

    // This mechanism is superseded by use of event constructors.
    // That is what we should use for any new event classes.

    // The following strings are the ones from the DOM specification
    // <https://dom.spec.whatwg.org/#dom-document-createevent>.

    if (equalLettersIgnoringASCIICase(type, "beforeunloadevent"_s))
        return BeforeUnloadEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "compositionevent"_s))
        return CompositionEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "customevent"_s))
        return CustomEvent::create();
    if (equalLettersIgnoringASCIICase(type, "dragevent"_s))
        return DragEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "event"_s) || equalLettersIgnoringASCIICase(type, "events"_s) || equalLettersIgnoringASCIICase(type, "htmlevents"_s) || equalLettersIgnoringASCIICase(type, "svgevents"_s))
        return Event::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "focusevent"_s))
        return FocusEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "hashchangeevent"_s))
        return HashChangeEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "keyboardevent"_s))
        return KeyboardEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "messageevent"_s))
        return MessageEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "storageevent"_s))
        return StorageEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "mouseevent"_s) || equalLettersIgnoringASCIICase(type, "mouseevents"_s))
        return MouseEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "textevent"_s))
        return TextEvent::createForBindings(); // FIXME: HTML specification says this should create a CompositionEvent, not a TextEvent.
    if (equalLettersIgnoringASCIICase(type, "uievent"_s) || equalLettersIgnoringASCIICase(type, "uievents"_s))
        return UIEvent::createForBindings();

    // FIXME: Consider including support for these event classes even when device orientation
    // support is not enabled.
#if ENABLE(DEVICE_ORIENTATION)
    if (equalLettersIgnoringASCIICase(type, "devicemotionevent"_s))
        return DeviceMotionEvent::createForBindings();
    if (equalLettersIgnoringASCIICase(type, "deviceorientationevent"_s))
        return DeviceOrientationEvent::createForBindings();
#endif

#if ENABLE(TOUCH_EVENTS)
    if (equalLettersIgnoringASCIICase(type, "touchevent"_s))
        return TouchEvent::createForBindings();
#endif

    // FIXME: Add support for "dragevent", which the DOM specification calls for.

    // The following strings are not part of the DOM specification and we would like to eliminate them.
    // However, we currently include them until we resolve any issues with backward compatibility.
    // FIXME: For each of the strings below, confirm that there is no content depending on it and remove
    // the string, remove the createForBindings function, and also consider removing the corresponding
    // init function for that class.

    if (equalLettersIgnoringASCIICase(type, "keyboardevents"_s))
        return KeyboardEvent::createForBindings();
    if (document().settings().mutationEventsEnabled() && (equalLettersIgnoringASCIICase(type, "mutationevent"_s) || equalLettersIgnoringASCIICase(type, "mutationevents"_s)))
        return MutationEvent::createForBindings();

    return Exception { ExceptionCode::NotSupportedError };
}

bool Document::hasListenerTypeForEventType(PlatformEvent::Type eventType) const
{
    switch (eventType) {
    case PlatformEvent::Type::MouseForceChanged:
        return m_listenerTypes.contains(Document::ListenerType::ForceChanged);
    case PlatformEvent::Type::MouseForceDown:
        return m_listenerTypes.contains(Document::ListenerType::ForceDown);
    case PlatformEvent::Type::MouseForceUp:
        return m_listenerTypes.contains(Document::ListenerType::ForceUp);
    case PlatformEvent::Type::MouseScroll:
        return m_listenerTypes.contains(Document::ListenerType::Scroll);
    default:
        return false;
    }
}

void Document::addListenerTypeIfNeeded(const AtomString& eventType)
{
    auto& eventNames = WebCore::eventNames();
    auto typeInfo = eventNames.typeInfoForEvent(eventType);
    switch (typeInfo.type()) {
    case EventType::DOMSubtreeModified:
        addListenerType(ListenerType::DOMSubtreeModified);
        break;
    case EventType::DOMNodeInserted:
        addListenerType(ListenerType::DOMNodeInserted);
        break;
    case EventType::DOMNodeRemoved:
        addListenerType(ListenerType::DOMNodeRemoved);
        break;
    case EventType::DOMNodeRemovedFromDocument:
        addListenerType(ListenerType::DOMNodeRemovedFromDocument);
        break;
    case EventType::DOMNodeInsertedIntoDocument:
        addListenerType(ListenerType::DOMNodeInsertedIntoDocument);
        break;
    case EventType::DOMCharacterDataModified:
        addListenerType(ListenerType::DOMCharacterDataModified);
        break;
    case EventType::scroll:
        addListenerType(ListenerType::Scroll);
        break;
    case EventType::webkitmouseforcewillbegin:
        addListenerType(ListenerType::ForceWillBegin);
        break;
    case EventType::webkitmouseforcechanged:
        addListenerType(ListenerType::ForceChanged);
        break;
    case EventType::webkitmouseforcedown:
        addListenerType(ListenerType::ForceDown);
        break;
    case EventType::webkitmouseforceup:
        addListenerType(ListenerType::ForceUp);
        break;
    case EventType::focusin:
        addListenerType(ListenerType::FocusIn);
        break;
    case EventType::focusout:
        addListenerType(ListenerType::FocusOut);
        break;
    default:
        if (typeInfo.isInCategory(EventCategory::CSSAnimation))
            addListenerType(ListenerType::CSSAnimation);
    }
}

void Document::didAddEventListenersOfType(const AtomString& eventType, IsCapture isCapture, uint16_t count)
{
    ASSERT(count);
    addListenerTypeIfNeeded(eventType);
    auto& counts = m_eventListenerCounts.ensure(eventType, [] { return EventListenerCounts { }; }).iterator->value;
    auto& field = isCapture == IsCapture::Yes ? counts.capturing : counts.bubbling;
    field = std::min<uint32_t>(field + count, std::numeric_limits<uint16_t>::max());
}

void Document::didRemoveEventListenersOfType(const AtomString& eventType, IsCapture isCapture, uint16_t count)
{
    ASSERT(count);
    ASSERT(m_eventListenerCounts.contains(eventType));
    auto it = m_eventListenerCounts.find(eventType);
    auto& field = isCapture == IsCapture::Yes ? it->value.capturing : it->value.bubbling;
    if (field != std::numeric_limits<uint16_t>::max()) [[likely]] {
        ASSERT(field >= count);
        field -= count;
    }
}

HTMLFrameOwnerElement* Document::ownerElement() const
{
    if (!frame())
        return nullptr;
    return frame()->ownerElement();
}

std::optional<OwnerPermissionsPolicyData> Document::ownerPermissionsPolicy() const
{
    if (RefPtr currentFrame = frame())
        return currentFrame->ownerPermissionsPolicy();

    return std::nullopt;
}

// https://html.spec.whatwg.org/#cookie-averse-document-object
bool Document::isCookieAverse() const
{
    // A Document that has no browsing context is cookie-averse.
    if (!frame())
        return true;

    URL cookieURL = this->cookieURL();

    // This is not part of the specification but we have historically allowed cookies over file protocol
    // and some developers rely on this for testing.
    if (cookieURL.protocolIsFile())
        return false;

    // A Document whose URL's scheme is not a network scheme is cookie-averse (https://fetch.spec.whatwg.org/#network-scheme).
    return !cookieURL.protocolIsInHTTPFamily() && !cookieURL.protocolIs("ftp"_s);
}

ExceptionOr<String> Document::cookie()
{
    if (page() && !page()->settings().cookieEnabled())
        return String();

    if (isCookieAverse())
        return String();

    if (canAccessResource(ScriptExecutionContext::ResourceType::Cookies) == ScriptExecutionContext::HasResourceAccess::No)
        return Exception { ExceptionCode::SecurityError };

    URL cookieURL = this->cookieURL();
    if (cookieURL.isEmpty())
        return String();

    if (!isDOMCookieCacheValid() && page())
        setCachedDOMCookies(protect(page()->cookieJar())->cookies(*this, cookieURL));

    return String { cachedDOMCookies() };
}

ExceptionOr<void> Document::setCookie(const String& value)
{
    if (page() && !page()->settings().cookieEnabled())
        return { };

    if (isCookieAverse())
        return { };

    if (canAccessResource(ScriptExecutionContext::ResourceType::Cookies) == ScriptExecutionContext::HasResourceAccess::No)
        return Exception { ExceptionCode::SecurityError };

    URL cookieURL = this->cookieURL();
    if (cookieURL.isEmpty())
        return { };

    invalidateDOMCookieCache();
    if (RefPtr page = this->page())
        page->cookieJar().setCookies(*this, cookieURL, CookieUtil::cookieStringForStorage(value));
    return { };
}

String Document::referrer()
{
    if (!m_referrerOverride.isEmpty())
        return m_referrerOverride;
    if (DeprecatedGlobalSettings::trackingPreventionEnabled() && frame()) {
        auto referrerStr = protect(frame()->loader())->referrer();
        if (!referrerStr.isEmpty()) {
            URL referrerURL { referrerStr.impl() };
            RegistrableDomain referrerRegistrableDomain { referrerURL };
            if (!referrerRegistrableDomain.matches(securityOrigin().data())) {
                m_referrerOverride = URL { referrerURL.protocolHostAndPort() }.string();
                return m_referrerOverride;
            }
        }
    }
    if (frame())
        return protect(frame()->loader())->referrer();
    return String();
}

String Document::referrerForBindings()
{
    bool shouldHideFromBindings = [&] {
        RefPtr loader = this->loader();
        if (!loader || RegistrableDomain { URL { protect(frame()->loader())->referrer().releaseImpl() } }.matches(securityOrigin().data()))
            return false;

        auto policies = loader->navigationalAdvancedPrivacyProtections();
        if (policies.contains(AdvancedPrivacyProtections::ScriptTrackingPrivacy) && requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::Referrer))
            return true;

        if (policies.contains(AdvancedPrivacyProtections::BaselineProtections)) {
            RefPtr frame = this->frame();
            if (!frame || !frame->opener())
                return true;

            RefPtr page = this->page();
            return !page || !page->openedByScriptDomain().matches(securityOrigin().data());
        }

        return false;
    }();

    if (shouldHideFromBindings)
        return emptyString();

    auto result = referrer();
    if (result.isEmpty())
        return result;

    RefPtr loader = this->loader();
    if (!loader)
        return result;

    // Prefer the requester over the referrer, which may be stripped by referrer policy.
    auto& requester = loader->crossSiteRequester() ? loader->crossSiteRequester() : loader->triggeringAction().requester();
    if (!requester || requester->adjustedURL.isEmpty())
        return result;

    // Only adjust a referrer that came from the requesting document.
    Ref requesterOrigin = SecurityOrigin::create(requester->url);
    if (!SecurityOrigin::create(URL { result.impl() })->isSameOriginAs(requesterOrigin))
        return result;

    if (!shouldAdjustReferrerForBindings(*requester))
        return result;

    // Trim the adjusted URL the way the real referrer was trimmed.
    auto requesterOriginString = requesterOrigin->toString();
    if (result == makeString(requesterOriginString, '/'))
        return makeString(SecurityOrigin::create(requester->adjustedURL)->toString(), '/');

    return requester->adjustedURL.strippedForUseAsReferrer().string;
}

// Whether the calling script would have seen the requesting document's adjusted URL as its document.URL.
bool Document::shouldAdjustReferrerForBindings(const NavigationRequester& requester)
{
    auto audience = requester.documentURLMutationAudience;
    if (audience.contains(DocumentURLMutationAudience::AllScripts))
        return true;

    if (audience.contains(DocumentURLMutationAudience::CrossSiteScripts)) {
        // From the requesting document's point of view, every script in a cross-site frame is a cross-site script.
        // Compare origins rather than URLs, so that about:blank and srcdoc documents count as same-site with their creator.
        auto& origin = securityOrigin().data();
        if (!RegistrableDomain { requester.url }.matches(origin) && !areSameSiteIgnoringPublicSuffix(requester.url.host(), origin.host()))
            return true;

        if (requester.hasLoadedThirdPartyScript && isCrossSiteSourceURLForDocumentURLMutation(currentSourceURL(), requester.securityOrigin->data()))
            return true;
    }

    if (audience.contains(DocumentURLMutationAudience::KnownTrackingScripts) && isKnownTrackingScript())
        return true;

    return audience.contains(DocumentURLMutationAudience::TaintedScripts) && requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::QueryParameters);
}

// https://html.spec.whatwg.org/multipage/origin.html#dom-document-domain
String Document::domain() const
{
    return securityOrigin().domain();
}

String Document::domainForBindings()
{
    // Subdomain hiding replaces the whole host with the registrable domain, and document.domain can't be relaxed
    // below the registrable domain. So the adjusted host is never more specific than domain(), even after relaxation.
    if (shouldAdjustOriginForBindings())
        return adjustedURLForBindings().host().toString();

    return domain();
}

ExceptionOr<void> Document::setDomainForBindings(const String& newDomain)
{
    return setDomain(newDomain);
}

ExceptionOr<void> Document::setDomain(const String& newDomain)
{
    if (!frame())
        return Exception { ExceptionCode::SecurityError, "A browsing context is required to set a domain."_s };

    if (isSandboxed(SandboxFlag::DocumentDomain))
        return Exception { ExceptionCode::SecurityError, "Assignment is forbidden for sandboxed iframes."_s };

    Ref securityOrigin = this->securityOrigin();
    if (LegacySchemeRegistry::isDomainRelaxationForbiddenForURLScheme(securityOrigin->protocol()))
        return Exception { ExceptionCode::SecurityError };

    // FIXME: We should add logging indicating why a domain was not allowed.

    const String& effectiveDomain = domain();
    if (effectiveDomain.isEmpty())
        return Exception { ExceptionCode::SecurityError, "The document has a null effectiveDomain."_s };

    if (!securityOrigin->isMatchingRegistrableDomainSuffix(newDomain, settings().treatIPAddressAsDomain()))
        return Exception { ExceptionCode::SecurityError, "Attempted to use a non-registrable domain."_s };

    if (originAgentCluster())
        return { };

    securityOrigin->setDomainFromDOM(newDomain);
    return { };
}

void Document::overrideLastModified(const std::optional<WallTime>& lastModified)
{
    m_overrideLastModified = lastModified;
}

// http://www.whatwg.org/specs/web-apps/current-work/#dom-document-lastmodified
String Document::lastModified() const
{
    std::optional<WallTime> dateTime;
    if (m_overrideLastModified)
        dateTime = m_overrideLastModified;
    else if (loader())
        dateTime = loader()->response().lastModified();

    // FIXME: If this document came from the file system, the HTML specification tells
    // us to read the last modification date from the file system.
    if (!dateTime)
        dateTime = WallTime::now();

    auto ctime = dateTime.value().secondsSinceEpoch().secondsAs<time_t>();
    auto localDateTime = std::localtime(&ctime);
    return makeString(pad('0', 2, localDateTime->tm_mon + 1), '/',
        pad('0', 2, localDateTime->tm_mday), '/',
        pad('0', 4, 1900 + localDateTime->tm_year), ' ',
        pad('0', 2, localDateTime->tm_hour), ':',
        pad('0', 2, localDateTime->tm_min), ':',
        pad('0', 2, localDateTime->tm_sec));
}

void Document::setCookieURL(const URL& url)
{
    if (m_cookieURL == url)
        return;

    m_cookieURL = url;
    invalidateDOMCookieCache();
    updateCachedCookiesEnabled();
}

void Document::setFirstPartyForCookies(const URL& url)
{
    if (m_firstPartyForCookies == url)
        return;

    m_firstPartyForCookies = url;
    updateCachedCookiesEnabled();
}

void Document::updateCachedCookiesEnabled()
{
    RefPtr page = this->page();
    if (!page || !page->settings().cookieEnabled() || canAccessResource(ScriptExecutionContext::ResourceType::Cookies) == ScriptExecutionContext::HasResourceAccess::No) {
        setCachedCookiesEnabled(false);
        return;
    }

    page->cookieJar().remoteCookiesEnabled(*this, [weakDocument = GCWeak { *this }](bool enabled) mutable {
        if (auto* document = weakDocument.get())
            document->setCachedCookiesEnabled(enabled);
    });
}

void Document::setDecoder(RefPtr<TextResourceDecoder>&& decoder)
{
    m_decoder = WTF::move(decoder);
}

URL Document::baseURLForComplete(const URL& baseURLOverride) const
{
    return ((baseURLOverride.isEmpty() || baseURLOverride == aboutBlankURL()) && parentDocument()) ? parentDocument()->baseURL() : baseURLOverride;
}

// https://html.spec.whatwg.org/multipage/webappapis.html#encoding-parsing-a-url
URL Document::encodingParseURL(const String& url, const URL& baseURLOverride) const
{
    // See also CSS::completeURL().

    // Always return a null URL when passed a null string.
    // FIXME: Should we change the URL constructor to have this behavior?
    if (url.isNull())
        return URL();

    URL baseURL = baseURLForComplete(baseURLOverride);
    // Same logic as openFunc() in XMLDocumentParserLibxml2.cpp. Keep them in sync.
    RefPtr decoder = m_decoder;
    if (!decoder)
        return URL(baseURL, url.impl());
    return URL(baseURL, url.impl(), decoder->encodingForURLParsing());
}

// https://html.spec.whatwg.org/multipage/webappapis.html#encoding-parsing-a-url
URL Document::encodingParseURL(const String& url) const
{
    return encodingParseURL(url, m_baseURL);
}

// https://html.spec.whatwg.org/multipage/webappapis.html#parse-a-url
URL Document::parseURL(const String& url) const
{
    if (url.isNull())
        return URL();
    return URL(baseURLForComplete(m_baseURL), url.impl());
}

bool Document::shouldMaskURLForBindingsInternal(const URL& urlToMask) const
{
    // Don't mask the URL if it has the same protocol as the document.
    if (urlToMask.protocolIs(url().protocol()))
        return false;

    RefPtr page = this->page();
    if (!page) [[unlikely]]
        return false;

    auto& maskedURLSchemes = page->maskedURLSchemes();
    if (maskedURLSchemes.isEmpty())
        return false;

    return maskedURLSchemes.contains<StringViewHashTranslator>(urlToMask.protocol());
}

static StaticStringImpl maskedURLString { "webkit-masked-url://hidden/" };
StaticStringImpl& Document::maskedURLStringForBindings()
{
    return maskedURLString;
}

const URL& Document::maskedURLForBindings()
{
    // This function can be called from GC heap thread, thus we need to use StaticStringImpl as a source of URL.
    // StaticStringImpl is never converted to AtomString, and it is safe to be used in any threads.
    static NeverDestroyed<URL> url { &static_cast<StringImpl&>(maskedURLStringForBindings()) };
    ASSERT(url->string() == &static_cast<StringImpl&>(maskedURLStringForBindings()));
    return url;
}

void Document::setBackForwardCacheState(BackForwardCacheState state)
{
    if (m_backForwardCacheState == state)
        return;

    m_backForwardCacheState = state;

    RefPtr frameView = view();
    RefPtr page = this->page();

    switch (state) {
    case InBackForwardCache:
        if (frameView) {
            // FIXME: There is some scrolling related work that needs to happen whenever a page goes into the
            // back/forward cache and similar work that needs to occur when it comes out. This is where we do the work
            // that needs to happen when we enter, and the work that needs to happen when we exit is in
            // HistoryController::restoreScrollPositionAndViewState(). It can't be here because this function is
            // called too early on in the process of a page exiting the cache for that work to be possible in this
            // function. It would be nice if there was more symmetry here.
            // https://bugs.webkit.org/show_bug.cgi?id=98698
            frameView->cacheCurrentScrollState();
            if (page && m_frame->isMainFrame()) {
                frameView->resetScrollbarsAndClearContentsSize();
                if (RefPtr scrollingCoordinator = page->scrollingCoordinator())
                    scrollingCoordinator->clearAllNodes(m_frame->rootFrame().frameID());
            }
        }

#if ENABLE(POINTER_LOCK)
        exitPointerLock();
#endif

        styleScope().clearResolver();
        m_styleRecalcTimer.stop();

        clearSharedObjectPool();

        if (RefPtr idbConnectionProxy = m_idbConnectionProxy)
            idbConnectionProxy->setContextSuspended(*this, true);
        break;
    case NotInBackForwardCache:
        if (childNeedsStyleRecalc())
            scheduleStyleRecalc();
        if (RefPtr idbConnectionProxy = m_idbConnectionProxy)
            idbConnectionProxy->setContextSuspended(*this, false);
        break;
    case AboutToEnterBackForwardCache:
        if (m_deferredFetchRegistry)
            m_deferredFetchRegistry->documentIsAboutToEnterBackForwardCache();
        break;
    }
}

void Document::documentWillBecomeInactive()
{
    ASSERT_IMPLIES(renderView(), view());
    if (RefPtr frameView = view())
        frameView->setIsInWindow(false);
}

void Document::suspend(ReasonForSuspension reason)
{
    if (m_isSuspended)
        return;

    documentWillBecomeInactive();

    for (auto& weakElement : m_documentSuspensionCallbackElements) {
        if (auto* element = weakElement.get())
            element->prepareForDocumentSuspension();
    }

#if ENABLE(SPATIAL_PORTAL)
    for (auto controller : copyToVectorOf<WeakPtr<SpatialPortalController>>(m_spatialPortalControllers)) {
        if (CheckedPtr checkedController = controller.get())
            checkedController->prepareForDocumentSuspension();
    }
#endif

    if (auto viewTransition = m_activeViewTransition)
        viewTransition->skipTransition();

    if (RefPtr page = this->page())
        page->lockAllOverlayScrollbarsToHidden(true);

    if (CheckedPtr view = renderView()) {
        if (view->usesCompositing())
            protect(view->compositor())->cancelCompositingLayerUpdate();
    }

#if ENABLE(WEB_RTC)
    if (RefPtr rtcNetworkManager = m_rtcNetworkManager)
        rtcNetworkManager->unregisterMDNSNames();
#endif

    if (settings().serviceWorkersEnabled() && reason == ReasonForSuspension::BackForwardCache)
        setServiceWorkerConnection(nullptr);

    // A cached document is outside the frame tree, so afterprint would never reach it.
    if (reason == ReasonForSuspension::BackForwardCache) {
        stopCanvasRecordingsForPrinting();
        m_isInPrintEventCycle = false;
    }

    suspendScheduledTasks(reason);

    ASSERT(m_frame);
    protect(m_frame)->clearTimers();

    addVisualUpdatePreventedReason(VisualUpdatesPreventedReason::Suspension);

    if (RefPtr fontLoader = m_fontLoader.get())
        fontLoader->suspendFontLoading();

    m_isSuspended = true;
}

void Document::resume(ReasonForSuspension reason)
{
    if (!m_isSuspended)
        return;

    m_documentSuspensionCallbackElements.forEach([](Element& element) {
        element.resumeFromDocumentSuspension();
    });

#if ENABLE(SPATIAL_PORTAL)
    for (auto controller : copyToVectorOf<WeakPtr<SpatialPortalController>>(m_spatialPortalControllers)) {
        if (CheckedPtr checkedController = controller.get())
            checkedController->resumeFromDocumentSuspension();
    }
#endif

    if (CheckedPtr view = renderView())
        view->setIsInWindow(true);

    if (RefPtr page = this->page())
        page->lockAllOverlayScrollbarsToHidden(false);

    ASSERT(m_frame);

    if (m_timelinesController)
        m_timelinesController->resumeAnimations();

    resumeScheduledTasks(reason);

    removeVisualUpdatePreventedReasons(VisualUpdatesPreventedReason::Suspension);

    if (RefPtr fontLoader = m_fontLoader.get())
        fontLoader->resumeFontLoading();

    m_isSuspended = false;

    if (settings().serviceWorkersEnabled() && reason == ReasonForSuspension::BackForwardCache)
        setServiceWorkerConnection(ServiceWorkerProvider::singleton().serviceWorkerConnection());

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    if (reason == ReasonForSuspension::BackForwardCache) {
        if (RefPtr immersive = immersiveIfExists())
            immersive->didResumeFromBackForwardCache();
    }
#endif
}

void Document::registerForDocumentSuspensionCallbacks(Element& element)
{
    m_documentSuspensionCallbackElements.add(element);
}

void Document::unregisterForDocumentSuspensionCallbacks(Element& element)
{
    m_documentSuspensionCallbackElements.remove(element);
}

#if ENABLE(SPATIAL_PORTAL)
void Document::registerSpatialPortalController(SpatialPortalController& controller)
{
    m_spatialPortalControllers.add(controller);
}

void Document::unregisterSpatialPortalController(SpatialPortalController& controller)
{
    m_spatialPortalControllers.remove(controller);
}
#endif

bool Document::requiresUserGestureForAudioPlayback() const
{
    if (auto* loader = this->loader()) {
        // If an audio playback policy was set during navigation, use it. If not, use the global settings.
        AutoplayPolicy policy = loader->autoplayPolicy();
        if (policy != AutoplayPolicy::Default)
            return policy == AutoplayPolicy::AllowWithoutSound || policy == AutoplayPolicy::Deny;
    }

    return settings().requiresUserGestureForAudioPlayback();
}

bool Document::requiresUserGestureForVideoPlayback() const
{
    if (auto* loader = this->loader()) {
        // If a video playback policy was set during navigation, use it. If not, use the global settings.
        AutoplayPolicy policy = loader->autoplayPolicy();
        if (policy != AutoplayPolicy::Default)
            return policy == AutoplayPolicy::Deny;
    }

    return settings().requiresUserGestureForVideoPlayback();
}

bool Document::mediaDataLoadsAutomatically() const
{
    if (auto* loader = this->loader()) {
        AutoplayPolicy policy = loader->autoplayPolicy();
        if (policy != AutoplayPolicy::Default)
            return policy != AutoplayPolicy::Deny;
    }

    return settings().mediaDataLoadsAutomatically();
}

void Document::storageBlockingStateDidChange()
{
    setStorageBlockingPolicy(settings().storageBlockingPolicy());
}

// Used only by WebKitLegacy.
void Document::privateBrowsingStateDidChange(PAL::SessionID sessionID)
{
    if (m_logger)
        m_logger->setEnabled(this, isAlwaysOnLoggingAllowed());

#if ENABLE(VIDEO)
    forEachMediaElement([sessionID] (HTMLMediaElement& element) {
        element.privateBrowsingStateDidChange(sessionID);
    });
#else
    UNUSED_PARAM(sessionID);
#endif
}

#if ENABLE(VIDEO)

void Document::registerForCaptionPreferencesChangedCallbacks(HTMLMediaElement& element)
{
    if (RefPtr page = this->page())
        protect(page->group().ensureCaptionPreferences())->setInterestedInCaptionPreferenceChanges();

    m_captionPreferencesChangedElements.add(element);
}

void Document::unregisterForCaptionPreferencesChangedCallbacks(HTMLMediaElement& element)
{
    m_captionPreferencesChangedElements.remove(element);
}

void Document::captionPreferencesChanged()
{
    m_captionPreferencesChangedElements.forEach([](HTMLMediaElement& element) {
        element.captionPreferencesChanged();
    });
}

void Document::setMediaElementShowingTextTrack(const HTMLMediaElement& element)
{
    m_mediaElementShowingTextTrack = element;
}

void Document::clearMediaElementShowingTextTrack()
{
    m_mediaElementShowingTextTrack = nullptr;
}

void Document::updateTextTrackRepresentationImageIfNeeded()
{
    if (auto* mediaElement = m_mediaElementShowingTextTrack.get())
        mediaElement->updateTextTrackRepresentationImageIfNeeded();
}

void Document::shouldSuppressHDRDidChange()
{
    forEachMediaElement([](HTMLMediaElement& element) {
        element.shouldSuppressHDRDidChange();
    });
}

#endif // ENABLE(VIDEO)

void Document::setShouldCreateRenderers(bool f)
{
    m_createRenderers = f;
}

// Support for Javascript execCommand, and related methods

static Editor::Command command(Document* document, const String& commandName, bool userInterface = false)
{

    document->updateStyleIfNeeded();

    RefPtr frame = document->frame();

    if (!frame || frame->document() != document)
        return Editor::Command();

    return protect(frame->editor())->command(commandName,
        userInterface ? EditorCommandSource::DOMWithUserInterface : EditorCommandSource::DOM);
}

ExceptionOr<bool> Document::execCommand(const String& commandName, bool userInterface, const Variant<String, Ref<TrustedHTML>>& value)
{
    if (!isHTMLDocument() && !isXHTMLDocument()) [[unlikely]]
        return Exception { ExceptionCode::InvalidStateError, "execCommand is only supported on HTML documents."_s };

    auto stringValueHolder = WTF::switchOn(value,
        [&commandName, this](const String& str) -> ExceptionOr<String> {
            if (!equalIgnoringASCIICase(commandName, "insertHTML"_s))
                return String(str);
            return trustedTypeCompliantString(TrustedType::TrustedHTML, contextDocument(), str, "Document execCommand"_s);
        },
        [](const Ref<TrustedHTML>& trustedHtml) -> ExceptionOr<String> {
            return trustedHtml->toString();
        }
    );

    if (stringValueHolder.hasException())
        return stringValueHolder.releaseException();

    EventQueueScope eventQueueScope;
    return command(this, commandName, userInterface).execute(stringValueHolder.releaseReturnValue());
}

ExceptionOr<bool> Document::queryCommandEnabled(const String& commandName)
{
    if (!isHTMLDocument() && !isXHTMLDocument()) [[unlikely]]
        return Exception { ExceptionCode::InvalidStateError, "queryCommandEnabled is only supported on HTML documents."_s };
    return command(this, commandName).isEnabled();
}

ExceptionOr<bool> Document::queryCommandIndeterm(const String& commandName)
{
    if (!isHTMLDocument() && !isXHTMLDocument()) [[unlikely]]
        return Exception { ExceptionCode::InvalidStateError, "queryCommandIndeterm is only supported on HTML documents."_s };
    return command(this, commandName).state() == TriState::Indeterminate;
}

ExceptionOr<bool> Document::queryCommandState(const String& commandName)
{
    if (!isHTMLDocument() && !isXHTMLDocument()) [[unlikely]]
        return Exception { ExceptionCode::InvalidStateError, "queryCommandState is only supported on HTML documents."_s };
    return command(this, commandName).state() == TriState::True;
}

ExceptionOr<bool> Document::queryCommandSupported(const String& commandName)
{
    if (!isHTMLDocument() && !isXHTMLDocument()) [[unlikely]]
        return Exception { ExceptionCode::InvalidStateError, "queryCommandSupported is only supported on HTML documents."_s };
    return command(this, commandName).isSupported();
}

ExceptionOr<String> Document::queryCommandValue(const String& commandName)
{
    if (!isHTMLDocument() && !isXHTMLDocument()) [[unlikely]]
        return Exception { ExceptionCode::InvalidStateError, "queryCommandValue is only supported on HTML documents."_s };
    return command(this, commandName).value();
}

void Document::pushCurrentScript(Element* newCurrentScript)
{
    m_currentScriptIsNullStack.append(!newCurrentScript);
    if (newCurrentScript)
        m_currentScriptStack.append(*this, *newCurrentScript);
}

void Document::popCurrentScript()
{
    ASSERT(!m_currentScriptIsNullStack.isEmpty());
    if (!m_currentScriptIsNullStack.takeLast()) {
        ASSERT(!m_currentScriptStack.isEmpty());
        m_currentScriptStack.removeAt(*this, m_currentScriptStack.size() - 1);
    }
}

bool Document::shouldDeferAsynchronousScriptsUntilParsingFinishes() const
{
    if (quirks().shouldBypassAsyncScriptDeferring())
        return false;

    return parsing() && !(view() && view()->hasEverPainted());
}

#if ENABLE(XSLT)

void Document::scheduleToApplyXSLTransforms()
{
    ASSERT(settings().isXSLTEnabled());

    m_hasPendingXSLTransforms = true;
    if (!m_applyPendingXSLTransformsTimer.isActive())
        m_applyPendingXSLTransformsTimer.startOneShot(0_s);
}

void Document::applyPendingXSLTransformsNowIfScheduled()
{
    if (!m_hasPendingXSLTransforms)
        return;
    m_applyPendingXSLTransformsTimer.stop();
    applyPendingXSLTransformsTimerFired();
}

void Document::logXSLTDeprecationWarningIfNeeded()
{
    if (m_hasLoggedXSLTDeprecationWarning)
        return;
    m_hasLoggedXSLTDeprecationWarning = true;
    addConsoleMessage(MessageSource::XML, MessageLevel::Warning, "XSLT is deprecated and will be removed in a future version of WebKit."_s);
}

void Document::applyPendingXSLTransformsTimerFired()
{
    ASSERT(settings().isXSLTEnabled());

    if (parsing())
        return;

    m_hasPendingXSLTransforms = false;
    RELEASE_ASSERT(ScriptDisallowedScope::InMainThread::isScriptAllowed());
    for (auto* processingInstruction : styleScope().collectXSLTransforms()) {
        ASSERT(processingInstruction->isXSL());

        // Don't apply XSL transforms to already transformed documents -- <rdar://problem/4132806>
        if (transformSourceDocument() || !processingInstruction->sheet())
            return;

        // Don't attempt to compile a stylesheet whose import chain is still loading.
        // Compiling a partially-loaded tree can cause libxslt to free imported docs
        // that WebKit still references, leading to use-after-free.
        if (protect(processingInstruction->sheet())->isLoading())
            continue;

        // If the Document has already been detached from the frame, or the frame is currently in the process of
        // changing to a new document, don't attempt to create a new Document from the XSLT.
        if (!frame() || frame()->documentIsBeingReplaced())
            return;

        logXSLTDeprecationWarningIfNeeded();

        auto& processor = XSLTProcessor::create();
        processor.setXSLStyleSheet(downcast<XSLStyleSheet>(processingInstruction->sheet()));
        String resultMIMEType;
        String newSource;
        String resultEncoding;
        if (!processor.transformToString(*this, resultMIMEType, newSource, resultEncoding))
            continue;
        // FIXME: If the transform failed we should probably report an error (like Mozilla does).
        processor.createDocumentFromSource(newSource, resultEncoding, resultMIMEType, this, protect(frame()).get());
    }
}

void Document::setTransformSource(std::unique_ptr<TransformSource> source)
{
    m_transformSource = WTF::move(source);
}

#endif

void Document::logXMLExternalEntityDeprecationWarningIfNeeded()
{
    // Documents created by DOMParser and XMLHttpRequest have no frame, and addConsoleMessage
    // silently drops messages in that case, so report on the context document instead. Throttling
    // on the target document also keeps repeated DOMParser parses from logging more than once.
    auto& document = contextDocument();
    if (document.m_hasLoggedXMLExternalEntityDeprecationWarning)
        return;
    document.m_hasLoggedXMLExternalEntityDeprecationWarning = true;
    document.addConsoleMessage(MessageSource::XML, MessageLevel::Warning, "XML external entities are deprecated and will be removed in a future version of WebKit."_s);
}

String Document::designMode() const
{
    return inDesignMode() ? onAtom() : offAtom();
}

void Document::setDesignMode(const String& value)
{
    DesignMode mode = equalLettersIgnoringASCIICase(value, "on"_s) ? DesignMode::On : DesignMode::Off;
    m_designMode = mode;
    scheduleFullStyleRebuild();
    if (CheckedPtr cache = existingAXObjectCache())
        cache->handlePageEditibilityChanged(*this);
}

Document* Document::parentDocument() const
{
    if (!m_frame)
        return nullptr;
    auto* parent = dynamicDowncast<LocalFrame>(m_frame->tree().parent());
    if (!parent)
        return nullptr;
    return parent->document();
}

Document* Document::mainFrameDocument() const
{
    if (settings().siteIsolationEnabled()) {
        if (RefPtr localMainFrame = this->localMainFrame())
            return localMainFrame->document();
        return nullptr;
    }

    // FIXME: This special-casing avoids incorrectly determined top documents during the process
    // of AXObjectCache teardown or notification posting for cached or being-destroyed documents.
    if (backForwardCacheState() == NotInBackForwardCache && renderTreeState() != RenderTreeState::BeingDestroyed) {
        Document* localMainDocument = nullptr;
        if (RefPtr localMainFrame = this->localMainFrame())
            localMainDocument = localMainFrame->document();
        return localMainDocument ? localMainDocument : const_cast<Document*>(this);
    }

    Document* document = const_cast<Document*>(this);
    while (HTMLFrameOwnerElement* element = document->ownerElement())
        document = &element->document();
    return document;
}

bool Document::isTopLevelMediaDocument() const
{
    if (!frame())
        return false;

    return isMediaDocument() && frame()->isMainFrame();
}

Document* Document::sameOriginTopLevelTraversable() const
{
    if (!m_frame)
        return nullptr;

    RefPtr<Frame> topLevelAncestorFrame = m_frame;
    for (Ref ancestor : ancestorFrames(*m_frame))
        topLevelAncestorFrame = ancestor.ptr();

    RefPtr localTopAncestor = dynamicDowncast<LocalFrame>(topLevelAncestorFrame);
    if (!localTopAncestor)
        return nullptr;

    auto* document = localTopAncestor->document();
    if (!document)
        return nullptr;

    return protect(document->securityOrigin())->isSameOriginDomain(protect(securityOrigin())) ? document : nullptr;
}

bool Document::printing() const
{
    if (auto* frame = m_frame.get())
        return frame->isPrinting();
    return false;
}

RefPtr<LocalFrame> Document::localMainFrame() const
{
    if (auto* page = this->page())
        return page->localMainFrame();
    return nullptr;
}

RefPtr<LocalFrame> Document::rootFrame() const
{
    return m_frame ? &m_frame->rootFrame() : nullptr;
}

ScriptRunner& Document::ensureScriptRunner()
{
    lazyInitialize(m_scriptRunner, makeUniqueWithoutRefCountedCheck<ScriptRunner>(*this));
    return *m_scriptRunner;
}

ScriptModuleLoader& Document::ensureModuleLoader()
{
    ASSERT(!m_moduleLoader);
    m_moduleLoader = makeUnique<ScriptModuleLoader>(*this, ScriptModuleLoader::OwnerType::Document);
    return *m_moduleLoader;
}

ExceptionOr<Attr&> Document::createAttribute(const AtomString& localName)
{
    if (!NameValidation::isValidAttributeName(localName))
        return Exception { ExceptionCode::InvalidCharacterError, makeString("Invalid attribute name: '"_s, localName, '\'') };
    return Attr::create(*this, QualifiedName { nullAtom(), isHTMLDocument() ? localName.convertToASCIILowercase() : localName, nullAtom() }, emptyAtom());
}

ExceptionOr<Attr&> Document::createAttributeNS(const AtomString& namespaceURI, const AtomString& qualifiedName, bool shouldIgnoreNamespaceChecks)
{
    auto parseResult = NameValidation::parseQualifiedAttributeName(namespaceURI, qualifiedName);
    if (parseResult.hasException())
        return parseResult.releaseException();
    QualifiedName parsedName { parseResult.releaseReturnValue() };
    if (!shouldIgnoreNamespaceChecks && !NameValidation::hasValidNamespaceForAttributes(parsedName))
        return Exception { ExceptionCode::NamespaceError };
    return Attr::create(*this, parsedName, emptyAtom());
}

SVGDocumentExtensions& Document::svgExtensions()
{
    if (!m_svgExtensions)
        lazyInitialize(m_svgExtensions, makeUnique<SVGDocumentExtensions>(*this));
    return *m_svgExtensions;
}

bool Document::hasSVGRootNode() const
{
    return documentElement() && documentElement()->hasTagName(SVGNames::svgTag);
}

#if HAVE(SUPPORT_HDR_DISPLAY)

void Document::setHasHDRContent()
{
    if (m_hasHDRContent)
        return;

    m_hasHDRContent = true;

    if (auto* ownerElement = this->ownerElement())
        ownerElement->contentFrameCompositingChanged();
}

bool Document::drawsHDRContent() const
{
    if (!(settings().supportHDRDisplayEnabled() || settings().canvasColorTypeEnabled()))
        return false;

    if (!hasHDRContent())
        return false;

    if (RefPtr frameView = view())
        return screenSupportsHighDynamicRange(frameView.get());

    return false;
}
#endif

template <CollectionType collectionType>
HTMLCollection& Document::ensureCachedCollection()
{
    return ensureRareData().ensureNodeLists().addCachedCollection<GenericCachedHTMLCollection<collectionType>>(*this);
}

HTMLCollection& Document::images()
{
    return ensureCachedCollection<CollectionType::DocImages>();
}

HTMLCollection& Document::applets()
{
    return ensureRareData().ensureNodeLists().addCachedCollection<EmptyHTMLCollection>(*this);
}

HTMLCollection& Document::embeds()
{
    return ensureCachedCollection<CollectionType::DocEmbeds>();
}

HTMLCollection& Document::scripts()
{
    return ensureCachedCollection<CollectionType::DocScripts>();
}

HTMLCollection& Document::links()
{
    return ensureCachedCollection<CollectionType::DocLinks>();
}

HTMLCollection& Document::forms()
{
    return ensureCachedCollection<CollectionType::DocForms>();
}

HTMLCollection& Document::anchors()
{
    return ensureCachedCollection<CollectionType::DocAnchors>();
}

HTMLAllCollection& Document::all()
{
    return ensureRareData().ensureNodeLists().addCachedCollection<HTMLAllCollection>(*this);
}

HTMLCollection& Document::allFilteredByName(const AtomString& name)
{
    return ensureRareData().ensureNodeLists().addCachedCollection<HTMLAllNamedSubCollection>(*this, name);
}

HTMLCollection& Document::windowNamedItems(const AtomString& name)
{
    return ensureRareData().ensureNodeLists().addCachedCollection<WindowNameCollection>(*this, name);
}

HTMLCollection& Document::documentNamedItems(const AtomString& name)
{
    return ensureRareData().ensureNodeLists().addCachedCollection<DocumentNameCollection>(*this, name);
}

NodeList& Document::getElementsByName(const AtomString& elementName)
{
    return ensureRareData().ensureNodeLists().addCacheWithAtomName<NameNodeList>(*this, elementName);
}

void Document::queueCompressionDictionaryLoad(Function<void()>&& load)
{
    if (!m_loadEventFinished) {
        m_pendingCompressionDictionaryLoads.append(WTF::move(load));
        return;
    }
    queueTask(TaskSource::Networking, WTF::move(load));
}

// Dictionary fetches must not compete with the page's critical-path loads, so they are held back
// until the load event has been dispatched: those from <link> elements, and those named by this
// document's own Link headers, which are only looked at for dictionaries here.
void Document::flushPendingCompressionDictionaryLoads()
{
    ASSERT(m_loadEventFinished);

    if (!settings().compressionDictionaryEnabled())
        return;

    if (RefPtr documentLoader = loader()) {
        auto linkHeader = documentLoader->response().httpHeaderField(HTTPHeaderName::Link);
        if (!linkHeader.isEmpty()) {
            m_pendingCompressionDictionaryLoads.append([document = GCPersistent { this }, linkHeader = WTF::move(linkHeader)] {
                LinkLoader::loadCompressionDictionariesFromHeader(linkHeader, document->url(), *document);
            });
        }
    }

    for (auto& load : std::exchange(m_pendingCompressionDictionaryLoads, { }))
        queueTask(TaskSource::Networking, WTF::move(load));
}

void Document::finishedParsing()
{
    ASSERT(!scriptableDocumentParser() || !m_parser->isParsing());
    ASSERT(!scriptableDocumentParser() || m_readyState != ReadyState::Loading);
    setParsing(false);


    // Covers documents that never called processViewport at all, which have therefore not opted in.
    // Runs before deferred scripts and DOMContentLoaded so script does not observe the change.
    updateSafeAreaInsetOptIn();

    if (RefPtr scriptRunner = m_scriptRunner.get())
        scriptRunner->documentFinishedParsing();

    if (!m_eventTiming.domContentLoadedEventStart) {
        auto now = MonotonicTime::now();
        m_eventTiming.domContentLoadedEventStart = now;
        if (auto* eventTiming = documentEventTimingFromNavigationTiming())
            eventTiming->domContentLoadedEventStart = now;
        WTFEmitSignpost(this, NavigationAndPaintTiming, "domContentLoadedEventBegin");
    }

    // FIXME: Schedule a task to fire DOMContentLoaded event instead. See webkit.org/b/82931
    RefPtr documentLoader = loader();
    bool isInMiddleOfInitializingIframe = documentLoader && documentLoader->isInFinishedLoadingOfEmptyDocument();
    if (hasBrowsingContext() && !isInMiddleOfInitializingIframe)
        performMicrotaskCheckpoint();

    dispatchEvent(Event::create(eventNames().DOMContentLoadedEvent, Event::CanBubble::Yes, Event::IsCancelable::No));

    if (!m_eventTiming.domContentLoadedEventEnd) {
        auto now = MonotonicTime::now();
        m_eventTiming.domContentLoadedEventEnd = now;
        if (auto* eventTiming = documentEventTimingFromNavigationTiming())
            eventTiming->domContentLoadedEventEnd = now;
        WTFEmitSignpost(this, NavigationAndPaintTiming, "domContentLoadedEventEnd");
    }

    if (RefPtr frame = this->frame()) {
#if ENABLE(XSLT)
        applyPendingXSLTransformsNowIfScheduled();
#endif

        // FrameLoader::finishedParsing() might end up calling Document::implicitClose() if all
        // resource loads are complete. HTMLObjectElements can start loading their resources from
        // post attach callbacks triggered by resolveStyle(). This means if we parse out an <object>
        // tag and then reach the end of the document without updating styles, we might not have yet
        // started the resource load and might fire the window load event too early. To avoid this
        // we force the styles to be up to date before calling FrameLoader::finishedParsing().
        // See https://bugs.webkit.org/show_bug.cgi?id=36864 starting around comment 35.
        updateStyleIfNeeded();

        frame->loader().finishedParsing();
        InspectorInstrumentation::domContentLoadedEventFired(*frame);
    }

    // Schedule dropping of the DocumentSharedObjectPool. We keep it alive for a while after parsing finishes
    // so that dynamically inserted content can also benefit from sharing optimizations.
    // Note that we don't refresh the timer on pool access since that could lead to huge caches being kept
    // alive indefinitely by something innocuous like JS setting .innerHTML repeatedly on a timer.
    static const Seconds timeToKeepSharedObjectPoolAliveAfterParsingFinished { 10_s };
    m_sharedObjectPoolClearTimer.startOneShot(timeToKeepSharedObjectPoolAliveAfterParsingFinished);

    // Parser should have picked up all speculative preloads by now
    if (m_cachedResourceLoader)
        m_cachedResourceLoader->clearPreloads(CachedResourceLoader::ClearPreloadsMode::ClearSpeculativePreloads);

    if (settings().serviceWorkersEnabled()) {
        // Stop queuing service worker client messages now that the DOMContentLoaded event has been fired.
        if (RefPtr serviceWorkerContainer = this->serviceWorkerContainer())
            serviceWorkerContainer->startMessages();
    }

#if ENABLE(APP_HIGHLIGHTS)
    if (auto* appHighlightStorage = appHighlightStorageIfExists())
        appHighlightStorage->restoreUnrestoredAppHighlights();
#endif
}

void Document::clearSharedObjectPool()
{
    m_sharedObjectPool = nullptr;
    m_sharedObjectPoolClearTimer.stop();
}

#if ENABLE(TELEPHONE_NUMBER_DETECTION)

// FIXME: Find a better place for this code.

bool Document::isTelephoneNumberParsingEnabled() const
{
    return settings().telephoneNumberParsingEnabled() && m_isTelephoneNumberParsingAllowed;
}

#endif

String Document::originIdentifierForPasteboard() const
{
    ASSERT(m_constructionDidFinish);
    auto origin = protect(securityOrigin())->toString();
    if (origin != "null"_s)
        return origin;
    if (!m_uniqueIdentifier)
        m_uniqueIdentifier = makeString("null:"_s, WTF::UUID::createVersion4Weak());
    return m_uniqueIdentifier;
}

ExceptionOr<Ref<XPathExpression>> Document::createExpression(const String& expression, RefPtr<XPathNSResolver>&& resolver)
{
    if (!m_xpathEvaluator)
        lazyInitialize(m_xpathEvaluator, XPathEvaluator::create());
    return m_xpathEvaluator->createExpression(expression, WTF::move(resolver));
}

Ref<XPathNSResolver> Document::createNSResolver(Node& nodeResolver)
{
    if (!m_xpathEvaluator)
        lazyInitialize(m_xpathEvaluator, XPathEvaluator::create());
    return m_xpathEvaluator->createNSResolver(nodeResolver);
}

ExceptionOr<XPathResult&> Document::evaluate(const String& expression, Node& contextNode, RefPtr<XPathNSResolver>&& resolver, unsigned short type, XPathResult* result)
{
    if (!m_xpathEvaluator)
        lazyInitialize(m_xpathEvaluator, XPathEvaluator::create());
    return m_xpathEvaluator->evaluate(expression, contextNode, WTF::move(resolver), type, result);
}

void Document::initSecurityContext(RefPtr<SecurityOriginPolicy>&& securityOriginPolicy)
{
    if (haveInitializedSecurityOrigin()) {
        ASSERT(SecurityContext::securityOrigin());
        return;
    }

    if (!m_frame) {
        // Without a browsing context, the origin comes from the document's creator, if it has one.
        ASSERT(m_cookieURL.isNull());
        setSecurityOriginPolicyAndEmptyContentSecurityPolicy(WTF::move(securityOriginPolicy));
        return;
    }

    // In the common case, create the security context from the currently
    // loading URL with a fresh content security policy.
    setCookieURL(m_url);

    // Flags from CSP will be added when the response is received, but should not be carried over to the frame's next document.
    enforceSandboxFlags(m_frame->sandboxFlagsFromSandboxAttributeNotCSP());

    setReferrerPolicy(m_frame->effectiveReferrerPolicy());

    if (shouldEnforceContentDispositionAttachmentSandbox())
        applyContentDispositionAttachmentSandbox();

    RefPtr documentLoader = m_frame->loader().documentLoader();
    bool isOpaqueResponse = documentLoader && documentLoader->response().tainting() == ResourceResponse::Tainting::Opaque;

    // FIXME: Only ContentFilter's blocked page has an opaque response. Give it an opaque origin some other way, so that determineOrigin() alone decides.
    setSecurityOriginPolicy(SecurityOriginPolicy::create(isOpaqueResponse ? SecurityOrigin::createOpaque() : SecurityPolicy::determineOrigin(m_url, sandboxFlags(), nullptr)));
    setContentSecurityPolicy(makeUnique<ContentSecurityPolicy>(URL { m_url }, *this));

    String overrideContentSecurityPolicy = protect(m_frame->loader().client())->overrideContentSecurityPolicy();
    if (!overrideContentSecurityPolicy.isNull())
        protect(contentSecurityPolicy())->didReceiveHeader(overrideContentSecurityPolicy, ContentSecurityPolicyHeaderType::Enforce, ContentSecurityPolicy::PolicyFrom::API, referrer(), documentLoader ? documentLoader->response().httpStatusCode() : 0);

#if USE(QUICK_LOOK)
    if (shouldEnforceQuickLookSandbox())
        applyQuickLookSandbox();
#endif

    if (shouldEnforceHTTP09Sandbox()) {
        auto message = makeString("Sandboxing '"_s, m_url.url().stringCenterEllipsizedToLength(), "' because it is using HTTP/0.9."_s);
        addConsoleMessage(MessageSource::Security, MessageLevel::Error, message);
        enforceSandboxFlags({ SandboxFlag::Scripts, SandboxFlag::Plugins });
    }

    if (settings().needsStorageAccessFromFileURLsQuirk())
        securityOrigin().grantStorageAccessFromFileURLsQuirk();
    if (!settings().webSecurityEnabled()) {
        // Web security is turned off. We should let this document access every other document. This is used primary by testing
        // harnesses for web sites.
        securityOrigin().grantUniversalAccess();
    } else if (securityOrigin().isLocal()) {
        if (settings().allowUniversalAccessFromFileURLs() || protect(m_frame->loader().client())->shouldForceUniversalAccessFromLocalURL(m_url)) {
            // Some clients want local URLs to have universal access, but that setting is dangerous for other clients.
            securityOrigin().grantUniversalAccess();
        } else if (!settings().allowFileAccessFromFileURLs()) {
            // Some clients want local URLs to have even tighter restrictions by default, and not be able to access other local files.
            // FIXME 81578: The naming of this is confusing. Files with restricted access to other local files
            // still can have other privileges that can be remembered, thereby not making them opaque origins.
            securityOrigin().setEnforcesFilePathSeparation();
        }
    }

    auto* parentDocument = ownerElement() ? &ownerElement()->document() : nullptr;
    if (parentDocument && protect(m_frame->loader())->shouldTreatURLAsSrcdocDocument(url()))
        m_isSrcdocDocument = true;

    m_isSecureContext = computeIsSecureContext();

    if (!SecurityPolicy::shouldInheritSecurityOriginFromOwner(m_url))
        return;

    // If we do not obtain a meaningful origin from the URL, then we try to
    // find one via the frame hierarchy.
    RefPtr parentFrame = m_frame->tree().parent();
    RefPtr openerFrame = dynamicDowncast<LocalFrame>(m_frame->opener());

    RefPtr ownerFrame = dynamicDowncast<LocalFrame>(parentFrame.get());
    if (!ownerFrame)
        ownerFrame = openerFrame;

    if (!ownerFrame) {
        didFailToInitializeSecurityOrigin();
        return;
    }

    auto* ownerDocument = ownerFrame->document();
    m_aboutBaseURL = ownerDocument->baseURL();
    updateBaseURL();

    CheckedPtr contentSecurityPolicy = this->contentSecurityPolicy();
    contentSecurityPolicy->copyStateFrom(protect(ownerDocument->contentSecurityPolicy()).get());
    contentSecurityPolicy->updateSourceSelf(protect(ownerDocument->securityOrigin()));

    setCrossOriginEmbedderPolicy(ownerDocument->crossOriginEmbedderPolicy());
    setDocumentIsolationPolicy(ownerDocument->documentIsolationPolicy());
    setIsOriginKeyed(ownerDocument->isOriginKeyed());
    m_isSecureContext = ownerDocument->m_isSecureContext;
    setAgentClusterIdentifier(ownerDocument->agentClusterIdentifier());

    // https://html.spec.whatwg.org/multipage/browsers.html#creating-a-new-browsing-context (Step 12)
    // If creator is non-null and creator's origin is same origin with creator's relevant settings object's top-level origin, then set coop
    // to creator's browsing context's top-level browsing context's active document's cross-origin opener policy.
    auto* openerDocument = openerFrame ? openerFrame->document() : nullptr;
    if (m_frame->isMainFrame() && openerDocument && openerDocument->isSameOriginAsTopDocument())
        setCrossOriginOpenerPolicy(openerDocument->crossOriginOpenerPolicy());

    // Per <http://www.w3.org/TR/upgrade-insecure-requests/>, new browsing contexts must inherit from an
    // ongoing set of upgraded requests. When opening a new browsing context, we need to capture its
    // existing upgrade request. Nested browsing contexts are handled during DocumentWriter::begin.
    if (openerDocument)
        contentSecurityPolicy->inheritInsecureNavigationRequestsToUpgradeFromOpener(*protect(openerDocument->contentSecurityPolicy()));

    if (isSandboxed(SandboxFlag::Origin)) {
        // If we're supposed to inherit our security origin from our owner,
        // but we're also sandboxed, the only thing we inherit is the ability
        // to load local resources. This lets about:blank iframes in file://
        // URL documents load images and other resources from the file system.
        if (ownerDocument->securityOrigin().canLoadLocalResources())
            securityOrigin().grantLoadLocalResources();
        return;
    }

    setCookieURL(ownerDocument->cookieURL());
    // We alias the SecurityOrigins to match Firefox, see Bug 15313
    // https://bugs.webkit.org/show_bug.cgi?id=15313
    setSecurityOriginPolicy(SecurityOriginPolicy::create(SecurityPolicy::determineOrigin(m_url, sandboxFlags(), protect(ownerDocument->securityOrigin()).ptr())));
}

void Document::initContentSecurityPolicy()
{
    if (!m_frame)
        return;
    ASSERT(m_frame->document() != this);
    RefPtr parentOrProvisionalParent = m_frame->tree().parent();
    if (!parentOrProvisionalParent)
        parentOrProvisionalParent = protect(m_frame->loader().client())->provisionalParentFrame();
    RefPtr parentFrame = dynamicDowncast<LocalFrame>(parentOrProvisionalParent);
    if (parentFrame)
        protect(contentSecurityPolicy())->copyUpgradeInsecureRequestStateFrom(*protect(parentFrame->document()->contentSecurityPolicy()));
    else if (parentOrProvisionalParent) {
        Ref syncData = parentOrProvisionalParent->frameTreeSyncData();
        bool parentUpgradesInsecureRequests = syncData->frameDocumentSecurityPolicy && syncData->frameDocumentSecurityPolicy->hasUpgradeInsecureRequests;
        protect(contentSecurityPolicy())->inheritUpgradeInsecureRequestStateFromParent(parentUpgradesInsecureRequests, syncData->frameInsecureNavigationRequestsToUpgrade);
    }

    // FIXME: Remove this special plugin document logic. We are stricter than the CSP 3 spec. with regards to plugins: we prefer to
    // inherit the full policy unless the plugin document is opened in a new window. The CSP 3 spec. implies that only plugin documents
    // delivered with a local scheme (e.g. blob, file, data) should inherit a policy.
    if (!isPluginDocument())
        return;
    RefPtr openerFrame = dynamicDowncast<LocalFrame>(m_frame->opener());
    auto* openerDocument = openerFrame ? openerFrame->document() : nullptr;
    bool shouldInhert = parentFrame || (openerDocument && protect(openerDocument->securityOrigin())->isSameOriginDomain(protect(securityOrigin())));
    if (!shouldInhert)
        return;
    setContentSecurityPolicy(makeUnique<ContentSecurityPolicy>(URL { m_url }, *this));
    if (openerDocument)
        protect(contentSecurityPolicy())->createPolicyForPluginDocumentFrom(*protect(openerDocument->contentSecurityPolicy()));
    else
        protect(contentSecurityPolicy())->copyStateFrom(protect(parentFrame->document()->contentSecurityPolicy()).get());
}

void Document::inheritPolicyContainerFrom(const PolicyContainer& policyContainer)
{
    ASSERT(!m_frame || m_frame->document() != this);
    setContentSecurityPolicy(makeUnique<ContentSecurityPolicy>(URL { m_url }, *this));
    SecurityContext::inheritPolicyContainerFrom(policyContainer);
}

// https://html.spec.whatwg.org/#the-rules-for-choosing-a-browsing-context-given-a-browsing-context-name (Step 8.2)
bool Document::shouldForceNoOpenerBasedOnCOOP() const
{
    if (!settings().crossOriginOpenerPolicyEnabled())
        return false;

    auto coopValue = crossOriginOpenerPolicy().value;

    return (coopValue == CrossOriginOpenerPolicyValue::SameOrigin || coopValue == CrossOriginOpenerPolicyValue::SameOriginPlusCOEP) && !isSameOriginAsTopDocument();
}

bool Document::isContextThread() const
{
    return isMainThread();
}

// https://w3c.github.io/webappsec-secure-contexts/#is-settings-object-contextually-secure step 5.3 and 5.4
static inline bool isDocumentSecure(const Document& document)
{
    if (document.isSandboxed(SandboxFlag::Origin))
        return isURLPotentiallyTrustworthy(document.url());
    return protect(document.securityOrigin())->isPotentiallyTrustworthy();
}

void Document::setLoadSourceOriginOverrideForTesting(RefPtr<SecurityOrigin>&& origin)
{
    m_loadSourceOriginOverrideForTesting = WTF::move(origin);
}

// https://w3c.github.io/webappsec-secure-contexts/#is-settings-object-contextually-secure
bool Document::computeIsSecureContext() const
{
    // A provisional frame is not in the frame tree yet.
    RefPtr parentFrame = m_frame->tree().parent();
    if (!parentFrame)
        parentFrame = protect(m_frame->loader().client())->provisionalParentFrame();
    if (!parentFrame)
        return !url().protocolIsData() && isDocumentSecure(*this);

    auto parentSecurityPolicy = parentFrame->frameDocumentSecurityPolicy();
    if (!parentSecurityPolicy || parentSecurityPolicy->isSecureContext == IsSecureContext::No)
        return false;

    if (url().protocolIsData())
        return true;

    return isDocumentSecure(*this);
}

bool Document::isSecureContext() const
{
    if (!settings().secureContextChecksEnabled())
        return true;
    if (page() && page()->isServiceWorkerPage())
        return true;
    return m_isSecureContext;
}

bool Document::isInCrossOriginIsolatedAgentCluster() const
{
    if (crossOriginOpenerPolicy().value == CrossOriginOpenerPolicyValue::SameOriginPlusCOEP)
        return true;
    return documentIsolationPolicy().value != DocumentIsolationPolicyValue::None && ScriptExecutionContext::crossOriginMode() == CrossOriginMode::Isolated;
}

bool Document::crossOriginIsolated() const
{
    if (!isInCrossOriginIsolatedAgentCluster())
        return false;
    if (documentIsolationPolicy().value != DocumentIsolationPolicyValue::None)
        return true;
    return PermissionsPolicy::isFeatureEnabled(PermissionsPolicy::Feature::CrossOriginIsolated, *this, PermissionsPolicy::ShouldReportViolation::No);
}

void Document::setAgentClusterIdentifier(std::optional<AgentClusterIdentifier> identifier)
{
    ASSERT(!m_eventLoop || !isInWebProcess()); // Frame::setOpenerForWebKitLegacy violates this condition.
    m_agentClusterIdentifier = identifier;
}

String Document::agentClusterID() const
{
    if (auto* contextDocument = m_contextDocument.get())
        return contextDocument->agentClusterID();

    Ref origin = securityOrigin();
    auto& data = origin->data();
    // FIXME: The UI process should know when a document ends up with an opaque origin, so its identifier can account for that.
    if (origin->isOpaque()) {
        auto opaqueID = data.opaqueOriginIdentifier();
        return makeString("opaque-"_s, opaqueID ? opaqueID->toString() : String { });
    }
    if (m_agentClusterIdentifier)
        return makeString("agent-cluster-"_s, m_agentClusterIdentifier->toUInt64());
    // Without a UI process, as in WebKitLegacy, there is no identifier.
    if (data.protocol() == "file"_s)
        return "file://"_s;
    return Site(data).toString();
}

// https://html.spec.whatwg.org/multipage/origin.html#dom-originagentcluster
bool Document::originAgentCluster() const
{
    if (securityOrigin().isOpaque())
        return true;
    if (isInCrossOriginIsolatedAgentCluster() || documentIsolationPolicy().value != DocumentIsolationPolicyValue::None)
        return true;
    return m_isOriginKeyed == OriginKeyed::Yes;
}

void Document::updateURLForPushOrReplaceState(const URL& url)
{
    RefPtr frame = this->frame();
    if (!frame)
        return;

    setURL(URL { url });
    frame->loader().setOutgoingReferrer(url);

    if (RefPtr documentLoader = loader())
        documentLoader->replaceRequestURLForSameDocumentNavigation(url);
}

void Document::statePopped(Ref<SerializedScriptValue>&& stateObject)
{
    if (!frame())
        return;

    dispatchPopstateEvent(WTF::move(stateObject));
}

void Document::attachRange(Range& range)
{
    ASSERT(!m_ranges.contains(range));
    m_ranges.add(range);
}

void Document::detachRange(Range& range)
{
    // We don't ASSERT m_ranges.contains(&range) to allow us to call this
    // unconditionally to fix: https://bugs.webkit.org/show_bug.cgi?id=26044
    m_ranges.remove(range);
}

std::optional<RenderingContext> Document::getCSSCanvasContext(const String& type, const String& name, int width, int height)
{
    auto& element = getCSSCanvasElement(name);
    element.setSizeForControllingContext({ width, height });
    auto context = element.getContext(type);
    if (!context)
        return std::nullopt;

#if ENABLE(WEBGL)
    if (RefPtr renderingContext = dynamicDowncast<WebGLRenderingContext>(*context))
        return RenderingContext { renderingContext.releaseNonNull() };

    if (RefPtr renderingContext = dynamicDowncast<WebGL2RenderingContext>(*context))
        return RenderingContext { renderingContext.releaseNonNull() };
#endif

    if (RefPtr renderingContext = dynamicDowncast<ImageBitmapRenderingContext>(*context))
        return RenderingContext { renderingContext.releaseNonNull() };

#if ENABLE(WEBGPU)
    if (RefPtr renderingContext = dynamicDowncast<GPUCanvasContext>(*context))
        return RenderingContext { renderingContext.releaseNonNull() };
#endif


    return RenderingContext { downcast<CanvasRenderingContext2D>(*context) };
}

HTMLCanvasElement& Document::getCSSCanvasElement(const String& name)
{
    return m_cssCanvasElements.ensure(*this, name, [&] -> HTMLCanvasElement& {
        return HTMLCanvasElement::create(*this);
    });
}

String Document::nameForCSSCanvasElement(const HTMLCanvasElement& canvasElement) const
{
    String name;
    m_cssCanvasElements.forEach([&](auto& key, auto& element) {
        if (&element == &canvasElement)
            name = key;
    });
    return name;
}

TextAutoSizing& Document::textAutoSizing()
{
    if (!m_textAutoSizing)
        m_textAutoSizing = makeUnique<TextAutoSizing>();
    return *m_textAutoSizing;
}

void Document::getParserLocation(String& completedURL, unsigned& line, unsigned& column) const
{
    // We definitely cannot associate the message with a location being parsed if we are not even parsing.
    if (!parsing())
        return;

    RefPtr parser = scriptableDocumentParser();
    if (!parser)
        return;

    // When the parser waits for scripts, any messages must be coming from some other source, and are not related to the location of the script element that made the parser wait.
    if (!parser->shouldAssociateConsoleMessagesWithTextPosition())
        return;

    completedURL = url().string();
    TextPosition position = parser->textPosition();
    line = position.m_line.oneBasedInt();
    column = position.m_column.oneBasedInt();
}

void Document::addConsoleMessage(std::unique_ptr<Inspector::ConsoleMessage>&& consoleMessage)
{
    if (!isContextThread()) {
        postTask(AddConsoleMessageTask(WTF::move(consoleMessage)));
        return;
    }

    if (RefPtr frame = this->frame())
        frame->console().addMessage(WTF::move(consoleMessage));
}

void Document::addConsoleMessage(MessageSource source, MessageLevel level, const String& message, unsigned long requestIdentifier)
{
    if (!isContextThread()) {
        postTask(AddConsoleMessageTask(source, level, message));
        return;
    }

    if (RefPtr frame = this->frame())
        frame->console().addMessage(source, level, message, requestIdentifier, this);
}

void Document::addMessage(MessageSource source, MessageLevel level, const String& message, const String& sourceURL, unsigned lineNumber, unsigned columnNumber, RefPtr<Inspector::ScriptCallStack>&& callStack, JSC::JSGlobalObject* state, unsigned long requestIdentifier)
{
    if (!isContextThread()) {
        postTask(AddConsoleMessageTask(source, level, message));
        return;
    }

    if (RefPtr frame = this->frame())
        frame->console().addMessage(source, level, message, sourceURL, lineNumber, columnNumber, WTF::move(callStack), state, requestIdentifier);
}

void Document::postTask(Task&& task)
{
    callOnMainThread([documentID = identifier(), task = WTF::move(task)]() mutable {
        ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

        auto* document = allDocumentsMap().get(documentID);
        if (!document)
            return;

        RefPtr page = document->page();
        if ((page && page->defersLoading() && document->activeDOMObjectsAreSuspended()) || !document->m_pendingTasks.isEmpty())
            document->m_pendingTasks.append(WTF::move(task));
        else
            task.performTask(*document);
    });
}

void Document::pendingTasksTimerFired()
{
    auto pendingTasks = std::exchange(m_pendingTasks, Vector<Task> { });
    for (auto& task : pendingTasks)
        task.performTask(*this);
}

EventLoopTaskGroup& Document::eventLoop()
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());
    if (!m_documentTaskGroup) [[unlikely]] {
        lazyInitialize(m_documentTaskGroup, makeUnique<EventLoopTaskGroup>(protect(windowEventLoop())));
        m_documentTaskGroup->setScriptExecutionContext(*this);
        if (activeDOMObjectsAreStopped())
            m_documentTaskGroup->markAsReadyToStop();
        else if (activeDOMObjectsAreSuspended())
            m_documentTaskGroup->suspend();
    }
    return *m_documentTaskGroup;
}

WindowEventLoop& Document::windowEventLoop()
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());
    if (!m_eventLoop) [[unlikely]] {
        m_eventLoop = WindowEventLoop::eventLoopForAgentCluster(agentClusterID());
        protect(m_eventLoop)->addAssociatedContext(*this);
    }
    return *m_eventLoop;
}

void Document::suspendScheduledTasks(ReasonForSuspension reason)
{
    if (m_scheduledTasksAreSuspended) {
        // A page may subsequently suspend DOM objects, say as part of handling a scroll or zoom gesture, after the
        // embedding client requested the page be suspended. We ignore such requests so long as the embedding client
        // requested the suspension first. See <rdar://problem/13754896> for more details.
        ASSERT(reasonForSuspendingActiveDOMObjects() == ReasonForSuspension::PageWillBeSuspended);
        return;
    }

    suspendScriptedAnimationControllerCallbacks();
    suspendActiveDOMObjects(reason);
    if (RefPtr scriptRunner = m_scriptRunner.get())
        scriptRunner->suspend();
    m_pendingTasksTimer.stop();

#if ENABLE(XSLT)
    m_applyPendingXSLTransformsTimer.stop();
#endif

    // Deferring loading and suspending parser is necessary when we need to prevent re-entrant JavaScript execution
    // (e.g. while displaying an alert).
    // It is not currently possible to suspend parser unless loading is deferred, because new data arriving from network
    // will trigger parsing, and leave the scheduler in an inconsistent state where it doesn't know whether it's suspended or not.
    if (reason == ReasonForSuspension::WillDeferLoading && m_parser)
        protect(parser())->suspendScheduledTasks();

    m_scheduledTasksAreSuspended = true;
}

void Document::resumeScheduledTasks(ReasonForSuspension reason)
{
    if (reasonForSuspendingActiveDOMObjects() != reason)
        return;

    ASSERT(m_scheduledTasksAreSuspended);

    if (reason == ReasonForSuspension::WillDeferLoading && m_parser)
        protect(parser())->resumeScheduledTasks();

#if ENABLE(XSLT)
    if (m_hasPendingXSLTransforms)
        m_applyPendingXSLTransformsTimer.startOneShot(0_s);
#endif

    if (!m_pendingTasks.isEmpty())
        m_pendingTasksTimer.startOneShot(0_s);
    if (RefPtr scriptRunner = m_scriptRunner.get())
        scriptRunner->resume();
    resumeActiveDOMObjects(reason);
    resumeScriptedAnimationControllerCallbacks();

    m_scheduledTasksAreSuspended = false;
}

void Document::suspendScriptedAnimationControllerCallbacks()
{
    if (auto* scriptedAnimationController = m_scriptedAnimationController.get())
        scriptedAnimationController->suspend();
}

void Document::resumeScriptedAnimationControllerCallbacks()
{
    if (RefPtr scriptedAnimationController = m_scriptedAnimationController)
        scriptedAnimationController->resume();
}

void Document::serviceRequestAnimationFrameCallbacks()
{
    RefPtr scriptedAnimationController = m_scriptedAnimationController;
    if (scriptedAnimationController && window())
        scriptedAnimationController->serviceRequestAnimationFrameCallbacks(protect(window())->frozenNowTimestamp());
}

void Document::serviceCaretAnimation()
{
    protect(selection().caretAnimator())->serviceCaretAnimation();
}

void Document::serviceRequestVideoFrameCallbacks()
{
#if ENABLE(VIDEO)
    if (!window())
        return;

    bool isServicingRequestVideoFrameCallbacks = false;
    forEachMediaElement([now = protect(window())->frozenNowTimestamp(), &isServicingRequestVideoFrameCallbacks](auto& element) {
        auto* videoElement = dynamicDowncast<HTMLVideoElement>(element);
        if (videoElement && videoElement->shouldServiceRequestVideoFrameCallbacks()) {
            isServicingRequestVideoFrameCallbacks = true;
            videoElement->serviceRequestVideoFrameCallbacks(now);
        }
    });

    if (!isServicingRequestVideoFrameCallbacks)
        return;

    if (RefPtr page = this->page())
        page->scheduleRenderingUpdate(RenderingUpdateStep::VideoFrameCallbacks);
#endif
}

void Document::windowScreenDidChange(PlatformDisplayID displayID)
{
    for (auto& weakObserver : copyToVector(m_displayChangedObservers)) {
        if (RefPtr observer = weakObserver)
            (*observer)(displayID);
    }
}

void Document::screenPropertiesDidChange(PlatformDisplayID displayID)
{
    for (auto& weakObserver : copyToVector(m_screenPropertiesChangedObservers)) {
        if (RefPtr observer = weakObserver)
            (*observer)(displayID);
    }
}

String Document::displayStringModifiedByEncoding(const String& string) const
{
    if (!m_decoder)
        return string;
    return makeStringByReplacingAll(string, '\\', m_decoder->encoding().backslashAsCurrencySymbol());
}

void Document::dispatchPageshowEvent(PageshowEventPersistence persisted)
{
    // Pausing a page may trigger pagehide and pageshow events. WebCore also implicitly fires these
    // events when closing a WebView. Here we keep track of the state of the page to prevent duplicate,
    // unbalanced events per the definition of the pageshow event:
    // https://html.spec.whatwg.org/multipage/browsing-the-web.html#reactivate-a-document
    if (m_lastPageStatus == PageStatus::Shown)
        return;
    m_lastPageStatus = PageStatus::Shown;
    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=36334 Pageshow event needs to fire asynchronously.
    dispatchWindowEvent(PageTransitionEvent::create(eventNames().pageshowEvent, persisted == PageshowEventPersistence::Persisted), this);
}

void Document::dispatchPagehideEvent(PageshowEventPersistence persisted)
{
    // Pausing a page may trigger pagehide and pageshow events. WebCore also implicitly fires these
    // events when closing a WebView. Here we keep track of the state of the page to prevent duplicate,
    // unbalanced events per the definition of the pageshow event:
    // https://html.spec.whatwg.org/multipage/document-lifecycle.html#unload-a-document
    if (m_lastPageStatus == PageStatus::Hidden)
        return;
    m_lastPageStatus = PageStatus::Hidden;
    dispatchWindowEvent(PageTransitionEvent::create(eventNames().pagehideEvent, persisted == PageshowEventPersistence::Persisted), this);
}

// https://www.w3.org/TR/css-view-transitions-2/#vt-rule-algo
Variant<Document::SkipTransition, Vector<AtomString>> Document::resolveViewTransitionRule()
{
    if (hidden())
        return SkipTransition { };

    RefPtr rule = protect(styleScope().resolver())->viewTransitionRule();
    if (rule && rule->computedNavigation() == ViewTransitionNavigation::Auto)
        return rule->types();
    return SkipTransition { };
}

// https://html.spec.whatwg.org/multipage/browsing-the-web.html#revealing-the-document
void Document::reveal()
{
    if (m_hasBeenRevealed)
        return;

    // A navigation away from this document that will replace it is in progress, so this
    // document is being discarded before it was ever revealed. Do not reveal it (and do
    // not mark it revealed, so it can still reveal if the navigation is aborted).
    if (auto* frame = this->frame(); frame && frame->loader().provisionalDocumentLoader())
        return;

    m_hasBeenRevealed = true;

    PageRevealEvent::Init init;

    RefPtr inboundTransition = ViewTransition::resolveInboundCrossDocumentViewTransition(*this, std::exchange(m_inboundViewTransitionParams, nullptr));
    if (inboundTransition)
        init.viewTransition = inboundTransition;

    dispatchWindowEvent(PageRevealEvent::create(eventNames().pagerevealEvent, WTF::move(init)));

    if (inboundTransition) {
        // FIXME: Prepare to run script given document.

        inboundTransition->activateViewTransition();

        // FIXME: Clean up after running script given document.
        performMicrotaskCheckpoint();
    }
}

void Document::transferViewTransitionParams(Document& newDocument)
{
    newDocument.m_inboundViewTransitionParams = std::exchange(m_inboundViewTransitionParams, nullptr);
}

// https://html.spec.whatwg.org/multipage/browsing-the-web.html#deactivate-a-document-for-a-cross-document-navigation
void Document::dispatchPageswapEvent(CanTriggerCrossDocumentViewTransition canTriggerCrossDocumentViewTransition, RefPtr<NavigationActivation>&& activation, CompletionHandler<void()>&& proceedWithNavigation)
{
    ASSERT(canTriggerCrossDocumentViewTransition == CanTriggerCrossDocumentViewTransition::No || proceedWithNavigation);
    RefPtr<ViewTransition> oldViewTransition;

    auto startTime = MonotonicTime::now();
    PageSwapEvent::Init swapInit;
    swapInit.activation = WTF::move(activation);
    if (canTriggerCrossDocumentViewTransition == CanTriggerCrossDocumentViewTransition::Yes && globalObject()) {
        auto outboundPostCaptureSteps = [weakThis = GCWeak { *this }, startTime, proceedWithNavigation = std::exchange(proceedWithNavigation, nullptr)](std::unique_ptr<ViewTransitionParams>&& params) mutable {
            if (auto* protectedThis = weakThis.get(); protectedThis && params) {
                params->startTime = startTime;
                params->oldDocumentOrigin = &protectedThis->securityOrigin();
                // FIXME: This should set the params on the new Document, but it doesn't exist yet.
                // Store it on the old, and we'll call transferViewTransitionParams soon.
                protectedThis->m_inboundViewTransitionParams = WTF::move(params);
            }
            // Not from within whatever skipped or completed the capture, which may be script.
            callOnMainThread(WTF::move(proceedWithNavigation));
        };
        oldViewTransition = ViewTransition::setupCrossDocumentViewTransition(*this, WTF::move(outboundPostCaptureSteps));
        swapInit.viewTransition = oldViewTransition;
    }

    dispatchWindowEvent(PageSwapEvent::create(eventNames().pageswapEvent, WTF::move(swapInit)));

    // Proceeds from the transition's outbound post-capture steps instead, if there is one.
    if (proceedWithNavigation) {
        proceedWithNavigation();
        return;
    }
    // FIXME: This should capture in the next rendering update, but there is none until the new
    // document paints: the layer tree is frozen from when the provisional load started.
    if (oldViewTransition && oldViewTransition->phase() == ViewTransitionPhase::PendingCapture)
        oldViewTransition->setupViewTransition();
}

void Document::enqueueSecurityPolicyViolationEvent(SecurityPolicyViolationEventInit&& eventInit)
{
    queueTaskToDispatchEvent(TaskSource::DOMManipulation, SecurityPolicyViolationEvent::create(eventNames().securitypolicyviolationEvent, WTF::move(eventInit), Event::IsTrusted::Yes));
}

void Document::enqueueHashchangeEvent(const String& oldURL, const String& newURL)
{
    // FIXME: popstate event and hashchange event are supposed to fire in a single task.
    if (RefPtr window = m_domWindow)
        queueTaskToDispatchEventOnWindow(*window, TaskSource::DOMManipulation, HashChangeEvent::create(oldURL, newURL));
}

void Document::dispatchPopstateEvent(RefPtr<SerializedScriptValue>&& stateObject)
{
    RefPtr window = m_domWindow;
    RefPtr history = window ? &window->history() : nullptr;
    auto& event = PopStateEvent::create(WTF::move(stateObject), history.get());
    event.setHasUAVisualTransition(page() && page()->isInSwipeAnimation());
    dispatchWindowEvent(event);
}

void Document::addMediaCanStartListener(MediaCanStartListener& listener)
{
    m_mediaCanStartListeners.add(listener);
}

void Document::removeMediaCanStartListener(MediaCanStartListener& listener)
{
    ASSERT(m_mediaCanStartListeners.contains(listener));
    m_mediaCanStartListeners.remove(listener);
}

MediaCanStartListener* Document::takeAnyMediaCanStartListener()
{
    return m_mediaCanStartListeners.takeAny();
}

void Document::addDisplayChangedObserver(const DisplayChangedObserver& observer)
{
    ASSERT(!m_displayChangedObservers.contains(observer));
    m_displayChangedObservers.add(observer);
}

void Document::addScreenPropertiesChangedObserver(const ScreenPropertiesChangedObserver& observer)
{
    ASSERT(!m_screenPropertiesChangedObservers.contains(observer));
    m_screenPropertiesChangedObservers.add(observer);
}

#if HAVE(SPATIAL_TRACKING_LABEL)
String Document::defaultSpatialTrackingLabel() const
{
    if (RefPtr page = this->page())
        return page->defaultSpatialTrackingLabel();
    return emptyString();
}

void Document::defaultSpatialTrackingLabelChanged(const String& defaultSpatialTrackingLabel)
{
    for (auto& observer : copyToVector(m_defaultSpatialTrackingLabelChangedObservers)) {
        if (observer)
            (*observer)(defaultSpatialTrackingLabel);
    }
}

void Document::addDefaultSpatialTrackingLabelChangedObserver(const DefaultSpatialTrackingLabelChangedObserver& observer)
{
    ASSERT(!m_defaultSpatialTrackingLabelChangedObservers.contains(observer));
    m_defaultSpatialTrackingLabelChangedObservers.add(observer);
}
#endif

#if ENABLE(FULLSCREEN_API)
DocumentFullscreen& Document::fullscreen()
{
    if (!m_fullscreen)
        return ensureFullscreen();
    return *m_fullscreen;
}

const DocumentFullscreen& Document::fullscreen() const
{
    if (!m_fullscreen) {
        return const_cast<Document&>(*this).ensureFullscreen();
    }
    return *m_fullscreen;
}
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
DocumentImmersive& Document::immersive()
{
    if (!m_immersive)
        return ensureImmersive();
    return *m_immersive;
}

const DocumentImmersive& Document::immersive() const
{
    if (!m_immersive)
        return const_cast<Document&>(*this).ensureImmersive();
    return *m_immersive;
}
#endif

#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)

DeviceMotionController& Document::deviceMotionController() const
{
    return *m_deviceMotionController;
}

void Document::simulateDeviceMotionChange(double xAcceleration, double yAcceleration, double zAcceleration, double xAccelerationIncludingGravity, double yAccelerationIncludingGravity, double zAccelerationIncludingGravity, double xRotationRate, double yRotationRate, double zRotationRate)
{
    Ref motion = DeviceMotionData::create(DeviceMotionData::Acceleration::create(xAcceleration, yAcceleration, zAcceleration), DeviceMotionData::Acceleration::create(xAccelerationIncludingGravity, yAccelerationIncludingGravity, zAccelerationIncludingGravity), DeviceMotionData::RotationRate::create(xRotationRate, yRotationRate, zRotationRate), std::nullopt);

    deviceMotionController().didChangeDeviceMotion(motion.ptr());
}

DeviceOrientationController& Document::deviceOrientationController() const
{
    return *m_deviceOrientationController;
}

void Document::simulateDeviceOrientationChange(double alpha, double beta, double gamma)
{
    Ref orientation = DeviceOrientationData::create(alpha, beta, gamma, std::nullopt, std::nullopt);
    deviceOrientationController().didChangeDeviceOrientation(orientation.ptr());
}

#endif

#if ENABLE(POINTER_LOCK)

void Document::exitPointerLock()
{
    RefPtr page = this->page();
    if (!page)
        return;
    if (auto* target = page->pointerLockController().element()) {
        if (&target->document() != this)
            return;
    }
    page->pointerLockController().requestPointerUnlock();
}

#endif

void Document::decrementLoadEventDelayCount()
{
    ASSERT(m_loadEventDelayCount);
    --m_loadEventDelayCount;

    if (frame() && !m_loadEventDelayCount && !m_loadEventDelayTimer.isActive())
        m_loadEventDelayTimer.startOneShot(0_s);
}

void Document::loadEventDelayTimerFired()
{
    // FIXME: Should the call to FrameLoader::checkLoadComplete be moved inside Document::checkCompleted?
    // FIXME: Should this also call DocumentLoader::checkLoadComplete?
    // FIXME: Not obvious why checkCompleted needs to go first. The order these are called is
    // visible to WebKit clients, but it's more like a race than a well-defined relationship.
    checkCompleted();
    if (RefPtr frame = this->frame())
        frame->loader().checkLoadComplete();
}

void Document::checkCompleted()
{
    if (RefPtr frame = this->frame())
        frame->loader().checkCompleted();
}

void Document::checkLoadComplete()
{
    if (RefPtr frame = this->frame())
        frame->loader().checkLoadComplete();
}

double Document::monotonicTimestamp() const
{
    RefPtr loader = this->loader();
    if (!loader)
        return 0.0;
    return (MonotonicTime::now() - loader->timing().startTime()).seconds();
}

LargestContentfulPaintData& Document::largestContentfulPaintData() const
{
    if (!m_largestContentfulPaintData)
        m_largestContentfulPaintData = makeUnique<LargestContentfulPaintData>();

    return *m_largestContentfulPaintData;
}

void Document::didLoadImage(Element& element, const Style::Image* image) const
{
    if (!supportsLargestContentfulPaint())
        return;

    largestContentfulPaintData().didLoadImage(element, image);
}

void Document::didPaintImage(Element& element, const Style::Image* image, FloatRect localRect) const
{
    if (!supportsLargestContentfulPaint())
        return;

    largestContentfulPaintData().didPaintImage(element, image, localRect);
}

void Document::didPaintText(const RenderBlockFlow& formattingContextRoot, FloatRect localRect, bool isOnlyTextBoxForElement) const
{
    if (!supportsLargestContentfulPaint())
        return;

    largestContentfulPaintData().didPaintText(formattingContextRoot, localRect, isOnlyTextBoxForElement);
}

unsigned Document::requestAnimationFrame(Ref<RequestAnimationFrameCallback>&& callback)
{
    if (!m_scriptedAnimationController) {
        m_scriptedAnimationController = ScriptedAnimationController::create(*this);

        // It's possible that the Page may have suspended scripted animations before
        // we were created. We need to make sure that we don't start up the animation
        // controller on a background tab, for example.
        if (!page() || page()->scriptedAnimationsSuspended())
            m_scriptedAnimationController->suspend();

        if (!protect(topOrigin())->isSameOriginDomain(protect(securityOrigin())) && !hasHadUserInteraction())
            m_scriptedAnimationController->addThrottlingReason(ThrottlingReason::NonInteractedCrossOriginFrame);
    }

    return protect(m_scriptedAnimationController)->registerCallback(WTF::move(callback));
}

void Document::cancelAnimationFrame(unsigned id)
{
    if (RefPtr scriptedAnimationController = m_scriptedAnimationController)
        scriptedAnimationController->cancelCallback(id);
}

void Document::clearScriptedAnimationController()
{
    // FIXME: consider using ActiveDOMObject.
    if (RefPtr scriptedAnimationController = std::exchange(m_scriptedAnimationController, nullptr))
        scriptedAnimationController->clearDocumentPointer();
}

// https://html.spec.whatwg.org/multipage/dom.html#render-blocking-mechanism
bool Document::allowsAddingRenderBlockedElements() const
{
    return contentType() == "text/html"_s && !body();
}

bool Document::isRenderBlocked() const
{
    return m_visualUpdatesPreventedReasons.contains(VisualUpdatesPreventedReason::RenderBlocking);
}

void Document::blockRenderingOn(Element& element, ImplicitRenderBlocking implicit)
{
    if (allowsAddingRenderBlockedElements()) {
        m_renderBlockingElements.add(element);

        // Only forcibly complete the page transition when blocking ends (and override any
        // rendering freezing from WebKit) if the document has explictly opted-into render blocking.
        auto completePageTransition = CompletePageTransition::Yes;
        if (implicit == ImplicitRenderBlocking::Yes)
            completePageTransition = CompletePageTransition::No;

        addVisualUpdatePreventedReason(VisualUpdatesPreventedReason::RenderBlocking, completePageTransition);
    }
}

void Document::unblockRenderingOn(Element& element)
{
    m_renderBlockingElements.remove(element);
    if (m_renderBlockingElements.computeIsEmpty())
        removeVisualUpdatePreventedReasons(VisualUpdatesPreventedReason::RenderBlocking);
}

// https://html.spec.whatwg.org/multipage/links.html#process-internal-resource-links
void Document::processInternalResourceLinks(Element* element)
{
    GCRootedVector<Element*> copy;
    for (auto& weakElement : m_renderBlockingElements) {
        if (auto* blockingElement = weakElement.get())
            copy.append(blockingElement);
    }
    for (auto* blockingElement : copy) {
        if (auto* link = dynamicDowncast<HTMLLinkElement>(blockingElement))
            link->processInternalResourceLink(element);
    }
}

unsigned Document::requestIdleCallback(Ref<IdleRequestCallback>&& callback, Seconds timeout)
{
    if (!m_idleCallbackController)
        lazyInitialize(m_idleCallbackController, makeUnique<IdleCallbackController>(*this));
    return m_idleCallbackController->queueIdleCallback(WTF::move(callback), timeout);
}

void Document::cancelIdleCallback(unsigned id)
{
    if (!m_idleCallbackController)
        return;
    m_idleCallbackController->removeIdleCallback(id);
}

bool Document::hasPendingIdleCallback() const
{
    if (activeDOMObjectsAreSuspended() || activeDOMObjectsAreStopped())
        return false;
    return m_idleCallbackController && !m_idleCallbackController->isEmpty();
}

HttpEquivPolicy Document::httpEquivPolicy() const
{
    if (shouldEnforceContentDispositionAttachmentSandbox())
        return HttpEquivPolicy::DisabledByContentDispositionAttachmentSandbox;
    if (page() && !page()->settings().httpEquivEnabled())
        return HttpEquivPolicy::DisabledBySettings;
    return HttpEquivPolicy::Enabled;
}

void Document::wheelOrTouchEventHandlersChanged(Node* node)
{
#if ENABLE(WHEEL_EVENT_REGIONS) || ENABLE(TOUCH_EVENT_REGIONS)
    if (auto* element = dynamicDowncast<Element>(node)) {
        // Style is affected via eventListenerRegionTypes().
        element->invalidateStyle();
    }

    if (RefPtr frame = this->frame())
        frame->invalidateContentEventRegionsIfNeeded(LocalFrame::InvalidateContentEventRegionsReason::EventHandlerChange);

    // Adding or removing a handler only invalidates the target's style. That updates its event listener
    // region types, which doesn't cause a repaint, so nothing else schedules a rendering update to rebuild
    // the event region and send it to the UI process.
    scheduleRenderingUpdate(RenderingUpdateStep::EventRegionUpdate);
#else
    UNUSED_PARAM(node);
#endif
}

void Document::wheelEventHandlersChanged(Node* node)
{
    RefPtr page = this->page();
    if (!page)
        return;

    if (RefPtr frameView = view()) {
        if (RefPtr scrollingCoordinator = page->scrollingCoordinator())
            scrollingCoordinator->frameViewEventTrackingRegionsChanged(*frameView);
    }

#if ENABLE(WHEEL_EVENT_REGIONS)
    wheelOrTouchEventHandlersChanged(node);
#else
    UNUSED_PARAM(node);
#endif

    bool haveHandlers = !m_wheelEventTargets.computeIsEmpty();
    page->chrome().client().wheelEventHandlersChanged(haveHandlers);
}

void Document::didAddWheelEventHandler(Node& node)
{
    m_wheelEventTargets.add(node);
    wheelEventHandlersChanged(&node);

    if (RefPtr frame = this->frame())
        DebugPageOverlays::didChangeEventHandlers(*frame);
}

static bool removeHandlerFromSet(EventTargetSet& handlerSet, Node& node, EventHandlerRemoval removal)
{
    switch (removal) {
    case EventHandlerRemoval::One:
        return handlerSet.remove(node);
    case EventHandlerRemoval::All:
        return handlerSet.removeAll(node);
    }
    return false;
}

void Document::didRemoveWheelEventHandler(Node& node, EventHandlerRemoval removalMode)
{
    if (!removeHandlerFromSet(m_wheelEventTargets, node, removalMode))
        return;

    wheelEventHandlersChanged(&node);

    if (RefPtr frame = this->frame())
        DebugPageOverlays::didChangeEventHandlers(*frame);
}

unsigned Document::wheelEventHandlerCount() const
{
    unsigned count = 0;
    for (auto handler : m_wheelEventTargets)
        count += handler.value;
    return count;
}

void Document::didAddTouchEventHandler(Node& handler)
{
#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
    m_touchEventTargets.add(handler);

    if (auto* parent = parentDocument()) {
        parent->didAddTouchEventHandler(*this);
        return;
    }

    if (!shouldUseTouchEventRegions())
        return;

    wheelOrTouchEventHandlersChanged(&handler);
    invalidateEventListenerRegions();
#else
    UNUSED_PARAM(handler);
#endif
}

void Document::didRemoveTouchEventHandler(Node& handler, EventHandlerRemoval removalMode)
{
#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
    auto iterator = m_touchEventTargets.find(handler);
    if (iterator == m_touchEventTargets.end())
        return;

    unsigned removedCount = 1;
    if (removalMode == EventHandlerRemoval::All) {
        removedCount = iterator->value;
        m_touchEventTargets.removeAll(iterator);
    } else
        m_touchEventTargets.remove(iterator);

    // The parent document counts this document once per touch event handler it contains.
    if (auto* parent = parentDocument()) {
        for (unsigned i = 0; i < removedCount; ++i)
            parent->didRemoveTouchEventHandler(*this);
    }

    if (!shouldUseTouchEventRegions())
        return;

    wheelOrTouchEventHandlersChanged(&handler);
#else
    UNUSED_PARAM(handler);
    UNUSED_PARAM(removalMode);
#endif
}

void Document::didRemoveEventTargetNode(Node& handler)
{
#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
    if (m_touchEventTargets.removeAll(handler)) {
        if ((&handler == this || m_touchEventTargets.computeIsEmpty()) && parentDocument())
            parentDocument()->didRemoveEventTargetNode(*this);
    }
#endif

    if (m_wheelEventTargets.removeAll(handler)) {
        if ((&handler == this || m_wheelEventTargets.computeIsEmpty()) && parentDocument())
            parentDocument()->didRemoveEventTargetNode(*this);
    }
}

unsigned Document::touchEventHandlerCount() const
{
#if ENABLE(TOUCH_EVENTS)
    unsigned count = 0;
    for (auto handler : m_touchEventTargets)
        count += handler.value;
    return count;
#else
    return 0;
#endif
}

void Document::didAddOrRemoveMouseEventHandler(Node& node)
{
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    if (auto* element = dynamicDowncast<Element>(node)) {
        // Style is affected via eventListenerRegionTypes().
        element->invalidateStyle();
    }

    if (RefPtr frame = this->frame())
        frame->invalidateContentEventRegionsIfNeeded(LocalFrame::InvalidateContentEventRegionsReason::EventHandlerChange);
#else
    UNUSED_PARAM(node);
#endif

    if (RefPtr frame = this->frame())
        DebugPageOverlays::didChangeEventHandlers(*frame);
}

LayoutRect Document::absoluteEventHandlerBounds(bool& includesFixedPositionElements)
{
    includesFixedPositionElements = false;
    if (CheckedPtr renderView = this->renderView())
        return renderView->documentRect();

    return LayoutRect();
}

Document::RegionFixedPair Document::absoluteEventRegionForNode(Node& node)
{
    Region region;
    LayoutRect rootRelativeBounds;
    bool insideFixedPosition = false;

    if (auto* document = dynamicDowncast<Document>(node)) {
        if (document == this)
            rootRelativeBounds = absoluteEventHandlerBounds(insideFixedPosition);
        else if (auto* element = document->ownerElement())
            rootRelativeBounds = element->absoluteEventHandlerBounds(insideFixedPosition);
    } else if (auto* element = dynamicDowncast<Element>(node)) {
        if (is<HTMLBodyElement>(*element)) {
            // For the body, just use the document bounds.
            // The body may not cover this whole area, but it's OK for this region to be an overestimate.
            rootRelativeBounds = absoluteEventHandlerBounds(insideFixedPosition);
        } else
            rootRelativeBounds = element->absoluteEventHandlerBounds(insideFixedPosition);
    }

    if (!rootRelativeBounds.isEmpty())
        region.unite(Region(enclosingIntRect(rootRelativeBounds)));

    return RegionFixedPair(WTF::move(region), insideFixedPosition);
}

auto Document::absoluteRegionForWheelEventTargets() -> RegionFixedPair
{
    LayoutDisallowedScope layoutDisallowedScope(LayoutDisallowedScope::Reason::ReentrancyAvoidance);

    Region targetRegion;
    bool insideFixedPosition = false;

    for (auto keyValuePair : m_wheelEventTargets) {
        auto& node = keyValuePair.key;
        auto targetRegionFixedPair = absoluteEventRegionForNode(node);
        targetRegion.unite(targetRegionFixedPair.first);
        insideFixedPosition |= targetRegionFixedPair.second;
    }

    return RegionFixedPair(WTF::move(targetRegion), insideFixedPosition);
}

void Document::updateLastHandledUserGestureTimestamp(MonotonicTime time)
{
    m_lastHandledUserGestureTimestamp = time;

    if (static_cast<bool>(time) && m_scriptedAnimationController) {
        // It's OK to always remove NonInteractedCrossOriginFrame even if this frame isn't cross-origin.
        m_scriptedAnimationController->removeThrottlingReason(ThrottlingReason::NonInteractedCrossOriginFrame);
    }

    // DOM Timer alignment may depend on the user having interacted with the document.
    didChangeTimerAlignmentInterval();

    if (isTopDocument()) {
        if (RefPtr page = this->page())
            page->setTopDocumentHasHadUserInteraction(static_cast<bool>(time));
    }

    if (auto* element = ownerElement())
        element->document().updateLastHandledUserGestureTimestamp(time);
}

bool Document::mainFrameDocumentHasHadUserInteraction() const
{
    auto* page = this->page();
    return page && page->topDocumentHasHadUserInteraction();
}

bool Document::processingUserGestureForMedia() const
{
    return mediaUserGestureReason() != MediaGestureReason::None;
}

Document::MediaGestureReason Document::mediaUserGestureReason() const
{
    if (UserGestureIndicator::processingUserGestureForMedia())
        return MediaGestureReason::ActiveToken;

    if (RefPtr window = m_domWindow; window && window->hasTransientActivation())
        return MediaGestureReason::TransientActivation;

    if (m_userActivatedMediaFinishedPlayingTimestamp + maxIntervalForUserGestureForwardingAfterMediaFinishesPlaying >= MonotonicTime::now())
        return MediaGestureReason::MediaFinishedGrace;

    if (settings().mediaUserGestureInheritsFromDocument())
        return mainFrameDocumentHasHadUserInteraction() ? MediaGestureReason::InheritsFromDocumentSetting : MediaGestureReason::None;

    RefPtr loader = this->loader();
    if (loader && loader->allowedAutoplayQuirks().contains(AutoplayQuirk::InheritedUserGestures))
        return mainFrameDocumentHasHadUserInteraction() ? MediaGestureReason::InheritedUserGesturesQuirk : MediaGestureReason::None;

    return MediaGestureReason::None;
}

bool Document::hasRecentUserInteractionForNavigationFromJS() const
{
    if (UserGestureIndicator::processingUserGesture(this))
        return true;

    RefPtr window = this->window();
    if (!window || window->lastActivationTimestamp().isInfinity())
        return false;

    static constexpr Seconds maximumIntervalForUserActivationForwarding { 10_s };
    return (MonotonicTime::now() - window->lastActivationTimestamp()) <= maximumIntervalForUserActivationForwarding;
}

void Document::startTrackingStyleRecalcs()
{
    m_styleRecalcCount = 0;
}

#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
bool Document::hasTouchEventHandlers() const
{
    auto touchEventHandlerCountsIsEmpty = true;

#if ENABLE(IOS_TOUCH_EVENTS) && ENABLE(TOUCH_EVENT_REGIONS)
    touchEventHandlerCountsIsEmpty = !shouldUseTouchEventRegions() || m_touchEventHandlerCounts.computeIsEmpty();
#endif

    return !m_touchEventTargets.computeIsEmpty() || !touchEventHandlerCountsIsEmpty;
}
#endif

DocumentLoader* Document::loader() const
{
    if (!m_frame)
        return nullptr;

    DocumentLoader* loader = m_frame->loader().documentLoader();
    if (!loader)
        return nullptr;

    if (m_frame->document() != this)
        return nullptr;

    return loader;
}

bool Document::allowsContentJavaScript() const
{
    // FIXME: Get all SPI clients off of this potentially dangerous Setting.
    if (!settings().scriptMarkupEnabled())
        return false;

    if (!m_frame || m_frame->document() != this) {
        // If this Document is frameless or in the wrong frame, its context document
        // must allow for it to run content JavaScript.
        auto* contextDocument = m_contextDocument.get();
        return !contextDocument || contextDocument->allowsContentJavaScript();
    }

    return protect(frame()->loader().client())->allowsContentJavaScriptFromMostRecentNavigation() == AllowsContentJavaScript::Yes;
}

Element* eventTargetElementForDocument(Document* document)
{
    if (!document)
        return nullptr;
#if ENABLE(FULLSCREEN_API) && ENABLE(VIDEO)
    if (RefPtr documentFullscreen = document->fullscreenIfExists(); documentFullscreen && documentFullscreen->isFullscreen() && is<HTMLVideoElement>(documentFullscreen->fullscreenElement()))
        return documentFullscreen->fullscreenElement();
#endif
    auto* element = document->focusedElement();
    if (!element) {
        if (auto* pluginDocument = dynamicDowncast<PluginDocument>(*document))
            element = pluginDocument->pluginElement();
    }
    if (!element && document->isHTMLDocument())
        element = document->bodyOrFrameset();
    if (!element)
        element = document->documentElement();
    return element;
}

// get(Bounding)ClientRect APIs now returns scaled (=zoomed) rect.
// The zoom argument will be used to divide the rect, returning an unzoomed rect if passed.
// https://drafts.csswg.org/css-viewport/#zoom-om
std::optional<float> Document::zoomForClient(const Style::ComputedStyle& style) const
{
    if (!settings().getBoundingClientRectZoomedEnabled())
        return style.usedZoom();
    return { };
}

void Document::convertAbsoluteToClientQuads(Vector<FloatQuad>& quads, const Style::ComputedStyle& style)
{
    RefPtr frameView = view();
    if (!frameView)
        return;

    float inverseFrameScale = frameView->absoluteToDocumentScaleFactor(zoomForClient(style));
    auto documentToClientOffset = frameView->documentToClientOffset();

    for (auto& quad : quads) {
        if (inverseFrameScale != 1)
            quad.scale(inverseFrameScale);

        quad.move(documentToClientOffset);
    }
}

void Document::convertAbsoluteToClientRects(Vector<FloatRect>& rects, const Style::ComputedStyle& style)
{
    RefPtr frameView = view();
    if (!frameView)
        return;

    float inverseFrameScale = frameView->absoluteToDocumentScaleFactor(zoomForClient(style));
    auto documentToClientOffset = frameView->documentToClientOffset();

    for (auto& rect : rects) {
        if (inverseFrameScale != 1)
            rect.scale(inverseFrameScale);

        rect.move(documentToClientOffset);
    }
}

void Document::convertAbsoluteToClientRect(FloatRect& rect, const Style::ComputedStyle& style)
{
    RefPtr frameView = view();
    if (!frameView)
        return;

    rect = frameView->absoluteToDocumentRect(rect, zoomForClient(style));
    rect = frameView->documentToClientRect(rect);
}

bool Document::hasActiveParser()
{
    if (m_activeParserCount)
        return true;
    RefPtr parser = m_parser;
    return parser && parser->processingData();
}

void Document::decrementActiveParserCount()
{
    --m_activeParserCount;
    RefPtr frame = this->frame();
    if (!frame)
        return;

    // FIXME: We should call DocumentLoader::checkLoadComplete as well here,
    // but it seems to cause http/tests/security/feed-urls-from-remote.html
    // to timeout on Mac WK1; see http://webkit.org/b/110554 and http://webkit.org/b/110401.
    frame->loader().checkLoadComplete();
}

DocumentParserYieldToken::DocumentParserYieldToken(Document& document)
    : m_document(document)
{
    if (++document.m_parserYieldTokenCount != 1)
        return;

    if (CheckedPtr scriptRunner = document.scriptRunnerIfExists())
        scriptRunner->didBeginYieldingParser();
    if (RefPtr parser = document.parser())
        parser->didBeginYieldingParser();
}

DocumentParserYieldToken::~DocumentParserYieldToken()
{
    auto* protectedDocument = m_document.get();
    if (!protectedDocument)
        return;

    ASSERT(protectedDocument->m_parserYieldTokenCount);
    if (--protectedDocument->m_parserYieldTokenCount)
        return;

    if (CheckedPtr scriptRunner = protectedDocument->scriptRunnerIfExists())
        scriptRunner->didEndYieldingParser();
    if (RefPtr parser = protectedDocument->parser())
        parser->didEndYieldingParser();
}

static Element* findNearestCommonComposedAncestorForHover(Element* elementA, Element* elementB)
{
    if (!elementA || !elementB)
        return nullptr;

    if (elementA == elementB)
        return elementA;

    GCRootedHashSet<Element*> ancestorChain;
    for (SUPPRESS_UNCHECKED_LOCAL auto* element = elementA; element; element = element->parentElementInComposedTree()) {
        ancestorChain.add(element);
        if (element->isInTopLayer())
            break;
    }

    for (SUPPRESS_UNCHECKED_LOCAL auto* element = elementB; element; element = element->parentElementInComposedTree()) {
        if (ancestorChain.contains(element))
            return element;
        if (element->isInTopLayer())
            break;
    }
    return nullptr;
}

void Document::updateHoverActiveState(const HitTestRequest& request, Element* innerElement, CaptureChange captureElementChanged)
{
    ASSERT(!request.readOnly());

    GCRootedVector<Element*, 32> elementsToClearActive;
    GCRootedVector<Element*, 32> elementsToSetActive;
    GCRootedVector<Element*, 32> elementsToClearHover;
    GCRootedVector<Element*, 32> elementsToSetHover;

    auto* innerElementInDocument = innerElement;
    while (innerElementInDocument && &innerElementInDocument->document() != this) {
        innerElementInDocument->document().updateHoverActiveState(request, innerElementInDocument);
        innerElementInDocument = innerElementInDocument->document().ownerElement();
    }

    auto* oldActiveElement = m_activeElement.get();
    if (oldActiveElement && !request.active()) {
        // We are clearing the :active chain because the mouse has been released.
        for (auto& currentElement : composedTreeLineage(*oldActiveElement)) {
            elementsToClearActive.append(&currentElement);
            m_userActionElements.setInActiveChain(currentElement, false);
            if (currentElement.isInTopLayer())
                break;
        }
        m_activeElement.clear(*this);
    } else {
        auto* newActiveElement = innerElementInDocument;
        if (!oldActiveElement && newActiveElement && request.active() && !request.touchMove()) {
            // We are setting the :active chain and freezing it. If future moves happen, they
            // will need to reference this chain.
            for (CheckedPtr curr = newActiveElement->renderer(); curr; curr = curr->parent()) {
                auto* element = curr->element();
                if (!element || curr->isRenderTextOrLineBreak())
                    continue;
                m_userActionElements.setInActiveChain(*element, true);
                if (element->isInTopLayer())
                    break;
            }

            m_activeElement.set(*this, newActiveElement);
        }
    }
    // If the mouse has just been pressed, set :active on the chain. Those (and only those)
    // nodes should remain :active until the mouse is released.
    bool allowActiveChanges = !oldActiveElement && m_activeElement;

    // If the mouse is down and if this is a mouse move event, we want to restrict changes in
    // :hover/:active to only apply to elements that are in the :active chain that we froze
    // at the time the mouse went down, unless the capture element changed.
    bool mustBeInActiveChain = request.active() && request.move() && captureElementChanged == CaptureChange::No;

    auto* oldHoveredElement = hoveredElement();
    m_hoveredElement.clear(*this);

    // A touch release does not set a new hover target; clearing the element we're working with
    // will clear the chain of hovered elements all the way to the top of the tree.
    if (request.touchRelease())
        innerElementInDocument = nullptr;

    // Check to see if the hovered Element has changed.
    // If it hasn't, we do not need to do anything.
    auto* newHoveredElement = innerElementInDocument;
    while (newHoveredElement && !newHoveredElement->renderer())
        newHoveredElement = newHoveredElement->parentElementInComposedTree();

    m_hoveredElement.set(*this, newHoveredElement);

    auto isInForeignTopLayer = [](Element* candidate) {
        for (auto* element = candidate; element; element = element->parentElementInComposedTree()) {
            if (element->isInTopLayer())
                return !element->isInActiveChain();
        }
        return false;
    };
    bool clearMustBeInActiveChain = mustBeInActiveChain;
    bool setMustBeInActiveChain = mustBeInActiveChain;
    if (mustBeInActiveChain && hasTopLayerElement()) {
        clearMustBeInActiveChain = !isInForeignTopLayer(oldHoveredElement);
        setMustBeInActiveChain = !isInForeignTopLayer(newHoveredElement);
    }

    auto* commonAncestor = findNearestCommonComposedAncestorForHover(oldHoveredElement, newHoveredElement);
    if (commonAncestor && !commonAncestor->hovered())
        commonAncestor = nullptr;

    if (oldHoveredElement != newHoveredElement) {
        for (auto* element = oldHoveredElement; element; element = element->parentElementInComposedTree()) {
            if (element == commonAncestor)
                break;
            if (clearMustBeInActiveChain && !element->isInActiveChain())
                continue;
            elementsToClearHover.append(element);
            if (element->isInTopLayer())
                break;
        }
        // Unset hovered nodes in sub frame documents if the old hovered node was a frame owner.
        if (auto* frameOwnerElement = dynamicDowncast<HTMLFrameOwnerElement>(oldHoveredElement)) {
            if (auto* contentDocument = frameOwnerElement->contentDocument())
                contentDocument->updateHoverActiveState(request, nullptr);
        }
    }

    bool sawCommonAncestor = false;
    for (auto* element = newHoveredElement; element; element = element->parentElementInComposedTree()) {
        bool atTopLayerBoundary = element->isInTopLayer();
        if (setMustBeInActiveChain && !element->isInActiveChain()) {
            if (atTopLayerBoundary)
                break;
            continue;
        }
        if (allowActiveChanges)
            elementsToSetActive.append(element);
        if (element == commonAncestor)
            sawCommonAncestor = true;
        if (!sawCommonAncestor)
            elementsToSetHover.append(element);
        if (atTopLayerBoundary)
            break;
    }

    auto changeState = [](auto& elements, auto pseudoClass, auto value, auto&& setter) {
        if (elements.isEmpty())
            return;

        Style::PseudoClassChangeInvalidation styleInvalidation { *elements.last(), pseudoClass, value, Style::InvalidationScope::Descendants };

        // Style is resolved per tree scope, and the composed chain can cross scopes where a host's
        // children are slotted into its shadow tree. styleInvalidation covers the chain's topmost scope;
        // root one more at the top of each lower scope it crosses so a slotted subtree is invalidated in
        // the scope whose stylesheet has the rule.
        GCRootedVector<Style::PseudoClassChangeInvalidation> descendantStyleInvalidations;
        for (auto* element : elements) {
            if (hasShadowRootParent(*element) || element->assignedSlot())
                descendantStyleInvalidations.append(Style::PseudoClassChangeInvalidation { *element, pseudoClass, value, Style::InvalidationScope::Descendants });
        }

        for (auto* element : elements)
            setter(*element);
    };

    changeState(elementsToClearActive, CSSSelector::PseudoClass::Active, false, [](auto& element) {
        element.setActive(false, Style::InvalidationScope::SelfChildrenAndSiblings);
    });
    changeState(elementsToSetActive, CSSSelector::PseudoClass::Active, true, [](auto& element) {
        element.setActive(true, Style::InvalidationScope::SelfChildrenAndSiblings);
    });
    changeState(elementsToClearHover, CSSSelector::PseudoClass::Hover, false, [request](auto& element) {
        element.setHovered(false, Style::InvalidationScope::SelfChildrenAndSiblings, request);
    });
    changeState(elementsToSetHover, CSSSelector::PseudoClass::Hover, true, [request](auto& element) {
        element.setHovered(true, Style::InvalidationScope::SelfChildrenAndSiblings, request);
    });
}

bool Document::haveStylesheetsLoaded() const
{
    return !styleScope().hasPendingSheets() || m_ignorePendingStylesheets;
}

Locale& Document::getCachedLocale(const AtomString& locale)
{
    AtomString localeKey = locale;
    if (locale.isEmpty() || !settings().langAttributeAwareFormControlUIEnabled())
        localeKey = AtomString { defaultLanguage().get() };
    LocaleIdentifierToLocaleMap::AddResult result = m_localeCache.add(localeKey, nullptr);
    if (result.isNewEntry)
        result.iterator->value = Locale::create(localeKey);
    return *(result.iterator->value);
}

Document& Document::ensureTemplateDocument()
{
    if (const Document* document = templateDocument())
        return const_cast<Document&>(*document);

    auto& templateDocument = [&] -> Document& {
        if (isHTMLDocument())
            return HTMLDocument::create(contextDocument(), aboutBlankURL(), nullptr);
        return create(contextDocument(), aboutBlankURL(), nullptr);
    }();
    ASSERT(!m_templateDocument);
    m_templateDocument.set(*this, &templateDocument);
    templateDocument.setTemplateDocumentHost(this); // balanced in dtor.

    return *m_templateDocument;
}

DocumentFragment& Document::documentFragmentForInnerOuterHTML()
{
    if (!m_documentFragmentForInnerOuterHTML) [[unlikely]]
        m_documentFragmentForInnerOuterHTML.set(*this, DocumentFragment::createForInnerOuterHTML(*this));
    else if (m_documentFragmentForInnerOuterHTML->hasChildNodes()) [[unlikely]]
        m_documentFragmentForInnerOuterHTML->removeChildren();
    return *m_documentFragmentForInnerOuterHTML;
}

Ref<FontFaceSet> Document::fonts()
{
    return protect(fontSelector())->fontFaceSet();
}

EditingBehavior Document::editingBehavior() const
{
    return EditingBehavior { settings().editingBehaviorType() };
}

float Document::deviceScaleFactor() const
{
    auto* page = this->page();
    return page ? page->deviceScaleFactor() : 1;
}

void Document::updateRenderViewState()
{
    // RenderTreeUpdater transfers document-level state, like the scale factors and printing, to RenderView.
    if (renderTreeState() == RenderTreeState::Built)
        protect(ensurePendingRenderTreeUpdate())->addRenderViewStateUpdate();
}

float Document::pixelSnappingScaleFactor() const
{
    auto* documentPage = page();
    if (!documentPage)
        return 1;
    float scaleFactor = documentPage->deviceScaleFactor();
#if PLATFORM(MAC)
    // With scaling delegated to the UI process the page scale lives on the layer, so the backing store
    // grid is deviceScaleFactor * pageScaleFactor rather than deviceScaleFactor alone.
    if (documentPage->delegatesScaling())
        scaleFactor *= documentPage->pageScaleFactor();
#endif
    return scaleFactor;
}

#if ENABLE(DARK_MODE_CSS)
OptionSet<ColorScheme> Document::resolvedColorScheme(const Style::ComputedStyle* style) const
{
    bool isNormal = !style || style->colorScheme().isNormal();
    return isNormal ? m_colorScheme : style->colorScheme().colorScheme();
}
#endif

bool Document::useDarkAppearance([[maybe_unused]] const Style::ComputedStyle* style) const
{
#if ENABLE(DARK_MODE_CSS)
    auto colorScheme = resolvedColorScheme(style);

    if (colorScheme.contains(ColorScheme::Dark) && !colorScheme.contains(ColorScheme::Light))
        return true;
#else
    UNUSED_PARAM(style);
#endif

    RefPtr page = this->page();
    if (!page)
        return false;

    if (settings().useSystemAppearance())
        return page->useDarkAppearance();

#if ENABLE(DARK_MODE_CSS)
    if (colorScheme.contains(ColorScheme::Dark))
        return page->useDarkAppearance();
#endif

    if (RefPtr frame = this->frame(); frame && frame->isMainFrame() && !page->isUtilityPage()) {
        if (url().isAboutBlank() || !frame->loader().stateMachine().committedFirstRealDocumentLoad())
            return page->useDarkAppearance();
    }

    return false;
}

void Document::appearanceDidChange()
{
    styleScope().didChangeStyleSheetEnvironment();
    styleScope().evaluateMediaQueriesForAppearanceChange();
    updateElementsAffectedByMediaQueries();
    scheduleRenderingUpdate(RenderingUpdateStep::MediaQueryEvaluation);
    invalidateScrollbars();

    if (std::exchange(m_cachedThemeColor, Color()) != themeColor())
        themeColorChanged();
}

bool Document::useElevatedUserInterfaceLevel() const
{
    if (auto* documentPage = page())
        return documentPage->useElevatedUserInterfaceLevel();
    return false;
}

#if !ENABLE(ADAPTIVE_DARK_MODE)
void Document::adjustStyleColorOptionsIfNeeded(OptionSet<StyleColorOptions>&) const
{
}
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)

AXCustomColorModeController& Document::axCustomColorModeController()
{
    if (!m_axCustomColorModeController)
        m_axCustomColorModeController = makeUnique<AXCustomColorModeController>(*this);
    return *m_axCustomColorModeController;
}

void Document::adjustStyleColorOptionsIfNeeded(OptionSet<StyleColorOptions>& options) const
{
    if (isAXCustomColorModeActive())
        options.add(StyleColorOptions::UseDarkAppearance);
}

bool Document::isAXCustomColorModeActive() const
{
    if (RefPtr loader = this->loader(); loader && loader->forceDisableAXCustomColorMode())
        return false;

    RefPtr page = this->page();
    if (!page || !page->isAXCustomColorModeActive())
        return false;

    for (RefPtr<Frame> frame = this->frame(); frame; frame = frame->tree().parent()) {
        if (frame->isPrinting())
            return false;
    }

    return true;
}

#endif // ENABLE(ADAPTIVE_DARK_MODE)

OptionSet<StyleColorOptions> Document::styleColorOptions(const Style::ComputedStyle* style, StyleColorOptionsPurpose purpose) const
{
    OptionSet<StyleColorOptions> options;
    if (settings().useSystemAppearance())
        options.add(StyleColorOptions::UseSystemAppearance);
    if (useDarkAppearance(style))
        options.add(StyleColorOptions::UseDarkAppearance);
    if (useElevatedUserInterfaceLevel())
        options.add(StyleColorOptions::UseElevatedUserInterfaceLevel);

    if (purpose == StyleColorOptionsPurpose::Rendering)
        adjustStyleColorOptionsIfNeeded(options);

    return options;
}

CompositeOperator Document::compositeOperatorForBackgroundColor(const Color& color, const RenderElement& renderer) const
{
    if (!settings().punchOutWhiteBackgroundsInDarkMode() || !Color::isWhiteColor(color) || !renderer.useDarkAppearance()) [[likely]]
        return CompositeOperator::SourceOver;

    RefPtr frameView = view();
    if (!frameView)
        return CompositeOperator::SourceOver;

    // Mail on macOS uses a transparent view, and on iOS it is an opaque view. We need to
    // use different composite modes to get the right results in this case.
    return frameView->isTransparent() ? CompositeOperator::DestinationOut : CompositeOperator::DestinationIn;
}

bool Document::backgroundColorIsPunchedOut(const Color& color, const RenderElement& renderer) const
{
    auto compositeOperator = compositeOperatorForBackgroundColor(color, renderer);
    return compositeOperator == CompositeOperator::DestinationIn || compositeOperator == CompositeOperator::DestinationOut;
}

void Document::didAssociateFormControl(Element& element)
{
    RefPtr page = this->page();
    if (!page)
        return;
    if (!page->chrome().client().shouldNotifyOnFormChanges()
        && !eventListenerCountsOfType(eventNames().webkitassociateformcontrolsEvent).hasAny())
        return;

    auto isNewEntry = m_associatedFormControls.add(element).isNewEntry;
    if (isNewEntry && !m_didAssociateFormControlsTimer.isActive())
        m_didAssociateFormControlsTimer.startOneShot(isTopDocument() || hasHadUserInteraction() ? 0_s : 1_s);
}

void Document::didAssociateFormControlsTimerFired()
{
    Vector<GCPersistent<Element>> controls;
    for (auto& weakElement : std::exchange(m_associatedFormControls, { })) {
        if (auto* element = weakElement.get(); element && element->isConnected())
            controls.append(*element);
    }

    if (RefPtr page = this->page(); page && !controls.isEmpty()) {
        ASSERT(m_frame);
        page->chrome().client().didAssociateFormControls(controls, protect(frame()).releaseNonNull());
    }

    for (size_t i = 0; i < controls.size(); ++i) {
        auto& control = *controls[i];
        auto& event = Event::create(eventNames().webkitassociateformcontrolsEvent, Event::CanBubble::Yes, Event::IsCancelable::No, Event::IsComposed::Yes);
        event.setIsAutofillEvent();
        event.setTarget(&control);
        control.dispatchEvent(event);
    }
}

void Document::setCachedDOMCookies(const String& cookies)
{
    ASSERT(!isDOMCookieCacheValid());
    m_cachedDOMCookies = cookies;
    // The cookie cache is valid at most until we go back to the event loop.
    m_cookieCacheExpiryTimer.startOneShot(0_s);
}

void Document::invalidateDOMCookieCache()
{
    m_cookieCacheExpiryTimer.stop();
    m_cachedDOMCookies = String();
}

void Document::didLoadResourceSynchronously(const URL& url)
{
    // Synchronous resources loading can set cookies so we invalidate the cookies cache
    // in this case, to be safe.
    invalidateDOMCookieCache();

    if (RefPtr page = this->page())
        page->cookieJar().clearCacheForHost(url.host().toString());
}

std::optional<Vector<uint8_t>> Document::serializeAndWrapCryptoKey(CryptoKeyData&& keyData)
{
    RefPtr page = this->page();
    if (!page)
        return std::nullopt;

    return page->cryptoClient().serializeAndWrapCryptoKey(WTF::move(keyData));
}

std::optional<Vector<uint8_t>>Document::unwrapCryptoKey(const Vector<uint8_t>& wrappedKey)
{
    RefPtr page = this->page();
    if (!page)
        return std::nullopt;
    return page->cryptoClient().unwrapCryptoKey(wrappedKey);
}

Element* Document::activeElement()
{
    if (Element* element = treeScope().focusedElementInScope())
        return element;
    return bodyOrFrameset();
}

bool Document::hasFocus() const
{
    auto* page = this->page();
    if (!page || !page->focusController().isActive() || !page->focusController().isFocused())
        return false;
    if (auto* focusedFrame = page->focusController().focusedFrame()) {
        if (focusedFrame->tree().isDescendantOf(frame()))
            return true;
    }
    return false;
}

#if ENABLE(WIRELESS_PLAYBACK_TARGET)

void Document::addPlaybackTargetPickerClient(MediaPlaybackTargetClient& client)
{
    RefPtr page = this->page();
    if (!page)
        return;

    // FIXME: change this back to an ASSERT once https://webkit.org/b/144970 is fixed.
    m_clientToIDMap.removeNullReferences();
    if (m_clientToIDMap.contains(client))
        return;

    auto contextId = PlaybackTargetClientContextIdentifier::generate();
    m_clientToIDMap.add(client, contextId);
    m_idToClientMap.add(contextId, &client);
    page->addPlaybackTargetPickerClient(contextId);
}

void Document::removePlaybackTargetPickerClient(MediaPlaybackTargetClient& client)
{
    m_clientToIDMap.removeNullReferences();
    auto it = m_clientToIDMap.find(client);
    if (it == m_clientToIDMap.end())
        return;

    auto clientId = it->value;
    m_idToClientMap.remove(clientId);
    m_clientToIDMap.remove(client);

    if (RefPtr page = this->page())
        page->removePlaybackTargetPickerClient(clientId);
}

void Document::showPlaybackTargetPicker(MediaPlaybackTargetClient& client, bool isVideo, RouteSharingPolicy routeSharingPolicy, const String& routingContextUID)
{
    RefPtr page = this->page();
    if (!page)
        return;

    if (!frame())
        return;

    m_clientToIDMap.removeNullReferences();
    auto it = m_clientToIDMap.find(client);
    if (it == m_clientToIDMap.end())
        return;

    RefPtr view = frame()->view();
    if (!view)
        return;

    auto positionInMainFrameView = view->contentsToMainFrameView(view->windowToContents(flooredIntPoint(frame()->eventHandler().lastKnownMousePosition())));
    page->showPlaybackTargetPicker(it->value, positionInMainFrameView, isVideo, routeSharingPolicy, routingContextUID);
}

void Document::playbackTargetPickerClientStateDidChange(MediaPlaybackTargetClient& client, MediaProducerMediaStateFlags state)
{
    RefPtr page = this->page();
    if (!page)
        return;

    m_clientToIDMap.removeNullReferences();
    auto it = m_clientToIDMap.find(client);
    if (it == m_clientToIDMap.end())
        return;

    page->playbackTargetPickerClientStateDidChange(it->value, state);
}

void Document::playbackTargetAvailabilityDidChange(PlaybackTargetClientContextIdentifier contextId, bool available)
{
    auto it = m_idToClientMap.find(contextId);
    if (it == m_idToClientMap.end())
        return;

    if (RefPtr client = it->value.get())
        client->externalOutputDeviceAvailableDidChange(available);
}

void Document::setPlaybackTarget(PlaybackTargetClientContextIdentifier contextId, Ref<MediaPlaybackTarget>&& target)
{
    auto it = m_idToClientMap.find(contextId);
    if (it == m_idToClientMap.end())
        return;

    if (RefPtr client = it->value.get())
        client->setPlaybackTarget(target.copyRef());
}

void Document::setShouldPlayToPlaybackTarget(PlaybackTargetClientContextIdentifier contextId, bool shouldPlay)
{
    auto it = m_idToClientMap.find(contextId);
    if (it == m_idToClientMap.end())
        return;

    if (RefPtr client = it->value.get())
        client->setShouldPlayToPlaybackTarget(shouldPlay);
}

void Document::playbackTargetPickerWasDismissed(PlaybackTargetClientContextIdentifier contextId)
{
    auto it = m_idToClientMap.find(contextId);
    if (it == m_idToClientMap.end())
        return;

    if (RefPtr client = it->value.get())
        client->playbackTargetPickerWasDismissed();
}

#endif // ENABLE(WIRELESS_PLAYBACK_TARGET)

ShouldOpenExternalURLsPolicy Document::shouldOpenExternalURLsPolicyToPropagate() const
{
    if (RefPtr documentLoader = loader())
        return documentLoader->shouldOpenExternalURLsPolicyToPropagate();

    return ShouldOpenExternalURLsPolicy::ShouldNotAllow;
}

bool Document::shouldEnforceHTTP09Sandbox() const
{
    if (m_isSynthesized || !m_frame)
        return false;
    RefPtr documentLoader = m_frame->loader().activeDocumentLoader();
    return documentLoader && documentLoader->response().isHTTP09();
}

#if USE(QUICK_LOOK)

bool Document::shouldEnforceQuickLookSandbox() const
{
    if (m_isSynthesized || !m_frame)
        return false;
    RefPtr documentLoader = m_frame->loader().activeDocumentLoader();
    return documentLoader && documentLoader->response().isQuickLook();
}

void Document::applyQuickLookSandbox()
{
    Ref documentLoader = *m_frame->loader().activeDocumentLoader();
    auto documentURL = documentLoader->documentURL();
    auto& responseURL = documentLoader->responseURL();
    ASSERT(!documentURL.protocolIs(QLPreviewProtocol));
    ASSERT(responseURL.protocolIs(QLPreviewProtocol));

    setStorageBlockingPolicy(StorageBlockingPolicy::BlockAll);
    auto securityOrigin = SecurityOrigin::createNonLocalWithAllowedFilePath(responseURL, documentURL.fileSystemPath());
    setSecurityOriginPolicy(SecurityOriginPolicy::create(WTF::move(securityOrigin)));

    static NeverDestroyed<String> quickLookCSP = makeString("default-src "_s, QLPreviewProtocol, ": 'unsafe-inline'; base-uri 'none'; sandbox allow-same-origin allow-scripts"_s);
    RELEASE_ASSERT(contentSecurityPolicy());
    // The sandbox directive is only allowed if the policy is from an HTTP header.
    protect(contentSecurityPolicy())->didReceiveHeader(quickLookCSP, ContentSecurityPolicyHeaderType::Enforce, ContentSecurityPolicy::PolicyFrom::HTTPHeader, referrer());

    SandboxFlags sandboxFlagsToDisable { SandboxFlag::Navigation };
    if (isPluginDocument())
        sandboxFlagsToDisable.add(SandboxFlag::Plugins);
    disableSandboxFlags(sandboxFlagsToDisable);

    setReferrerPolicy(ReferrerPolicy::NoReferrer);
}

#endif

bool Document::shouldEnforceContentDispositionAttachmentSandbox() const
{
    if (!settings().contentDispositionAttachmentSandboxEnabled())
        return false;

    if (m_isSynthesized)
        return false;

    if (RefPtr documentLoader = m_frame ? m_frame->loader().activeDocumentLoader() : nullptr)
        return documentLoader->response().isAttachment();
    return false;
}

void Document::applyContentDispositionAttachmentSandbox()
{
    ASSERT(shouldEnforceContentDispositionAttachmentSandbox());

    setReferrerPolicy(ReferrerPolicy::NoReferrer);

    auto sandboxFlags = [this] -> SandboxFlags {
        if (isMediaDocument())
            return SandboxFlag::Origin;
        if (isPluginDocument()) {
            // This reads counterintuitively, but for PluginDocuments, we want all other
            // sandbox restrictions to still apply, inspite of the fact that the sandbox
            // should _not_ restrict plugin instantiation in configurations where we want
            // to display inline attachments despite the Content-Disposition header.
            return SandboxFlags::all() - SandboxFlag::Plugins;
        }
        return SandboxFlags::all();
    }();

    enforceSandboxFlags(sandboxFlags);
}

void Document::addDynamicMediaQueryDependentImage(HTMLImageElement& element)
{
    m_dynamicMediaQueryDependentImages.add(element);
}

void Document::removeDynamicMediaQueryDependentImage(HTMLImageElement& element)
{
    m_dynamicMediaQueryDependentImages.remove(element);
}

void Document::intersectionObserversInitialUpdateTimerFired()
{
    scheduleRenderingUpdate(RenderingUpdateStep::IntersectionObservations);
}

void Document::scheduleRenderingUpdate(OptionSet<RenderingUpdateStep> requestedSteps)
{
    if (m_intersectionObserversInitialUpdateTimer.isActive()) {
        m_intersectionObserversInitialUpdateTimer.stop();
        requestedSteps.add(RenderingUpdateStep::IntersectionObservations);
    }
    if (RefPtr page = this->page())
        page->scheduleRenderingUpdate(requestedSteps);
}

void Document::addIntersectionObserver(IntersectionObserver& observer)
{
    ASSERT(!m_localIntersectionObservers.contains(&observer));
    ASSERT(!m_remoteIntersectionObservers.contains(&observer));

    switch (observer.type()) {
    case IntersectionObserver::Type::Local:
        m_localIntersectionObservers.append(observer);
        break;

    case IntersectionObserver::Type::Remote:
        m_remoteIntersectionObservers.append(observer);
        break;
    }
}

void Document::removeIntersectionObserver(IntersectionObserver& observer)
{
    bool removed = false;

    switch (observer.type()) {
    case IntersectionObserver::Type::Local:
        ASSERT(!m_remoteIntersectionObservers.contains(&observer));
        removed = m_localIntersectionObservers.removeFirst(&observer);
        break;

    case IntersectionObserver::Type::Remote:
        ASSERT(!m_localIntersectionObservers.contains(&observer));
        removed = m_remoteIntersectionObservers.removeFirst(&observer);
        break;
    }

    ASSERT_UNUSED(removed, removed);
}

static void updateAndNotifyIntersectionObservers(const Vector<WeakPtr<IntersectionObserver>>& intersectionObservers, const Frame& hostFrame)
{
    Vector<WeakPtr<IntersectionObserver>> intersectionObserversWithPendingNotifications;

    for (auto& weakObserver : intersectionObservers) {
        RefPtr observer = weakObserver.get();
        if (!observer)
            continue;

        auto needNotify = observer->updateObservations(hostFrame);
        if (needNotify == IntersectionObserver::NeedNotify::Yes)
            intersectionObserversWithPendingNotifications.append(observer);
    }

    for (auto& weakObserver : intersectionObserversWithPendingNotifications) {
        if (RefPtr observer = weakObserver.get())
            observer->notify();
    }
}

void Document::updateRemoteIntersectionObservers()
{
    if (m_remoteIntersectionObservers.isEmpty())
        return;

    RefPtr page = this->page();
    if (!page)
        return;

    ASSERT(page->mainFrame().tree().containsRemoteFrame());

    RefPtr mainFrame = this->page()->mainFrame();
    if (!mainFrame)
        return;

    RefPtr frameView = view();
    if (!frameView)
        return;

    bool needsLayout = frameView->layoutContext().isLayoutPending() || (renderView() && renderView()->needsLayout());
    if (needsLayout || hasPendingStyleRecalc()) {
        scheduleRenderingUpdate(RenderingUpdateStep::IntersectionObservations);
        return;
    }

    updateAndNotifyIntersectionObservers(m_remoteIntersectionObservers, *mainFrame);
}

void Document::updateIntersectionObservers()
{
    RefPtr frame = this->frame();
    if (!frame)
        return;

    RefPtr frameView = view();
    if (!frameView)
        return;

    RefPtr page = this->page();
    if (!page || page->shouldDeferIntersectionObservations())
        return;

    bool needsLayout = frameView->layoutContext().isLayoutPending() || (renderView() && renderView()->needsLayout());
    if (needsLayout || hasPendingStyleRecalc()) {
        if (numberOfIntersectionObservers()) {
            LOG_WITH_STREAM(IntersectionObserver, stream << "Document " << this << " updateIntersectionObservations - needsLayout " << needsLayout << " or has pending style recalc " << hasPendingStyleRecalc() << "; scheduling another update");
            scheduleRenderingUpdate(RenderingUpdateStep::IntersectionObservations);
        }
        return;
    }

    updateAndNotifyIntersectionObservers(m_localIntersectionObservers, *frame);
    updateRemoteIntersectionObservers();
}

void Document::scheduleInitialIntersectionObservationUpdate()
{
    if (m_readyState == ReadyState::Complete)
        scheduleRenderingUpdate(RenderingUpdateStep::IntersectionObservations);
    else if (!m_intersectionObserversInitialUpdateTimer.isActive())
        m_intersectionObserversInitialUpdateTimer.startOneShot(intersectionObserversInitialUpdateDelay);
}

IntersectionObserverData& Document::ensureIntersectionObserverData()
{
    if (!m_intersectionObserverData)
        lazyInitialize(m_intersectionObserverData, makeUnique<IntersectionObserverData>());
    return *m_intersectionObserverData;
}

void Document::addResizeObserver(ResizeObserver& observer)
{
    if (!m_resizeObservers.contains(&observer))
        m_resizeObservers.append(observer);
}

void Document::removeResizeObserver(ResizeObserver& observer)
{
    m_resizeObservers.removeFirst(&observer);
}

bool Document::hasResizeObservers()
{
    return !m_resizeObservers.isEmpty();
}

size_t Document::gatherResizeObservations(size_t deeperThan)
{
    LOG_WITH_STREAM(ResizeObserver, stream << *this << " gatherResizeObservations");
    size_t minDepth = ResizeObserver::maxElementDepth();
    for (auto& weakObserver : borrow(m_resizeObservers).get()) {
        RefPtr observer = weakObserver.get();
        if (!observer || !observer->hasObservations())
            continue;
        auto depth = observer->gatherObservations(deeperThan);
        minDepth = std::min(minDepth, depth);
    }
    return minDepth;
}

size_t Document::gatherResizeObservationsForContainIntrinsicSize()
{
    if (!m_resizeObserverForContainIntrinsicSize)
        return ResizeObserver::maxElementDepth();

    LOG_WITH_STREAM(ResizeObserver, stream << *this << " gatherResizeObservationsForContainIntrinsicSize");
    return m_resizeObserverForContainIntrinsicSize->gatherObservations(0);
}

void Document::deliverResizeObservations()
{
    LOG_WITH_STREAM(ResizeObserver, stream << *this << " deliverResizeObservations");
    if (m_resizeObserverForContainIntrinsicSize)
        m_resizeObserverForContainIntrinsicSize->deliverObservations();

    auto observersToNotify = m_resizeObservers;
    for (auto& weakObserver : observersToNotify) {
        RefPtr observer = weakObserver.get();
        if (!observer || !observer->hasActiveObservations())
            continue;
        observer->deliverObservations();
    }
}

bool Document::hasSkippedResizeObservations() const
{
    for (const auto& observer : m_resizeObservers) {
        if (observer->hasSkippedObservations())
            return true;
    }
    return false;
}

void Document::setHasSkippedResizeObservations(bool skipped)
{
    for (auto& observer : m_resizeObservers)
        observer->setHasSkippedObservations(skipped);
}

void Document::updateResizeObservations(Page& page)
{
    if (quirks().shouldSilenceResizeObservers()) {
        addConsoleMessage(MessageSource::Other, MessageLevel::Info, "ResizeObservers silenced due to: http://webkit.org/b/258597"_s);
        return;
    }

    if (m_renderView) {
        // Per spec, this is recorded when ResizeObserver events are determined and delivered.
        // See https://drafts.csswg.org/css-anchor-position-1/#last-successful-position-option.
        auto lastSuccessfulPositionOptionMap = Style::AnchorPositionEvaluator::recordLastSuccessfulPositionOptions(m_renderView->positionTryBoxes());
        styleScope().setLastSuccessfulPositionOptionIndexMap(WTF::move(lastSuccessfulPositionOptionMap));
    }

    if (!hasResizeObservers() && !m_resizeObserverForContainIntrinsicSize && !m_contentVisibilityDocumentState)
        return;

    size_t resizeObserverDepth = 0;
    while (true) {
        // We need layout the whole frame tree here. Because ResizeObserver could observe element in other frame,
        // and it could change other frame in deliverResizeObservations().
        page.layoutIfNeeded();
        // If we have determined a change because of visibility we need to get up-to-date layout before reporting any values to resize observers.
        if (m_contentVisibilityDocumentState && m_contentVisibilityDocumentState->determineInitialVisibleContentVisibility() == HadInitialVisibleContentVisibilityDetermination::Yes)
            continue;

        // Start check resize observers;
        if (!resizeObserverDepth && gatherResizeObservationsForContainIntrinsicSize() != ResizeObserver::maxElementDepth())
            deliverResizeObservations();

        resizeObserverDepth = gatherResizeObservations(resizeObserverDepth);
        if (resizeObserverDepth == ResizeObserver::maxElementDepth())
            break;
        deliverResizeObservations();
    }

    if (hasSkippedResizeObservations()) {
        setHasSkippedResizeObservations(false);
        reportException("ResizeObserver loop completed with undelivered notifications."_s, 0, 0, url().string(), nullptr, nullptr);
        // Starting a new schedule the next round of notify.
        scheduleRenderingUpdate(RenderingUpdateStep::ResizeObservations);
    }
}

const AtomString& Document::dir() const
{
    auto* documentElement = dynamicDowncast<HTMLHtmlElement>(this->documentElement());
    return documentElement ? documentElement->dir() : nullAtom();
}

void Document::setDir(const AtomString& value)
{
    if (auto* documentElement = dynamicDowncast<HTMLHtmlElement>(this->documentElement()))
        documentElement->setAttributeWithoutSynchronization(dirAttr, value);
}

DOMSelection* Document::getSelection()
{
    if (RefPtr window = m_domWindow)
        return window->getSelection();
    return nullptr;
}

void Document::didInsertInDocumentShadowRoot(ShadowRoot& shadowRoot)
{
    ASSERT(shadowRoot.isConnected());
    ASSERT(!m_inDocumentShadowRoots.contains(shadowRoot));
    m_inDocumentShadowRoots.add(shadowRoot);
}

void Document::didRemoveInDocumentShadowRoot(ShadowRoot& shadowRoot)
{
    ASSERT(m_inDocumentShadowRoots.contains(shadowRoot));
    m_inDocumentShadowRoots.remove(shadowRoot);
}

void Document::orientationChanged(IntDegrees orientation)
{
    LOG(Events, "Document %p orientationChanged - orientation %d", this, orientation);
    dispatchWindowEvent(Event::create(eventNames().orientationchangeEvent, Event::CanBubble::No, Event::IsCancelable::No));
    if (m_orientationNotifier)
        m_orientationNotifier->orientationChanged(orientation);
}

OrientationNotifier& Document::orientationNotifier()
{
    if (!m_orientationNotifier)
        lazyInitialize(m_orientationNotifier, makeUnique<OrientationNotifier>(currentOrientation(protect(frame()))));
    return *m_orientationNotifier;
}

#if ENABLE(MEDIA_STREAM)
static bool isSourceMatchingMediaCaptureKind(const RealtimeMediaSource& source, MediaProducerMediaCaptureKind kind)
{
    switch (kind) {
    case MediaProducerMediaCaptureKind::Microphone:
        return source.deviceType() == CaptureDevice::DeviceType::Microphone;
    case MediaProducerMediaCaptureKind::Camera:
        return source.deviceType() == CaptureDevice::DeviceType::Camera;
    case MediaProducerMediaCaptureKind::Display: {
        return CaptureDevice::isVideoScreenShare(source.deviceType());
    }
    case MediaProducerMediaCaptureKind::SystemAudio:
        return source.deviceType() == CaptureDevice::DeviceType::SystemAudio;
    case MediaProducerMediaCaptureKind::EveryKind:
        return true;
    }
    RELEASE_ASSERT_NOT_REACHED();
    return false;
}

void Document::stopMediaCapture(MediaProducerMediaCaptureKind kind)
{
    bool didEndCapture = false;
    auto captureSources = m_captureSources;
    for (auto& source : captureSources) {
        if (isSourceMatchingMediaCaptureKind(source.get(), kind)) {
            source->endImmediatly();
            didEndCapture = true;
        }
    }
    if (didEndCapture)
        updateIsPlayingMedia();
}

void Document::mediaStreamCaptureStateChanged()
{
    updateSleepDisablerIfNeeded();

    if (!MediaProducer::isCapturing(m_mediaState))
        return;

    forEachMediaElement([] (HTMLMediaElement& element) {
        element.mediaStreamCaptureStarted();
    });
}

void Document::updateVideoCaptureStateForMicrophoneInterruption(bool isMicrophoneInterrupted)
{
    RELEASE_LOG_INFO(WebRTC, "Document::updateVideoCaptureStateForMicrophoneInterruption %d", isMicrophoneInterrupted);

    RefPtr page = this->page();
    if (!page)
        return;

    for (auto& weakDocument : allDocuments()) {
        auto* document = weakDocument.get();
        if (!document || page.get() != document->page())
            continue;
        for (Ref captureSource : document->m_captureSources) {
            if (!captureSource->isEnded() && captureSource->deviceType() == CaptureDevice::DeviceType::Camera)
                captureSource->setMuted(isMicrophoneInterrupted);
        }
    }
}
#endif // ENABLE(MEDIA_STREAM)

const AtomString& Document::bgColor() const
{
    auto* bodyElement = body();
    if (!bodyElement)
        return emptyAtom();
    return bodyElement->attributeWithoutSynchronization(bgcolorAttr);
}

void Document::setBgColor(const AtomString& value)
{
    if (auto* bodyElement = body())
        bodyElement->setAttributeWithoutSynchronization(bgcolorAttr, value);
}

const AtomString& Document::fgColor() const
{
    auto* bodyElement = body();
    return bodyElement ? bodyElement->attributeWithoutSynchronization(textAttr) : emptyAtom();
}

void Document::setFgColor(const AtomString& value)
{
    if (auto* bodyElement = body())
        bodyElement->setAttributeWithoutSynchronization(textAttr, value);
}

const AtomString& Document::alinkColor() const
{
    auto* bodyElement = body();
    return bodyElement ? bodyElement->attributeWithoutSynchronization(alinkAttr) : emptyAtom();
}

void Document::setAlinkColor(const AtomString& value)
{
    if (auto* bodyElement = body())
        bodyElement->setAttributeWithoutSynchronization(alinkAttr, value);
}

const AtomString& Document::linkColorForBindings() const
{
    auto* bodyElement = body();
    return bodyElement ? bodyElement->attributeWithoutSynchronization(linkAttr) : emptyAtom();
}

void Document::setLinkColorForBindings(const AtomString& value)
{
    if (auto* bodyElement = body())
        bodyElement->setAttributeWithoutSynchronization(linkAttr, value);
}

const AtomString& Document::vlinkColor() const
{
    auto* bodyElement = body();
    return bodyElement ? bodyElement->attributeWithoutSynchronization(vlinkAttr) : emptyAtom();
}

void Document::setVlinkColor(const AtomString& value)
{
    if (auto* bodyElement = body())
        bodyElement->setAttributeWithoutSynchronization(vlinkAttr, value);
}

class Document::LoggerObserver final : public Logger::Observer {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(LoggerObserver);
public:
    LoggerObserver(Document& document, Ref<Logger>&& logger)
        : m_document(document)
        , m_logger(WTF::move(logger))
    {
        m_logger->addObserver(*this);
    }

    ~LoggerObserver() final
    {
        m_logger->removeObserver(*this);
    }

    void didLogMessage(const WTFLogChannel& channel, WTFLogLevel level, std::optional<WTFLogLocation> location, Vector<JSONLogValue>&& logMessages) final
    {
        if (!isMainThread()) {
            callOnMainThread([weakDocument = m_document, channel, level, location, logMessages = WTF::move(logMessages)] mutable {
                if (auto* document = weakDocument.get())
                    document->didLogMessage(channel, level, location, WTF::move(logMessages));
            });
            return;
        }
        if (auto* document = m_document.get())
            document->didLogMessage(channel, level, location, WTF::move(logMessages));
    }

private:
    GCWeak<Document, WeakPtrImplWithEventTargetData> m_document;
    const Ref<Logger> m_logger;
};

Logger& Document::logger()
{
    if (!m_logger) {
        Ref logger = Logger::create(this);
        lazyInitialize(m_logger, logger.copyRef());
        RefPtr page = this->page();
        logger->setEnabled(this, isAlwaysOnLoggingAllowed());
        runAfterDeath(*this, [observer = makeUnique<LoggerObserver>(*this, logger.copyRef())] { });
        bool hasFrontends = InspectorInstrumentationPublic::hasFrontends();
        logger->setHasEnabledInspector(hasFrontends);
    }

    return *m_logger;
}

std::optional<PageIdentifier> Document::pageID() const
{
    if (auto* page = this->page())
        return page->identifier();
    return std::nullopt;
}

void Document::registerArticleElement(Element& article)
{
    m_articleElements.add(article);
}

void Document::unregisterArticleElement(Element& article)
{
    m_articleElements.remove(article);
    if (m_mainArticleElement == &article)
        m_mainArticleElement = nullptr;
}

void Document::updateMainArticleElementAfterLayout()
{
    ASSERT(page() && page()->requestedLayoutMilestones().contains(LayoutMilestone::DidRenderSignificantAmountOfText));

    // If there are too many article elements on the page, don't consider any one of them to be "main content".
    const unsigned maxNumberOfArticlesBeforeIgnoringMainContentArticle = 10;

    // We consider an article to be main content if it is either:
    // 1. The only article element in the document.
    // 2. Much taller than the next tallest article, and also much larger than the viewport.
    const float minimumSecondTallestArticleHeightFactor = 4;
    const float minimumViewportAreaFactor = 5;

    m_mainArticleElement = nullptr;

    auto numberOfArticles = m_articleElements.computeSize();
    if (!numberOfArticles || numberOfArticles > maxNumberOfArticlesBeforeIgnoringMainContentArticle)
        return;

    Element* tallestArticle = nullptr;
    float tallestArticleHeight = 0;
    float tallestArticleWidth = 0;
    float secondTallestArticleHeight = 0;

    for (auto& weakArticle : m_articleElements) {
        auto* article = weakArticle.get();
        if (!article)
            continue;
        CheckedPtr box = article->renderBox();
        float height = box ? box->borderBoxHeight().toFloat() : 0;
        if (height >= tallestArticleHeight) {
            secondTallestArticleHeight = tallestArticleHeight;
            tallestArticleHeight = height;
            tallestArticleWidth = box ? box->borderBoxWidth().toFloat() : 0;
            tallestArticle = article;
        } else if (height >= secondTallestArticleHeight)
            secondTallestArticleHeight = height;
    }

    if (numberOfArticles == 1) {
        m_mainArticleElement = tallestArticle;
        return;
    }

    if (tallestArticleHeight < minimumSecondTallestArticleHeightFactor * secondTallestArticleHeight)
        return;

    RefPtr view = this->view();
    if (!view)
        return;

    auto viewportSize = view->layoutViewportRect().size();
    if (tallestArticleWidth * tallestArticleHeight < minimumViewportAreaFactor * (viewportSize.width() * viewportSize.height()).toFloat())
        return;

    m_mainArticleElement = tallestArticle;
}

bool Document::hasRequestedPageSpecificStorageAccessWithUserInteraction(const RegistrableDomain& domain)
{
    return m_registrableDomainRequestedPageSpecificStorageAccessWithUserInteraction == domain;
}

void Document::setHasRequestedPageSpecificStorageAccessWithUserInteraction(const RegistrableDomain& domain)
{
    m_registrableDomainRequestedPageSpecificStorageAccessWithUserInteraction = domain;
}

void Document::wasLoadedWithDataTransferFromPrevalentResource()
{
    downgradeReferrerToRegistrableDomain();
}

void Document::downgradeReferrerToRegistrableDomain()
{
    URL referrerURL { referrer().releaseImpl() };
    if (referrerURL.isEmpty())
        return;

    auto domainString = RegistrableDomain { referrerURL }.string();
    if (domainString.isEmpty())
        return;

    if (auto port = referrerURL.port())
        m_referrerOverride = makeString(referrerURL.protocol(), "://"_s, domainString, ':', *port, '/');
    else
        m_referrerOverride = makeString(referrerURL.protocol(), "://"_s, domainString, '/');
}

AnimationTimelinesController& Document::ensureTimelinesController()
{
    if (!m_timelinesController)
        lazyInitialize(m_timelinesController, makeUnique<AnimationTimelinesController>(*this));
    return *m_timelinesController;
}

bool Document::hasProgressBasedScrollDrivenAnimation() const
{
    return m_timelinesController && m_timelinesController->hasProgressBasedScrollDrivenAnimation();
}

StyleOriginatedTimelinesController& Document::ensureStyleOriginatedTimelinesController()
{
    if (!m_styleOriginatedTimelinesController)
        lazyInitialize(m_styleOriginatedTimelinesController, makeUnique<StyleOriginatedTimelinesController>());
    return *m_styleOriginatedTimelinesController.get();
}

AnimationTriggersController& Document::ensureAnimationTriggersController()
{
    if (!m_animationTriggersController)
        lazyInitialize(m_animationTriggersController, makeUnique<AnimationTriggersController>(*this));
    return *m_animationTriggersController;
}

void Document::updateAnimationsAndSendEvents()
{
    RefPtr window = this->window();
    if (!window)
        return;

    if (CheckedPtr timelinesController = this->timelinesController())
        timelinesController->updateAnimationsAndSendEvents(window->frozenNowTimestamp());
}

void Document::updateStaleScrollTimelines()
{
    if (CheckedPtr timelinesController = this->timelinesController())
        timelinesController->updateStaleScrollTimelines();
}

#if ENABLE(THREADED_ANIMATIONS)
void Document::runPostRenderingUpdateAnimationTasks()
{
    if (CheckedPtr timelinesController = this->timelinesController())
        timelinesController->runPostRenderingUpdateTasks();
}
#endif

DocumentTimeline& Document::timeline()
{
    if (!m_timeline)
        m_timeline = DocumentTimeline::create(*this);

    return *m_timeline;
}

Vector<GCPersistent<WebAnimation>> Document::getAnimations()
{
    return matchingAnimations([](Element& target) {
        return !target.containingShadowRoot();
    });
}

Vector<GCPersistent<WebAnimation>> Document::matchingAnimations(NOESCAPE const Function<bool(Element&)>& function)
{
    // For the list of animations to be current, we need to account for any pending CSS changes,
    // such as updates to CSS Animations and CSS Transitions. This requires updating layout as
    // well since resolving layout-dependent media queries could yield animations.
    if (auto* owner = ownerElement())
        owner->document().updateLayout();
    updateStyleIfNeeded();

    Vector<GCPersistent<WebAnimation>> animations;

    auto effectCanBeListed = [&](AnimationEffect* effect) {
        if (is<CustomEffect>(effect))
            return true;

        if (auto* keyframeEffect = dynamicDowncast<KeyframeEffect>(effect)) {
            auto* target = keyframeEffect->target();
            return target && target->isConnected() && &target->document() == this && function(*target);
        }

        return false;
    };

    for (auto& weakAnimation : WebAnimation::instances()) {
        if (auto* animation = weakAnimation.get(); animation && animation->isRelevant() && effectCanBeListed(animation->effect()))
            animations.append(*animation);
    }

    std::ranges::stable_sort(animations, [](auto& lhs, auto& rhs) {
        return compareAnimationsByCompositeOrder(*lhs, *rhs);
    });

    return animations;
}

void Document::keyframesRuleDidChange(const String& name)
{
    for (auto& weakAnimation : WebAnimation::instances()) {
        auto* cssAnimation = dynamicDowncast<CSSAnimation>(weakAnimation);
        if (!cssAnimation || !cssAnimation->isRelevant())
            continue;

        if (cssAnimation->animationName() != name)
            continue;

        auto owningElement = cssAnimation->owningElement();
        if (!owningElement || !owningElement->element->isConnected() || &owningElement->element->document() != this)
            continue;

        cssAnimation->keyframesRuleDidChange();
    }
}

void Document::addPopoverToList(PopoverListType listType, HTMLElement& popover)
{
    auto& list = listType == PopoverListType::Auto ? m_autoPopoverList : m_hintPopoverList;
#if ENABLE(IOS_TOUCH_EVENTS)
    bool neededEventHandling = needsPointerEventHandlingForPopoverOrDialog();
#endif
    bool isNewEntry = list.add(*this, popover);
#if ENABLE(IOS_TOUCH_EVENTS)
    if (!neededEventHandling) {
        invalidateRenderingDependentRegions();
        invalidateEventListenerRegions();
    }
#endif
    RELEASE_ASSERT(isNewEntry);
}

void Document::removePopoverFromList(PopoverListType listType, HTMLElement& popover)
{
    auto& list = listType == PopoverListType::Auto ? m_autoPopoverList : m_hintPopoverList;
    list.remove(*this, popover);
#if ENABLE(IOS_TOUCH_EVENTS)
    if (!needsPointerEventHandlingForPopoverOrDialog()) {
        invalidateRenderingDependentRegions();
        invalidateEventListenerRegions();
    }
#endif
}

void Document::addOpenDialog(HTMLDialogElement& dialog)
{
    m_openDialogsList.add(*this, dialog);
}

void Document::removeOpenDialog(HTMLDialogElement& dialog)
{
    m_openDialogsList.remove(*this, dialog);
}

void Document::addTopLayerElement(Element& element)
{
    RELEASE_ASSERT(&element.document() == this && !element.isInTopLayer());
    bool isNewEntry = m_topLayerElements.add(*this, element);
    RELEASE_ASSERT(isNewEntry);
    auto* candidatePopover = dynamicDowncast<HTMLElement>(element);
    if (!candidatePopover)
        return;

#if ENABLE(FULLSCREEN_API)
    if (candidatePopover->hasFullscreenFlag())
        return;
#endif

    auto* dialogElement = dynamicDowncast<HTMLDialogElement>(*candidatePopover);
    if (dialogElement && dialogElement->isModal())
        return;

    if (candidatePopover->popoverState() == PopoverState::Auto || candidatePopover->popoverState() == PopoverState::Hint) {
        bool asHint = candidatePopover->popoverData() && candidatePopover->popoverData()->showingAsHint();
        addPopoverToList(asHint ? PopoverListType::Hint : PopoverListType::Auto, *candidatePopover);
    }
}

void Document::removeTopLayerElement(Element& element)
{
    RELEASE_ASSERT(&element.document() == this && element.isInTopLayer());
    bool didRemove = m_topLayerElements.remove(*this, element);
    RELEASE_ASSERT(didRemove);
    if (auto* candidatePopover = dynamicDowncast<HTMLElement>(element); candidatePopover && candidatePopover->isPopoverShowing()) {
        if (candidatePopover->popoverState() == PopoverState::Auto || candidatePopover->popoverState() == PopoverState::Hint) {
            bool asHint = candidatePopover->popoverData() && candidatePopover->popoverData()->showingAsHint();
            removePopoverFromList(asHint ? PopoverListType::Hint : PopoverListType::Auto, *candidatePopover);
        }
    }
}

HTMLDialogElement* Document::activeModalDialog() const
{
    for (auto& element : m_topLayerElements | std::views::reverse) {
        if (auto* dialog = dynamicDowncast<HTMLDialogElement>(element.get()); dialog && dialog->isModal())
            return dialog;
    }

    return nullptr;
}

HTMLElement* Document::topmostAutoPopover() const
{
    if (m_autoPopoverList.isEmpty())
        return nullptr;
    return &m_autoPopoverList.last();
}

HTMLElement* Document::topmostHintPopover() const
{
    if (m_hintPopoverList.isEmpty())
        return nullptr;
    return &m_hintPopoverList.last();
}

// Popover ancestor relationships are defined over the flat/composed tree, so a hint popover
// slotted into shadow content is still considered nested inside its host's popover. See the
// "nearest inclusive open popover" definition: https://html.spec.whatwg.org/#nearest-inclusive-open-popover
HTMLElement* Document::nearestOpenHintAncestor(Element& element) const
{
    for (auto& ancestor : composedTreeLineage(element)) {
        auto* htmlElement = dynamicDowncast<HTMLElement>(ancestor);
        if (htmlElement && htmlElement->popoverData()
            && htmlElement->popoverData()->showingAsHint()
            && htmlElement->popoverData()->visibilityState() == PopoverVisibilityState::Showing)
            return htmlElement;
    }
    return nullptr;
}

void Document::closeAllHintPopovers(FocusPreviousElement focusPreviousElement, FireEvents fireEvents)
{
    while (auto* popover = topmostHintPopover())
        popover->hidePopoverInternal(focusPreviousElement, fireEvents);
    m_popoverHintPointerDownTarget = nullptr;
}

void Document::closeHintPopoversUntil(const HTMLElement* endpoint, FocusPreviousElement focusPreviousElement, FireEvents fireEvents)
{
    if (!endpoint)
        return closeAllHintPopovers(focusPreviousElement, fireEvents);

    while (auto* topHint = topmostHintPopover()) {
        if (topHint == endpoint)
            break;
        topHint->hidePopoverInternal(focusPreviousElement, fireEvents);
    }
}

// Used when a dialog is shown or an element enters fullscreen. Such an element joins the top layer
// and must light-dismiss every popover that is not one of its ancestors: auto popovers up to the
// nearest ancestor auto, and hint popovers up to the nearest ancestor hint. Both are dismissed
// unconditionally — an unrelated auto must still be hidden even when the element is nested inside a
// hint (in which case there is no ancestor auto and every auto is hidden).
void Document::hidePopoversForTopLayerElement(Element& element, FireEvents fireEvents)
{
    auto* hideUntil = element.topmostPopoverAncestor(Element::TopLayerElementType::Other);
    auto* hintAncestor = nearestOpenHintAncestor(element);
    hideAutoPopoversUntil(hideUntil, FocusPreviousElement::No, fireEvents);
    closeHintPopoversUntil(hintAncestor, FocusPreviousElement::No, fireEvents);
}

HTMLDialogElement* Document::nearestClickedDialog(const PointerEvent& event, Node& target) const
{
    auto* currentNode = dynamicDowncast<Element>(&target);
    auto* dialog = dynamicDowncast<HTMLDialogElement>(currentNode);

    if (dialog) {
        Ref dialogRect = dialog->getBoundingClientRect();
        auto insideBounds = event.clientX() >= dialogRect->left()
            && event.clientX() < dialogRect->right()
            && event.clientY() >= dialogRect->top()
            && event.clientY() < dialogRect->bottom();
        if (dialog->isOpen() && dialog->isModal() && !insideBounds)
            return nullptr;
    }

    do {
        if (dialog && dialog->isOpen())
            return dialog;

        currentNode = currentNode->parentElementInComposedTree();
        if (!currentNode)
            break;
        dialog = dynamicDowncast<HTMLDialogElement>(*currentNode);
    } while (currentNode);

    return nullptr;
}

// https://html.spec.whatwg.org/#hide-all-popovers-until
void Document::hideAutoPopoversUntil(HTMLElement* endpoint, FocusPreviousElement focusPreviousElement, FireEvents fireEvents)
{
    auto closeAllAutoPopovers = [&]() {
        while (auto* popover = topmostAutoPopover())
            popover->hidePopoverInternal(focusPreviousElement, fireEvents);
    };

    if (!endpoint) {
        closeAllAutoPopovers();
        return;
    }

    bool repeatingHide = false;
    do {
        Element* lastToHide = nullptr;
        bool foundEndPoint = false;
        for (auto& popover : autoPopoverList()) {
            if (popover.ptr() == endpoint)
                foundEndPoint = true;
            else if (foundEndPoint) {
                lastToHide = popover.ptr();
                break;
            }
        }
        if (!foundEndPoint) {
            closeAllAutoPopovers();
            return;
        }
        while (lastToHide && lastToHide->isPopoverShowing()) {
            auto* topmostAutoPopover = this->topmostAutoPopover();
            if (!topmostAutoPopover)
                break;
            topmostAutoPopover->hidePopoverInternal(focusPreviousElement, fireEvents);
        }
        repeatingHide = m_autoPopoverList.contains(*endpoint) && topmostAutoPopover() != endpoint;
        if (repeatingHide)
            fireEvents = FireEvents::No;
    } while (repeatingHide);
}

// https://html.spec.whatwg.org/#popover-light-dismiss
void Document::handlePopoverLightDismiss(const PointerEvent& event, Node& target)
{
    ASSERT(event.isTrusted());

    auto* topmostAutoPopover = this->topmostAutoPopover();
    auto* topmostHintPopover = this->topmostHintPopover();
    if (!topmostAutoPopover && !topmostHintPopover)
        return;

    auto* popoverToAvoidHiding = [&] -> HTMLElement* {
        auto [clickedPopover, invokerPopover] = [&]() {
            HTMLElement* clickedPopover = nullptr;
            HTMLElement* invokerPopover = nullptr;
            auto isShowingAutoPopover = [](HTMLElement& element) -> bool {
                // A popover=auto demoted into the hint stack (showingAsHint()) lives in
                // m_hintPopoverList, not m_autoPopoverList, so it must not be treated as an
                // "effective auto" here -- hideAutoPopoversUntil() would never find it as an
                // endpoint and would fall back to closing every unrelated auto popover.
                return element.popoverState() == PopoverState::Auto && !element.popoverData()->showingAsHint() && element.popoverData()->visibilityState() == PopoverVisibilityState::Showing;
            };
            auto checkElement = [&](Element& element) {
                if (auto* htmlElement = dynamicDowncast<HTMLElement>(element)) {
                    if (!clickedPopover && isShowingAutoPopover(*htmlElement))
                        clickedPopover = htmlElement;

                    if (!invokerPopover) {
                        if (auto* button = dynamicDowncast<HTMLButtonElement>(*htmlElement)) {
                            if (auto* popover = dynamicDowncast<HTMLElement>(button->commandForElement()); popover && isShowingAutoPopover(*popover))
                                invokerPopover = popover;
                            else if (auto* popover = button->popoverTargetElement(); popover && isShowingAutoPopover(*popover))
                                invokerPopover = popover;
                        } else if (auto* input = dynamicDowncast<HTMLInputElement>(*htmlElement)) {
                            if (auto* popover = input->popoverTargetElement(); popover && isShowingAutoPopover(*popover))
                                invokerPopover = popover;
                        } else if (settings().htmlEnhancedSelectEnabled()) {
                            if (auto* select = dynamicDowncast<HTMLSelectElement>(*htmlElement)) {
                                if (auto* popover = select->pickerPopoverElement(); popover && isShowingAutoPopover(*popover))
                                    invokerPopover = popover;
                            }
                        }
                    }
                }
            };
            if (auto* targetElement = dynamicDowncast<Element>(target))
                checkElement(*targetElement);
            if (!clickedPopover || !invokerPopover) {
                for (auto& element : composedTreeAncestors(target)) {
                    checkElement(element);
                    if (clickedPopover && invokerPopover)
                        break;
                }
            }
            return std::tuple { clickedPopover, invokerPopover };
        }();

        auto highestInTopLayer = [&](HTMLElement* first, HTMLElement* second) -> HTMLElement* {
            if (!first || first == second)
                return second;
            if (!second)
                return first;
            for (auto& element : m_autoPopoverList | std::views::reverse) {
                if (element.ptr() == first || element.ptr() == second)
                    return element.ptr();
            }
            ASSERT_NOT_REACHED();
            return nullptr;
        };
        return highestInTopLayer(clickedPopover, invokerPopover);
    }();

    // Find the showing hint popover (if any) that contains the pointer target.
    HTMLElement* clickedHintPopover = nullptr;
    if (auto* targetElement = dynamicDowncast<Element>(target))
        clickedHintPopover = nearestOpenHintAncestor(*targetElement);
    else if (auto* parent = target.parentElementInComposedTree())
        clickedHintPopover = nearestOpenHintAncestor(*parent);

    if (event.type() == eventNames().pointerdownEvent) {
        m_popoverPointerDownTarget = popoverToAvoidHiding;
        m_popoverHintPointerDownTarget = clickedHintPopover;
        return;
    }

    ASSERT(event.type() == eventNames().pointerupEvent);

    bool clickedInsideHint = clickedHintPopover || m_popoverHintPointerDownTarget;

    if (clickedInsideHint) {
        // Click was inside a hint popover — close hints stacked above the clicked one, keep the
        // clicked hint, but still light-dismiss auto popovers that are not ancestors of the click
        // (popoverToAvoidHiding is the nearest auto containing the click).
        if (clickedHintPopover && m_popoverHintPointerDownTarget == clickedHintPopover)
            closeHintPopoversUntil(clickedHintPopover, FocusPreviousElement::No, FireEvents::Yes);
        if (m_popoverPointerDownTarget == popoverToAvoidHiding)
            hideAutoPopoversUntil(popoverToAvoidHiding, FocusPreviousElement::No, FireEvents::Yes);
    } else {
        // Click was outside all hint popovers — perform auto and hint light dismiss.
        if (m_popoverPointerDownTarget == popoverToAvoidHiding)
            hideAutoPopoversUntil(popoverToAvoidHiding, FocusPreviousElement::No, FireEvents::Yes);
        closeAllHintPopovers(FocusPreviousElement::No, FireEvents::Yes);
    }

    m_popoverPointerDownTarget = nullptr;
    m_popoverHintPointerDownTarget = nullptr;
}

// https://html.spec.whatwg.org/multipage/interactive-elements.html#dialog-light-dismiss
void Document::handleDialogLightDismiss(const PointerEvent& event, Node& target)
{
    ASSERT(event.isTrusted());

    if (m_openDialogsList.isEmpty())
        return;

    auto* ancestor = nearestClickedDialog(event, target);

    if (event.type() == eventNames().pointerdownEvent) {
        m_dialogPointerDownTarget = ancestor;
        return;
    }

    ASSERT(event.type() == eventNames().pointerupEvent);

    bool sameTarget = ancestor == m_dialogPointerDownTarget;

    m_dialogPointerDownTarget = nullptr;

    if (!sameTarget)
        return;

    auto* topMostDialog = &m_openDialogsList.last();

    if (ancestor == topMostDialog)
        return;

    if (topMostDialog->computedClosedByState() != ClosedByState::Any)
        return;

    topMostDialog->requestClose(nullString());
}

#if ENABLE(ATTACHMENT_ELEMENT)

void Document::registerAttachmentIdentifier(const String& identifier, const AttachmentAssociatedElement& element)
{
    protect(editor())->registerAttachmentIdentifier(identifier, element);
}

void Document::didInsertAttachmentElement(HTMLAttachmentElement& attachment)
{
    auto identifier = attachment.uniqueIdentifier();
    auto previousIdentifier = identifier;
    bool previousIdentifierIsNotUnique = !previousIdentifier.isEmpty() && m_attachmentIdentifierToElementMap.contains(previousIdentifier);
    if (identifier.isEmpty() || previousIdentifierIsNotUnique) {
        previousIdentifier = identifier;
        identifier = createVersion4UUIDStringWeak();
        attachment.setUniqueIdentifier(identifier);
    }

    m_attachmentIdentifierToElementMap.set(*this, identifier, attachment);

    // FIXME: Can this null check for Frame be removed?
    if (frame()) {
        Ref editor = this->editor();
        if (previousIdentifierIsNotUnique)
            editor->cloneAttachmentData(previousIdentifier, identifier);
        editor->didInsertAttachmentElement(attachment);
    }
}

void Document::didRemoveAttachmentElement(HTMLAttachmentElement& attachment)
{
    auto identifier = attachment.uniqueIdentifier();
    if (!identifier)
        return;

    m_attachmentIdentifierToElementMap.remove(*this, identifier);

    // FIXME: Can this null check for Frame be removed?
    if (frame())
        protect(editor())->didRemoveAttachmentElement(attachment);
}

Vector<GCPersistent<HTMLAttachmentElement>> Document::attachmentElements() const
{
    auto values = m_attachmentIdentifierToElementMap.values();
    return WTF::map(values, [](auto& element) {
        return GCPersistent { *element };
    });
}

HTMLAttachmentElement* Document::attachmentForIdentifier(const String& identifier) const
{
    return m_attachmentIdentifierToElementMap.get(identifier);
}

#endif // ENABLE(ATTACHMENT_ELEMENT)

static MessageSource messageSourceForWTFLogChannel(const WTFLogChannel& channel)
{
    auto channelName = unsafeSpan(channel.name);
    if (equalLettersIgnoringASCIICase(channelName, "media"_s))
        return MessageSource::Media;

    if (equalLettersIgnoringASCIICase(channelName, "webrtc"_s))
        return MessageSource::WebRTC;

    if (equalLettersIgnoringASCIICase(channelName, "mediasource"_s))
        return MessageSource::MediaSource;

    return MessageSource::Other;
}

NODELETE static MessageLevel messageLevelFromWTFLogLevel(WTFLogLevel level)
{
    switch (level) {
    case WTFLogLevel::Always:
        return MessageLevel::Log;
    case WTFLogLevel::Error:
        return MessageLevel::Error;
        break;
    case WTFLogLevel::Warning:
        return MessageLevel::Warning;
        break;
    case WTFLogLevel::Info:
        return MessageLevel::Info;
        break;
    case WTFLogLevel::Debug:
        return MessageLevel::Debug;
        break;
    }

    ASSERT_NOT_REACHED();
    return MessageLevel::Log;
}

void Document::didLogMessage(const WTFLogChannel& channel, WTFLogLevel level, std::optional<WTFLogLocation> location, Vector<JSONLogValue>&& logMessages)
{
    if (!isMainThread()) {
        postTask([weakThis = GCWeak { *this }, channel, level, location, logMessages = WTF::move(logMessages)](auto&) mutable {
            if (auto* document = weakThis.get())
                document->didLogMessage(channel, level, location, WTF::move(logMessages));
        });
        return;
    }
    RefPtr page = this->page();
    if (!page)
        return;

    ASSERT(isAlwaysOnLoggingAllowed());

    auto messageSource = messageSourceForWTFLogChannel(channel);
    if (messageSource == MessageSource::Other)
        return;

    queueTask(TaskSource::InternalAsyncTask, [weakThis = GCWeak { *this }, level, messageSource, logMessages = WTF::move(logMessages)] mutable {
        auto* document = weakThis.get();
        if (!document || !document->page())
            return;

        auto messageLevel = messageLevelFromWTFLogLevel(level);
        auto* globalObject = mainWorldGlobalObject(protect(document->frame()));
        auto message = makeUnique<Inspector::ConsoleMessage>(messageSource, MessageType::Log, messageLevel, WTF::move(logMessages), globalObject);
        document->addConsoleMessage(WTF::move(message));
    });
}

void Document::setServiceWorkerConnection(RefPtr<SWClientConnection>&& serviceWorkerConnection)
{
    if (m_serviceWorkerConnection == serviceWorkerConnection || m_hasPreparedForDestruction || m_isSuspended)
        return;

    if (RefPtr oldServiceWorkerConnection = m_serviceWorkerConnection)
        oldServiceWorkerConnection->unregisterServiceWorkerClient(identifier());

    m_serviceWorkerConnection = WTF::move(serviceWorkerConnection);
    updateServiceWorkerClientData();
}

void Document::updateServiceWorkerClientData()
{
    RefPtr serviceWorkerConnection = m_serviceWorkerConnection;
    if (!serviceWorkerConnection)
        return;

    Ref storageTopOrigin = this->storageTopOrigin();
    if (!storageTopOrigin->isHTTPFamily() && !LegacySchemeRegistry::shouldTreatURLSchemeAsAllowingServiceWorkerClients(storageTopOrigin->protocol()) && !(page() && page()->isServiceWorkerPage()))
        return;

    auto controllingServiceWorkerRegistrationIdentifier = activeServiceWorker() ? std::make_optional<ServiceWorkerRegistrationIdentifier>(activeServiceWorker()->registrationIdentifier()) : std::nullopt;
    serviceWorkerConnection->registerServiceWorkerClient(storageClientOrigin(), ServiceWorkerClientData::from(*this), controllingServiceWorkerRegistrationIdentifier, userAgent(url()));
}

void Document::navigateFromServiceWorker(const URL& url, CompletionHandler<void(ScheduleLocationChangeResult)>&& callback)
{
    if (activeDOMObjectsAreSuspended() || activeDOMObjectsAreStopped()) {
        callback(ScheduleLocationChangeResult::Stopped);
        return;
    }
    queueTask(TaskSource::DOMManipulation, [weakThis = GCWeak { *this }, url, callback = WTF::move(callback)] mutable {
        auto* document = weakThis.get();
        RefPtr frame = document ? document->frame() : nullptr;
        if (!frame) {
            callback(ScheduleLocationChangeResult::Stopped);
            return;
        }
        protect(frame->navigationScheduler())->scheduleLocationChange(*document, protect(document->securityOrigin()), url, frame->loader().outgoingReferrer(), LockHistory::Yes, LockBackForwardList::No, NavigationHistoryBehavior::Auto, ReplaceIfNotCompletelyLoaded::No, DelayOwnerDocumentLoadEvent::No, [callback = WTF::move(callback)](auto result) mutable {
            callback(result);
        });
    });
}

const Style::CustomPropertyRegistry& Document::customPropertyRegistry() const
{
    return styleScope().customPropertyRegistry();
}

const CSSCounterStyleRegistry& Document::counterStyleRegistry() const
{
    return styleScope().counterStyleRegistry();
}

CSSCounterStyleRegistry& Document::counterStyleRegistry()
{
    return styleScope().counterStyleRegistry();
}

const Style::ComputedStyle& Document::initialStyle() const
{
    if (!m_cachedInitialStyle) {
        float zoom = 1;
        float zoomForFontDescription = 1;
        if (auto* frame = this->frame()) {
            zoom = !printing() ? frame->pageZoomFactor() : 1;
            zoomForFontDescription = zoom * frame->textZoomFactor();
        }

        m_cachedInitialStyle = Style::ComputedStyle::createPtr();
        CheckedRef cachedInitialStyle = *m_cachedInitialStyle;

        cachedInitialStyle->setZoom(zoom);

        auto initialFontFamily = FontFamily { standardFamily, FontFamilyKind::Generic };
        auto initialComputedFontSize = Style::fontSizeForKeyword(CSSValueID::Medium, false, *this);
        auto initialUsedFontSize = Style::usedFontSizeFromComputedSize(initialComputedFontSize, false, zoomForFontDescription, Style::MinimumFontSizeRule::AbsoluteAndRelative, settingsValues());
        auto allowUserInstalledFonts = settings().shouldAllowUserInstalledFonts() ? AllowUserInstalledFonts::Yes : AllowUserInstalledFonts::No;

        FontCascadeDescription fontDescription;
        fontDescription.setComputedLocale(contentLanguage());
        fontDescription.setOneFamily(WTF::move(initialFontFamily));
        fontDescription.setKeywordSizeFromIdentifier(CSSValueID::Medium);
        fontDescription.setComputedSize(initialComputedFontSize);
        fontDescription.setUsedSize(initialUsedFontSize, zoomForFontDescription);
        fontDescription.setShouldAllowUserInstalledFonts(allowUserInstalledFonts);

        cachedInitialStyle->setFontDescription(WTF::move(fontDescription));
    }
    return *m_cachedInitialStyle;
}

void Document::invalidateCachedInitialStyle()
{
    m_cachedInitialStyle = { };
}

const CSSParserContext& Document::cssParserContext() const
{
    if (!m_cachedCSSParserContext)
        m_cachedCSSParserContext = makeUnique<CSSParserContext>(*this, URL { }, ""_s);
    return *m_cachedCSSParserContext;
}

void Document::invalidateCachedCSSParserContext()
{
    m_cachedCSSParserContext = { };
    if (CheckedPtr svgExtensions = svgExtensionsIfExists())
        svgExtensions->clearPresentationalHintValueCache();
}

const FixedVector<CSSPropertyID>& Document::exposedComputedCSSPropertyIDs()
{
    if (!m_exposedComputedCSSPropertyIDs.has_value()) {
        std::remove_const_t<decltype(computedPropertyIDs)> exposed;
        auto end = std::copy_if(computedPropertyIDs.begin(), computedPropertyIDs.end(), exposed.begin(), [this](auto property) {
            if (!isExposed(property, m_settings.ptr()))
                return false;
            // If the standard property is exposed no need to expose the alias.
            if (auto standard = cascadeAliasProperty(property); standard != property && isExposed(standard, m_settings.ptr()))
                return false;
            return true;
        });
        m_exposedComputedCSSPropertyIDs.emplace(exposed.begin(), end);
    }
    return m_exposedComputedCSSPropertyIDs.value();
}

void Document::detachFromFrame()
{
    observeFrame(nullptr);
    updateRenderViewState();
}

void Document::willBeDisconnectedFromFrame(Document& parentDocument)
{
    parentDocument.didRemoveTouchEventHandler(*this, EventHandlerRemoval::All);
}

bool Document::hitTest(const HitTestRequest& request, HitTestResult& result)
{
    return hitTest(request, result.hitTestLocation(), result);
}

bool Document::hitTest(const HitTestRequest& request, const HitTestLocation& location, HitTestResult& result)
{

    if (renderTreeState() != RenderTreeState::Built)
        return false;

    Ref frameView = renderView()->frameView();

    // If hit testing can descend into child frames, then we should make sure those frames have an updated layout
    // before proceeding
    if (request.allowsAnyFrameContent())
        frameView->updateLayoutAndStyleIfNeededRecursive();
    else
        updateLayout();

    if (renderTreeState() != RenderTreeState::Built)
        return false;

#if ASSERT_ENABLED
    SetForScope hitTestRestorer { m_inHitTesting, true };
#endif

    bool resultLayer = protect(renderView()->layer())->hitTest(request, location, result);

    // ScrollView scrollbars are not the same as RenderLayer scrollbars tested by RenderLayer::hitTestOverflowControls,
    // so we need to test ScrollView scrollbars separately here. In case of using overlay scrollbars, the layer hit test
    // will always work so we need to check the ScrollView scrollbars in that case too.
    if (!resultLayer || frameView->usesOverlayScrollbars()) {
        // FIXME: Consider if this test should be done unconditionally.
        if (request.allowsFrameScrollbars()) {
            IntPoint windowPoint = frameView->contentsToWindow(location.roundedPoint());
            if (RefPtr frameScrollbar = frameView->scrollbarAtPoint(windowPoint)) {
                result.setScrollbar(WTF::move(frameScrollbar));
                return true;
            }
        }
    }
    return resultLayer;
}

PaintWorklet& Document::ensurePaintWorklet()
{
    if (!m_paintWorklet)
        lazyInitialize(m_paintWorklet, PaintWorklet::create(*this));
    return *m_paintWorklet;
}

PaintWorkletGlobalScope* Document::paintWorkletGlobalScopeForName(const String& name)
{
    return m_paintWorkletGlobalScopes.get(name);
}

void Document::setPaintWorkletGlobalScopeForName(const String& name, Ref<PaintWorkletGlobalScope>&& scope)
{
    auto addResult = m_paintWorkletGlobalScopes.add(name, WTF::move(scope));
    ASSERT_UNUSED(addResult, addResult);
}

#if ENABLE(CONTENT_CHANGE_OBSERVER)

ContentChangeObserver& Document::contentChangeObserver()
{
    if (!m_contentChangeObserver)
        lazyInitialize(m_contentChangeObserver, makeUniqueWithoutRefCountedCheck<ContentChangeObserver>(*this));
    return *m_contentChangeObserver;
}

DOMTimerHoldingTank& Document::domTimerHoldingTank()
{
    if (m_domTimerHoldingTank)
        return *m_domTimerHoldingTank;
    lazyInitialize(m_domTimerHoldingTank, makeUnique<DOMTimerHoldingTank>());
    return *m_domTimerHoldingTank;
}

#endif

void Document::didRejectSyncXHRDuringPageDismissal()
{
    ++m_numberOfRejectedSyncXHRs;
    if (m_numberOfRejectedSyncXHRs > 1)
        return;

    postTask([weakThis = GCWeak { *this }](auto&) mutable {
        if (auto* protectedThis = weakThis.get())
            protectedThis->m_numberOfRejectedSyncXHRs = 0;
    });
}

bool Document::shouldIgnoreSyncXHRs() const
{
    const unsigned maxRejectedSyncXHRsPerEventLoopIteration = 5;
    return m_numberOfRejectedSyncXHRs > maxRejectedSyncXHRsPerEventLoopIteration;
}

MessagePortChannelProvider& Document::messagePortChannelProvider()
{
    return MessagePortChannelProvider::singleton();
}

#if USE(SYSTEM_PREVIEW)
void Document::dispatchSystemPreviewActionEvent(const SystemPreviewInfo& systemPreviewInfo, const String& message)
{
    auto* node = systemPreviewInfo.element.nodeIdentifier ? Node::fromIdentifier(*systemPreviewInfo.element.nodeIdentifier) : nullptr;
    if (!is<HTMLAnchorElement>(node))
        return;

    if (&node->document() != this)
        return;

    auto& event = MessageEvent::create(message, securityOrigin());
    UserGestureIndicator gestureIndicator(IsProcessingUserGesture::Yes, this);
    node->dispatchEvent(event);
}
#endif

#if ENABLE(PICTURE_IN_PICTURE_API)
HTMLVideoElement* Document::pictureInPictureElement() const
{
    if (quirks().returnNullPictureInPictureElementDuringFullscreenChange()) {
        auto* JSDOMWindowBase = toJSDOMWindow(protect(frame()), mainThreadNormalWorldSingleton());

        if (!JSDOMWindowBase)
            return m_pictureInPictureElement.get();

        auto* currentEvent = JSDOMWindowBase->currentEvent();

        if (currentEvent && currentEvent->type() == eventNames().fullscreenchangeEvent)
            return nullptr;
    }

    return m_pictureInPictureElement.get();
};

void Document::setPictureInPictureElement(HTMLVideoElement* element)
{
    auto* oldElement = m_pictureInPictureElement.get();
    if (oldElement == element)
        return;

    std::optional<Style::PseudoClassChangeInvalidation> oldInvalidation;
    if (oldElement)
        emplace(oldInvalidation, *oldElement, { { CSSSelector::PseudoClass::PictureInPicture, false } });

    std::optional<Style::PseudoClassChangeInvalidation> newInvalidation;
    if (element)
        emplace(newInvalidation, *element, { { CSSSelector::PseudoClass::PictureInPicture, true } });

    m_pictureInPictureElement = element;
}
#endif

TextManipulationController& Document::textManipulationController()
{
    if (!m_textManipulationController)
        m_textManipulationController = makeUnique<TextManipulationController>(*this);
    return *m_textManipulationController;
}

LazyLoadElementObserver& Document::lazyLoadElementObserver()
{
    if (!m_lazyLoadElementObserver)
        m_lazyLoadElementObserver = makeUnique<LazyLoadElementObserver>();
    return *m_lazyLoadElementObserver;
}

CrossOriginOpenerPolicy Document::crossOriginOpenerPolicy() const
{
    if (isTopDocument())
        return SecurityContext::crossOriginOpenerPolicy();

    if (RefPtr page = this->page()) {
        if (auto policy = protect(page->mainFrame())->frameDocumentSecurityPolicy())
            return policy->crossOriginOpenerPolicy;
    }

    return SecurityContext::crossOriginOpenerPolicy();
}

FragmentDirective& Document::fragmentDirectiveForBindings()
{
    return m_fragmentDirectiveForBindings;
}

void Document::prepareCanvasesForDisplayOrFlushIfNeeded()
{
    auto contexts = copyToVectorOf<WeakPtr<CanvasRenderingContext>>(m_canvasContextsToPrepare);
    m_canvasContextsToPrepare.clear();
    for (auto& weakContext : contexts) {
        RefPtr context = weakContext.get();
        if (!context)
            continue;

        context->setIsInPreparationForDisplayOrFlush(false);
        context->canvasBase().clearPendingEntireContentsUpdate();

        // Some canvas contexts hold memory that should be periodically freed.
        if (context->hasDeferredOperations())
            context->flushDeferredOperations();

        // Some canvases need to do work when rendering has finished but before their content is composited.
        if (auto* htmlCanvas = dynamicDowncast<HTMLCanvasElement>(context->canvasBase())) {
            if (htmlCanvas->needsPreparationForDisplay())
                htmlCanvas->prepareForDisplay();
        }
    }
}

void Document::addCanvasNeedingPreparationForDisplayOrFlush(CanvasRenderingContext& context)
{
    if (context.hasDeferredOperations() || context.needsPreparationForDisplay()) {
        bool shouldSchedule = m_canvasContextsToPrepare.computeIsEmpty();
        m_canvasContextsToPrepare.add(context);
        context.setIsInPreparationForDisplayOrFlush(true);
        if (shouldSchedule)
            scheduleRenderingUpdate(RenderingUpdateStep::PrepareCanvasesForDisplayOrFlush);
    }
}

void Document::removeCanvasNeedingPreparationForDisplayOrFlush(CanvasRenderingContext& context)
{
    m_canvasContextsToPrepare.remove(context);
    context.setIsInPreparationForDisplayOrFlush(false);
    context.canvasBase().clearPendingEntireContentsUpdate();
}

void Document::addCanvasRecordingForPrinting(CanvasRenderingContext& context)
{
    m_canvasesRecordingForPrinting.add(context);
}

void Document::dispatchBeforePrintEvent()
{
    if (m_isInPrintEventCycle)
        return;
    m_isInPrintEventCycle = true;

    if (RefPtr window = this->window())
        window->dispatchEvent(Event::create(eventNames().beforeprintEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

void Document::dispatchAfterPrintEvent()
{
    stopCanvasRecordingsForPrinting();

    if (!m_isInPrintEventCycle)
        return;
    m_isInPrintEventCycle = false;

    RefPtr window = this->window();
    if (!window)
        return;
    queueTask(TaskSource::DOMManipulation, [window = WTF::move(window)] {
        window->dispatchEvent(Event::create(eventNames().afterprintEvent, Event::CanBubble::No, Event::IsCancelable::No));
    });
}

void Document::stopCanvasRecordingsForPrinting()
{
    for (Ref context : std::exchange(m_canvasesRecordingForPrinting, { }))
        context->stopRecordingForPrinting();
}

void Document::serviceCanvasPaintEvents()
{
    auto canvases = std::exchange(m_canvasesNeedingPaintEvent, { });
    for (auto& weakCanvas : canvases) {
        auto* canvas = weakCanvas.get();
        if (!canvas || !canvas->isConnected())
            continue;
        canvas->dispatchPaintEvent();
    }
}

void Document::requestCanvasPaintEvent(HTMLCanvasElement& canvas)
{
    bool shouldSchedule = m_canvasesNeedingPaintEvent.computeIsEmpty();
    m_canvasesNeedingPaintEvent.add(canvas);
    if (shouldSchedule)
        scheduleRenderingUpdate(RenderingUpdateStep::CanvasPaintEvent);
}

void Document::cancelCanvasPaintEvent(HTMLCanvasElement& canvas)
{
    m_canvasesNeedingPaintEvent.remove(canvas);
}

void Document::updateSleepDisablerIfNeeded()
{
    MediaProducerMediaStateFlags activeVideoCaptureMask { MediaProducerMediaState::HasActiveVideoCaptureDevice, MediaProducerMediaState::HasActiveScreenCaptureDevice, MediaProducerMediaState::HasActiveWindowCaptureDevice };
    if (m_mediaState & activeVideoCaptureMask) {
        m_sleepDisabler = makeUnique<SleepDisabler>("com.apple.WebCore: Document doing camera, screen or window capture"_s, PAL::SleepDisabler::Type::Display, pageID());
        return;
    }
    m_sleepDisabler = nullptr;
}

JSC::VM& Document::vm()
{
    return commonVM();
}

JSC::VM* Document::vmIfExists() const
{
    return commonVMOrNull();
}

String Document::debugDescription() const
{
    StringBuilder builder;

    builder.append("Document 0x"_s, hex(reinterpret_cast<uintptr_t>(this), Lowercase));
    if (frame() && frame()->isMainFrame())
        builder.append(" (main frame)"_s);

    builder.append(' ', documentURI());
    return builder.toString();
}

TextStream& operator<<(TextStream& ts, const Document& document)
{
    ts << document.debugDescription();
    return ts;
}

TextStream& operator<<(TextStream& ts, const Document::VisualUpdatesPreventedReason& reason)
{
    switch (reason) {
    case Document::VisualUpdatesPreventedReason::ReadyState: ts << "ReadyState"_s; break;
    case Document::VisualUpdatesPreventedReason::Suspension: ts << "Suspension"_s; break;
    case Document::VisualUpdatesPreventedReason::RenderBlocking: ts << "RenderBlocking"_s; break;
    }
    return ts;
}

void Document::whenVisible(Function<void()>&& callback)
{
    if (hidden()) {
        m_whenIsVisibleHandlers.append(WTF::move(callback));
        return;
    }
    callback();
}

NotificationClient* Document::notificationClient()
{
#if ENABLE(NOTIFICATIONS)
    RefPtr page = this->page();
    if (!page)
        return nullptr;

    return &NotificationController::from(page)->client();
#else
    return nullptr;
#endif
}

GraphicsClient* Document::graphicsClient()
{
    if (auto* page = this->page())
        return &page->chrome();
    return nullptr;
}

std::optional<PAL::SessionID> Document::sessionID() const
{
    if (auto* page = this->page())
        return page->sessionID();

    return std::nullopt;
}

const NetworkLoadPolicy& Document::networkLoadPolicy() const
{
    if (auto* page = this->page())
        return page->networkLoadPolicy();

    return NetworkLoadPolicy::unrestricted();
}

void Document::addElementWithPendingUserAgentShadowTreeUpdate(Element& element)
{
    ASSERT(&element.document() == this);
    auto result = m_elementsWithPendingUserAgentShadowTreeUpdates.add(element);
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(result.isNewEntry);
}

void Document::removeElementWithPendingUserAgentShadowTreeUpdate(Element& element)
{
    ASSERT(&element.document() == this);
    m_elementsWithPendingUserAgentShadowTreeUpdates.remove(element);
    // FIXME: Assert that element was in m_elementsWithPendingUserAgentShadowTreeUpdates once re-entrancy to update style and layout have been removed.
}

bool Document::hasElementWithPendingUserAgentShadowTreeUpdate(Element& element) const
{
    return m_elementsWithPendingUserAgentShadowTreeUpdates.contains(element);
}

bool Document::isSameSiteForCookies(const URL& url) const
{
    auto domain = isTopDocument() ? RegistrableDomain(securityOrigin().data()) : RegistrableDomain(siteForCookies());
    return domain.matches(url);
}

void Document::notifyReportObservers(Ref<Report>&& reports)
{
    protect(reportingScope())->notifyReportObservers(WTF::move(reports));
}

String Document::endpointURIForToken(const String& token) const
{
    return protect(reportingScope())->endpointURIForToken(token);
}

String Document::httpUserAgent() const
{
    return userAgent(url());
}

void Document::sendReportToEndpoints(const URL& baseURL, std::span<const String> endpointURIs, std::span<const String> endpointTokens, Ref<FormData>&& report, ViolationReportType reportType)
{
    RefPtr frame = this->frame();
    for (auto& url : endpointURIs)
        PingLoader::sendViolationReport(*frame, URL { baseURL, url.impl() }, report.copyRef(), reportType);
    for (auto& token : endpointTokens) {
        if (auto url = endpointURIForToken(token); !url.isEmpty())
            PingLoader::sendViolationReport(*frame, URL { baseURL, url.impl() }, report.copyRef(), reportType);
    }
}

void Document::addElementWithLangAttrMatchingDocumentElement(Element& element)
{
    m_elementsWithLangAttrMatchingDocumentElement.add(element);
}

void Document::removeElementWithLangAttrMatchingDocumentElement(Element& element)
{
    m_elementsWithLangAttrMatchingDocumentElement.remove(element);
}

RefPtr<ResizeObserver> Document::ensureResizeObserverForContainIntrinsicSize()
{
    if (!m_resizeObserverForContainIntrinsicSize)
        m_resizeObserverForContainIntrinsicSize = ResizeObserver::createNativeObserver(*this, CallbackForContainIntrinsicSize);
    return m_resizeObserverForContainIntrinsicSize;
}

void Document::observeForContainIntrinsicSize(Element& element)
{
    RefPtr resizeObserver = ensureResizeObserverForContainIntrinsicSize();
    resizeObserver->observe(element);
}

void Document::unobserveForContainIntrinsicSize(Element& element)
{
    if (RefPtr resizeObserverForContainIntrinsicSize = m_resizeObserverForContainIntrinsicSize)
        resizeObserverForContainIntrinsicSize->unobserve(element);
}

void Document::resetObservationSizeForContainIntrinsicSize(Element& target)
{
    if (RefPtr resizeObserverForContainIntrinsicSize = m_resizeObserverForContainIntrinsicSize)
        resizeObserverForContainIntrinsicSize->resetObservationSize(target);
}

OptionSet<NoiseInjectionPolicy> Document::noiseInjectionPolicies() const
{
    OptionSet<NoiseInjectionPolicy> policies;
    if (advancedPrivacyProtections().contains(AdvancedPrivacyProtections::FingerprintingProtections) || quirks().mayBenefitFromFingerprintingProtectionQuirk(topURL()))
        policies.add(NoiseInjectionPolicy::Minimal);
    if (advancedPrivacyProtections().contains(AdvancedPrivacyProtections::ScriptTrackingPrivacy))
        policies.add(NoiseInjectionPolicy::Enhanced);
    return policies;
}

OptionSet<AdvancedPrivacyProtections> Document::advancedPrivacyProtections() const
{
    if (RefPtr page = this->page())
        return page->advancedPrivacyProtections();

    return { };
}

std::optional<uint64_t> Document::noiseInjectionHashSalt() const
{
    if (!page() || !noiseInjectionPolicies())
        return std::nullopt;
    return protect(page())->noiseInjectionHashSaltForDomain(RegistrableDomain { m_url });
}

GCOwnedRefScope<Document, ContentVisibilityDocumentState> Document::contentVisibilityDocumentState()
{
    if (!m_contentVisibilityDocumentState)
        m_contentVisibilityDocumentState = makeUnique<ContentVisibilityDocumentState>();
    return { *this, *m_contentVisibilityDocumentState };
}

bool Document::isObservingContentVisibilityTargets() const
{
    return m_contentVisibilityDocumentState && m_contentVisibilityDocumentState->hasObservationTargets();
}

DidUpdateAnyContentRelevancy Document::updateRelevancyOfContentVisibilityElements(UpdateLayoutIfContentVisibilityChanged updateLayout)
{
    if (m_contentRelevancyUpdate.isEmpty() || !isObservingContentVisibilityTargets())
        return DidUpdateAnyContentRelevancy::No;
    const DidUpdateAnyContentRelevancy result = m_contentVisibilityDocumentState->updateRelevancyOfContentVisibilityElements(m_contentRelevancyUpdate);
    if (result == DidUpdateAnyContentRelevancy::Yes && updateLayout == UpdateLayoutIfContentVisibilityChanged::Yes)
        updateLayoutIgnorePendingStylesheets();

    m_contentRelevancyUpdate = { };
    return result;
}

void Document::scheduleContentRelevancyUpdate(ContentRelevancy contentRelevancy)
{
    if (!isObservingContentVisibilityTargets())
        return;
    m_contentRelevancyUpdate.add(contentRelevancy);
    scheduleRenderingUpdate(RenderingUpdateStep::UpdateContentRelevancy);
}

void Document::updateContentRelevancyForScrollIfNeeded(const Element& scrollAnchor)
{
    if (!m_contentVisibilityDocumentState)
        return;
    return m_contentVisibilityDocumentState->updateContentRelevancyForScrollIfNeeded(scrollAnchor);
}

ViewTransition* Document::activeViewTransition() const
{
    return m_activeViewTransition.get();
}

bool Document::activeViewTransitionCapturedDocumentElement() const
{
    if (auto* activeViewTransition = m_activeViewTransition.get())
        return activeViewTransition->documentElementIsCaptured();
    return false;
}

void Document::setActiveViewTransition(RefPtr<ViewTransition>&& viewTransition)
{
    std::optional<Style::PseudoClassChangeInvalidation> activeViewTransitionInvalidation;
    std::optional<Style::PseudoClassChangeInvalidation> activeViewTransitionTypeInvalidation;
    if (auto* documentElement = this->documentElement()) {
        activeViewTransitionInvalidation.emplace(*documentElement, CSSSelector::PseudoClass::ActiveViewTransition, !!viewTransition);
        activeViewTransitionTypeInvalidation.emplace(*documentElement, CSSSelector::PseudoClass::ActiveViewTransitionType, Style::PseudoClassChangeInvalidation::AnyValue);
    }

    clearRenderingIsSuppressedForViewTransition();
    bool hadViewTransition = !!m_activeViewTransition;
    m_activeViewTransition = WTF::move(viewTransition);
    bool hasViewTransition = !!m_activeViewTransition;
    if (hadViewTransition != hasViewTransition) {
        if (CheckedPtr view = renderView()) {
            if (hasViewTransition)
                protect(view->compositor())->enableCompositingMode();
            else
                view->layer()->setNeedsCompositingConfigurationUpdate();
        }
    }
}

void Document::setHasViewTransitionPseudoElementTree(bool value)
{
    m_hasViewTransitionPseudoElementTree = value;
}

void Document::setRenderingIsSuppressedForViewTransitionAfterUpdateRendering()
{
    m_enableRenderingIsSuppressedForViewTransitionAfterUpdateRendering = true;
}

// FIXME: Remove this once cross-document view transitions capture old state on the subsequent rendering update instead of immediately.
void Document::setRenderingIsSuppressedForViewTransitionImmediately()
{
    m_renderingIsSuppressedForViewTransition = true;
    if (CheckedPtr view = renderView())
        view->compositor().setRenderingIsSuppressed(true);
}

void Document::clearRenderingIsSuppressedForViewTransition()
{
    m_enableRenderingIsSuppressedForViewTransitionAfterUpdateRendering = false;
    if (std::exchange(m_renderingIsSuppressedForViewTransition, false)) {
        if (CheckedPtr view = renderView())
            view->compositor().setRenderingIsSuppressed(false);

        scheduleRenderingUpdate({ });
    }
}

void Document::flushDeferredRenderingIsSuppressedForViewTransitionChanges()
{
    if (std::exchange(m_enableRenderingIsSuppressedForViewTransitionAfterUpdateRendering, false))
        setRenderingIsSuppressedForViewTransitionImmediately();
}

// https://drafts.csswg.org/css-view-transitions/#ViewTransition-prepare
RefPtr<ViewTransition> Document::startViewTransition(StartViewTransitionCallbackOptions&& callbackOptions)
{
    LOG_WITH_STREAM(ViewTransitions, stream << "Document " << this << " startViewTransition");
    if (!globalObject())
        return nullptr;

    Ref viewTransition  = WTF::switchOn(WTF::move(callbackOptions),
        [&](RefPtr<JSViewTransitionUpdateCallback>&& callback) {
            return ViewTransition::createSamePage(*this, WTF::move(callback), { });
        },
        [&](StartViewTransitionOptions&& options) {
            return ViewTransition::createSamePage(*this, WTF::move(options.update), WTF::move(options.types).value_or(Vector<AtomString> { }));
        }
    );

    if (hidden()) {
        viewTransition->skipViewTransition(Exception { ExceptionCode::InvalidStateError, "View transition was skipped because document visibility state is hidden."_s });
        return viewTransition;
    }

    if (RefPtr activeViewTransition = m_activeViewTransition)
        activeViewTransition->skipViewTransition(Exception { ExceptionCode::AbortError, "Old view transition aborted by new view transition."_s });

    setActiveViewTransition(WTF::move(viewTransition));
    scheduleRenderingUpdate(RenderingUpdateStep::PerformPendingViewTransitions);

    return m_activeViewTransition;
}

void Document::performPendingViewTransitions()
{
    if (!m_activeViewTransition) {
        if (renderingIsSuppressedForViewTransition()) {
            clearRenderingIsSuppressedForViewTransition();
            DOCUMENT_RELEASE_LOG_ERROR(ViewTransitions, "Rendering suppressed enabled without active view transition");
        }
        return;
    }
    Ref activeViewTransition = *m_activeViewTransition;
    if (activeViewTransition->phase() == ViewTransitionPhase::PendingCapture)
        activeViewTransition->setupViewTransition();
    else if (activeViewTransition->phase() == ViewTransitionPhase::Animating)
        activeViewTransition->handleTransitionFrame();

    if (m_activeViewTransition)
        scheduleRenderingUpdate(RenderingUpdateStep::PerformPendingViewTransitions);
}

String Document::mediaKeysStorageDirectory()
{
    RefPtr currentPage = page();
    return currentPage ? currentPage->ensureMediaKeysStorageDirectoryForOrigin(securityOrigin().data(), frameID()) : emptyString();
}

PermissionsPolicy Document::permissionsPolicy() const
{
    if (!m_permissionsPolicy)
        return PermissionsPolicy { PermissionsPolicy::InheritedPolicy { } };

    return *m_permissionsPolicy;
}

void Document::securityOriginDidChange()
{
    ASSERT(!m_eventLoop || !isInWebProcess()); // Frame::setOpenerForWebKitLegacy violates this condition.
    m_syncData->documentSecurityOrigin = SecurityContext::securityOrigin();
    // A top-level document's permissions policy doesn't depend on its origin.
    ASSERT(!m_permissionsPolicy || (m_frame && m_frame->isMainFrame()));
    if (m_hasUnpartitionedStorageAccess) {
        if (RefPtr origin = SecurityContext::securityOrigin(); !origin || origin->isOpaque()) {
            m_hasUnpartitionedStorageAccess = false;
            m_siteForCookies = { };
            if (RefPtr frame = m_frame.get(); frame && frame->document() == this)
                protect(frame->loader())->updateFirstPartyForCookies();
        }
    }
    if (RefPtr frame = m_frame; frame && frame->document() == this)
        frame->documentURLOrOriginDidChange();
}

Element* Document::cachedFirstElementWithAttribute(const QualifiedName& attribute) const
{
    if (m_cachedFirstElementWithAttribute && m_cachedFirstElementWithAttribute->first == attribute)
        return m_cachedFirstElementWithAttribute->second.get();
    return nullptr;
}

void Document::setCachedFirstElementWithAttribute(const QualifiedName& attribute, Element& element)
{
    m_cachedFirstElementWithAttribute.emplace(attribute, element);
}

void Document::attributeAddedToElement(const QualifiedName& attribute)
{
    if (m_cachedFirstElementWithAttribute && m_cachedFirstElementWithAttribute->first == attribute)
        m_cachedFirstElementWithAttribute = std::nullopt;
}

void Document::elementDisconnectedFromDocument(const Element& element)
{
    if (m_cachedFirstElementWithAttribute && m_cachedFirstElementWithAttribute->second == &element)
        m_cachedFirstElementWithAttribute = std::nullopt;
}

FrameMemoryMonitor& Document::frameMemoryMonitor()
{
    ASSERT(!frame()->isMainFrame());

    if (!m_frameMemoryMonitor)
        m_frameMemoryMonitor = FrameMemoryMonitor::create(*frame());

    return *m_frameMemoryMonitor;
}

#if ENABLE(CONTENT_EXTENSIONS)

ResourceMonitor* Document::resourceMonitorIfExists()
{
    return m_resourceMonitor.get();
}

ResourceMonitor& Document::resourceMonitor()
{
    ASSERT(!frame()->isMainFrame());

    if (!m_resourceMonitor) {
        lazyInitialize(m_resourceMonitor, ResourceMonitor::create(*protect(frame())));
        DOCUMENT_RELEASE_LOG(ResourceMonitoring, "ResourceMonitor is created for the document.");
    }
    return *m_resourceMonitor.get();
}

ResourceMonitor* Document::parentResourceMonitorIfExists()
{
    if (auto* parent = parentDocument())
        return parent->resourceMonitorIfExists();

    return nullptr;
}

#endif

double Document::lookupCSSRandomBaseValue(const CSSCalc::RandomCachingKey& key) const
{
    if (!m_randomCachingKeyMap)
        lazyInitialize(m_randomCachingKeyMap, CSSCalc::RandomCachingKeyMap::create());
    return m_randomCachingKeyMap->lookupCSSRandomBaseValue(key);
}

void Document::prefetch(const URL& url, const Vector<String>& tags, std::optional<ReferrerPolicy> referrerPolicy, bool lowPriority)
{
    RefPtr frame = this->frame();
    if (!frame)
        return;

    frame->loader().prefetch(url, tags, referrerPolicy, lowPriority);
}

// https://html.spec.whatwg.org/C#process-the-speculation-rules-header
void Document::processSpeculationRulesHeader(const String& headerValue, const URL& baseURL)
{
    if (!settings().speculationRulesPrefetchEnabled())
        return;

    // 1. Let parsedList be the result of getting a structured field value given `Speculation-Rules` and "list" from response's header list.
    auto parsedList = RFC8941::parseListStructuredFieldValue(headerValue);
    // 2. If parsedList is null, then return.
    if (!parsedList)
        return;

    // 3. For each item of parsedList:
    for (const auto& [itemOrInnerList, parameters] : *parsedList) {
        // 3.1. If item is not a string, then continue.
        const auto* bareItem = std::get_if<RFC8941::BareItem>(&itemOrInnerList);
        if (!bareItem)
            continue;

        const auto* urlString = std::get_if<String>(bareItem);
        if (!urlString || urlString->isEmpty())
            continue;

        // 3.2. Let url be the result of URL parsing item with document's document base URL.
        URL speculationRulesURL(baseURL, urlString->impl());
        // 3.3. If url is failure, then continue.
        if (!speculationRulesURL.isValid())
            continue;

        // 3.4.2. Queue a global task on the speculation rules task source given document's relevant global object to perform the following steps
        queueTask(TaskSource::SpeculationRules, [protectedThis = GCPersistent { this }, speculationRulesURL] {
            auto loadableSpeculationRules = LoadableSpeculationRules::create(*protectedThis, speculationRulesURL);
            if (loadableSpeculationRules->load(*protectedThis, speculationRulesURL))
                protectedThis->m_loadableSpeculationRules.append(WTF::move(loadableSpeculationRules));
        });
    }
}

void Document::ariaNotify(const String& announcement)
{
    if (!settings().isARIANotifyEnabled())
        return;

    if (CheckedPtr cache = axObjectCache())
        cache->postARIANotifyNotification(*this, announcement, { });
}

void Document::ariaNotify(const String& announcement, const AriaNotifyOptions& options)
{
    if (!settings().isARIANotifyEnabled())
        return;

    if (CheckedPtr cache = axObjectCache())
        cache->postARIANotifyNotification(*this, announcement, options);
}

void Document::invalidateCachedSetInnerHTML()
{
    auto& cache = cachedSetInnerHTML();
    if (auto* cachedContainer = cache.cachedContainer.get())
        cachedContainer->setDidMutateSubtreeAfterSetInnerHTML();
    cache.source = String();
}

void Document::updateCachedSetInnerHTML(const String& sourceString, ContainerNode& container, Element& contextElement)
{
    auto& cache = cachedSetInnerHTML();

    if (sourceString.length() < cache.source.length() || sourceString.length() > maxCachedSetInnerHTMLStringSize())
        return;

    cache.source = sourceString;
    cache.cachedContainer = &container;
    cache.contextElementName = contextElement.elementName();
    container.clearDidMutateSubtreeAfterSetInnerHTML();
}

std::optional<TextPosition> Document::currentParserSourcePosition() const
{
    if (RefPtr parser = scriptableDocumentParser(); parser && !isInDocumentWrite())
        return { parser->textPosition() };

    return { };
}

bool Document::shouldUseTouchEventRegions() const
{
#if ENABLE(TOUCH_EVENT_REGIONS)
    return settings().siteIsolationEnabled() || settings().alwaysUseTouchEventRegions();
#else
    return false;
#endif
}

} // namespace WebCore

#undef DOCUMENT_RELEASE_LOG
#undef DOCUMENT_RELEASE_LOG_ERROR
