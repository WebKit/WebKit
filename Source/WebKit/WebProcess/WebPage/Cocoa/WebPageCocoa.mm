/*
 * Copyright (C) 2016-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "WebPage.h"

#import "DrawingArea.h"
#import "EditorState.h"
#import "FindController.h"
#import "FindMatchRectsCollector.h"
#import "GPUProcessConnection.h"
#import "InsertTextOptions.h"
#import "InteractionInformationAtPosition.h"
#import "LoadParameters.h"
#import "MessageSenderInlines.h"
#import "PDFPlugin.h"
#import "PDFPluginBase.h"
#import "PageScaleFactor.h"
#import "PluginView.h"
#import "PositionInformationForWebPage.h"
#import "PrintInfo.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeDrawingArea.h"
#import "RemoteLayerTreeTransaction.h"
#import "RemoteRenderingBackendProxy.h"
#import "RemoteScrollingCoordinator.h"
#import "RemoteSnapshotRecorderProxy.h"
#import "SharedBufferReference.h"
#import "TextAnimationController.h"
#import "UserMediaCaptureManager.h"
#import "ViewGestureGeometryCollector.h"
#import "VisibleContentRectUpdateInfo.h"
#import "WKAccessibilityWebPageObjectBase.h"
#import "WebEventConversion.h"
#import "WebFoundTextRangeController.h"
#import "WebFrame.h"
#import "WebImage.h"
#import "WebMouseEvent.h"
#import "WebPageInternals.h"
#import "WebPageProxyMessages.h"
#import "WebPasteboardOverrides.h"
#import "WebPaymentCoordinator.h"
#import "WebPreferencesKeys.h"
#import "WebProcess.h"
#import "WebRemoteObjectRegistry.h"
#import <WebCore/AXCrossProcessSearch.h>
#import <WebCore/AXObjectCache.h>
#import <WebCore/AXRemoteFrame.h>
#import <WebCore/AXSearchManager.h>
#import <WebCore/AccessibilityObject.h>
#import <WebCore/AccessibilityScrollView.h>
#import <WebCore/AnimationTimelinesController.h>
#import <WebCore/BoundaryPointInlines.h>
#import <WebCore/CSSKeywordValue.h>
#import <WebCore/Chrome.h>
#import <WebCore/ChromeClient.h>
#import <WebCore/ContainerNodeInlines.h>
#if ENABLE(CONTENT_CHANGE_OBSERVER)
#import <WebCore/ContentChangeObserver.h>
#endif
#import <WebCore/CornerRadii.h>
#import <WebCore/DeprecatedGlobalSettings.h>
#import <WebCore/DictionaryLookup.h>
#import <WebCore/DocumentMarkerController.h>
#import <WebCore/DocumentMarkers.h>
#import <WebCore/DocumentQuirks.h>
#import <WebCore/DocumentView.h>
#import <WebCore/DragImage.h>
#import <WebCore/Editing.h>
#import <WebCore/EditingHTMLConverter.h>
#import <WebCore/EditingInlines.h>
#import <WebCore/Editor.h>
#import <WebCore/ElementAncestorIteratorInlines.h>
#import <WebCore/EventHandler.h>
#import <WebCore/EventNames.h>
#import <WebCore/FixedContainerEdges.h>
#import <WebCore/FocusController.h>
#import <WebCore/FrameDestructionObserverInlines.h>
#import <WebCore/FrameLoader.h>
#import <WebCore/FrameView.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/HTMLAnchorElement.h>
#import <WebCore/HTMLAreaElement.h>
#import <WebCore/HTMLBodyElement.h>
#import <WebCore/HTMLElement.h>
#import <WebCore/HTMLFrameOwnerElement.h>
#import <WebCore/HTMLIFrameElement.h>
#import <WebCore/HTMLImageElement.h>
#import <WebCore/HTMLLabelElement.h>
#import <WebCore/HTMLMediaElement.h>
#import <WebCore/HTMLModelElement.h>
#import <WebCore/HTMLOListElement.h>
#import <WebCore/HTMLPlugInElement.h>
#import <WebCore/HTMLSelectElement.h>
#import <WebCore/HTMLSummaryElement.h>
#import <WebCore/HTMLTextAreaElement.h>
#import <WebCore/HTMLTextFormControlElement.h>
#import <WebCore/HTMLUListElement.h>
#import <WebCore/HandleUserInputEventResult.h>
#import <WebCore/HitTestResult.h>
#import <WebCore/Image.h>
#import <WebCore/ImageOverlay.h>
#import <WebCore/ImageUtilities.h>
#import <WebCore/JSNode.h>
#import <WebCore/LegacyWebArchive.h>
#import <WebCore/LocalDOMWindow.h>
#import <WebCore/LocalFrameInlines.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/MIMETypeRegistry.h>
#import <WebCore/MutableStyleProperties.h>
#import <WebCore/NetworkExtensionContentFilter.h>
#import <WebCore/NodeDocument.h>
#import <WebCore/NodeHTMLConverter.h>
#import <WebCore/NodeList.h>
#import <WebCore/NodeRenderStyle.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/NowPlayingInfo.h>
#import <WebCore/PDFDocumentBuffer.h>
#import <WebCore/PaymentCoordinator.h>
#import <WebCore/PlatformMediaSessionManager.h>
#import <WebCore/PlatformMouseEvent.h>
#import <WebCore/PlatformRenderTheme.h>
#import <WebCore/PrintContext.h>
#import <WebCore/Range.h>
#import <WebCore/RemoteFrame.h>
#import <WebCore/RemoteFrameGeometryTransformer.h>
#import <WebCore/RemoteFrameView.h>
#import <WebCore/RemoteUserInputEventData.h>
#import <WebCore/RenderBlock.h>
#import <WebCore/RenderBox.h>
#import <WebCore/RenderBoxInlines.h>
#import <WebCore/RenderElement.h>
#import <WebCore/RenderLayer.h>
#import <WebCore/RenderObjectInlines.h>
#import <WebCore/RenderView.h>
#import <WebCore/RenderedDocumentMarker.h>
#import <WebCore/SVGImage.h>
#import <WebCore/Settings.h>
#import <WebCore/StylePropertiesInlines.h>
#import <WebCore/TextControlInnerElements.h>
#import <WebCore/TextIterator.h>
#import <WebCore/TextPlaceholderElement.h>
#import <WebCore/UTIRegistry.h>
#import <WebCore/UTIUtilities.h>
#import <WebCore/UserTypingGestureIndicator.h>
#import <WebCore/VisibleSelection.h>
#import <WebCore/VisibleUnits.h>
#import <WebCore/WebAccessibilityObjectWrapperMac.h>
#import <WebCore/markup.h>
#import <pal/spi/cocoa/LaunchServicesSPI.h>
#import <pal/spi/cocoa/NSAccessibilitySPI.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/CoroutineUtilities.h>
#import <wtf/MemoryPressureHandler.h>
#import <wtf/MonotonicTime.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/URLEscapeSequences.h>
#import <wtf/cf/VectorCF.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/spi/darwin/SandboxSPI.h>
#import <wtf/text/StringToIntegerConversion.h>

#if ENABLE(GPU_PROCESS) && PLATFORM(COCOA)
#include "LibWebRTCCodecs.h"
#endif

#if PLATFORM(IOS) || PLATFORM(VISION)
#import <WebCore/ParentalControlsContentFilter.h>
#endif

#if USE(EXTENSIONKIT)
#import "WKProcessExtension.h"
#endif

#if ENABLE(THREADED_ANIMATIONS)
#import <WebCore/AcceleratedEffectStackUpdater.h>
#endif

#if HAVE(PDFKIT)
#import "PDFKitSPI.h"
#endif

#if ENABLE(WK_WEB_EXTENSIONS)
#include "WebExtensionControllerProxy.h"
#endif

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
#import <WebCore/TextEffectController.h>
#endif

#import <pal/cocoa/PDFKitSoftLink.h>

#define WEBPAGE_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [webPageID=%" PRIu64 "] WebPage::" fmt, this, m_identifier.toUInt64(), ##__VA_ARGS__)
#define WEBPAGE_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [webPageID=%" PRIu64 "] WebPage::" fmt, this, m_identifier.toUInt64(), ##__VA_ARGS__)

#if PLATFORM(COCOA)

namespace WebKit {

using namespace WebCore;

// FIXME: Unclear if callers in this file are correctly choosing which of these two functions to use.

String plainTextForContext(const SimpleRange& range)
{
    return WebCore::plainTextReplacingNoBreakSpace(range);
}

String plainTextForContext(const std::optional<SimpleRange>& range)
{
    return range ? plainTextForContext(*range) : emptyString();
}

String plainTextForDisplay(const SimpleRange& range)
{
    return WebCore::plainTextReplacingNoBreakSpace(range, { }, true);
}

String plainTextForDisplay(const std::optional<SimpleRange>& range)
{
    return range ? plainTextForDisplay(*range) : emptyString();
}

void WebPage::platformInitialize(const WebPageCreationParameters& parameters)
{
#if ENABLE(INITIALIZE_ACCESSIBILITY_ON_DEMAND)
    bool shouldInitializeAccessibility = WebProcess::singleton().shouldInitializeAccessibility() || !parameters.store.getBoolValueForKey(WebPreferencesKey::enableAccessibilityOnDemandKey());
#else
    bool shouldInitializeAccessibility = false;
#endif

    platformInitializeAccessibility(shouldInitializeAccessibility ? ShouldInitializeNSAccessibility::Yes : ShouldInitializeNSAccessibility::No);

#if ENABLE(MEDIA_STREAM)
    protect(WebProcess::singleton().userMediaCaptureManager())->setupCaptureProcesses(parameters.shouldCaptureAudioInUIProcess, parameters.store.getBoolValueForKey(WebPreferencesKey::captureAudioInGPUProcessEnabledKey()), parameters.shouldCaptureVideoInUIProcess, parameters.store.getBoolValueForKey(WebPreferencesKey::captureVideoInGPUProcessEnabledKey()), parameters.shouldCaptureDisplayInUIProcess, parameters.store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForDisplayCaptureKey()),
#if ENABLE(WEB_RTC)
        m_page->settings().webRTCRemoteVideoFrameEnabled()
#else
        false
#endif // ENABLE(WEB_RTC)
    );
#endif // ENABLE(MEDIA_STREAM)
#if USE(LIBWEBRTC)
    LibWebRTCCodecs::setCallbacks(m_page->settings().webRTCPlatformCodecsInGPUProcessEnabled(), m_page->settings().webRTCRemoteVideoFrameEnabled());
    LibWebRTCCodecs::setWebRTCMediaPipelineAdditionalLoggingEnabled(m_page->settings().webRTCMediaPipelineAdditionalLoggingEnabled());
#endif

#if PLATFORM(MAC)
    // In order to be able to block launchd on macOS, we need to eagerly open up a connection to CARenderServer here.
    // This is because PDF rendering on macOS requires access to CARenderServer, unless unified PDF is enabled.
    // In Lockdown mode we always block access to CARenderServer.
    bool pdfRenderingRequiresRenderServerAccess = true;
#if ENABLE(UNIFIED_PDF)
    pdfRenderingRequiresRenderServerAccess = !m_page->settings().unifiedPDFEnabled();
#endif
    if (pdfRenderingRequiresRenderServerAccess && !WebProcess::singleton().isLockdownModeEnabled())
        CARenderServerGetServerPort(nullptr);
#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)
    setInsertionPointColor(parameters.insertionPointColor);
    setHardwareKeyboardState(parameters.hardwareKeyboardState);
#if ENABLE(UNIFIED_PDF)
    setInitialPDFDisplayMode(parameters.initialPDFDisplayMode);
#endif
#endif
    if (!WebProcess::singleton().isLockdownModeEnabled()) {
        WebCore::setAdditionalSupportedImageTypes(parameters.additionalSupportedImageTypes);
        WebCore::setImageSourceAllowableTypes(WebCore::allowableImageTypes());
    }
}

#if HAVE(SANDBOX_STATE_FLAGS)
void WebPage::setHasLaunchedWebContentProcess()
{
    static bool hasSetLaunchVariable = false;
    if (!hasSetLaunchVariable) {
        auto auditToken = WebProcess::singleton().auditTokenForSelf();
#if USE(EXTENSIONKIT)
        if (WKProcessExtension.sharedInstance)
            [WKProcessExtension.sharedInstance lockdownSandbox:@"2.0"];
#endif
        sandbox_enable_state_flag("local:WebContentProcessLaunched", *auditToken);
        hasSetLaunchVariable = true;
    }
}
#endif

void WebPage::platformDidReceiveLoadParameters(const LoadParameters& parameters)
{
    WebCore::PublicSuffixStore::singleton().addPublicSuffix(parameters.publicSuffix);
    m_dataDetectionReferenceDate = parameters.dataDetectionReferenceDate;
}

void WebPage::requestActiveNowPlayingSessionInfo(CompletionHandler<void(bool, std::optional<WebCore::NowPlayingInfo>&&, WebCore::NowPlayingSelectionState&&)>&& completionHandler)
{
    RefPtr manager = mediaSessionManagerIfExists();
    if (!manager)
        return completionHandler(false, std::nullopt, { });

    // Cached info, as without site isolation. Fresh state, so the UI process can rank this reply against other processes.
    completionHandler(manager->registeredAsNowPlayingApplication(), manager->nowPlayingInfo(), manager->nowPlayingSelectionState());
}

#if ENABLE(PDF_PLUGIN)
bool WebPage::shouldUsePDFPlugin(const String& contentType, StringView path) const
{
#if ENABLE(PDFJS)
    if (corePage()->settings().pdfJSViewerEnabled())
        return false;
#endif

    bool pluginEnabled = false;
#if ENABLE(LEGACY_PDFKIT_PLUGIN)
    pluginEnabled |= pdfPluginEnabled() && PDFPlugin::pdfKitLayerControllerIsAvailable();
#endif
#if ENABLE(UNIFIED_PDF)
    pluginEnabled |= corePage()->settings().unifiedPDFEnabled();
#endif
    if (!pluginEnabled)
        return false;

    return MIMETypeRegistry::isPDFMIMEType(contentType) || (contentType.isEmpty() && path.endsWithIgnoringASCIICase(".pdf"_s));
}
#endif

void WebPage::performDictionaryLookupAtLocation(FrameIdentifier frameID, const FloatPoint& floatPoint, CompletionHandler<void(std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr localFrame = webFrame ? webFrame->coreLocalFrame() : nullptr;
    RefPtr view = localFrame ? localFrame->view() : nullptr;
    if (!view)
        return completionHandler(std::nullopt);

    // Find the frame the point is over.
    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowChildFrameContent };
    auto point = roundedIntPoint(floatPoint);
    auto result = localFrame->eventHandler().hitTestResultAtPoint(view->rootViewToContents(point), hitType);

    if (auto remoteUserInputEventData = remoteUserInputEventDataForHitTestResult(result, *view, point))
        return completionHandler(WTF::move(remoteUserInputEventData));

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = result.isOverWidget() ? pluginViewForFrame(protect(result.innerNodeFrame()).get()) : nullptr) {
        if (pluginView->performDictionaryLookupAtLocation(floatPoint))
            return completionHandler(std::nullopt);
    }
#endif

    if (auto rangeResult = DictionaryLookup::rangeAtHitTestResult(result)) {
        if (RefPtr frame = rangeResult->start.document().frame())
            performDictionaryLookupForRange(*frame, *rangeResult, TextIndicatorPresentationTransition::Bounce);
    }

    completionHandler(std::nullopt);
}

void WebPage::performDictionaryLookupForSelection(LocalFrame& frame, const VisibleSelection& selection, TextIndicatorPresentationTransition presentationTransition)
{
    auto range = DictionaryLookup::rangeForSelection(selection);
    if (!range)
        return;

    performDictionaryLookupForRange(frame, *range, presentationTransition);
}

void WebPage::performDictionaryLookupForRange(LocalFrame& frame, const SimpleRange& range, TextIndicatorPresentationTransition presentationTransition)
{
    send(Messages::WebPageProxy::DidPerformDictionaryLookup(dictionaryPopupInfoForRange(frame, range, presentationTransition)));
}

DictionaryPopupInfo WebPage::dictionaryPopupInfoForRange(LocalFrame& frame, const SimpleRange& range, TextIndicatorPresentationTransition presentationTransition)
{
    Ref editor = frame.editor();
    editor->setIsGettingDictionaryPopupInfo(true);

    if (plainText(range).find(deprecatedIsNotSpaceOrNewline) == notFound) {
        editor->setIsGettingDictionaryPopupInfo(false);
        return { };
    }

    const Vector quads = RenderObject::absoluteTextQuads(range);
    if (quads.isEmpty()) {
        editor->setIsGettingDictionaryPopupInfo(false);
        return { };
    }

    DictionaryPopupInfo dictionaryPopupInfo;

    IntRect rangeRect = protect(frame.view())->contentsToMainFrameView(quads[0].enclosingBoundingBox());

    const CheckedPtr style = range.startContainer().renderStyle();
    float scaledAscent = style ? style->metricsOfPrimaryFont().intAscent() * pageScaleFactor() : 0;
    dictionaryPopupInfo.origin = FloatPoint(rangeRect.x(), rangeRect.y() + scaledAscent);

#if PLATFORM(MAC)
    auto attributedString = editingAttributedString(range, { }).nsAttributedString();
    auto scaledAttributedString = adoptNS([[NSMutableAttributedString alloc] initWithString:[attributedString string]]);
    NSFontManager *fontManager = [NSFontManager sharedFontManager];
    [attributedString enumerateAttributesInRange:NSMakeRange(0, [attributedString length]) options:0 usingBlock:^(NSDictionary *attributes, NSRange range, BOOL *stop) {
        RetainPtr<NSMutableDictionary> scaledAttributes = adoptNS([attributes mutableCopy]);
        RetainPtr font = dynamic_objc_cast<NSFont>([scaledAttributes objectForKey:NSFontAttributeName]);
        if (font)
            font = [fontManager convertFont:font.get() toSize:font.get().pointSize * pageScaleFactor()];
        if (font)
            [scaledAttributes setObject:font.get() forKey:NSFontAttributeName];
        [scaledAttributedString addAttributes:scaledAttributes.get() range:range];
    }];
#endif // PLATFORM(MAC)

    OptionSet<TextIndicatorOption> indicatorOptions { TextIndicatorOption::UseBoundingRectAndPaintAllContentForComplexRanges };
    if (ImageOverlay::isInsideOverlay(range))
        indicatorOptions.add({ TextIndicatorOption::PaintAllContent, TextIndicatorOption::PaintBackgrounds });

    if (presentationTransition == TextIndicatorPresentationTransition::BounceAndCrossfade)
        indicatorOptions.add(TextIndicatorOption::IncludeSnapshotWithSelectionHighlight);
    
    auto textIndicator = TextIndicator::createWithRange(range, indicatorOptions, presentationTransition);
    if (!textIndicator) {
        editor->setIsGettingDictionaryPopupInfo(false);
        return dictionaryPopupInfo;
    }

    dictionaryPopupInfo.textIndicator = textIndicator;
#if PLATFORM(MAC)
#if ENABLE(LEGACY_PDFKIT_PLUGIN)
    dictionaryPopupInfo.platformData.attributedString = WebCore::AttributedString::fromNSAttributedString(scaledAttributedString);
#else
    dictionaryPopupInfo.text = [scaledAttributedString string];
#endif

#elif PLATFORM(MACCATALYST)
#if ENABLE(LEGACY_PDFKIT_PLUGIN)
    dictionaryPopupInfo.platformData.attributedString = WebCore::AttributedString::fromNSAttributedString(adoptNS([[NSMutableAttributedString alloc] initWithString:plainText(range).createNSString().get()]));
#else
    dictionaryPopupInfo.text = plainText(range);
#endif

#endif

    editor->setIsGettingDictionaryPopupInfo(false);
    return dictionaryPopupInfo;
}

void WebPage::insertDictatedTextAsync(const String& text, const EditingRange& replacementEditingRange, const Vector<WebCore::DictationAlternative>& dictationAlternativeLocations, InsertTextOptions&& options)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (replacementEditingRange.location != notFound) {
        auto replacementRange = EditingRange::toRange(*frame, replacementEditingRange);
        if (replacementRange)
            protect(frame->selection())->setSelection(VisibleSelection { *replacementRange });
    }

    if (options.registerUndoGroup)
        send(Messages::WebPageProxy::RegisterInsertionUndoGrouping { });

    RefPtr<Element> focusedElement = frame->document() ? frame->document()->focusedElement() : nullptr;
    if (focusedElement && options.shouldSimulateKeyboardInput)
        focusedElement->dispatchEvent(Event::create(eventNames().keydownEvent, Event::CanBubble::Yes, Event::IsCancelable::Yes));

    if (frame->editor().hasComposition())
        return;

    protect(frame->editor())->insertDictatedText(text, dictationAlternativeLocations, nullptr /* triggeringEvent */);

    if (focusedElement && options.shouldSimulateKeyboardInput) {
        focusedElement->dispatchEvent(Event::create(eventNames().keyupEvent, Event::CanBubble::Yes, Event::IsCancelable::Yes));
        focusedElement->dispatchEvent(Event::create(eventNames().changeEvent, Event::CanBubble::Yes, Event::IsCancelable::Yes));
    }
}

void WebPage::addDictationAlternative(const String& text, DictationContext context, CompletionHandler<void(bool)>&& completion)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame) {
        completion(false);
        return;
    }

    RefPtr document = frame->document();
    if (!document) {
        completion(false);
        return;
    }

    auto selection = frame->selection().selection();
    RefPtr editableRoot = selection.rootEditableElement();
    if (!editableRoot) {
        completion(false);
        return;
    }

    auto firstEditablePosition = firstPositionInNode(*editableRoot);
    auto selectionEnd = selection.end();
    auto searchRange = makeSimpleRange(firstEditablePosition, selectionEnd);
    if (!searchRange) {
        completion(false);
        return;
    }

    auto targetOffset = characterCount(*searchRange);
    targetOffset -= std::min<uint64_t>(targetOffset, text.length());
    auto matchRange = findClosestPlainText(*searchRange, text, { FindOption::Backwards, FindOption::DoNotRevealSelection }, targetOffset);
    if (matchRange.collapsed()) {
        completion(false);
        return;
    }

    protect(document->markers())->addMarker(matchRange, DocumentMarkerType::DictationAlternatives, { DocumentMarker::DictationData { context, text } });
    completion(true);
}

void WebPage::dictationAlternativesAtSelection(CompletionHandler<void(Vector<DictationContext>&&)>&& completion)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame) {
        completion({ });
        return;
    }

    RefPtr document = frame->document();
    if (!document) {
        completion({ });
        return;
    }

    auto selection = frame->selection().selection();
    auto expandedSelectionRange = VisibleSelection { selection.visibleStart().previous(EditingBoundaryCrossingRule::CannotCross), selection.visibleEnd().next(EditingBoundaryCrossingRule::CannotCross) }.range();
    if (!expandedSelectionRange) {
        completion({ });
        return;
    }

    auto markers = protect(document->markers())->markersInRange(*expandedSelectionRange, DocumentMarkerType::DictationAlternatives);
    auto contexts = WTF::compactMap(markers, [](auto& marker) -> std::optional<DictationContext> {
        if (std::holds_alternative<DocumentMarker::DictationData>(marker->data()))
            return std::get<DocumentMarker::DictationData>(marker->data()).context;
        return std::nullopt;
    });
    completion(WTF::move(contexts));
}

void WebPage::clearDictationAlternatives(Vector<DictationContext>&& contextsMoveIn)
{
    const auto contexts = WTF::move(contextsMoveIn);
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    RefPtr document = frame->document();
    if (!document)
        return;

    HashSet<DictationContext> setOfContextsToRemove;
    setOfContextsToRemove.reserveInitialCapacity(contexts.size());
    for (auto context : contexts)
        setOfContextsToRemove.add(context);

    auto documentRange = makeRangeSelectingNodeContents(*document);
    protect(document->markers())->filterMarkers(documentRange, [&] (auto& marker) {
        if (!std::holds_alternative<DocumentMarker::DictationData>(marker.data()))
            return FilterMarkerResult::Keep;
        return setOfContextsToRemove.contains(std::get<WebCore::DocumentMarker::DictationData>(marker.data()).context) ? FilterMarkerResult::Remove : FilterMarkerResult::Keep;
    }, DocumentMarkerType::DictationAlternatives);
}

std::optional<SimpleRange> WebPage::findDictatedTextRangeBeforeCursor(LocalFrame& frame, const String& text)
{
    VisiblePosition position = frame.selection().selection().start();
    for (auto i = numGraphemeClusters(text); i; --i)
        position = position.previous();
    if (position.isNull())
        position = startOfDocument(protect(frame.document()));

    auto range = makeSimpleRange(position, frame.selection().selection().start());
    if (!range || plainTextForContext(*range) != text)
        return std::nullopt;
    return range;
}

void WebPage::setDictationStreamingOpacity(const String& hypothesisText, WebCore::CharacterRange streamingRangeInHypothesis, float opacity)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame) {
        WEBPAGE_RELEASE_LOG(ViewState, "setDictationStreamingOpacity - no focused frame");
        return;
    }

    if (frame->selection().isNone() || !frame->selection().selection().isContentEditable()) {
        WEBPAGE_RELEASE_LOG(ViewState, "setDictationStreamingOpacity - no editable selection");
        return;
    }

    auto hypothesisRange = findDictatedTextRangeBeforeCursor(*frame, hypothesisText);
    if (!hypothesisRange) {
        WEBPAGE_RELEASE_LOG(ViewState, "setDictationStreamingOpacity - hypothesis text not found, expected length %u", hypothesisText.length());
        return;
    }

    auto streamingRange = resolveCharacterRange(*hypothesisRange, streamingRangeInHypothesis);
    if (streamingRange.collapsed()) {
        WEBPAGE_RELEASE_LOG(ViewState, "setDictationStreamingOpacity - resolved streaming range is collapsed");
        return;
    }

    protect(protect(frame->document())->markers())->addDictationStreamingOpacityMarker(streamingRange, opacity);
}

void WebPage::clearDictationStreamingOpacity()
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame || !frame->document())
        return;

    protect(protect(frame->document())->markers())->removeAllDictationStreamingOpacityMarkers();
}

void WebPage::accessibilityTransferRemoteToken(RetainPtr<NSData> remoteToken)
{
    send(Messages::WebPageProxy::RegisterWebProcessAccessibilityToken(span(remoteToken.get())));
}

void WebPage::accessibilityManageRemoteElementStatus(bool registerStatus, int processIdentifier)
{
#if PLATFORM(MAC)
    if (registerStatus)
        [NSAccessibilityRemoteUIElement registerRemoteUIProcessIdentifier:processIdentifier];
    else
        [NSAccessibilityRemoteUIElement unregisterRemoteUIProcessIdentifier:processIdentifier];
#else
    UNUSED_PARAM(registerStatus);
    UNUSED_PARAM(processIdentifier);
#endif
}

void WebPage::bindRemoteAccessibilityFrames(int processIdentifier, WebCore::FrameIdentifier frameID, WebCore::AccessibilityRemoteToken dataToken, CompletionHandler<void(WebCore::AccessibilityRemoteToken, int)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame) {
        ASSERT_NOT_REACHED();
        return completionHandler({ }, 0);
    }

    RefPtr coreLocalFrame = webFrame->coreLocalFrame();
    if (!coreLocalFrame) {
        ASSERT_NOT_REACHED();
        return completionHandler({ }, 0);
    }

    if (!coreLocalFrame->contentRenderer()) {
        ASSERT_NOT_REACHED();
        return completionHandler({ }, 0);
    }

    registerRemoteFrameAccessibilityTokens(processIdentifier, dataToken, frameID);

    // Get our remote token data and send back to the RemoteFrame. This must be the token for this
    // frame's own mock element, so the UI process's placeholder for this iframe resolves to this
    // frame rather than to another frame sharing this process.
#if PLATFORM(MAC)
    completionHandler({ makeVector(accessibilityRemoteTokenDataForFrame(frameID).get()) }, getpid());
#else
    completionHandler({ dataToken }, getpid());
#endif
}

void WebPage::resolveAccessibilityHitTestForTesting(WebCore::FrameIdentifier frameID, const WebCore::IntPoint& point, CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return completionHandler("NULL"_s);
#if PLATFORM(MAC)
    if (RetainPtr coreObject = [m_mockAccessibilityElement accessibilityRootObjectWrapper:protect(webFrame->coreLocalFrame()).get()]) {
        if (RetainPtr hitTestResult = [coreObject accessibilityHitTest:point]) {
            ALLOW_DEPRECATED_DECLARATIONS_BEGIN
            completionHandler(dynamic_objc_cast<NSString>([hitTestResult accessibilityAttributeValue:@"AXInfoStringForTesting"]));
            ALLOW_DEPRECATED_DECLARATIONS_END
            return;
        }
    }
#endif
    UNUSED_PARAM(point);
    completionHandler("NULL"_s);
}

#if PLATFORM(MAC)
// Creates an AccessibilityRemoteToken from an accessibility wrapper.
// Returns std::nullopt if the wrapper is nil or token creation fails.
static std::optional<WebCore::AccessibilityRemoteToken> tokenFromWrapper(id wrapper)
{
    if (!wrapper)
        return std::nullopt;
    if (RetainPtr tokenData = [NSAccessibilityRemoteUIElement remoteTokenForLocalUIElement:wrapper])
        return WebCore::AccessibilityRemoteToken { makeVector(tokenData.get()) };
    return std::nullopt;
}

static Vector<WebCore::AccessibilityRemoteToken> convertSearchResultsToRemoteTokens(WebCore::AccessibilitySearchResults&& searchResults)
{
    Vector<WebCore::AccessibilityRemoteToken> results;
    for (auto& result : borrow(searchResults)) {
        if (RefPtr object = result.objectIfLocalResult()) {
            if (auto token = tokenFromWrapper(protect(object->wrapper())))
                results.append(WTF::move(*token));
        } else if (result.isRemote())
            results.append(*result.remoteToken());
    }
    return results;
}

void WebPage::performAccessibilitySearchInRemoteFrame(WebCore::FrameIdentifier frameID, WebCore::AccessibilitySearchCriteriaIPC criteria, CompletionHandler<void(Vector<WebCore::AccessibilityRemoteToken>&&)>&& completionHandler)
{
    AX_ASSERT(isMainRunLoop());

    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = webFrame ? webFrame->coreLocalFrame() : nullptr;
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    CheckedPtr cache = document ? document->axObjectCache() : nullptr;
    // Get the web area for this frame as the anchor object.
    RefPtr webArea = cache ? cache->rootObjectForFrame(*coreFrame) : nullptr;
    if (!webArea) {
        completionHandler({ });
        return;
    }

    // Convert IPC criteria to local criteria with this frame's web area as anchor.
    auto localCriteria = criteria.toSearchCriteria(webArea.get());

    // Since this frame is being searched by a parent frame (via performAccessibilitySearchInRemoteFrame),
    // only search this frame and its nested child frames - do NOT coordinate with the parent.
    // The parent already handles its own elements and will merge our results appropriately.
    auto searchResults = WebCore::performSearchWithCrossProcessCoordination(*webArea, WTF::move(localCriteria));

    completionHandler(convertSearchResultsToRemoteTokens(WTF::move(searchResults)));
}

void WebPage::postAccessibilitySelectedTextChangeFromRemoteFrame(const WebCore::AXRemoteFrameSelectedTextChange& change)
{
    RefPtr coreFrame = m_mainFrame->coreLocalFrame();
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    // This is null if accessibility isn't enabled, in which case no assistive technology is listening.
    if (CheckedPtr cache = document ? document->axObjectCache() : nullptr)
        cache->postSelectedTextChangeFromRemoteFrame(change);
}

void WebPage::continueAccessibilitySearchInParentFrame(WebCore::FrameIdentifier childFrameID, WebCore::AccessibilitySearchCriteriaIPC criteria, CompletionHandler<void(Vector<WebCore::AccessibilityRemoteToken>&&)>&& completionHandler)
{
    // Get the main frame's document and AXObjectCache for this (parent) process.
    RefPtr coreFrame = m_mainFrame->coreLocalFrame();
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    CheckedPtr cache = document ? document->axObjectCache() : nullptr;
    if (!cache) {
        completionHandler({ });
        return;
    }

    // Find the AXRemoteFrame via the frame tree and AccessibilityScrollView.
    RefPtr remoteFrame = dynamicDowncast<WebCore::RemoteFrame>(coreFrame->tree().descendantByFrameID(childFrameID));
    RefPtr remoteFrameView = remoteFrame ? remoteFrame->view() : nullptr;
    RefPtr scrollView = dynamicDowncast<WebCore::AccessibilityScrollView>(cache->get(remoteFrameView.get()));
    RefPtr childRemoteFrame = scrollView ? scrollView->remoteFrame() : nullptr;

    if (!childRemoteFrame) {
        completionHandler({ });
        return;
    }

    unsigned originalLimit = criteria.resultsLimit;
    // Get the web area as the anchor and use the child remote frame as the start object.
    RefPtr webArea = cache->rootObjectForFrame(*coreFrame);
    if (!webArea) {
        completionHandler({ });
        return;
    }

    // Create local criteria with webArea as anchor and AXRemoteFrame as start object.
    auto localCriteria = criteria.toSearchCriteria(webArea.get());
    localCriteria.startObject = childRemoteFrame.get();

    auto stream = WebCore::AXSearchManager().findMatchingObjectsAsStream(WTF::move(localCriteria));
    // Perform cross-process search coordination if there are nested remote frames in this process.
    // Pass childFrameID as the excluded frame to prevent re-searching the frame that requested continuation.
    auto searchResults = WebCore::performCrossProcessSearch(WTF::move(stream), criteria, webArea->treeID(), originalLimit, childFrameID);

    completionHandler(convertSearchResultsToRemoteTokens(WTF::move(searchResults)));
}
#endif // PLATFORM(MAC)

#if PLATFORM(MAC)
void WebPage::getAccessibilityWebProcessDebugInfo(CompletionHandler<void(WebCore::AXDebugInfo)>&& completionHandler)
{
    if (!AXObjectCache::isAppleInternalInstall()) {
        completionHandler({ });
        return;
    }

    auto mode = WebCore::AXObjectCache::accessibilityMode();
    Vector<String> warnings;

    RefPtr focusedFrame = [m_mockAccessibilityElement localFocusedFrame];
    RefPtr document = focusedFrame ? focusedFrame->document() : nullptr;

    if (document) {
        if (CheckedPtr cache = document->axObjectCache()) {
            auto treeData = cache->treeData();
            warnings = WTF::move(treeData.warnings);
            completionHandler({ mode, WTF::move(treeData.liveTree), WTF::move(treeData.isolatedTree), WTF::move(warnings), [m_mockAccessibilityElement remoteTokenHash], [accessibilityRemoteTokenData() hash] });
            return;
        }
        warnings.append("No AXObjectCache"_s);
    } else if (!focusedFrame)
        warnings.append("No focused LocalFrame found"_s);
    else
        warnings.append("Focused LocalFrame has no document"_s);

    completionHandler({ mode, emptyString(), emptyString(), WTF::move(warnings), [m_mockAccessibilityElement remoteTokenHash], [accessibilityRemoteTokenData() hash] });
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
void WebPage::clearAccessibilityIsolatedTree()
{
    if (RefPtr page = m_page)
        page->clearAccessibilityIsolatedTree();
}
#endif

#endif // PLATFORM(MAC)

#if ENABLE(APPLE_PAY)
WebPaymentCoordinator* WebPage::paymentCoordinator()
{
    if (!m_page)
        return nullptr;
    return dynamicDowncast<WebPaymentCoordinator>(m_page->paymentCoordinator().client());
}
#endif

void WebPage::getContentsAsAttributedString(CompletionHandler<void(const WebCore::AttributedString&)>&& completionHandler)
{
    RefPtr localFrame = corePage()->localMainFrame();
    if (!localFrame)
        return completionHandler(AttributedString { });

    auto range = makeRangeSelectingNodeContents(*protect(localFrame->document()));
    if (!localFrame->tree().containsRemoteFrame())
        return completionHandler(attributedString(range, IgnoreUserSelectNone::No));

    auto string = attributedString(range, IgnoreUserSelectNone::No, MarkRemoteFrameContentPositions::Yes);
    auto remoteFrameContent = attributedStringsForRemoteFrames(localFrame->frameID(), { localFrame->frameID() });
    completionHandler(AttributedString::fromNSAttributedString(attributedStringByReplacingRemoteFrameMarkers(string.nsAttributedString(), remoteFrameContent)));
}

void WebPage::getSelectionAsAttributedStringForTesting(CompletionHandler<void(const WebCore::AttributedString&)>&& completionHandler)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    auto range = frame ? frame->selection().selection().firstRange() : std::nullopt;
    completionHandler(range ? attributedString(*range, IgnoreUserSelectNone::Yes) : AttributedString { });
}

HashMap<WebCore::FrameIdentifier, WebCore::AttributedString> WebPage::attributedStringsForRemoteFrames(WebCore::FrameIdentifier rootFrameIdentifier, const Vector<WebCore::FrameIdentifier>& selectedSubframeIdentifiers)
{
    if (selectedSubframeIdentifiers.isEmpty())
        return { };

    auto sendResult = sendSync(Messages::WebPageProxy::GetAttributedStringsForRemoteFrames(rootFrameIdentifier, selectedSubframeIdentifiers));
    auto [result] = sendResult.takeReplyOr(HashMap<WebCore::FrameIdentifier, WebCore::AttributedString> { });

    // Skip frames in our own process to avoid deadlock.
    RefPtr rootFrame = WebProcess::singleton().webFrame(rootFrameIdentifier);
    RefPtr rootCoreFrame = rootFrame ? rootFrame->coreLocalFrame() : nullptr;
    if (!rootCoreFrame)
        return result;

    for (RefPtr frame = rootCoreFrame->tree().traverseNext(rootCoreFrame.get()); frame; frame = frame->tree().traverseNext(rootCoreFrame.get())) {
        RefPtr localFrame = dynamicDowncast<WebCore::LocalFrame>(frame.get());
        if (!localFrame)
            continue;

        if (!localFrame->tree().hasRemoteFrameAncestor())
            continue;

        if (RefPtr document = localFrame->document())
            result.add(localFrame->frameID(), attributedString(makeRangeSelectingNodeContents(*document), IgnoreUserSelectNone::No, WebCore::MarkRemoteFrameContentPositions::Yes));
    }

    return result;
}

void WebPage::setRemoteObjectRegistry(WebRemoteObjectRegistry* registry)
{
    m_remoteObjectRegistry = registry;
}

WebRemoteObjectRegistry* WebPage::remoteObjectRegistry()
{
    return m_remoteObjectRegistry.get();
}

void WebPage::updateMockAccessibilityElementAfterCommittingLoad()
{
    RefPtr mainFrame = dynamicDowncast<WebCore::LocalFrame>(this->mainFrame());
    RefPtr document = mainFrame ? mainFrame->document() : nullptr;
    [m_mockAccessibilityElement setHasMainFramePlugin:document && document->isPluginDocument()];
}

void WebPage::getProcessDisplayName(CompletionHandler<void(String&&)>&& completionHandler)
{
#if PLATFORM(MAC)
#if ENABLE(SET_WEBCONTENT_PROCESS_INFORMATION_IN_NETWORK_PROCESS)
    WebProcess::singleton().getProcessDisplayName(WTF::move(completionHandler));
#else
    completionHandler(adoptCF((CFStringRef)_LSCopyApplicationInformationItem(kLSDefaultSessionID, _LSGetCurrentApplicationASN(), _kLSDisplayNameKey)).get());
#endif
#else
    completionHandler({ });
#endif
}

static bool rendererIsTransparentOrFullyClipped(const RenderObject& renderer)
{
    CheckedPtr enclosingLayer = renderer.enclosingLayer();
    if (enclosingLayer && enclosingLayer->isTransparentRespectingParentFrames())
        return true;

    return renderer.hasEmptyVisibleRectRespectingParentFrames();
}

bool WebPage::isTransparentOrFullyClipped(const Node& node) const
{
    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return false;
    return rendererIsTransparentOrFullyClipped(*renderer);
}

static bool selectionIsTransparentOrFullyClipped(const VisibleSelection& selection)
{
    RefPtr startContainer = selection.start().containerNode();
    if (!startContainer)
        return false;

    RefPtr endContainer = selection.end().containerNode();
    if (!endContainer)
        return false;

    CheckedPtr startRenderer = startContainer->renderer();
    if (!startRenderer)
        return false;

    CheckedPtr endRenderer = endContainer->renderer();
    if (!endRenderer)
        return false;

    if (!rendererIsTransparentOrFullyClipped(*startRenderer))
        return false;

    return startRenderer == endRenderer || rendererIsTransparentOrFullyClipped(*endRenderer);
}

static void convertContentToMainFrameView(const LocalFrameView& view, Vector<SelectionGeometry>& geometries)
{
    for (auto& geometry : borrow(geometries))
        geometry.setQuad(view.contentsToMainFrameView(geometry.quad()));
}

static std::optional<IntRect> overflowClipRectForSelection(const VisibleSelection& selection)
{
    auto range = selection.range();
    if (!range)
        return std::nullopt;

    CheckedPtr enclosingLayer = computeEnclosingLayer(*range).enclosingLayer;
    if (!enclosingLayer)
        return std::nullopt;

    CheckedRef renderer = enclosingLayer->renderer();
    std::optional<IntRect> clipRect;
    CheckedPtr<RenderBoxModelObject> containingBlock = dynamicDowncast<RenderBlock>(renderer);
    if (!containingBlock)
        containingBlock = renderer->containingBlock();
    for (; containingBlock && !is<RenderView>(*containingBlock); containingBlock = containingBlock->containingBlock()) {
        if (!containingBlock->hasNonVisibleOverflow())
            continue;

        // Inline boxes don't clip their overflow, so this is a block.
        CheckedRef block = downcast<RenderBlock>(*containingBlock);

        auto blockClipRect = enclosingIntRect(block->localToAbsoluteQuad(FloatQuad { block->overflowClipRect({ }) }).boundingBox());
        if (clipRect)
            clipRect->intersect(blockClipRect);
        else
            clipRect = blockClipRect;
    }
    return clipRect;
}

void WebPage::getPlatformEditorStateCommon(LocalFrame& frame, EditorState& result) const
{
    if (!result.hasPostLayoutAndVisualData())
        return;

    const auto& selection = frame.selection().selection();

    if (selection.isNone())
        return;

    ASSERT(frame.view());
    Ref view = *frame.view();

    auto& postLayoutData = *result.postLayoutData;
    auto& visualData = *result.visualData;

    if (result.isContentEditable) {
        if (auto editingStyle = EditingStyle::styleAtSelectionStart(selection, false, EditingStyle::PropertiesToInclude::PostLayoutProperties)) {
            if (editingStyle->fontWeightIsBold())
                postLayoutData.typingAttributes.add(TypingAttribute::Bold);

            if (editingStyle->fontStyleIsItalic())
                postLayoutData.typingAttributes.add(TypingAttribute::Italics);

            if (editingStyle->webkitTextDecorationsInEffectIsUnderline())
                postLayoutData.typingAttributes.add(TypingAttribute::Underline);

            if (RefPtr styleProperties = editingStyle->style()) {
                bool isLeftToRight = styleProperties->propertyAsValueID(CSSPropertyID::Direction) == CSSValueID::Ltr;
                switch (styleProperties->propertyAsValueID(CSSPropertyID::TextAlign).value_or(CSSValueID::Invalid)) {
                case CSSValueID::Right:
                case CSSValueID::WebkitRight:
                    postLayoutData.textAlignment = TextAlignment::Right;
                    break;
                case CSSValueID::Left:
                case CSSValueID::WebkitLeft:
                    postLayoutData.textAlignment = TextAlignment::Left;
                    break;
                case CSSValueID::Center:
                case CSSValueID::WebkitCenter:
                    postLayoutData.textAlignment = TextAlignment::Center;
                    break;
                case CSSValueID::Justify:
                    postLayoutData.textAlignment = TextAlignment::Justified;
                    break;
                case CSSValueID::Start:
                    postLayoutData.textAlignment = isLeftToRight ? TextAlignment::Left : TextAlignment::Right;
                    break;
                case CSSValueID::End:
                    postLayoutData.textAlignment = isLeftToRight ? TextAlignment::Right : TextAlignment::Left;
                    break;
                default:
                    break;
                }
                if (auto textColor = styleProperties->propertyAsColor(CSSPropertyID::Color))
                    postLayoutData.textColor = *textColor;
            }
        }

        if (RefPtr enclosingListElement = enclosingList(RefPtr { selection.start().containerNode() }.get())) {
            if (is<HTMLUListElement>(*enclosingListElement))
                postLayoutData.enclosingListType = ListType::UnorderedList;
            else if (is<HTMLOListElement>(*enclosingListElement))
                postLayoutData.enclosingListType = ListType::OrderedList;
            else
                ASSERT_NOT_REACHED();
        }

        postLayoutData.baseWritingDirection = protect(frame.editor())->baseWritingDirectionForSelectionStart();
        postLayoutData.canEnableWritingSuggestions = [&] {
            if (!selection.canEnableWritingSuggestions())
                return false;

            if (!m_lastNodeBeforeWritingSuggestions)
                return true;

            RefPtr currentNode = protect(frame.editor())->nodeBeforeWritingSuggestions();
            return !currentNode || m_lastNodeBeforeWritingSuggestions == currentNode.get();
        }();
    }

    RefPtr enclosingFormControl = enclosingTextFormControl(selection.start());
    if (RefPtr editableRootOrFormControl = enclosingFormControl.get() ?: selection.rootEditableElement()) {
        postLayoutData.selectionIsTransparentOrFullyClipped = result.isContentEditable && isTransparentOrFullyClipped(*editableRootOrFormControl);
        visualData.editableRootBounds = rootViewInteractionBounds(Ref { *editableRootOrFormControl });
    } else if (result.selectionType == WebCore::SelectionType::Range)
        postLayoutData.selectionIsTransparentOrFullyClipped = selectionIsTransparentOrFullyClipped(selection);

#if PLATFORM(IOS_FAMILY)
    bool selectionHonorsOverflowScrolling = m_page->settings().selectionHonorsOverflowScrolling();
#else
    bool selectionHonorsOverflowScrolling = false;
#endif
    if (enclosingFormControl || !selectionHonorsOverflowScrolling)
        visualData.selectionClipRect = visualData.editableRootBounds;

#if PLATFORM(MAC)
    // Nothing on macOS moves selection UI along with an overflow scroller, so clip it to the scrollers
    // that enclose the selection.
    if (auto overflowClipRect = overflowClipRectForSelection(selection)) {
        auto overflowClipRectInRootView = view->contentsToRootView(*overflowClipRect);
        if (visualData.selectionClipRect.isEmpty())
            visualData.selectionClipRect = overflowClipRectInRootView;
        else
            visualData.selectionClipRect.intersect(overflowClipRectInRootView);
    }
#endif

    bool startNodeIsInsideFixedPosition = false;
    bool endNodeIsInsideFixedPosition = false;

    if (selection.isCaret()) {
        visualData.caretRectAtStart = view->contentsToMainFrameView(WTF::protect(frame.selection())->absoluteCaretBounds(&startNodeIsInsideFixedPosition));
        endNodeIsInsideFixedPosition = startNodeIsInsideFixedPosition;
        visualData.caretRectAtEnd = visualData.caretRectAtStart;
    } else if (selection.isRange()) {
        visualData.caretRectAtStart = view->contentsToMainFrameView(VisiblePosition(selection.start()).absoluteCaretBounds(&startNodeIsInsideFixedPosition));
        visualData.caretRectAtEnd = view->contentsToMainFrameView(VisiblePosition(selection.end()).absoluteCaretBounds(&endNodeIsInsideFixedPosition));

        auto selectedRange = selection.toNormalizedRange();
        if (selectedRange) {
            auto [selectionGeometries, intersectingLayerIDs] = RenderObject::collectSelectionGeometries(*selectedRange);
            convertContentToMainFrameView(view, selectionGeometries);

            visualData.selectionGeometries = WTF::move(selectionGeometries);
            visualData.intersectingLayerIDs = WTF::move(intersectingLayerIDs);
        }
    }

    postLayoutData.insideFixedPosition = startNodeIsInsideFixedPosition || endNodeIsInsideFixedPosition;
}

void WebPage::clipAndMapSelectionClipRectsForSubframe(LocalFrame& frame, EditorState& result) const
{
    if (!result.hasVisualData())
        return;

    RefPtr view = frame.view();
    RefPtr localRootView = frame.rootFrame().view();
    if (frame.rootFrame().isMainFrame() || !view || !localRootView)
        return;

    auto& visualData = *result.visualData;
    auto frameClipRect = view->convertToRootView(IntRect { { }, view->size() });
    for (RefPtr ancestor = dynamicDowncast<LocalFrameView>(view->parent()); ancestor; ancestor = dynamicDowncast<LocalFrameView>(ancestor->parent()))
        frameClipRect.intersect(ancestor->convertToRootView(IntRect { { }, ancestor->size() }));
#if !PLATFORM(MAC)
    if (auto overflowClipRect = overflowClipRectForSelection(frame.selection().selection()))
        frameClipRect.intersect(view->contentsToRootView(*overflowClipRect));
#endif
    if (visualData.selectionClipRect.isEmpty())
        visualData.selectionClipRect = frameClipRect;
    else
        visualData.selectionClipRect.intersect(frameClipRect);

    auto convertRect = [&](IntRect& rect) {
        rect = roundedIntRect(localRootView->convertToRootViewAcrossIsolatedFrames(FloatRect { rect }));
    };
    convertRect(visualData.selectionClipRect);
    convertRect(visualData.editableRootBounds);
}

void WebPage::getPDFFirstPageSize(WebCore::FrameIdentifier frameID, CompletionHandler<void(WebCore::FloatSize)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return completionHandler({ });

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = pluginViewForFrame(protect(webFrame->coreLocalFrame()).get()))
        return completionHandler(pluginView->pdfDocumentSizeForPrinting());
#endif

    completionHandler({ });
}

#if ENABLE(DATA_DETECTION)

void WebPage::handleClickForDataDetectionResult(const DataDetectorElementInfo& info, const IntPoint& clickLocation)
{
    send(Messages::WebPageProxy::HandleClickForDataDetectionResult(info, clickLocation));
}

#endif

static String& replaceSelectionPasteboardName()
{
    static NeverDestroyed<String> string("ReplaceSelectionPasteboard"_s);
    return string;
}

class OverridePasteboardForSelectionReplacement {
    WTF_MAKE_NONCOPYABLE(OverridePasteboardForSelectionReplacement);
    WTF_MAKE_TZONE_ALLOCATED_INLINE(OverridePasteboardForSelectionReplacement);
public:
    OverridePasteboardForSelectionReplacement(const Vector<String>& types, std::span<const uint8_t> data)
        : m_types(types)
    {
        for (auto& type : borrow(types))
            WebPasteboardOverrides::sharedPasteboardOverrides().addOverride(replaceSelectionPasteboardName(), type, { data });
    }

    ~OverridePasteboardForSelectionReplacement()
    {
        for (auto& type : borrow(m_types))
            WebPasteboardOverrides::sharedPasteboardOverrides().removeOverride(replaceSelectionPasteboardName(), type);
    }

private:
    Vector<String> m_types;
};

#if ENABLE(IMAGE_ANALYSIS)

void WebPage::replaceImageForRemoveBackground(const ElementContext& elementContext, const Vector<String>& types, std::span<const uint8_t> data)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    auto element = elementForContext(elementContext);
    if (!element || !element->isContentEditable())
        return;

    Ref document = element->document();
    if (frame->document() != document.ptr())
        return;

    auto originalSelection = frame->selection().selection();
    RefPtr selectionHost = originalSelection.rootEditableElement() ?: document->body();
    if (!selectionHost)
        return;

    constexpr OptionSet iteratorOptions = TextIteratorBehavior::EmitsCharactersBetweenAllVisiblePositions;
    std::optional<CharacterRange> rangeToRestore;
    uint64_t numberOfCharactersInSelectionHost = 0;
    if (auto range = originalSelection.range()) {
        auto selectionHostRangeBeforeReplacement = makeRangeSelectingNodeContents(*selectionHost);
        rangeToRestore = characterRange(selectionHostRangeBeforeReplacement, *range, iteratorOptions);
        numberOfCharactersInSelectionHost = characterCount(selectionHostRangeBeforeReplacement, iteratorOptions);
    }

    {
        OverridePasteboardForSelectionReplacement overridePasteboard { types, data };
        IgnoreSelectionChangeForScope ignoreSelectionChanges { *frame };
        protect(frame->editor())->replaceNodeFromPasteboard(*element, replaceSelectionPasteboardName(), EditAction::RemoveBackground);

        auto position = frame->selection().selection().visibleStart();
        if (auto imageRange = makeSimpleRange(WebCore::VisiblePositionRange { position.previous(), position })) {
            for (WebCore::TextIterator iterator { *imageRange, { } }; !iterator.atEnd(); iterator.advance()) {
                if (RefPtr image = dynamicDowncast<HTMLImageElement>(iterator.node())) {
                    m_elementsToExcludeFromRemoveBackground.add(*image);
                    break;
                }
            }
        }
    }

    constexpr auto restoreSelectionOptions = FrameSelection::defaultSetSelectionOptions(UserTriggered::Yes);
    if (!originalSelection.isNoneOrOrphaned()) {
        protect(frame->selection())->setSelection(originalSelection, restoreSelectionOptions);
        return;
    }

    if (!rangeToRestore || !selectionHost->isConnected())
        return;

    auto selectionHostRange = makeRangeSelectingNodeContents(*selectionHost);
    if (numberOfCharactersInSelectionHost != characterCount(selectionHostRange, iteratorOptions)) {
        // FIXME: We don't attempt to restore the selection if the replaced element contains a different
        // character count than the content that replaces it, since this codepath is currently only used
        // to replace a single non-text element with another. If this is used to replace text content in
        // the future, we should adjust the `rangeToRestore` to fit the newly inserted content.
        return;
    }

    // The node replacement may have orphaned the original selection range; in this case, try to restore
    // the original selected character range.
    auto newSelectionRange = resolveCharacterRange(selectionHostRange, *rangeToRestore, iteratorOptions);
    protect(frame->selection())->setSelection(newSelectionRange, restoreSelectionOptions);
}

#endif // ENABLE(IMAGE_ANALYSIS)

void WebPage::replaceSelectionWithPasteboardData(const Vector<String>& types, std::span<const uint8_t> data)
{
    OverridePasteboardForSelectionReplacement overridePasteboard { types, data };
    readSelectionFromPasteboard(replaceSelectionPasteboardName(), [](bool) { });
}

void WebPage::readSelectionFromPasteboard(const String& pasteboardName, CompletionHandler<void(bool&&)>&& completionHandler)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler(false);
    if (frame->selection().isNone())
        return completionHandler(false);
    protect(frame->editor())->readSelectionFromPasteboard(pasteboardName);
    completionHandler(true);
}

#if ENABLE(MULTI_REPRESENTATION_HEIC)
void WebPage::insertMultiRepresentationHEIC(std::span<const uint8_t> data, const String& altText)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return;
    if (frame->selection().isNone())
        return;
    frame->editor().insertMultiRepresentationHEIC(data, altText);
}
#endif

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
static StringView percentDecodedIfNeeded(StringView value, String& storage)
{
    if (!value.contains('%'))
        return value;
    storage = decodeURLEscapeSequences(value);
    return storage;
}

static bool isLowEntropyQueryParameter(StringView key, StringView value, StringView rawParameter)
{
    if (value.length() != 3 || !value.containsOnly<isASCIIDigit>())
        return false;

    if (rawParameter.length() != key.length() + 1 + value.length()
        || !rawParameter.startsWith(key)
        || rawParameter[key.length()] != '='
        || !rawParameter.endsWith(value))
        return false;

    constexpr auto base = 10;
    return !!WTF::parseInteger<uint8_t>(value, base, WTF::ParseIntegerWhitespacePolicy::Disallow);
}
#endif

std::pair<URL, DidFilterLinkDecoration> WebPage::applyLinkDecorationFilteringWithResult(const URL& url, LinkDecorationFilteringTrigger trigger)
{
#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    if (m_internals->linkDecorationFilteringData.isEmpty()) {
        RELEASE_LOG_ERROR(ResourceLoadStatistics, "Unable to filter tracking query parameters (missing data)");
        return { url, DidFilterLinkDecoration::No };
    }

    if (!WebCore::DeprecatedGlobalSettings::trackingPreventionEnabled())
        return { url, DidFilterLinkDecoration::No };

    RefPtr mainFrame = m_mainFrame->coreLocalFrame();
    // FIXME: When the main frame is remote, a navigation's effective protections are on its in-flight loader, which
    // only the caller knows. Have callers pass in the protections (and the source URL for the quirk) instead.
    if (!mainFrame && trigger == LinkDecorationFilteringTrigger::Navigation)
        return { url, DidFilterLinkDecoration::No };

    auto isLinkDecorationFilteringEnabled = [&](const DocumentLoader* loader) {
        if (!loader)
            return false;
        auto effectivePolicies = trigger == LinkDecorationFilteringTrigger::Navigation ? loader->navigationalAdvancedPrivacyProtections() : loader->advancedPrivacyProtections();
        return effectivePolicies.contains(AdvancedPrivacyProtections::LinkDecorationFiltering);
    };

    bool hasOptedInToLinkDecorationFiltering = [&] {
        if (!mainFrame)
            return protect(m_page->mainFrame())->advancedPrivacyProtections().contains(AdvancedPrivacyProtections::LinkDecorationFiltering);

        if (isLinkDecorationFilteringEnabled(mainFrame->loader().activeDocumentLoader()))
            return true;

        return isLinkDecorationFilteringEnabled(mainFrame->loader().policyDocumentLoader());
    }();

    if (!url.hasQuery())
        return { url, DidFilterLinkDecoration::No };

    if (!hasOptedInToLinkDecorationFiltering && !m_page->settings().filterLinkDecorationByDefaultEnabled())
        return { url, DidFilterLinkDecoration::No };

    auto sanitizedURL = url;
    bool needsConsistentQueryParameterFiltering { false };
    if (RefPtr document = mainFrame ? mainFrame->document() : nullptr; document && trigger == LinkDecorationFilteringTrigger::Navigation) {
        RegistrableDomain sourceDomain { document->url() };
        bool isCrossSiteNavigation = !sourceDomain.isEmpty() && !sourceDomain.matches(url);
        auto consistencyLevel = document->quirks().consistentQueryParameterFilteringLevel(document->url(), url);
        if (isCrossSiteNavigation && consistencyLevel == ConsistentQueryParameterFilteringLevel::High) {
            const Vector removedParameters = WTF::removeQueryParameters(sanitizedURL, [](StringImpl*, StringImpl*, StringView) {
                return true;
            });
            if (!removedParameters.isEmpty()) {
                send(Messages::WebPageProxy::DidApplyLinkDecorationFiltering(url, sanitizedURL));
                auto removedParametersString = makeStringByJoining(borrow(removedParameters).get(), ", "_si);
                WEBPAGE_RELEASE_LOG(ResourceLoadStatistics, "applyLinkDecorationFilteringWithResult: Removed all query parameters after cross-site navigation: %s", removedParametersString);
            }
            return { sanitizedURL, removedParameters.isEmpty() ? DidFilterLinkDecoration::No : DidFilterLinkDecoration::Yes };
        }

        needsConsistentQueryParameterFiltering = consistencyLevel >= ConsistentQueryParameterFilteringLevel::Medium;
    }

    bool allowLowEntropyException = !(hasOptedInToLinkDecorationFiltering || needsConsistentQueryParameterFiltering);
    HashSet<String> keysWithLowEntropyException;
    // Decoded on first use
    String decodedPathStorage;
    std::optional<StringView> decodedPath;
    const Vector removedParameters = WTF::removeQueryParameters(sanitizedURL, [&](StringImpl* key, StringImpl* value, StringView rawParameter) {
        Borrow linkDecorationFilteringData { m_internals->linkDecorationFilteringData };
        auto it = linkDecorationFilteringData->find(key);
        if (it == linkDecorationFilteringData->end())
            return false;

        if (allowLowEntropyException && isLowEntropyQueryParameter(key, value, rawParameter) && keysWithLowEntropyException.add(key).isNewEntry)
            return false;

        const auto& conditionals = it->value;
        bool isEmptyOrFoundDomain = conditionals.domains.isEmpty() || conditionals.domains.contains(RegistrableDomain { url });
        bool isEmptyOrFoundPath = conditionals.paths.isEmpty() || std::ranges::any_of(conditionals.paths,
            [&](auto& path) {
                if (!decodedPath)
                    decodedPath = percentDecodedIfNeeded(url.path(), decodedPathStorage);
                return decodedPath->contains(path);
            });

        return isEmptyOrFoundDomain && isEmptyOrFoundPath;
    });

    if (removedParameters.isEmpty())
        return { url, DidFilterLinkDecoration::No };

    if (trigger != LinkDecorationFilteringTrigger::Unspecified) {
        if (trigger == LinkDecorationFilteringTrigger::Navigation)
            send(Messages::WebPageProxy::DidApplyLinkDecorationFiltering(url, sanitizedURL));
        auto removedParametersString = makeStringByJoining(removedParameters, ", "_si);
        WEBPAGE_RELEASE_LOG(ResourceLoadStatistics, "applyLinkDecorationFilteringWithResult: Blocked known tracking query parameters: %s", removedParametersString);
    }

    return { sanitizedURL, DidFilterLinkDecoration::Yes };
#else
    return { url, DidFilterLinkDecoration::No };
#endif
}

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

enum class LinkComponentPatternMatch : bool { WholeValue, AnyPart };

static bool matchesLinkComponentPattern(const String& pattern, StringView value, LinkComponentPatternMatch match = LinkComponentPatternMatch::WholeValue)
{
    if (pattern.isEmpty())
        return true;

    // Whole-value patterns are anchored when compiled.
    bool isWholeValue = match == LinkComponentPatternMatch::WholeValue;
    static MainRunLoopNeverDestroyed<HashMap<String, RetainPtr<NSRegularExpression>>> compiledPatterns;
    auto cacheKey = makeString(isWholeValue ? "W:"_s : "P:"_s, pattern);
    auto it = compiledPatterns->find(cacheKey);
    if (it == compiledPatterns->end()) {
        auto source = isWholeValue ? makeString("\\A(?:"_s, pattern, ")\\z"_s) : pattern;
        RetainPtr expression = [NSRegularExpression regularExpressionWithPattern:source.createNSString().get() options:0 error:nil];
        it = compiledPatterns->add(cacheKey, WTF::move(expression)).iterator;
    }

    RetainPtr expression = it->value;
    if (!expression)
        return false;

    RetainPtr string = value.createNSString();
    return [expression firstMatchInString:string.get() options:0 range:NSMakeRange(0, [string length])];
}

// The labels left of the registrable domain. For "login.abc.x.com" on x.com this is "login.abc".
static StringView linkComponentSubdomains(StringView host, const RegistrableDomain& domain)
{
    StringView registrableDomain = domain.string();
    if (host.length() <= registrableDomain.length() + 1 || !host.endsWithIgnoringASCIICase(registrableDomain) || host[host.length() - registrableDomain.length() - 1] != '.')
        return { };
    return host.left(host.length() - registrableDomain.length() - 1);
}

// `index` is 1-based, counting from the leftmost label.
static StringView linkComponentSubdomainLabel(StringView subdomains, unsigned index)
{
    unsigned current = 0;
    for (auto label : subdomains.splitAllowingEmptyEntries('.')) {
        if (++current == index)
            return label;
    }
    return { };
}

// `index` is 1-based.
static StringView linkComponentPathSegment(StringView path, unsigned index)
{
    if (path.startsWith('/'))
        path = path.substring(1);

    unsigned current = 0;
    for (auto segment : path.splitAllowingEmptyEntries('/')) {
        if (++current == index)
            return segment;
    }
    return { };
}

// The domain is the registrable domain of the URL, and the decoded path is its percent-decoded path.
static bool urlMatchesDocumentURLMutationConstraints(const DocumentURLMutationURLConstraints& constraints, const URL& url, const RegistrableDomain& domain, StringView decodedPath)
{
    if (constraints.domain && *constraints.domain != domain)
        return false;

    if (constraints.subdomain.isEmpty() && constraints.path.isEmpty())
        return true;

    // When both a subdomain and a path are given, seeing either one is enough.
    if (!constraints.subdomain.isEmpty()) {
        for (auto label : linkComponentSubdomains(url.host(), domain).splitAllowingEmptyEntries('.')) {
            if (equalIgnoringASCIICase(label, constraints.subdomain))
                return true;
        }
    }
    return !constraints.path.isEmpty() && decodedPath.contains(StringView { constraints.path });
}

static bool linkComponentRuleAppliesToURL(const DocumentURLMutationData& rule, const URL& url, const RegistrableDomain& domain, StringView decodedPath, const URL& sourceURL, const RegistrableDomain& sourceDomain, StringView decodedSourcePath)
{
    if (!urlMatchesDocumentURLMutationConstraints(rule.documentURL, url, domain, decodedPath))
        return false;

    if (rule.sourceURL.isEmpty())
        return true;

    // A rule with source constraints only applies when the navigation source is known.
    return !sourceDomain.isEmpty() && urlMatchesDocumentURLMutationConstraints(rule.sourceURL, sourceURL, sourceDomain, decodedSourcePath);
}

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

URL WebPage::adjustedLinkComponentsParametersForAdvancedPrivacyProtections(const URL& url, const URL& navigationSourceURL)
{
#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    bool hasAllowedQueryParameters = !m_internals->allowedQueryParametersForAdvancedPrivacyProtections.isEmpty();
    if (!hasAllowedQueryParameters)
        RELEASE_LOG_ERROR(ResourceLoadStatistics, "Unable to hide query parameters from script (missing data)");

    Borrow linkComponentRules = m_internals->documentURLMutationData;
    if (!hasAllowedQueryParameters && linkComponentRules->isEmpty())
        return url;

    if (!url.hasQuery() && !url.hasFragmentIdentifier() && linkComponentRules->isEmpty())
        return url;

    auto sanitizedURL = url;
    auto domain = RegistrableDomain { url };
    // Computed once, rather than for each rule.
    RegistrableDomain navigationSourceDomain { navigationSourceURL };
    String decodedPathStorage;
    String decodedNavigationSourcePathStorage;
    auto decodedPath = percentDecodedIfNeeded(url.path(), decodedPathStorage);
    auto decodedNavigationSourcePath = percentDecodedIfNeeded(navigationSourceURL.path(), decodedNavigationSourcePathStorage);

    // Rules are evaluated against the original URL, so that hiding one component can't affect the matching of another.
    bool shouldHidePath = false;
    bool shouldHideSubdomains = false;
    bool shouldHideFragment = false;
    if (!domain.isEmpty()) {
        for (const auto& rule : linkComponentRules) {
            if (!linkComponentRuleAppliesToURL(rule, url, domain, decodedPath, navigationSourceURL, navigationSourceDomain, decodedNavigationSourcePath))
                continue;

            switch (rule.component) {
            case LinkComponent::Query:
                break;
            case LinkComponent::Path:
                if (auto segment = linkComponentPathSegment(url.path(), rule.index); !segment.isEmpty()) {
                    // The segment is split from the encoded path, so that "%2F" can't shift which segment a rule targets.
                    String decodedSegmentStorage;
                    if (matchesLinkComponentPattern(rule.pattern, percentDecodedIfNeeded(segment, decodedSegmentStorage)))
                        shouldHidePath = true;
                }
                break;
            case LinkComponent::Subdomain:
                if (auto label = linkComponentSubdomainLabel(linkComponentSubdomains(url.host(), domain), rule.index); !label.isEmpty() && matchesLinkComponentPattern(rule.pattern, label))
                    shouldHideSubdomains = true;
                break;
            case LinkComponent::Fragment:
                if (auto fragment = url.fragmentIdentifier(); !fragment.isEmpty() && matchesLinkComponentPattern(rule.pattern, fragment, LinkComponentPatternMatch::AnyPart))
                    shouldHideFragment = true;
                break;
            }
        }
    }

    HashSet<String> allowedParameters;
    if (hasAllowedQueryParameters) {
        allowedParameters = m_internals->allowedQueryParametersForAdvancedPrivacyProtections.get(domain);
        if (!allowedParameters.contains("#"_s))
            sanitizedURL.removeFragmentIdentifier();
    }

    if (url.hasQuery()) {
        // A parameter is hidden if it isn't allowed, or if a query rule names it.
        WTF::removeQueryParameters(sanitizedURL, [&](StringImpl* key, StringImpl* value, StringView) {
            if (hasAllowedQueryParameters && !allowedParameters.contains(key))
                return true;

            return linkComponentRules->containsIf([&](const auto& rule) {
                return rule.component == LinkComponent::Query
                    && rule.queryParameter == key
                    && linkComponentRuleAppliesToURL(rule, url, domain, decodedPath, navigationSourceURL, navigationSourceDomain, decodedNavigationSourcePath)
                    && matchesLinkComponentPattern(rule.pattern, value);
            });
        });
    }

    if (shouldHidePath || shouldHideSubdomains || shouldHideFragment)
        WEBPAGE_RELEASE_LOG(ResourceLoadStatistics, "Hiding link components from script (path: %d, subdomains: %d, fragment: %d)", shouldHidePath, shouldHideSubdomains, shouldHideFragment);

    if (shouldHidePath)
        sanitizedURL.setPath("/"_s);
    if (shouldHideSubdomains)
        sanitizedURL.setHost(domain.string());
    if (shouldHideFragment)
        sanitizedURL.removeFragmentIdentifier();

    return sanitizedURL;
#else
    return url;
#endif
}

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
void WebPage::setMediaPlaybackEnvironment(const String& environment, const String& environmentURL)
{
    m_mediaPlaybackEnvironment = environment;
    m_mediaPlaybackEnvironmentURL = environmentURL;
    assertIsMainRunLoop();
    if (RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection())
        gpuProcessConnection->setMediaPlaybackEnvironment(identifier(), environment, environmentURL);
}

void WebPage::setDisplayCaptureEnvironment(const String& environment)
{
    m_displayCaptureEnvironment = environment;
    assertIsMainRunLoop();
    if (RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection())
        gpuProcessConnection->setDisplayCaptureEnvironment(identifier(), environment);
}
#endif

#if ENABLE(WRITING_TOOLS)
void WebPage::willBeginWritingToolsSession(const std::optional<WebCore::WritingTools::Session>& session, Vector<WebCore::JSHandleIdentifier>&& preservedNodeIdentifiersMoveIn, CompletionHandler<void(const Vector<WebCore::WritingTools::Context>&)>&& completionHandler)
{
    const auto preservedNodeIdentifiers = WTF::move(preservedNodeIdentifiersMoveIn);
    WeakHashSet<Node, WeakPtrImplWithEventTargetData> preservedNodes;
    for (auto& identifier : preservedNodeIdentifiers) {
        auto* object = WebKitJSHandle::objectForIdentifier(identifier);
        if (!object)
            continue;

        if (auto* jsNode = dynamicDowncast<JSNode>(object))
            preservedNodes.add(protect(jsNode->wrapped()));
    }

    protect(corePage())->willBeginWritingToolsSession(session, WTF::move(preservedNodes), WTF::move(completionHandler));
}

void WebPage::didBeginWritingToolsSession(const WebCore::WritingTools::Session& session, const Vector<WebCore::WritingTools::Context>& contexts)
{
    protect(corePage())->didBeginWritingToolsSession(session, contexts);
}

void WebPage::proofreadingSessionDidReceiveSuggestions(const WebCore::WritingTools::Session& session, const Vector<WebCore::WritingTools::TextSuggestion>& suggestions, const WebCore::CharacterRange& processedRange, const WebCore::WritingTools::Context& context, bool finished, CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->proofreadingSessionDidReceiveSuggestions(session, suggestions, processedRange, context, finished);
    completionHandler();
}

void WebPage::proofreadingSessionDidUpdateStateForSuggestion(const WebCore::WritingTools::Session& session, WebCore::WritingTools::TextSuggestion::State state, const WebCore::WritingTools::TextSuggestion& suggestion, const WebCore::WritingTools::Context& context)
{
    protect(corePage())->proofreadingSessionDidUpdateStateForSuggestion(session, state, suggestion, context);
}

void WebPage::willEndWritingToolsSession(const WebCore::WritingTools::Session& session, bool accepted, CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->willEndWritingToolsSession(session, accepted);
    completionHandler();
}

void WebPage::didEndWritingToolsSession(const WebCore::WritingTools::Session& session, bool accepted)
{
    protect(corePage())->didEndWritingToolsSession(session, accepted);
}

void WebPage::compositionSessionDidReceiveTextWithReplacementRange(const WebCore::WritingTools::Session& session, const WebCore::AttributedString& attributedText, const WebCore::CharacterRange& range, const WebCore::WritingTools::Context& context, bool finished, CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->compositionSessionDidReceiveTextWithReplacementRange(session, attributedText, range, context, finished);
    completionHandler();
}

void WebPage::writingToolsSessionDidReceiveAction(const WritingTools::Session& session, WebCore::WritingTools::Action action)
{
    protect(corePage())->writingToolsSessionDidReceiveAction(session, action);
}

void WebPage::proofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(const WebCore::WritingTools::TextSuggestion::ID& replacementID, WebCore::IntRect rect)
{
    send(Messages::WebPageProxy::ProofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(replacementID, rect));
}

void WebPage::proofreadingSessionUpdateStateForSuggestionWithID(WebCore::WritingTools::TextSuggestion::State state, const WebCore::WritingTools::TextSuggestion::ID& replacementID)
{
    send(Messages::WebPageProxy::ProofreadingSessionUpdateStateForSuggestionWithID(state, replacementID));
}

void WebPage::addTextAnimationForAnimationID(const WTF::UUID& uuid, const WebCore::TextAnimationData& styleData, const RefPtr<WebCore::TextIndicator> textIndicator, CompletionHandler<void(WebCore::TextAnimationRunMode)>&& completionHandler)
{
    if (completionHandler)
        sendWithAsyncReply(Messages::WebPageProxy::AddTextAnimationForAnimationIDWithCompletionHandler(uuid, styleData, textIndicator), WTF::move(completionHandler));
    else
        send(Messages::WebPageProxy::AddTextAnimationForAnimationID(uuid, styleData, textIndicator));
}

void WebPage::removeTextAnimationForAnimationID(const WTF::UUID& uuid)
{
    send(Messages::WebPageProxy::RemoveTextAnimationForAnimationID(uuid));
}

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
void WebPage::addTextEffectForID(const WTF::UUID& uuid, WebCore::TextEffectData&& data, RefPtr<WebCore::TextIndicator>&& textIndicator, RefPtr<WebCore::TextIndicator>&& decorationIndicator)
{
    send(Messages::WebPageProxy::AddTextEffectForID(uuid, WTF::move(data), WTF::move(textIndicator), WTF::move(decorationIndicator)));
}

void WebPage::removeTextEffectForID(const WTF::UUID& uuid)
{
    send(Messages::WebPageProxy::RemoveTextEffectForID(uuid));
}
#endif // ENABLE(WRITING_TOOLS_TEXT_EFFECTS)

void WebPage::removeInitialTextAnimationForActiveWritingToolsSession()
{
    m_textAnimationController->removeInitialTextAnimationForActiveWritingToolsSession();
}

void WebPage::addInitialTextAnimationForActiveWritingToolsSession()
{
    m_textAnimationController->addInitialTextAnimationForActiveWritingToolsSession();
}

void WebPage::addSourceTextAnimationForActiveWritingToolsSession(const WTF::UUID& sourceAnimationUUID, const WTF::UUID& destinationAnimationUUID, bool finished, const CharacterRange& range, const String& string, CompletionHandler<void(WebCore::TextAnimationRunMode)>&& completionHandler)
{
    m_textAnimationController->addSourceTextAnimationForActiveWritingToolsSession(sourceAnimationUUID, destinationAnimationUUID, finished, range, string, WTF::move(completionHandler));
}

void WebPage::addDestinationTextAnimationForActiveWritingToolsSession(Markable<WTF::UUID> sourceAnimationUUID, Markable<WTF::UUID> destinationAnimationUUID, const std::optional<CharacterRange>& range, const String& string)
{
    m_textAnimationController->addDestinationTextAnimationForActiveWritingToolsSession(sourceAnimationUUID, destinationAnimationUUID, range, string);
}

void WebPage::saveSnapshotOfTextPlaceholderForAnimation(const WebCore::SimpleRange& placeholderRange)
{
    m_textAnimationController->saveSnapshotOfTextPlaceholderForAnimation(placeholderRange);
}

void WebPage::clearAnimationsForActiveWritingToolsSession()
{
    m_textAnimationController->clearAnimationsForActiveWritingToolsSession();
}

void WebPage::showWritingToolsAffordance()
{
    send(Messages::WebPageProxy::ShowWritingToolsAffordance());
}

void WebPage::setWritingToolsAvailable(bool isAvailable)
{
    m_writingToolsAvailable = isAvailable;

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    RefPtr document = frame ? frame->document() : nullptr;
    if (CheckedPtr cache = document ? document->axObjectCache() : nullptr)
        cache->setWritingToolsAvailable(isAvailable);
}

void WebPage::updateUnderlyingTextVisibilityForTextAnimationID(const WTF::UUID& uuid, bool visible, CompletionHandler<void()>&& completionHandler)
{
    m_textAnimationController->updateUnderlyingTextVisibilityForTextAnimationID(uuid, visible, WTF::move(completionHandler));
}

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
void WebPage::updateUnderlyingTextVisibilityForTextEffectID(const WTF::UUID& uuid, bool visible, CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->textEffectController().updateUnderlyingTextVisibilityForTextEffectID(uuid, visible, WTF::move(completionHandler));
}

void WebPage::createTextIndicatorForTextEffectID(const WTF::UUID& uuid, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    protect(corePage())->textEffectController().createTextIndicatorForTextEffectID(uuid, WTF::move(completionHandler));
}
#endif // ENABLE(WRITING_TOOLS_TEXT_EFFECTS)

void WebPage::proofreadingSessionSuggestionTextRectsInRootViewCoordinates(const WebCore::CharacterRange& enclosingRangeRelativeToSessionRange, CompletionHandler<void(Vector<FloatRect>&&)>&& completionHandler) const
{
    auto rects = protect(corePage())->proofreadingSessionSuggestionTextRectsInRootViewCoordinates(enclosingRangeRelativeToSessionRange);
    completionHandler(WTF::move(rects));
}

void WebPage::updateTextVisibilityForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, bool visible, const WTF::UUID& identifier, CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->updateTextVisibilityForActiveWritingToolsSession(rangeRelativeToSessionRange, visible, identifier);
    completionHandler();
}

void WebPage::textPreviewDataForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    RefPtr textIndicator = protect(corePage())->textPreviewDataForActiveWritingToolsSession(rangeRelativeToSessionRange);
    completionHandler(WTF::move(textIndicator));
}

void WebPage::decorateTextReplacementsForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, CompletionHandler<void(void)>&& completionHandler)
{
    protect(corePage())->decorateTextReplacementsForActiveWritingToolsSession(rangeRelativeToSessionRange);
    completionHandler();
}

void WebPage::setSelectionForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, CompletionHandler<void(void)>&& completionHandler)
{
    protect(corePage())->setSelectionForActiveWritingToolsSession(rangeRelativeToSessionRange);
    completionHandler();
}

void WebPage::intelligenceTextAnimationsDidComplete()
{
    protect(corePage())->intelligenceTextAnimationsDidComplete();
}

void WebPage::didEndPartialIntelligenceTextAnimation()
{
    send(Messages::WebPageProxy::DidEndPartialIntelligenceTextAnimation());
}

#endif

static std::optional<bool> elementHasHiddenVisibility(StyledElement* styledElement)
{
    RefPtr inlineStyle = styledElement->inlineStyle();
    if (!inlineStyle)
        return std::nullopt;

    RefPtr value = dynamicDowncast<CSSKeywordValue>(inlineStyle->getPropertyCSSValue(CSSPropertyID::Visibility));
    if (!value)
        return false;

    return value->valueID() == CSSValueID::Hidden;
}

void WebPage::createTextIndicatorForElementWithID(const String& elementID, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    RefPtr<Element> element;
    protect(corePage())->forEachDocument([&](Document& document) {
        if (!element)
            element = document.getElementById(elementID);
    });

    RefPtr styledElement = dynamicDowncast<StyledElement>(element.get());
    if (!styledElement) {
        completionHandler(nil);
        return;
    }

    // Temporarily force the content to be visible so that it can be snapshotted.

    auto isHiddenInitially = elementHasHiddenVisibility(styledElement.get());

    styledElement->setInlineStyleProperty(CSSPropertyID::Visibility, CSSValueID::Visible, IsImportant::Yes);

    auto elementRange = WebCore::makeRangeSelectingNodeContents(*styledElement);

    std::optional<WebCore::TextIndicatorData> textIndicatorData;
    constexpr OptionSet textIndicatorOptions {
        WebCore::TextIndicatorOption::ExpandClipBeyondVisibleRect,
        WebCore::TextIndicatorOption::SkipReplacedContent,
        WebCore::TextIndicatorOption::RespectTextColor,
#if PLATFORM(VISION)
        WebCore::TextIndicatorOption::SnapshotContentAt3xBaseScale,
#endif
    };

    RefPtr textIndicator = WebCore::TextIndicator::createWithRange(elementRange, textIndicatorOptions, WebCore::TextIndicatorPresentationTransition::None, { });

    // If `initialVisibility` is an empty optional, this means there was no initial inline style.
    // Ensure the state is idempotent after by removing the inline style if this is the case.

    if (isHiddenInitially.has_value())
        styledElement->setInlineStyleProperty(CSSPropertyID::Visibility, *isHiddenInitially ? CSSValueID::Hidden : CSSValueID::Visible, IsImportant::Yes);
    else
        styledElement->removeInlineStyleProperty(CSSPropertyID::Visibility);

    completionHandler(WTF::move(textIndicator));
}

void WebPage::createBitmapsFromImageData(Ref<WebCore::SharedBuffer>&& buffer, const Vector<unsigned>& lengths, CompletionHandler<void(Vector<Ref<WebCore::ShareableBitmap>>&&)>&& completionHandler)
{
    WebCore::Image::decodeToShareableBitmaps(Ref { WTF::move(buffer) }->span(), borrow(lengths)->span(), WebCore::ImageRenditionOptions::withoutURL("-[WKWebView _createIconDataFromImageData:withLengths:completionHandler:] takes no URL"_s), WTF::move(completionHandler));
}

void WebPage::decodeImageData(Ref<WebCore::SharedBuffer>&& buffer, std::optional<WebCore::FloatSize> preferredSize, CompletionHandler<void(RefPtr<WebCore::ShareableBitmap>&&)>&& completionHandler)
{
    WebCore::Image::decodeToShareableBitmap(Ref { WTF::move(buffer) }->span(), preferredSize, WebCore::ImageRenditionOptions::withoutURL("-[WKWebView _decodeImageData:preferredSize:completionHandler:] takes no URL"_s), WTF::move(completionHandler));
}

#if HAVE(PDFKIT)

void WebPage::computePagesForPrintingPDFDocument(WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, Vector<IntRect>& resultPageRects)
{
    ASSERT(resultPageRects.isEmpty());
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : nullptr;
    RetainPtr<PDFDocument> pdfDocument = coreFrame ? pdfDocumentForPrintingFrame(coreFrame.get()) : 0;
    if ([pdfDocument allowsPrinting]) {
        NSUInteger pageCount = [pdfDocument pageCount];
        IntRect pageRect(0, 0, ceilf(printInfo.availablePaperWidth), ceilf(printInfo.availablePaperHeight));
        for (NSUInteger i = 1; i <= pageCount; ++i) {
            resultPageRects.append(pageRect);
            pageRect.move(0, pageRect.height());
        }
    }
}

static inline CGFloat roundCGFloat(CGFloat f)
{
    if (sizeof(CGFloat) == sizeof(float))
        return roundf(static_cast<float>(f));
    return static_cast<CGFloat>(round(f));
}

static void drawPDFPage(PDFDocument *pdfDocument, CFIndex pageIndex, CGContextRef context, CGFloat pageSetupScaleFactor, CGSize paperSize)
{
    CGContextSaveGState(context);

    CGContextScaleCTM(context, pageSetupScaleFactor, pageSetupScaleFactor);

    RetainPtr<PDFPage> pdfPage = [pdfDocument pageAtIndex:pageIndex];
    NSRect cropBox = [pdfPage boundsForBox:kPDFDisplayBoxCropBox];
    if (CGRectIsEmpty(cropBox))
        cropBox = [pdfPage boundsForBox:kPDFDisplayBoxMediaBox];
    else {
        cropBox = CGRectIntersection(cropBox, [pdfPage boundsForBox:kPDFDisplayBoxMediaBox]);
        if (CGRectIsNull(cropBox))
            cropBox = CGRectZero;
    }

    // Always auto-rotate PDF content regardless of the paper orientation.
    NSInteger rotation = [pdfPage rotation];
    if (rotation == 90 || rotation == 270)
        std::swap(cropBox.size.width, cropBox.size.height);

    bool shouldRotate = (paperSize.width < paperSize.height) != (cropBox.size.width < cropBox.size.height);
    if (shouldRotate)
        std::swap(cropBox.size.width, cropBox.size.height);

    // Center.
    CGFloat widthDifference = paperSize.width / pageSetupScaleFactor - cropBox.size.width;
    CGFloat heightDifference = paperSize.height / pageSetupScaleFactor - cropBox.size.height;
    if (widthDifference || heightDifference)
        CGContextTranslateCTM(context, roundCGFloat(widthDifference / 2), roundCGFloat(heightDifference / 2));

    if (shouldRotate) {
        CGContextRotateCTM(context, static_cast<CGFloat>(piOverTwoDouble));
        CGContextTranslateCTM(context, 0, -cropBox.size.width);
    }

    [pdfPage drawWithBox:kPDFDisplayBoxCropBox toContext:context];

    CGAffineTransform transform = CGContextGetCTM(context);

    for (PDFAnnotation *annotation in [pdfPage annotations]) {
        if (![[annotation valueForAnnotationKey:PAL::get_PDFKit_PDFAnnotationKeySubtypeSingleton()] isEqualToString:PAL::get_PDFKit_PDFAnnotationSubtypeLinkSingleton()])
            continue;

        RetainPtr<NSURL> url = annotation.URL;
        if (!url)
            continue;

        CGRect transformedRect = CGRectApplyAffineTransform(annotation.bounds, transform);
        CGPDFContextSetURLForRect(context, (CFURLRef)url.get(), transformedRect);
    }

    CGContextRestoreGState(context);
}

void WebPage::drawPDFDocument(CGContextRef context, PDFDocument *pdfDocument, const PrintInfo& printInfo, const WebCore::IntRect& rect)
{
    NSUInteger pageCount = [pdfDocument pageCount];
    IntSize paperSize(ceilf(printInfo.availablePaperWidth), ceilf(printInfo.availablePaperHeight));
    IntRect pageRect(IntPoint(), paperSize);
    for (NSUInteger i = 0; i < pageCount; ++i) {
        if (pageRect.intersects(rect)) {
            CGContextSaveGState(context);

            CGContextTranslateCTM(context, pageRect.x() - rect.x(), pageRect.y() - rect.y());
            drawPDFPage(pdfDocument, i, context, printInfo.pageSetupScaleFactor, paperSize);

            CGContextRestoreGState(context);
        }
        pageRect.move(0, pageRect.height());
    }
}

void WebPage::drawPagesToPDFFromPDFDocument(GraphicsContext& context, PDFDocument *pdfDocument, const PrintInfo& printInfo, const WebCore::FloatRect& mediaBox, uint32_t first, uint32_t count)
{
    NSUInteger pageCount = [pdfDocument pageCount];
    for (uint32_t page = first; page < first + count; ++page) {
        if (page >= pageCount)
            break;

        context.beginPage(mediaBox);
        drawPDFPage(pdfDocument, page, protect(context.platformContext()).get(), printInfo.pageSetupScaleFactor, CGSizeMake(printInfo.availablePaperWidth, printInfo.availablePaperHeight));
        context.endPage();
    }
}

#else

void WebPage::drawPDFDocument(CGContextRef, PDFDocument *, const PrintInfo&, const WebCore::IntRect&)
{
    notImplemented();
}

void WebPage::computePagesForPrintingPDFDocument(WebCore::FrameIdentifier, const PrintInfo&, Vector<IntRect>&)
{
    notImplemented();
}

void WebPage::drawPagesToPDFFromPDFDocument(GraphicsContext&, PDFDocument *, const PrintInfo&, const WebCore::FloatRect&, uint32_t, uint32_t)
{
    notImplemented();
}

#endif

BoxSideSet WebPage::sidesRequiringFixedContainerEdges() const
{
    if (!m_page->settings().contentInsetBackgroundFillEnabled())
        return { };

#if PLATFORM(IOS_FAMILY)
    auto obscuredInsets = m_page->obscuredInsets();
#else
    auto obscuredInsets = m_page->obscuredContentInsets();
#endif

#if PLATFORM(MAC)
    auto additionalHeight = m_overflowHeightForTopScrollEdgeEffect;
#else
    auto additionalHeight = 0;
#endif

    auto sides = m_page->fixedContainerEdges().fixedEdges();

#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)
    if (m_fullScreenTitlebarOverlayIsDisplayed)
        sides.add(BoxSide::Top);
#endif

    if ((additionalHeight + obscuredInsets.top()) > 0)
        sides.add(BoxSide::Top);

    if (obscuredInsets.left() > 0)
        sides.add(BoxSide::Left);

    if (obscuredInsets.right() > 0)
        sides.add(BoxSide::Right);

    if (obscuredInsets.bottom() > 0)
        sides.add(BoxSide::Bottom);

    return sides;
}

void WebPage::getWebArchivesForFrames(const Vector<WebCore::FrameIdentifier>& frameIdentifiers, const Vector<WebCore::MarkupExclusionRule>& markupExclusionRules, const String& mainResourceFileName, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, Ref<WebCore::LegacyWebArchive>>&&)>&& completionHandler)
{
    if (!m_page)
        return completionHandler({ });

    HashMap<WebCore::FrameIdentifier, Ref<LegacyWebArchive>> result;
    for (auto& frameIdentifier : borrow(frameIdentifiers)) {
        RefPtr frame = WebFrame::webFrame(frameIdentifier);
        if (!frame)
            continue;

        RefPtr localFrame = frame->coreLocalFrame();
        if (!localFrame)
            continue;

        RefPtr document = localFrame->document();
        if (!document)
            continue;

        WebCore::LegacyWebArchive::ArchiveOptions options {
            LegacyWebArchive::ShouldSaveScriptsFromMemoryCache::Yes,
            LegacyWebArchive::ShouldArchiveSubframes::No,
            markupExclusionRules,
            mainResourceFileName
        };
        if (RefPtr archive = WebCore::LegacyWebArchive::create(*document, WTF::move(options)))
            result.add(localFrame->frameID(), archive.releaseNonNull());
    }
    completionHandler(WTF::move(result));
}

void WebPage::getContentsAsAttributedStringForFrames(const Vector<FrameIdentifier>& frameIdentifiers, CompletionHandler<void(HashMap<FrameIdentifier, AttributedString>&&)>&& completionHandler)
{
    HashMap<FrameIdentifier, AttributedString> result;
    for (auto& frameIdentifier : borrow(frameIdentifiers)) {
        RefPtr frame = WebFrame::webFrame(frameIdentifier);
        if (!frame)
            continue;

        RefPtr localFrame = frame->coreLocalFrame();
        if (!localFrame)
            continue;

        RefPtr document = localFrame->document();
        if (!document)
            continue;

        result.ensure(frameIdentifier, [&] {
            return attributedString(makeRangeSelectingNodeContents(*document), IgnoreUserSelectNone::No, WebCore::MarkRemoteFrameContentPositions::Yes);
        });
    }
    completionHandler(WTF::move(result));
}

void WebPage::getWebArchiveData(CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&& completionHandler)
{
    RetainPtr<CFDataRef> data = m_mainFrame->webArchiveData(nullptr, nullptr);
    completionHandler(IPC::SharedBufferReference(SharedBuffer::create(data.get())));
}

void WebPage::processSystemWillSleep() const
{
    if (RefPtr manager = mediaSessionManagerIfExists())
        manager->processSystemWillSleep();
}

void WebPage::processSystemDidWake() const
{
    if (RefPtr manager = mediaSessionManagerIfExists())
        manager->processSystemDidWake();
}

NSObject *WebPage::accessibilityObjectForMainFramePlugin()
{
#if ENABLE(PDF_PLUGIN)
    if (!m_page)
        return nil;

    if (RefPtr pluginView = mainFramePlugIn())
        return pluginView->accessibilityObject();
#endif

    return nil;
}

bool WebPage::shouldFallbackToWebContentAXObjectForMainFramePlugin() const
{
#if ENABLE(PDF_PLUGIN)
    RefPtr pluginView = mainFramePlugIn();
    return pluginView && pluginView->isPresentingLockedContent();
#else
    return false;
#endif
}

WKAccessibilityWebPageObject* WebPage::accessibilityRemoteObject()
{
    return m_mockAccessibilityElement.get();
}

WKAccessibilityWebPageObject* WebPage::ensureRemoteFrameAccessibilityElement(WebCore::FrameIdentifier frameID)
{
    return m_remoteFrameAccessibilityElements.ensure(frameID, [&] {
        // The presenting process identifier is corrected by registerRemoteFrameAccessibilityTokens
        // once the UI process binds this frame.
        return createMockAccessibilityElementWithPresenter(0);
    }).iterator->value.get();
}

WKAccessibilityWebPageObject* WebPage::accessibilityRemoteObjectForFrame(WebCore::LocalFrame& frame)
{
    Ref rootFrame = frame.rootFrame();
    // The main frame is served by the page-level element, whose token goes to the UI process.
    if (rootFrame->isMainFrame())
        return m_mockAccessibilityElement.get();

    // Any other root frame is a cross-process frame hosted here, and gets its own element. Creating
    // it on demand keeps its identity stable whether or not the UI process has bound the frame yet.
    // otherwise an object asking early would cache the page-level element as its remote parent while
    // the token handed to the parent process names a different element, and walking up from inside
    // the frame would dead-end at an element with no parent.
    return ensureRemoteFrameAccessibilityElement(rootFrame->frameID());
}

RetainPtr<PDFDocument> WebPage::pdfDocumentForPrintingFrame(LocalFrame* coreFrame)
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = pluginViewForFrame(coreFrame))
        return pluginView->pdfDocumentForPrinting();
#endif
    return nullptr;
}

void WebPage::drawToPDF(const std::optional<FloatRect>& rect, bool allowTransparentBackground, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&& completionHandler)
{
    RefPtr localMainFrame = this->localMainFrame();
    if (!localMainFrame)
        return;

    Ref frameView = *localMainFrame->view();
    auto snapshotRect = IntRect { rect.value_or(FloatRect { { }, frameView->contentsSize() }) };

    auto buffer = PDFDocumentBuffer::create(snapshotRect.size());
    if (!buffer)
        return;

    drawMainFrameToPDF(*localMainFrame, buffer->context(), snapshotRect, allowTransparentBackground);
    completionHandler(buffer->takeData());
}

void WebPage::drawRectToImage(FrameIdentifier frameID, const PrintInfo& printInfo, const IntRect& rect, const WebCore::IntSize& imageSize, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&)>&& completionHandler)
{
    PrintContextAccessScope scope { *this };
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : 0;

    RefPtr<WebImage> image;

#if USE(CG)
    if (coreFrame) {
        ASSERT(coreFrame->document()->printing() || pdfDocumentForPrintingFrame(coreFrame.get()));
        image = WebImage::create(imageSize, ImageOption::Local, ColorSpace::SRGB(), &m_page->chrome().client());
        if (!image || !image->context()) {
            ASSERT_NOT_REACHED();
            return completionHandler({ });
        }

        auto& graphicsContext = *image->context();
        float printingScale = static_cast<float>(imageSize.width()) / rect.width();
        graphicsContext.scale(printingScale);

        if (RetainPtr<PDFDocument> pdfDocument = pdfDocumentForPrintingFrame(coreFrame.get())) {
            ASSERT(!m_printContext);
            graphicsContext.scale(FloatSize(1, -1));
            graphicsContext.translate(0, -rect.height());
            drawPDFDocument(protect(graphicsContext.platformContext()).get(), pdfDocument.get(), printInfo, rect);
        } else
            Ref { *m_printContext }->spoolRect(graphicsContext, rect);
    }
#endif

    std::optional<ShareableBitmap::Handle> handle;
    if (image)
        handle = image->createHandle(SharedMemory::Protection::ReadOnly);

    completionHandler(WTF::move(handle));
}

void WebPage::drawPagesToPDF(FrameIdentifier frameID, const PrintInfo& printInfo, uint32_t first, uint32_t count, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&& callback)
{
    PrintContextAccessScope scope { *this };
    RefPtr<SharedBuffer> pdfPageData;
    drawPagesToPDFImpl(frameID, printInfo, first, count, pdfPageData);
    callback(WTF::move(pdfPageData));
}

void WebPage::drawPagesToPDFImpl(FrameIdentifier frameID, const PrintInfo& printInfo, uint32_t first, uint32_t count, RefPtr<SharedBuffer>& pdfPageData)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : 0;

#if USE(CG)
    if (coreFrame) {
        ASSERT(coreFrame->document()->printing() || pdfDocumentForPrintingFrame(coreFrame.get()));

        FloatRect mediaBox = printedPageMediaBox(printInfo);

        auto buffer = PDFDocumentBuffer::create(mediaBox.size());
        if (!buffer)
            return;
        GraphicsContext& context = buffer->context();

        if (RetainPtr<PDFDocument> pdfDocument = pdfDocumentForPrintingFrame(coreFrame.get())) {
            ASSERT(!m_printContext);
            drawPagesToPDFFromPDFDocument(context, pdfDocument.get(), printInfo, mediaBox, first, count);
        } else {
            if (!m_printContext)
                return;

            drawPrintContextPagesToGraphicsContext(context, mediaBox, first, count);
        }
        pdfPageData = buffer->takeData();
    }
#endif
}

// Page rects are in CSS px, but PDF pages are in points.
FloatRect WebPage::printedPageMediaBox(const PrintInfo& printInfo)
{
    RefPtr printContext = m_printContext;
    if (!printContext || !printContext->pageCount())
        return { 0, 0, printInfo.availablePaperWidth, printInfo.availablePaperHeight };

    FloatRect mediaBox { { }, printContext->pageRect(0).size() };
    if (auto scale = totalScaleFactorForPrinting(*printContext, printInfo); scale > 0)
        mediaBox.scale(scale);
    return mediaBox;
}

void WebPage::drawPrintContextPagesToGraphicsContext(GraphicsContext& context, const FloatRect& mediaBox, uint32_t first, uint32_t count)
{
    RefPtr printContext = m_printContext;
    for (uint32_t page = first; page < first + count; ++page) {
        if (page >= printContext->pageCount())
            break;

        context.beginPage(mediaBox);

        context.scale(FloatSize(1, -1));
        context.translate(0, -mediaBox.height());
        printContext->spoolPage(context, page, mediaBox.width());

        context.endPage();
    }
}

void WebPage::drawPrintingRectToSnapshot(RemoteSnapshotIdentifier snapshotIdentifier, WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, const WebCore::IntRect& rect, const WebCore::IntSize& imageSize, CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler = failRemoteSnapshotIfRootFails(snapshotIdentifier, WTF::move(completionHandler));

    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame) {
        completionHandler(false);
        return;
    }

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame) {
        completionHandler(false);
        return;
    }

    if (pdfDocumentForPrintingFrame(coreFrame.get())) {
        // Can't do this remotely.
        completionHandler(false);
        return;
    }
    ASSERT(coreFrame->document()->printing());
    PrintContextAccessScope scope { *this };

    // Painted at the size of the image.
    recordRemoteSnapshot(snapshotIdentifier, frameID, RemoteSnapshotRole::Root, RenderingMode::DisplayList, IntRect { { }, imageSize }, { 1, 1 }, imageSize, MainRunLoopSuccessCallbackAggregator::create(WTF::move(completionHandler)), [&](GraphicsContext& context) {
        float printingScale = static_cast<float>(imageSize.width()) / rect.width();
        context.scale(printingScale);

        Ref { *m_printContext }->spoolRect(context, rect);
    });
}

void WebPage::drawPrintingPagesToSnapshot(RemoteSnapshotIdentifier snapshotIdentifier, FrameIdentifier frameID, const PrintInfo& printInfo, uint32_t first, uint32_t count, CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler = failRemoteSnapshotIfRootFails(snapshotIdentifier, WTF::move(completionHandler));

    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame) {
        completionHandler(false);
        return;
    }

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame) {
        completionHandler(false);
        return;
    }

    if (pdfDocumentForPrintingFrame(coreFrame.get())) {
        // Can't do this remotely.
        completionHandler(false);
        return;
    }

    if (!m_printContext) {
        completionHandler(false);
        return;
    }

    PrintContextAccessScope scope { *this };
    ASSERT(coreFrame->document()->printing());

    FloatRect mediaBox = printedPageMediaBox(printInfo);

    recordRemoteSnapshot(snapshotIdentifier, frameID, RemoteSnapshotRole::Root, RenderingMode::PDFDocument, mediaBox, { 1, 1 }, mediaBox.size(), MainRunLoopSuccessCallbackAggregator::create(WTF::move(completionHandler)), [&](GraphicsContext& context) {
        drawPrintContextPagesToGraphicsContext(context, mediaBox, first, count);
    });
}

void WebPage::handleAlternativeTextUIResult(const String& result)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->handleAlternativeTextUIResult(result);
}

void WebPage::setTextAsync(const String& text)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (frame->selection().selection().isContentEditable()) {
        UserTypingGestureIndicator indicator(*frame);
        protect(frame->selection())->selectAll();
        if (text.isEmpty())
            protect(frame->editor())->deleteSelectionWithSmartDelete(false);
        else
            protect(frame->editor())->insertText(text, nullptr, TextEventInputKeyboard);
        return;
    }

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(m_focusedElement)) {
        input->setValueForUser(text);
        return;
    }

    ASSERT_NOT_REACHED();
}

void WebPage::insertTextAsync(const String& text, const EditingRange& replacementEditingRange, InsertTextOptions&& options)
{
    platformWillPerformEditingCommand();

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    UserGestureIndicator gestureIndicator { options.processingUserGesture ? IsProcessingUserGesture::Yes : IsProcessingUserGesture::No, protect(frame->document()) };
    std::optional<UserTypingGestureIndicator> userTypingGestureIndicator;
    if (options.processingUserGesture)
        userTypingGestureIndicator.emplace(*frame);

    bool replacesText = false;
    if (replacementEditingRange.location != notFound) {
        if (auto replacementRange = EditingRange::toRange(*frame, replacementEditingRange, options.editingRangeIsRelativeTo)) {
            SetForScope isSelectingTextWhileInsertingAsynchronously(m_isSelectingTextWhileInsertingAsynchronously, options.suppressSelectionUpdate);
            protect(frame->selection())->setSelection(VisibleSelection(*replacementRange));
            replacesText = replacementEditingRange.length;
        }
    }

    if (options.registerUndoGroup)
        send(Messages::WebPageProxy::RegisterInsertionUndoGrouping());

    RefPtr focusedElement = frame->document() ? frame->document()->focusedElement() : nullptr;
    if (focusedElement && options.shouldSimulateKeyboardInput)
        focusedElement->dispatchEvent(Event::create(eventNames().keydownEvent, Event::CanBubble::Yes, Event::IsCancelable::Yes));

    Ref editor = frame->editor();
    if (!editor->hasComposition()) {
        if (text.isEmpty() && frame->selection().isRange())
            editor->deleteWithDirection(SelectionDirection::Backward, TextGranularity::CharacterGranularity, false, true);
        else {
            // An insertText: might be handled by other responders in the chain if we don't handle it.
            // One example is space bar that results in scrolling down the page.
            editor->insertText(text, nullptr, replacesText ? TextEventInputAutocompletion : TextEventInputKeyboard);
        }
    } else
        editor->confirmComposition(text);

    auto baseWritingDirectionFromInputMode = [&] -> std::optional<WritingDirection> {
        auto direction = options.directionFromCurrentInputMode;
        if (!direction)
            return { };

        if (text != "\n"_s)
            return { };

        auto selection = frame->selection().selection();
        if (!selection.isCaret() || !selection.isContentEditable())
            return { };

        auto start = selection.visibleStart();
        if (!isStartOfLine(start) || !isEndOfLine(start))
            return { };

        if (direction == directionOfEnclosingBlock(start.deepEquivalent()))
            return { };

        return { direction == TextDirection::LTR ? WritingDirection::LeftToRight : WritingDirection::RightToLeft };
    }();

    if (baseWritingDirectionFromInputMode) {
        editor->setBaseWritingDirection(*baseWritingDirectionFromInputMode);
        editor->setTextAlignmentForChangedBaseWritingDirection(*baseWritingDirectionFromInputMode);
    }

    if (focusedElement && options.shouldSimulateKeyboardInput) {
        focusedElement->dispatchEvent(Event::create(eventNames().keyupEvent, Event::CanBubble::Yes, Event::IsCancelable::Yes));
        focusedElement->dispatchEvent(Event::create(eventNames().changeEvent, Event::CanBubble::Yes, Event::IsCancelable::Yes));
    }
}

void WebPage::hasMarkedText(CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr focusedOrMainFrame = corePage()->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return completionHandler(false);
    completionHandler(focusedOrMainFrame->editor().hasComposition());
}

void WebPage::isMarkedTextRequiredForComposition(CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr focusedOrMainFrame = corePage()->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return completionHandler(false);
    RefPtr document = focusedOrMainFrame->document();
    if (!document)
        return completionHandler(false);
    completionHandler(document->quirks().inputMethodMustUseCompositionEvents());
}

void WebPage::getMarkedRangeAsync(CompletionHandler<void(const EditingRange&)>&& completionHandler)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ });

    completionHandler(EditingRange::fromRange(*frame, protect(frame->editor())->compositionRange()));
}

void WebPage::getSelectedRangeAsync(CompletionHandler<void(const EditingRange& selectedRange, const EditingRange& compositionRange)>&& completionHandler)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ }, { });

    completionHandler(EditingRange::fromRange(*frame, frame->selection().selection().toNormalizedRange()),
        EditingRange::fromRange(*frame, protect(frame->editor())->compositionRange()));
}

void WebPage::characterIndexForPointAsync(const WebCore::IntPoint& point, CompletionHandler<void(uint64_t)>&& completionHandler)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler(notFound);

    RefPtr view = frame->view();
    if (!view)
        return completionHandler(notFound);

    // The point arrives in the main frame's root view; map it into this frame. Like the main-frame-only
    // code this replaces, it is then treated as a contents point, which ignores scroll offset.
    auto pointInFrame = roundedIntPoint(view->convertFromRootViewAcrossIsolatedFrames(FloatPoint { point }));
    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent,  HitTestRequest::Type::AllowChildFrameContent };
    auto result = frame->eventHandler().hitTestResultAtPoint(pointInFrame, hitType);
    RefPtr targetFrame = result.innerNonSharedNode() ? result.innerNodeFrame() : frame.get();
    if (!targetFrame)
        return completionHandler(notFound);
    auto range = targetFrame->rangeForPoint(result.roundedPointInInnerNodeFrame());
    auto editingRange = EditingRange::fromRange(*targetFrame, range);
    completionHandler(editingRange.location);
}

void WebPage::firstRectForCharacterRangeAsync(const EditingRange& editingRange, CompletionHandler<void(const WebCore::IntRect&, const EditingRange&)>&& completionHandler)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ }, { });

    auto range = EditingRange::toRange(*frame, editingRange);
    if (!range)
        return completionHandler({ }, editingRange);

    auto rect = RefPtr(frame->view())->contentsToMainFrameView(protect(frame->editor())->firstRectForRange(*range));
    auto startPosition = makeContainerOffsetPosition(range->start);

    auto endPosition = endOfLine(startPosition);
    if (endPosition.isNull())
        endPosition = startPosition;
    else if (endPosition.affinity() == Affinity::Downstream && inSameLine(startPosition, endPosition)) {
        auto nextLineStartPosition = positionOfNextBoundaryOfGranularity(endPosition, TextGranularity::LineGranularity, SelectionDirection::Forward);
        if (nextLineStartPosition.isNotNull() && endPosition < nextLineStartPosition)
            endPosition = nextLineStartPosition;
    }

    auto endBoundary = makeBoundaryPoint(endPosition);
    if (!endBoundary)
        return completionHandler({ }, editingRange);

    auto rangeForFirstLine = EditingRange::fromRange(*frame, makeSimpleRange(range->start, WTF::move(endBoundary)));

    completionHandler(rect, EditingRange::clampedFirstLineRange(rangeForFirstLine, editingRange));
}

void WebPage::setCompositionAsync(const String& text, const Vector<CompositionUnderline>& underlines, const Vector<CompositionHighlight>& highlights, const HashMap<String, Vector<CharacterRange>>& annotations, const EditingRange& selection, const EditingRange& replacementEditingRange)
{
    platformWillPerformEditingCommand();

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (frame->selection().selection().isContentEditable()) {
        if (replacementEditingRange.location != notFound) {
            if (auto replacementRange = EditingRange::toRange(*frame, replacementEditingRange))
                protect(frame->selection())->setSelection(VisibleSelection(*replacementRange));
        }
        protect(frame->editor())->setComposition(text, underlines, highlights, annotations, selection.location, selection.location + selection.length);
    }
}

void WebPage::setWritingSuggestion(const String& fullTextWithPrediction, const EditingRange& selection)
{
    platformWillPerformEditingCommand();

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->setWritingSuggestion(fullTextWithPrediction, { selection.location, selection.length });
}

void WebPage::confirmCompositionAsync()
{
    platformWillPerformEditingCommand();

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->confirmComposition();
}

void WebPage::getInformationFromImageData(const Vector<uint8_t>& data, CompletionHandler<void(std::expected<std::pair<String, Vector<IntSize>>, WebCore::ImageDecodingError>&&)>&& completionHandler)
{
    if (m_isClosed)
        return completionHandler(makeUnexpected(ImageDecodingError::Internal));

    Borrow borrowedData = data;
    if (SVGImage::isDataDecodable(protect(m_page->settings()), borrowedData->span()))
        return completionHandler(std::make_pair(String { "public.svg-image"_s }, Vector<IntSize> { }));

    completionHandler(utiAndAvailableSizesFromImageData(borrowedData->span()));
}

void WebPage::getImageMetadata(const Vector<uint8_t>& data, CompletionHandler<void(std::expected<Vector<std::pair<String, float>>, WebCore::ImageDecodingError>&&)>&& completionHandler)
{
    if (m_isClosed)
        return completionHandler(makeUnexpected(ImageDecodingError::Internal));

    completionHandler(imageMetadataFromImageData(borrow(data)->span()));
}

void WebPage::insertTextPlaceholder(const IntSize& size, CompletionHandler<void(const std::optional<WebCore::ElementContext>&)>&& completionHandler)
{
    // Inserting the placeholder may run JavaScript, which can do anything, including frame destruction.
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ });

    auto placeholder = protect(frame->editor())->insertTextPlaceholder(size);
    completionHandler(placeholder ? contextForElement(*placeholder) : std::nullopt);
}

void WebPage::removeTextPlaceholder(const ElementContext& placeholder, CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr element = dynamicDowncast<TextPlaceholderElement>(elementForContext(placeholder))) {
        if (RefPtr frame = element->document().frame())
            protect(frame->editor())->removeTextPlaceholder(*element);
    }
    completionHandler();
}

void WebPage::setObscuredContentInsetsFenced(const FloatBoxExtent& obscuredContentInsets, const WTF::MachSendRight& machSendRight)
{
    protect(drawingArea())->addFence(machSendRight);
    setObscuredContentInsets(obscuredContentInsets);
}

void WebPage::willCommitLayerTree(RemoteLayerTreeTransaction& layerTransaction, WebCore::FrameIdentifier rootFrameID)
{
    RefPtr rootFrame = WebProcess::singleton().webFrame(rootFrameID);
    if (!rootFrame)
        return;

    RefPtr localRootFrame = rootFrame->coreLocalFrame();
    if (!localRootFrame)
        return;

    RefPtr frameView = localRootFrame->view();
    if (!frameView)
        return;

    Ref page = *corePage();

#if ENABLE(THREADED_ANIMATIONS)
    if (auto* acceleratedTimelinesUpdater = page->acceleratedTimelinesUpdater())
        layerTransaction.setTimelinesUpdate(acceleratedTimelinesUpdater->takeTimelinesUpdate());
#endif

    layerTransaction.setContentsSize(frameView->contentsSize());
    layerTransaction.setScrollGeometryContentSize(frameView->scrollGeometryContentSize());
    layerTransaction.setScrollOrigin(frameView->scrollOrigin());
    layerTransaction.setScrollPosition(frameView->scrollPosition());

    findMatchRectsCollector().willCommitLayerTree(layerTransaction, *localRootFrame);
#if PLATFORM(IOS_FAMILY)
    findMatchRectsCollector().sendTextIndicatorIfChanged(FindOverlayOwnerType::WebFoundTextRangeController, layerTransaction, *localRootFrame, foundTextRangeController().textIndicatorForFindOverlay(*localRootFrame));
    findMatchRectsCollector().sendTextIndicatorIfChanged(FindOverlayOwnerType::FindController, layerTransaction, *localRootFrame, findController().textIndicatorForFindOverlay(*localRootFrame));
#endif

    m_pendingThemeColorChange = false;
}

void WebPage::setFindMatchRectsAreRequested(FindOverlayOwnerType ownerType, bool matchRectsAreRequested)
{
    m_findMatchRectsCollector->setMatchRectsAreRequested(ownerType, matchRectsAreRequested);
}

void WebPage::setFindMatchRectsNeedUpdate()
{
    m_findMatchRectsCollector->setMatchRectsNeedUpdate();
}

void WebPage::willCommitMainFrameData(MainFrameData& data, const TransactionID& transactionID)
{
    RefPtr mainFrameView = localMainFrameView();
    if (!mainFrameView)
        return;

    Ref page = *corePage();
    data.pageScaleFactor = page->pageScaleFactor();
    data.themeColor = page->themeColor();
    data.pageExtendedBackgroundColor = page->pageExtendedBackgroundColor();
    data.sampledPageTopColor = page->sampledPageTopColor();

    if (std::exchange(m_needsFixedContainerEdgesUpdate, false)) {
        page->updateFixedContainerEdges(sidesRequiringFixedContainerEdges());
        data.fixedContainerEdges = page->fixedContainerEdges();
        data.topFixedContainerEdgeIsLocked = !page->canSampleTopFixedContainerEdge();
    }

    data.baseLayoutViewportSize = mainFrameView->baseLayoutViewportSize();
    data.minStableLayoutViewportOrigin = mainFrameView->minStableLayoutViewportOrigin();
    data.maxStableLayoutViewportOrigin = mainFrameView->maxStableLayoutViewportOrigin();

#if PLATFORM(IOS_FAMILY)
    data.scaleWasSetByUIProcess = scaleWasSetByUIProcess();
    data.minimumScaleFactor = m_viewportConfiguration.minimumScale();
    data.maximumScaleFactor = m_viewportConfiguration.maximumScale();
    data.initialScaleFactor = m_viewportConfiguration.initialScale();
    data.viewportMetaTagInteractiveWidget = m_viewportConfiguration.viewportArguments().interactiveWidgetValue;
    data.viewportMetaTagWidth = m_viewportConfiguration.viewportArguments().width;
    data.viewportMetaTagWidthWasExplicit = m_viewportConfiguration.viewportArguments().widthWasExplicit;
    data.viewportMetaTagCameFromImageDocument = m_viewportConfiguration.viewportArguments().type == ViewportArguments::Type::ImageDocument;
    data.viewportFitEdges = m_viewportConfiguration.viewportFitEdges();
    data.isInStableState = m_isInStableState;
    if (RefPtr document = mainFrameView->frame().document())
        data.hasMainThreadScrollDrivenAnimations = document->hasProgressBasedScrollDrivenAnimation();
    data.allowsUserScaling = allowsUserScaling();
    if (m_pendingDynamicViewportSizeUpdateID) {
        data.dynamicViewportSizeUpdateID = *m_pendingDynamicViewportSizeUpdateID;
        m_pendingDynamicViewportSizeUpdateID = std::nullopt;
    }
    if (m_lastTransactionPageScaleFactor != data.pageScaleFactor) {
        m_lastTransactionPageScaleFactor = data.pageScaleFactor;
        m_internals->lastTransactionIDWithScaleChange = transactionID;
    }
#elif ENABLE(UI_SIDE_COMPOSITING)
    if (m_lastTransactionPageScaleFactor != data.pageScaleFactor) {
        m_lastTransactionPageScaleFactor = data.pageScaleFactor;
        if (!m_scaleWasSetByUIProcess)
            m_internals->lastTransactionIDWithScaleChange = transactionID;
    }
#endif
}

std::optional<EditorState> WebPage::editorStateIfUpdateNeeded()
{
    std::optional<EditorState> editorState;

    if (hasPendingEditorStateUpdate() || m_needsEditorStateVisualDataUpdate) {
        editorState = this->editorState();

        m_pendingEditorStateUpdateStatus = PendingEditorStateUpdateStatus::NotScheduled;
        m_pendingEditorStateUpdateIsForSelectionGeometry = false;
        m_needsEditorStateVisualDataUpdate = false;
    }

    return editorState;
}

void WebPage::didFlushLayerTreeAtTime(MonotonicTime timestamp, bool flushSucceeded)
{
#if PLATFORM(IOS_FAMILY)
    if (m_oldestNonStableUpdateVisibleContentRectsTimestamp != MonotonicTime()) {
        Seconds elapsed = timestamp - m_oldestNonStableUpdateVisibleContentRectsTimestamp;
        m_oldestNonStableUpdateVisibleContentRectsTimestamp = MonotonicTime();

        m_estimatedLatency = m_estimatedLatency * 0.80 + elapsed * 0.20;
    }
#else
    UNUSED_PARAM(timestamp);
#endif
#if ENABLE(GPU_PROCESS)
    if (!flushSucceeded) {
        if (m_remoteRenderingBackendProxy)
            m_remoteRenderingBackendProxy->didBecomeUnresponsive();
    }
#endif
}

bool WebPage::isSpeaking()
{
    auto sendResult = sendSync(Messages::WebPageProxy::GetIsSpeaking());
    auto [result] = sendResult.takeReplyOr(false);
    return result;
}

bool WebPage::shouldAllowSingleClickToChangeSelection(WebCore::Node& targetNode, const WebCore::VisibleSelection& newSelection, WebCore::MouseEventInputSource inputSource)
{
#if !PLATFORM(MAC) || HAVE(APPKIT_GESTURES_SUPPORT)
    if (RefPtr editableRoot = newSelection.rootEditableElement(); editableRoot && editableRoot == targetNode.rootEditableElement()) {
        // FIXME: This logic should be made consistent for both macOS and iOS.
#if PLATFORM(MAC)
        return targetNode.shouldSelectOnMouseDown() || inputSource != WebCore::MouseEventInputSource::Touch;
#else
        // Text interaction gestures will handle selection in the case where we are already editing the node. In the case where we're
        // just starting to focus an editable element by tapping on it, only change the selection if we weren't already showing an
        // input view prior to handling the tap.
        return !(m_completingSyntheticClick ? m_wasShowingInputViewForFocusedElementDuringLastPotentialTap : m_isShowingInputViewForFocusedElement);
#endif
    }
#endif // !PLATFORM(MAC) || HAVE(APPKIT_GESTURES_SUPPORT)

    return true;
}

WebCore::IntPoint WebPage::mainFrameCoordinatesToRootView(WebCore::IntPoint point) const
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    RefPtr localRootView = frame ? frame->rootFrame().view() : nullptr;
    if (!localRootView)
        return point;

    // Convert the incoming main-frame root-view point into the root-view coordinates of the focused
    // frame's local root, applying any CSS transforms on the ancestor frames -- a plain translation
    // offset could not represent a scale. The local root can be under a remote ancestor even when the
    // main frame is in this process. Convert to the local root's coordinates, not the focused frame's,
    // since the caller applies the focused frame's offset within its local root via rootViewToContents().
    return roundedIntPoint(localRootView->convertFromRootViewAcrossIsolatedFrames(WebCore::FloatPoint { point }));
}

std::optional<WebCore::RemoteUserInputEventData> WebPage::remoteUserInputEventDataForSelectionGesture(WebCore::LocalFrame* localRootFrame, WebCore::IntPoint point)
{
    if (!localRootFrame)
        return std::nullopt;

    FloatPoint adjustedPoint;
    RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(localRootFrame->nodeRespondingToClickEvents(point, adjustedPoint));
    RefPtr remoteFrame = frameOwner ? dynamicDowncast<RemoteFrame>(frameOwner->contentFrame()) : nullptr;
    if (!remoteFrame)
        return std::nullopt;

    RefPtr localRootView = localRootFrame->view();
    RefPtr remoteFrameView = remoteFrame->view();
    if (!localRootView || !remoteFrameView)
        return std::nullopt;

    RemoteFrameGeometryTransformer transformer(remoteFrameView.releaseNonNull(), localRootView.releaseNonNull(), remoteFrame->frameID());
    return WebCore::RemoteUserInputEventData { remoteFrame->frameID(), transformer.transformToRemoteFrameCoordinates(FloatPoint { point }) };
}

void WebPage::selectWithGesture(std::optional<WebCore::FrameIdentifier> frameID, const IntPoint& point, GestureType gestureType, GestureRecognizerState gestureState, bool isInteractingWithFocusedElement, CompletionHandler<void(SelectWithGestureResult, std::optional<WebCore::RemoteUserInputEventData>)>&& completionHandler)
{
    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    RefPtr localRootFrame = this->localRootFrame(frameID);

    if (auto remoteUserInputEventData = remoteUserInputEventDataForSelectionGesture(localRootFrame.get(), point)) {
        completionHandler({ point, gestureType, gestureState, { } }, WTF::move(remoteUserInputEventData));
        return;
    }

    if (gestureState == GestureRecognizerState::Began)
        updateFocusBeforeSelectingTextAtLocation(frameID, point);

    RefPtr<WebCore::LocalFrame> frame = frameID ? localRootFrame : RefPtr { m_page->focusController().focusedOrMainFrame() };
    if (!frame) {
        completionHandler({ { }, gestureType, gestureState, { } }, std::nullopt);
        return;
    }

    VisiblePosition position = visiblePositionInFocusedNodeForPoint(*frame, point, isInteractingWithFocusedElement);

    if (position.isNull()) {
        completionHandler({ point, gestureType, gestureState, { } }, std::nullopt);
        return;
    }
    std::optional<SimpleRange> range;
    OptionSet<SelectionFlags> flags;
    GestureRecognizerState wkGestureState = gestureState;
    switch (gestureType) {
    case GestureType::PhraseBoundary: {
        if (!frame->editor().hasComposition())
            break;
        auto markedRange = WTF::protect(frame->editor())->compositionRange();
        auto startPosition = VisiblePosition { makeDeprecatedLegacyPosition(markedRange->start) };
        position = std::clamp(position, startPosition, VisiblePosition { makeDeprecatedLegacyPosition(markedRange->end) });
        if (wkGestureState != GestureRecognizerState::Began)
            flags = distanceBetweenPositions(startPosition, frame->selection().selection().start()) != distanceBetweenPositions(startPosition, position) ? SelectionFlags::PhraseBoundaryChanged : OptionSet<SelectionFlags> { };
        else
            flags = SelectionFlags::PhraseBoundaryChanged;
        range = makeSimpleRange(position);
        break;
    }

    case GestureType::OneFingerTap: {
        auto [adjustedPosition, withinWordBoundary] = wordBoundaryForPositionWithoutCrossingLine(position);
        if (withinWordBoundary == WithinWordBoundary::Yes)
            flags = SelectionFlags::WordIsNearTap;
        range = makeSimpleRange(adjustedPosition);
        break;
    }

    case GestureType::Loupe:
        if (position.rootEditableElement())
            range = makeSimpleRange(position);
        else {
#if !PLATFORM(MACCATALYST)
            range = wordRangeFromPosition(position);
#else
            switch (wkGestureState) {
            case GestureRecognizerState::Began:
                m_startingGestureRange = makeSimpleRange(position);
                break;
            case GestureRecognizerState::Changed:
                if (m_startingGestureRange) {
                    auto& start = m_startingGestureRange->start;
                    if (makeDeprecatedLegacyPosition(start) < position)
                        range = makeSimpleRange(start, position);
                    else
                        range = makeSimpleRange(position, start);
                }
                break;
            case GestureRecognizerState::Ended:
            case GestureRecognizerState::Cancelled:
                m_startingGestureRange = std::nullopt;
                break;
            case GestureRecognizerState::Failed:
            case GestureRecognizerState::Possible:
                ASSERT_NOT_REACHED();
                break;
            }
#endif
        }
        break;

    case GestureType::TapAndAHalf:
        switch (wkGestureState) {
        case GestureRecognizerState::Began:
            range = wordRangeFromPosition(position);
            if (range)
                m_currentWordRange = { { *range } };
            else
                m_currentWordRange = std::nullopt;
            break;
        case GestureRecognizerState::Changed:
            if (!m_currentWordRange)
                break;
            range = m_currentWordRange;
            if (position < makeDeprecatedLegacyPosition(range->start))
                range->start = *makeBoundaryPoint(position);
            if (position > makeDeprecatedLegacyPosition(range->end))
                range->end = *makeBoundaryPoint(position);
            break;
        case GestureRecognizerState::Ended:
        case GestureRecognizerState::Cancelled:
            m_currentWordRange = std::nullopt;
            break;
        case GestureRecognizerState::Failed:
        case GestureRecognizerState::Possible:
            ASSERT_NOT_REACHED();
            break;
        }
        break;

    case GestureType::OneFingerDoubleTap:
        if (atBoundaryOfGranularity(position, TextGranularity::LineGranularity, SelectionDirection::Forward)) {
            // Double-tap at end of line only places insertion point there.
            // This helps to get the callout for pasting at ends of lines,
            // paragraphs, and documents.
            range = makeSimpleRange(position);
        } else
            range = wordRangeFromPosition(position);
        break;

    case GestureType::TwoFingerSingleTap:
        // Single tap with two fingers selects the entire paragraph.
        range = enclosingTextUnitOfGranularity(position, TextGranularity::ParagraphGranularity, SelectionDirection::Forward);
        break;

    case GestureType::OneFingerTripleTap:
        if (atBoundaryOfGranularity(position, TextGranularity::LineGranularity, SelectionDirection::Forward)) {
            // Triple-tap at end of line only places insertion point there.
            // This helps to get the callout for pasting at ends of lines, paragraphs, and documents.
            range = makeSimpleRange(position);
        } else
            range = enclosingTextUnitOfGranularity(position, TextGranularity::ParagraphGranularity, SelectionDirection::Forward);
        break;

    default:
        break;
    }
    if (range)
        WTF::protect(frame->selection())->setSelectedRange(range, position.affinity(), WebCore::FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes);

    completionHandler({ point, gestureType, gestureState, flags }, std::nullopt);
}

void WebPage::updateFocusBeforeSelectingTextAtLocation(std::optional<WebCore::FrameIdentifier> frameID, const IntPoint& point)
{
    static constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    RefPtr localRootFrame = this->localRootFrame(frameID);
    if (!localRootFrame)
        return;

    RefPtr localRootView = localRootFrame->view();
    if (!localRootView)
        return;

    auto result = localRootFrame->eventHandler().hitTestResultAtPoint(localRootView->rootViewToContents(point), hitType);
    RefPtr hitNode = result.innerNode();
    if (!hitNode || !hitNode->renderer())
        return;

    RefPtr frame = result.innerNodeFrame();
    protect(m_page->focusController())->setFocusedFrame(frame.get());

    if (!result.isOverWidget())
        return;

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = pluginViewForFrame(frame.get()))
        pluginView->focusPluginElement();
    else if (RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(hitNode.get())) {
        if (RefPtr pluginView = dynamicDowncast<PluginView>(pluginElement->pluginWidget()))
            pluginView->focusPluginElement();
    }
#endif
}

IntRect WebPage::rootViewInteractionBounds(const Node& node)
{
    RefPtr frame = node.document().frame();
    if (!frame)
        return { };

    RefPtr view = frame->view();
    if (!view)
        return { };

    return view->contentsToRootView(absoluteInteractionBounds(node));
}

IntRect WebPage::mainFrameViewInteractionBounds(const Node& node)
{
    RefPtr frame = node.document().frame();
    if (!frame)
        return { };

    RefPtr view = frame->view();
    if (!view)
        return { };

    return view->contentsToMainFrameView(absoluteInteractionBounds(node));
}

IntRect WebPage::absoluteInteractionBounds(const Node& node)
{
    RefPtr frame = node.document().frame();
    if (!frame)
        return { };

    RefPtr view = frame->view();
    if (!view)
        return { };

    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return { };

    return WebCore::absoluteInteractionBounds(*renderer);
}

static RefPtr<const Element> focusedElementConstraintElement(const Element& focusedElement)
{
    if (focusedElement.hasTagName(HTMLNames::textareaTag) || focusedElement.hasTagName(HTMLNames::inputTag) || focusedElement.hasTagName(HTMLNames::selectTag))
        return &focusedElement;

    if (RefPtr rootEditableElement = focusedElement.rootEditableElement())
        return rootEditableElement;

    return nullptr;
}

#if ENABLE(SPATIAL_PORTAL)
static bool isInHostedSpatialPortalChild(const Node& node)
{
    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return false;

    CheckedPtr layer = renderer->enclosingLayer();
    return layer && layer->enclosingSpatialPortalLayerIfHosted();
}

static FloatPoint constrainLocalPointInBox(const RenderBox& box, const FloatPoint& localPoint, float inset = 2)
{
    FloatRect bounds = box.localInteractionBounds();
    float minX = bounds.x() + inset;
    float maxX = bounds.maxX() - inset;
    float minY = bounds.y() + inset;
    float maxY = bounds.maxY() - inset;

    FloatPoint constrained = localPoint;
    if (minX > maxX)
        constrained.setX(bounds.center().x());
    else if (localPoint.x() < minX)
        constrained.setX(minX);
    else if (localPoint.x() > maxX)
        constrained.setX(maxX);

    if (minY > maxY)
        constrained.setY(bounds.center().y());
    else if (localPoint.y() < minY)
        constrained.setY(minY);
    else if (localPoint.y() >= maxY)
        constrained.setY(maxY);

    return constrained;
}
#endif

IntPoint WebPage::constrainPoint(const IntPoint& point, const LocalFrame& frame, const Element& focusedElement)
{
    ASSERT(&focusedElement.document() == frame.document());
    WTF::protect(frame.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    RefPtr constraintElement = focusedElementConstraintElement(focusedElement);
#if ENABLE(SPATIAL_PORTAL)
    if (constraintElement && isInHostedSpatialPortalChild(*constraintElement)) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(constraintElement->renderer())) {
            FloatPoint localPoint = box->absoluteToLocal(FloatPoint(point), MapCoordinatesMode::UseTransforms);
            FloatPoint constrainedLocal = constrainLocalPointInBox(*box, localPoint);
            return roundedIntPoint(box->localToAbsolute(constrainedLocal, MapCoordinatesMode::UseTransforms));
        }
    }
#endif

    const int DEFAULT_CONSTRAIN_INSET = 2;
    IntRect innerFrame = constraintElement ? WebPage::absoluteInteractionBounds(*constraintElement) : IntRect { };
    IntPoint constrainedPoint = point;

    int minX = innerFrame.x() + DEFAULT_CONSTRAIN_INSET;
    int maxX = innerFrame.maxX() - DEFAULT_CONSTRAIN_INSET;
    int minY = innerFrame.y() + DEFAULT_CONSTRAIN_INSET;
    int maxY = innerFrame.maxY() - DEFAULT_CONSTRAIN_INSET;

    if (point.x() < minX)
        constrainedPoint.setX(minX);
    else if (point.x() > maxX)
        constrainedPoint.setX(maxX);

    if (point.y() < minY)
        constrainedPoint.setY(minY);
    else if (point.y() >= maxY)
        constrainedPoint.setY(maxY);

    return constrainedPoint;
}

VisiblePosition WebPage::visiblePositionInFocusedNodeForPoint(const LocalFrame& frame, const IntPoint& point, bool isInteractingWithFocusedElement)
{
    IntPoint adjustedPoint(WTF::protect(frame.view())->rootViewToContents(point));
    if (!m_focusedElement || !isInteractingWithFocusedElement)
        return frame.visiblePositionForPoint(adjustedPoint);

    Ref focusedElement = *m_focusedElement;
    IntPoint constrainedPoint = WebPage::constrainPoint(adjustedPoint, frame, focusedElement);

#if ENABLE(SPATIAL_PORTAL)
    if (isInHostedSpatialPortalChild(focusedElement)) {
        constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
        HitTestResult result = frame.eventHandler().hitTestResultAtPoint(constrainedPoint, hitType);
        RefPtr rootEditable = focusedElement->rootEditableElement();
        if (RefPtr node = result.innerNonSharedNode(); node && (focusedElement->isShadowIncludingInclusiveAncestorOf(node.get()) || (rootEditable && rootEditable->isShadowIncludingInclusiveAncestorOf(node.get())))) {
            if (CheckedPtr renderer = node->renderer()) {
                if (auto visiblePosition = renderer->visiblePositionForPoint(result.localPoint(), HitTestSource::User); visiblePosition.isNotNull())
                    return visiblePosition;
            }
        }

        RefPtr<Element> editableTarget;
        if (RefPtr textControl = dynamicDowncast<HTMLTextFormControlElement>(focusedElement))
            editableTarget = textControl->innerTextElement();
        if (!editableTarget) {
            if (rootEditable)
                editableTarget = WTF::move(rootEditable);
            else
                editableTarget = focusedElement.ptr();
        }

        if (CheckedPtr targetRenderer = editableTarget ? editableTarget->renderer() : nullptr) {
            FloatPoint constrainedFloatPoint(constrainedPoint);
            if (RefPtr constraintElement = focusedElementConstraintElement(focusedElement.get())) {
                if (CheckedPtr constraintBox = dynamicDowncast<RenderBox>(constraintElement->renderer())) {
                    FloatPoint localPoint = constraintBox->absoluteToLocal(FloatPoint(adjustedPoint), MapCoordinatesMode::UseTransforms);
                    constrainedFloatPoint = constraintBox->localToAbsolute(constrainLocalPointInBox(*constraintBox, localPoint), MapCoordinatesMode::UseTransforms);
                }
            }
            FloatPoint targetLocalPoint = targetRenderer->absoluteToLocal(constrainedFloatPoint, MapCoordinatesMode::UseTransforms);
            if (auto visiblePosition = targetRenderer->visiblePositionForPoint(LayoutPoint(targetLocalPoint), HitTestSource::User); visiblePosition.isNotNull())
                return visiblePosition;
        }
    }
#endif

    return frame.visiblePositionForPoint(constrainedPoint);
}

static void convertPositionInformationToMainFrameCoordinates(const LocalFrameView& localRootView, InteractionInformationAtPosition& information)
{
    if (localRootView.frame().isMainFrame())
        return;

    auto convertRect = [&](auto rect) {
        return localRootView.convertToRootViewAcrossIsolatedFrames(rect);
    };
    auto convertPoint = [&](WebCore::IntPoint point) {
        return roundedIntPoint(localRootView.convertToRootViewAcrossIsolatedFrames(FloatPoint { point }));
    };

    information.request.point = convertPoint(information.request.point);
    if (information.nearbySliderInteractionLocation)
        information.nearbySliderInteractionLocation = convertPoint(*information.nearbySliderInteractionLocation);

    information.bounds = convertRect(information.bounds);
    information.adjustedPointForNodeRespondingToClickEvents = localRootView.convertToRootViewAcrossIsolatedFrames(information.adjustedPointForNodeRespondingToClickEvents);
    information.cursorContext.lineCaretExtent = convertRect(information.cursorContext.lineCaretExtent);
#if PLATFORM(MACCATALYST)
    information.caretRect = convertRect(information.caretRect);
#endif
#if ENABLE(DATA_DETECTION) && PLATFORM(IOS_FAMILY)
    information.dataDetectorBounds = convertRect(information.dataDetectorBounds);
#endif
}

std::optional<InteractionInformationAtPosition> WebPage::positionInformation(WebCore::LocalFrame& localRoot, const InteractionInformationRequest& request)
{
    RefPtr localRootView = localRoot.view();
    if (!localRootView)
        return std::nullopt;

    auto result = WebKit::positionInformationForWebPage(*this, localRoot, request);
    return WTF::switchOn(WTF::move(result), [&](InteractionInformationAtPosition&& information) -> std::optional<InteractionInformationAtPosition> {
        convertPositionInformationToMainFrameCoordinates(*localRootView, information);
        return WTF::move(information);
    }, [](const RemoteUserInputEventData&) {
        return std::optional<InteractionInformationAtPosition>();
    });
}

void WebPage::requestPositionInformation(std::optional<WebCore::FrameIdentifier> frameID, const InteractionInformationRequest& request, CompletionHandler<void(Variant<InteractionInformationAtPosition, RemoteUserInputEventData>&&)>&& completionHandler)
{
    sendEditorStateUpdate();

    RefPtr localRoot = localRootFrame(frameID);
    RefPtr localRootView = localRoot ? localRoot->view() : nullptr;
    if (!localRootView)
        return completionHandler(InteractionInformationAtPosition::invalidInformation());

    auto result = positionInformationForWebPage(*this, *localRoot, request);
    if (auto* information = std::get_if<InteractionInformationAtPosition>(&result))
        convertPositionInformationToMainFrameCoordinates(*localRootView, *information);

    completionHandler(WTF::move(result));
}

bool WebPage::isAssistableElement(Element& element)
{
    if (is<HTMLSelectElement>(element))
        return true;
    if (is<HTMLTextAreaElement>(element))
        return true;
    if (auto* inputElement = dynamicDowncast<HTMLInputElement>(element)) {
        // FIXME: This laundry list of types is not a good way to factor this. Need a suitable function on HTMLInputElement itself.
#if ENABLE(INPUT_TYPE_WEEK_PICKER)
        if (inputElement->isWeekField())
            return true;
#endif
        return inputElement->isTextField() || inputElement->isDateField() || inputElement->isDateTimeLocalField() || inputElement->isMonthField() || inputElement->isTimeField() || inputElement->isColorControl();
    }
    if (is<HTMLIFrameElement>(element))
        return false;
    return element.isContentEditable();
}

RefPtr<HTMLAnchorElement> WebPage::containingLinkAnchorElement(Element& element)
{
    // FIXME: There is code in the drag controller that supports any link, even if it's not an HTMLAnchorElement. Why is this different?
    for (Ref currentElement : lineageOfType<HTMLAnchorElement>(element)) {
        if (currentElement->isLink())
            return currentElement.ptr();
    }
    return nullptr;
}

void WebPage::selectPositionAtPoint(std::optional<WebCore::FrameIdentifier> frameID, WebCore::IntPoint point, bool isInteractingWithFocusedElement, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&& completionHandler)
{
    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    RefPtr localRootFrame = this->localRootFrame(frameID);

    if (auto remoteUserInputEventData = remoteUserInputEventDataForSelectionGesture(localRootFrame.get(), point)) {
        completionHandler(WTF::move(remoteUserInputEventData));
        return;
    }

    updateFocusBeforeSelectingTextAtLocation(frameID, point);

    RefPtr<WebCore::LocalFrame> frame = frameID ? localRootFrame : RefPtr { m_page->focusController().focusedOrMainFrame() };
    if (!frame)
        return completionHandler(std::nullopt);

    VisiblePosition position = visiblePositionInFocusedNodeForPoint(*frame, point, isInteractingWithFocusedElement);

    if (position.isNotNull())
        WTF::protect(frame->selection())->setSelectedRange(makeSimpleRange(position), position.affinity(), WebCore::FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes);
    completionHandler(std::nullopt);
}

std::optional<SimpleRange> WebPage::rangeForGranularityAtPoint(LocalFrame& frame, const WebCore::IntPoint& point, WebCore::TextGranularity granularity, bool isInteractingWithFocusedElement)
{
    auto position = visiblePositionInFocusedNodeForPoint(frame, point, isInteractingWithFocusedElement);
    switch (granularity) {
    case TextGranularity::CharacterGranularity:
        return makeSimpleRange(position);
    case TextGranularity::WordGranularity:
        return wordRangeFromPosition(position);
    case TextGranularity::SentenceGranularity:
    case TextGranularity::ParagraphGranularity:
        return enclosingTextUnitOfGranularity(position, granularity, SelectionDirection::Forward);
    case TextGranularity::DocumentGranularity:
        // FIXME: Makes no sense that this mutates the current selection and returns null.
        protect(frame.selection())->selectAll();
        return std::nullopt;
    case TextGranularity::LineGranularity:
    case TextGranularity::LineBoundary:
    case TextGranularity::SentenceBoundary:
    case TextGranularity::ParagraphBoundary:
    case TextGranularity::DocumentBoundary:
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }
    ASSERT_NOT_REACHED();
    return std::nullopt;
}

void WebPage::setSelectionRange(std::optional<WebCore::FrameIdentifier> frameID, WebCore::IntPoint point, WebCore::TextGranularity granularity, bool isInteractingWithFocusedElement)
{
    updateFocusBeforeSelectingTextAtLocation(frameID, point);

    RefPtr<WebCore::LocalFrame> frame = frameID ? this->localRootFrame(frameID) : RefPtr { m_page->focusController().focusedOrMainFrame() };
    if (!frame)
        return;

#if ENABLE(PDF_PLUGIN) && ENABLE(TWO_PHASE_CLICKS)
    if (RefPtr pluginView = focusedPluginViewForFrame(*frame)) {
        pluginView->setSelectionRange(point, granularity);
        return;
    }
#endif // ENABLE(PDF_PLUGIN) && ENABLE(TWO_PHASE_CLICKS)

    auto range = rangeForGranularityAtPoint(*frame, point, granularity, isInteractingWithFocusedElement);
    if (range)
        protect(frame->selection())->setSelectedRange(*range, Affinity::Upstream, WebCore::FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes);

    m_initialSelection = range;
}

#if HAVE(APPKIT_GESTURES_SUPPORT) && ENABLE(TWO_PHASE_CLICKS)
static RefPtr<WebCore::Node> hitNodeAtPointInRootView(WebCore::LocalFrame& frame, const WebCore::IntPoint& pointInRootView)
{
    RefPtr view = frame.view();
    if (!view)
        return nullptr;

    static constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    return frame.eventHandler().hitTestResultAtPoint(view->rootViewToContents(pointInRootView), hitType).innerNonSharedNode();
}

static RefPtr<WebCore::HTMLImageElement> imageThatMayZoomInPlaceAtPointInRootView(WebCore::LocalFrame& frame, const WebCore::IntPoint& pointInRootView)
{
    constexpr int minimumImageSize = 200;

    RefPtr image = dynamicDowncast<WebCore::HTMLImageElement>(hitNodeAtPointInRootView(frame, pointInRootView));
    if (!image)
        return nullptr;

    for (RefPtr ancestor = image->parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
        if (ancestor->isLink())
            return nullptr;
    }

    auto bounds = image->boundingBoxInRootViewCoordinates();
    if (bounds.width() < minimumImageSize || bounds.height() < minimumImageSize)
        return nullptr;

    return image;
}

static Vector<String> zoomStateForImage(const WebCore::HTMLImageElement& image)
{
    Vector<String> state;
    for (RefPtr<const WebCore::Element> element = &image; element && state.size() < 6; element = element->parentElementInComposedTree()) {
        state.append(element->getAttribute(WebCore::HTMLNames::classAttr));
        state.append(element->getAttribute(WebCore::HTMLNames::styleAttr));
    }
    return state;
}
#endif

static bool isPointOverLink(WebCore::LocalFrame& frame, const WebCore::IntPoint& pointInRootView)
{
    RefPtr view = frame.view();
    if (!view)
        return false;

    static constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    return frame.eventHandler().hitTestResultAtPoint(view->rootViewToContents(pointInRootView), hitType).isOverLink();
}

void WebPage::updateSelectionWithExtentPointAndBoundary(WebCore::IntPoint point, WebCore::TextGranularity granularity, bool isInteractingWithFocusedElement, TextInteractionSource source, SelectionExtentAnchor anchor, CompletionHandler<void(bool)>&& callback)
{
    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    if (anchor == SelectionExtentAnchor::CurrentSelection) {
        // The previous gesture's initial range must not outlive this one, even if this update bails out early.
        m_initialSelection = std::nullopt;

        if (m_page->localMainFrame())
            updateFocusBeforeSelectingTextAtLocation(std::nullopt, point);
    }

    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return callback(false);

    auto localPoint = mainFrameCoordinatesToRootView(point);

#if ENABLE(PDF_PLUGIN) && ENABLE(TWO_PHASE_CLICKS)
    if (RefPtr pluginView = focusedPluginViewForFrame(*frame)) {
        auto movedEndpoint = pluginView->extendInitialSelection(localPoint, granularity, anchor);
        return callback(movedEndpoint == SelectionEndpoint::End);
    }
#endif // ENABLE(PDF_PLUGIN) && ENABLE(TWO_PHASE_CLICKS)

    if (anchor == SelectionExtentAnchor::CurrentSelection && isPointOverLink(*frame, localPoint))
        return callback(false);

    auto position = visiblePositionInFocusedNodeForPoint(*frame, localPoint, isInteractingWithFocusedElement);
    auto newRange = rangeForGranularityAtPoint(*frame, localPoint, granularity, isInteractingWithFocusedElement);

    if (position.isNull() || !newRange)
        return callback(false);

    // A gesture that begins by extending has no gesture-start range to measure from; it anchors on the
    // endpoint of the existing selection that a shift-click would keep. Collapsing the anchor down to
    // that endpoint makes the extent logic below reproduce shift-click, both for this update and for any
    // drag that follows.
    if (anchor == SelectionExtentAnchor::CurrentSelection) {
        auto anchorPosition = frame->selection().selection().endpointToPreserveWhenExtendedTo(position.deepEquivalent());
        VisibleSelection anchorSelection { anchorPosition.isNotNull() ? anchorPosition : position.deepEquivalent(), Affinity::Upstream };
        anchorSelection.expandUsingGranularity(granularity);
        m_initialSelection = anchorSelection.firstRange();
    }

    if (!m_initialSelection)
        return callback(false);

#if PLATFORM(IOS_FAMILY)
    addTextInteractionSources(source);
#endif

    auto initialSelectionStartPosition = makeDeprecatedLegacyPosition(m_initialSelection->start);
    auto initialSelectionEndPosition = makeDeprecatedLegacyPosition(m_initialSelection->end);

    VisiblePosition selectionStart = initialSelectionStartPosition;
    VisiblePosition selectionEnd = initialSelectionEndPosition;
    bool endIsMoving = true;
    if (position > initialSelectionEndPosition) {
        selectionEnd = makeDeprecatedLegacyPosition(newRange->end);
    } else if (position < initialSelectionStartPosition) {
        selectionStart = makeDeprecatedLegacyPosition(newRange->start);
        endIsMoving = false;
    }

    auto selectionStartBoundary = makeBoundaryPoint(selectionStart);
    auto selectionEndBoundary = makeBoundaryPoint(selectionEnd);
    if (selectionStartBoundary && selectionEndBoundary && &selectionStartBoundary->document() == &selectionEndBoundary->document()) {
        VisibleSelection newSelection {
            (endIsMoving ? selectionStart : selectionEnd).deepEquivalent(),
            (endIsMoving ? selectionEnd : selectionStart).deepEquivalent(),
            Affinity::Upstream
        };
        protect(frame->selection())->setSelectedVisibleSelection(newSelection, WebCore::FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes);
    }

#if PLATFORM(MAC)
    updateSelectionAutoscroll(*frame, localPoint);
#endif

#if PLATFORM(IOS_FAMILY)
    if (!m_hasAnyActiveTouchPoints) {
        // Ensure that `Touch` doesn't linger around in `m_activeTextInteractionSources` after
        // the user has ended all active touches.
        removeTextInteractionSources(TextInteractionSource::Touch);
    }
#endif // PLATFORM(IOS_FAMILY)

    callback(endIsMoving);
}

static bool insideImageOverlay(const VisiblePosition& position)
{
    RefPtr container = position.deepEquivalent().containerNode();
    return container && ImageOverlay::isInsideOverlay(*container);
}

static std::optional<SimpleRange> expandForImageOverlay(const SimpleRange& range)
{
    VisiblePosition expandedStart(makeContainerOffsetPosition(protect(range.startContainer()), range.startOffset()));
    VisiblePosition expandedEnd(makeContainerOffsetPosition(protect(range.endContainer()), range.endOffset()));

    for (auto start = expandedStart; insideImageOverlay(start); start = start.previous()) {
        if (RefPtr container = start.deepEquivalent().containerNode(); is<Text>(container)) {
            expandedStart = firstPositionInNode(*container).downstream();
            break;
        }
    }

    for (auto end = expandedEnd; insideImageOverlay(end); end = end.next()) {
        if (RefPtr container = end.deepEquivalent().containerNode(); is<Text>(container)) {
            expandedEnd = lastPositionInNode(*container).upstream();
            break;
        }
    }

    return makeSimpleRange({ expandedStart, expandedEnd });
}

struct HostedSpatialPortalChild {
    Ref<Element> element;
    RefPtr<Element> portalElement;
};

static std::optional<HostedSpatialPortalChild> enclosingHostedSpatialPortalChild(const VisibleSelection& selection)
{
#if ENABLE(SPATIAL_PORTAL)
    RefPtr anchorNode = selection.start().anchorNode();
    if (!anchorNode)
        anchorNode = selection.anchor().anchorNode();
    if (!anchorNode)
        return std::nullopt;

    CheckedPtr renderer = anchorNode->renderer();
    if (!renderer)
        return std::nullopt;

    CheckedPtr layer = renderer->enclosingLayer();
    if (!layer)
        return std::nullopt;

    CheckedPtr promotedChildLayer = layer->enclosingHostedSpatialPortalChildLayer();
    if (!promotedChildLayer)
        return std::nullopt;

    RefPtr promotedChildElement = promotedChildLayer->renderer().element();
    if (!promotedChildElement)
        return std::nullopt;

    CheckedPtr portalLayer = layer->enclosingSpatialPortalLayerIfHosted();
    RefPtr portalElement = portalLayer ? portalLayer->renderer().element() : nullptr;
    return HostedSpatialPortalChild { promotedChildElement.releaseNonNull(), WTF::move(portalElement) };
#else
    UNUSED_PARAM(selection);
    return std::nullopt;
#endif
}

static VisiblePosition fallbackVisiblePositionInSelectionContainer(const VisibleSelection& existingSelection, const Element& promotedChild, const IntPoint& pointInDocument)
{
    if (RefPtr editableRoot = existingSelection.rootEditableElement()) {
        if (CheckedPtr editableRenderer = editableRoot->renderer()) {
            FloatPoint localPoint = editableRenderer->absoluteToLocal(FloatPoint(pointInDocument), MapCoordinatesMode::UseTransforms);
            return editableRenderer->visiblePositionForPoint(LayoutPoint(localPoint), HitTestSource::User);
        }
    }

    if (CheckedPtr promotedRenderer = promotedChild.renderer()) {
        FloatPoint localPoint = promotedRenderer->absoluteToLocal(FloatPoint(pointInDocument), MapCoordinatesMode::UseTransforms);
        return promotedRenderer->visiblePositionForPoint(LayoutPoint(localPoint), HitTestSource::User);
    }

    return VisiblePosition();
}

static bool shouldProjectPointOntoHostedPortalChild(const Node* targetNode, const HostedSpatialPortalChild& promotedChild, const VisibleSelection& existingSelection)
{
    if (!targetNode)
        return true;
    for (RefPtr ancestor = promotedChild.element->parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
        if (targetNode == ancestor)
            return true;
        if (ancestor == promotedChild.portalElement)
            break;
    }
#if ENABLE(MODEL_ELEMENT)
    if (is<HTMLModelElement>(*targetNode))
        return true;
#endif
    if (!HTMLElement::shouldExtendSelectionToTargetNode(*targetNode, existingSelection))
        return true;
    return false;
}

static std::pair<std::optional<SimpleRange>, SelectionWasFlipped> rangeForPointInRootViewCoordinates(LocalFrame& frame, const IntPoint& pointInRootViewCoordinates, bool baseIsStart, bool selectionFlippingEnabled)
{
    VisibleSelection existingSelection = frame.selection().selection();
    VisiblePosition selectionStart = existingSelection.visibleStart();
    VisiblePosition selectionEnd = existingSelection.visibleEnd();

    RefPtr frameView = frame.view();
    if (!frameView)
        return { std::nullopt, SelectionWasFlipped::No };

    // Constrain the drag point (in this frame's root-view coordinates) to the visible viewport so the
    // selection can't be extended outside it. For a frame whose local root is the main frame, use the main
    // frame's unobscured content rect, and otherwise this frame's own. Either is converted to root-view
    // coordinates: the two only coincide where the main frame's scrolling is delegated to a native scroll
    // view, and clamping against a contents-space rect would fold the scroll offset into the point, which
    // rootViewToContents would then apply a second time.
    RefPtr localMainFrame = frame.rootFrame().isMainFrame() ? frame.localMainFrame() : nullptr;
    RefPtr<LocalFrameView> viewToConstrainWithin = localMainFrame ? localMainFrame->view() : frameView.get();
    auto viewportToConstrainWithin = viewToConstrainWithin->contentsToRootView(viewToConstrainWithin->unobscuredContentRect());
    auto pointInDocument = frameView->rootViewToContents(pointInRootViewCoordinates.constrainedWithin(viewportToConstrainWithin));
    auto promotedChild = enclosingHostedSpatialPortalChild(existingSelection);

    // A hosted spatial portal child may be rotated in 3D, so its text baseline is not
    // axis-aligned in document coordinates; clamping pointInDocument against an axis-aligned
    // startY/endY would push points off rotated lines. Logical-order non-flipping is still
    // enforced below via `flipSelection && !selectionFlippingEnabled`.
    if (!selectionFlippingEnabled && !promotedChild) {
        RefPtr node = selectionStart.deepEquivalent().containerNode();
        if (node && node->renderStyle() && node->renderStyle()->writingMode().isVertical()) {
            if (baseIsStart) {
                int startX = selectionStart.absoluteCaretBounds().center().x();
                if (pointInDocument.x() > startX)
                    pointInDocument.setX(startX);
            } else {
                int endX = selectionEnd.absoluteCaretBounds().center().x();
                if (pointInDocument.x() < endX)
                    pointInDocument.setX(endX);
            }
        } else {
            if (baseIsStart) {
                int startY = selectionStart.absoluteCaretBounds().center().y();
                if (pointInDocument.y() < startY)
                    pointInDocument.setY(startY);
            } else {
                int endY = selectionEnd.absoluteCaretBounds().center().y();
                if (pointInDocument.y() > endY)
                    pointInDocument.setY(endY);
            }
        }
    }

    auto hitTest = frame.eventHandler().hitTestResultAtPoint(pointInDocument, {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::Active,
        HitTestRequest::Type::AllowVisibleChildFrameContentOnly,
    });

    RefPtr targetNode = hitTest.targetNode();
    bool projectOntoPromotedChild = promotedChild && shouldProjectPointOntoHostedPortalChild(targetNode.get(), *promotedChild, existingSelection);
    if (!projectOntoPromotedChild && targetNode && !HTMLElement::shouldExtendSelectionToTargetNode(*targetNode, existingSelection))
        return { std::nullopt, SelectionWasFlipped::No };

    VisiblePosition result;
    std::optional<SimpleRange> range;
    SelectionWasFlipped selectionFlipped = SelectionWasFlipped::No;

    auto shouldUseOldExtentAsNewBase = [&] {
#if PLATFORM(IOS_FAMILY)
        return frame.settings().visuallyContiguousBidiTextSelectionEnabled()
            && crossesBidiTextBoundaryInSameLine(result, baseIsStart ? selectionEnd : selectionStart);
#else
        return false;
#endif
    };

    if (projectOntoPromotedChild) {
        result = fallbackVisiblePositionInSelectionContainer(existingSelection, promotedChild->element.get(), pointInDocument).deepEquivalent();
        targetNode = existingSelection.rootEditableElement() ? existingSelection.rootEditableElement() : promotedChild->element.ptr();
    } else if (promotedChild) {
        if (RefPtr hitNode = hitTest.innerNonSharedNode() ? hitTest.innerNonSharedNode() : targetNode.get()) {
            result = frame.eventHandler().selectionExtentRespectingEditingBoundary(existingSelection, hitTest.localPoint(), hitNode.get()).deepEquivalent();
            if (result.isNull())
                result = fallbackVisiblePositionInSelectionContainer(existingSelection, promotedChild->element.get(), pointInDocument).deepEquivalent();
        } else {
            result = frame.visiblePositionForPoint(pointInDocument).deepEquivalent();
            if (result.isNull())
                result = fallbackVisiblePositionInSelectionContainer(existingSelection, promotedChild->element.get(), pointInDocument).deepEquivalent();
        }
    } else if (targetNode)
        result = frame.eventHandler().selectionExtentRespectingEditingBoundary(frame.selection().selection(), hitTest.localPoint(), targetNode.get()).deepEquivalent();
    else
        result = frame.visiblePositionForPoint(pointInDocument).deepEquivalent();

    if (baseIsStart) {
        bool flipSelection = result < selectionStart;

        if ((flipSelection && !selectionFlippingEnabled) || result == selectionStart)
            result = selectionStart.next();
        else if (RefPtr containerNode = selectionStart.deepEquivalent().containerNode(); containerNode && targetNode && &containerNode->treeScope() != &targetNode->treeScope())
            result = VisibleSelection::adjustPositionForEnd(result.deepEquivalent(), containerNode.get());

        if (selectionFlippingEnabled && flipSelection) {
            range = makeSimpleRange(result, shouldUseOldExtentAsNewBase() ? selectionEnd : selectionStart);
            selectionFlipped = SelectionWasFlipped::Yes;
        } else
            range = makeSimpleRange(selectionStart, result);
    } else {
        bool flipSelection = selectionEnd < result;

        if ((flipSelection && !selectionFlippingEnabled) || result == selectionEnd)
            result = selectionEnd.previous();
        else if (RefPtr containerNode = selectionEnd.deepEquivalent().containerNode(); containerNode && targetNode && &containerNode->treeScope() != &targetNode->treeScope())
            result = VisibleSelection::adjustPositionForStart(result.deepEquivalent(), containerNode.get());

        if (selectionFlippingEnabled && flipSelection) {
            range = makeSimpleRange(shouldUseOldExtentAsNewBase() ? selectionStart : selectionEnd, result);
            selectionFlipped = SelectionWasFlipped::Yes;
        } else
            range = makeSimpleRange(result, selectionEnd);
    }

    if (range && ImageOverlay::isInsideOverlay(*range))
        return { expandForImageOverlay(*range), SelectionWasFlipped::No };

    return { range, selectionFlipped };
}

static std::optional<SimpleRange> rangeAtWordBoundaryForPosition(LocalFrame* frame, const VisiblePosition& position, bool baseIsStart)
{
    SelectionDirection sameDirection = baseIsStart ? SelectionDirection::Forward : SelectionDirection::Backward;
    SelectionDirection oppositeDirection = baseIsStart ? SelectionDirection::Backward : SelectionDirection::Forward;
    VisiblePosition base = baseIsStart ? frame->selection().selection().visibleStart() : frame->selection().selection().visibleEnd();
    VisiblePosition extent = baseIsStart ? frame->selection().selection().visibleEnd() : frame->selection().selection().visibleStart();
    VisiblePosition initialExtent = position;

    if (atBoundaryOfGranularity(extent, TextGranularity::WordGranularity, sameDirection)) {
        // This is a word boundary. Leave selection where it is.
        return std::nullopt;
    }

    if (atBoundaryOfGranularity(extent, TextGranularity::WordGranularity, oppositeDirection)) {
        // This is a word boundary in the wrong direction. Nudge the selection to a character before proceeding.
        extent = baseIsStart ? extent.previous() : extent.next();
    }

    // Extend to the boundary of the word.

    VisiblePosition wordBoundary = positionOfNextBoundaryOfGranularity(extent, TextGranularity::WordGranularity, sameDirection);
    if (wordBoundary.isNotNull()
        && atBoundaryOfGranularity(wordBoundary, TextGranularity::WordGranularity, sameDirection)
        && initialExtent != wordBoundary) {
        extent = wordBoundary;
        if (!(base < extent))
            std::swap(base, extent);
        return makeSimpleRange(base, extent);
    }
    // Conversely, if the initial extent equals the current word boundary, then
    // run the rest of this function to see if the selection should extend
    // the other direction to the other word.

    // If this is where the extent was initially, then iterate in the other direction in the document until we hit the next word.
    while (extent.isNotNull()
        && !atBoundaryOfGranularity(extent, TextGranularity::WordGranularity, sameDirection)
        && extent != base
        && !atBoundaryOfGranularity(extent, TextGranularity::LineGranularity, sameDirection)
        && !atBoundaryOfGranularity(extent, TextGranularity::LineGranularity, oppositeDirection)) {
        extent = baseIsStart ? extent.next() : extent.previous();
    }

    // Don't let the smart extension make the extent equal the base.
    // Expand out to word boundary.
    if (extent.isNull() || extent == base)
        extent = wordBoundary;
    if (extent.isNull())
        return std::nullopt;

    if (!(base < extent))
        std::swap(base, extent);
    return makeSimpleRange(base, extent);
}

void WebPage::updateSelectionWithTouches(const IntPoint& point, SelectionTouch selectionTouch, bool baseIsStart, CompletionHandler<void(const WebCore::IntPoint&, SelectionTouch, OptionSet<SelectionFlags>)>&& completionHandler)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler(point, selectionTouch, { });

    auto localPoint = mainFrameCoordinatesToRootView(point);

#if ENABLE(PDF_PLUGIN) && ENABLE(TWO_PHASE_CLICKS)
    if (RefPtr pluginView = focusedPluginViewForFrame(*frame)) {
        OptionSet<SelectionFlags> resultFlags;
        auto startOrEnd = baseIsStart ? SelectionEndpoint::End : SelectionEndpoint::Start;
        if (pluginView->moveSelectionEndpoint(localPoint, startOrEnd) == SelectionWasFlipped::Yes)
            resultFlags.add(SelectionFlags::SelectionFlipped);
        return completionHandler(point, selectionTouch, resultFlags);
    }
#endif

    if (selectionTouch == SelectionTouch::Moved
        && m_bidiSelectionFlippingState != BidiSelectionFlippingState::NotFlipping
        && baseIsStart == (m_bidiSelectionFlippingState == BidiSelectionFlippingState::FlippingToStart)) {
        // The last selection update caused the selection base and extent to swap. Ignore any in-flight selection
        // update that's still trying to adjust the new selection base (after flipping).
        return completionHandler(point, selectionTouch, { });
    }

#if PLATFORM(IOS_FAMILY)
    if (selectionTouch == SelectionTouch::Started)
        addTextInteractionSources(TextInteractionSource::Touch);
#endif

    IntPoint pointInDocument = RefPtr(frame->view())->rootViewToContents(localPoint);
    const auto& existingSelection = frame->selection().selection();
    VisiblePosition position;
    if (auto promotedChild = enclosingHostedSpatialPortalChild(existingSelection)) {
        auto hitTest = frame->eventHandler().hitTestResultAtPoint(pointInDocument, {
            HitTestRequest::Type::ReadOnly,
            HitTestRequest::Type::Active,
            HitTestRequest::Type::AllowVisibleChildFrameContentOnly,
        });
        if (RefPtr editableRoot = existingSelection.rootEditableElement()) {
            if (RefPtr hitNode = hitTest.innerNonSharedNode(); hitNode && editableRoot->isShadowIncludingInclusiveAncestorOf(hitNode.get())) {
                if (CheckedPtr hitRenderer = hitNode->renderer())
                    position = hitRenderer->visiblePositionForPoint(hitTest.localPoint(), HitTestSource::User);
            }
        } else {
            RefPtr targetNode = hitTest.targetNode();
            if (!shouldProjectPointOntoHostedPortalChild(targetNode.get(), *promotedChild, existingSelection))
                position = frame->visiblePositionForPoint(pointInDocument);
        }
        if (position.isNull())
            position = fallbackVisiblePositionInSelectionContainer(existingSelection, promotedChild->element.get(), pointInDocument);
    } else
        position = frame->visiblePositionForPoint(pointInDocument);
    if (position.isNull())
        return completionHandler(point, selectionTouch, { });

#if PLATFORM(IOS_FAMILY)
    if (shouldDispatchSyntheticMouseEventsWhenModifyingSelection())
        dispatchSyntheticMouseEventsForSelectionGesture(selectionTouch, localPoint);
#endif

    std::optional<SimpleRange> range;
    OptionSet<SelectionFlags> flags;
    SelectionWasFlipped selectionFlipped = SelectionWasFlipped::No;

    switch (selectionTouch) {
    case SelectionTouch::Started:
    case SelectionTouch::EndedNotMoving:
        break;

    case SelectionTouch::Ended:
        if (frame->selection().selection().isContentEditable())
            range = makeSimpleRange(closestWordBoundaryForPosition(position));
        else
            std::tie(range, selectionFlipped) = rangeForPointInRootViewCoordinates(*frame, localPoint, baseIsStart, selectionFlippingEnabled());
        break;

    case SelectionTouch::EndedMovingForward:
    case SelectionTouch::EndedMovingBackward:
        range = rangeAtWordBoundaryForPosition(frame.get(), position, baseIsStart);
        break;

    case SelectionTouch::Moved:
        std::tie(range, selectionFlipped) = rangeForPointInRootViewCoordinates(*frame, localPoint, baseIsStart, selectionFlippingEnabled());
        break;
    }

    if (range)
        protect(frame->selection())->setSelectedRange(range, position.affinity(), WebCore::FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes);

#if PLATFORM(IOS_FAMILY)
    switch (selectionTouch) {
    case SelectionTouch::Started:
    case SelectionTouch::Moved:
        break;
    case SelectionTouch::Ended:
    case SelectionTouch::EndedMovingForward:
    case SelectionTouch::EndedMovingBackward:
    case SelectionTouch::EndedNotMoving:
        removeTextInteractionSources(TextInteractionSource::Touch);
        break;
    }
#endif

#if PLATFORM(MAC)
    if (selectionTouch == SelectionTouch::Moved)
        updateSelectionAutoscroll(*frame, localPoint);
#endif

    if (selectionFlipped == SelectionWasFlipped::Yes) {
        flags.add(SelectionFlags::SelectionFlipped);
        m_bidiSelectionFlippingState = baseIsStart ? BidiSelectionFlippingState::FlippingToStart : BidiSelectionFlippingState::FlippingToEnd;
    } else
        m_bidiSelectionFlippingState = BidiSelectionFlippingState::NotFlipping;

    completionHandler(point, selectionTouch, flags);
}

void WebPage::updateSelectionWithExtentPoint(WebCore::IntPoint point, bool isInteractingWithFocusedElement, RespectSelectionAnchor respectSelectionAnchor, CompletionHandler<void(bool)>&& callback)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return callback(false);

    auto position = visiblePositionInFocusedNodeForPoint(*frame, mainFrameCoordinatesToRootView(point), isInteractingWithFocusedElement);

    if (position.isNull())
        return callback(false);

    VisiblePosition selectionStart;
    VisiblePosition selectionEnd;

    if (respectSelectionAnchor == RespectSelectionAnchor::Yes) {
#if PLATFORM(IOS_FAMILY)
        if (m_selectionAnchor == SelectionAnchor::Start) {
            selectionStart = frame->selection().selection().visibleStart();
            selectionEnd = position;
            if (position <= selectionStart) {
                selectionStart = selectionStart.previous();
                selectionEnd = frame->selection().selection().visibleEnd();
                m_selectionAnchor = SelectionAnchor::End;
            }
        } else {
            selectionStart = position;
            selectionEnd = frame->selection().selection().visibleEnd();
            if (position >= selectionEnd) {
                selectionStart = frame->selection().selection().visibleStart();
                selectionEnd = selectionEnd.next();
                m_selectionAnchor = SelectionAnchor::Start;
            }
        }
#endif // PLATFORM(IOS_FAMILY)
    } else {
        auto currentStart = frame->selection().selection().visibleStart();
        auto currentEnd = frame->selection().selection().visibleEnd();
        if (position <= currentStart) {
            selectionStart = position;
            selectionEnd = currentEnd;
        } else if (position >= currentEnd) {
            selectionStart = currentStart;
            selectionEnd = position;
        }
    }

    if (auto range = makeSimpleRange(selectionStart, selectionEnd))
        protect(frame->selection())->setSelectedRange(range, Affinity::Upstream, WebCore::FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes);

#if PLATFORM(IOS_FAMILY)
    callback(m_selectionAnchor == SelectionAnchor::Start);
#else
    callback(true);
#endif
}

RenderObject* WebPage::rendererForSelectionAutoscroll(LocalFrame& frame) const
{
    if (m_focusedElement && m_focusedElement->renderer())
        return m_focusedElement->renderer();

    auto& selection = frame.selection().selection();
    if (!selection.isRange())
        return nullptr;

    auto range = selection.toNormalizedRange();
    if (!range)
        return nullptr;

    return range->start.container->renderer();
}

void WebPage::startAutoscrollAtPosition(const WebCore::FloatPoint& positionInWindow, CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler(false);

    CheckedPtr renderer = rendererForSelectionAutoscroll(*frame);
    if (!renderer)
        return completionHandler(false);

    completionHandler(frame->eventHandler().startSelectionAutoscroll(renderer.get(), mainFrameCoordinatesToRootView(roundedIntPoint(positionInWindow))));
}

void WebPage::updateSelectionAppearance()
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    Ref editor = frame->editor();
    if (editor->ignoreSelectionChanges())
        return;

    if (editor->client() && !protect(editor->client())->shouldRevealCurrentSelectionAfterInsertion())
        return;

    if (!editor->hasComposition() && frame->selection().selection().isNone())
        return;

#if PLATFORM(MAC)
    scheduleEditorStateUpdateForSelectionGeometry();
#else
    didChangeOrMoveSelection(*frame);
#endif
}

void WebPage::scheduleEditorStateUpdateForSelectionGeometry()
{
#if PLATFORM(MAC)
    if (!m_wantsSelectionGeometryUpdates)
        return;

    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame || frame->selection().selection().isNone())
        return;

    bool hadPendingUpdate = hasPendingEditorStateUpdate() || m_needsEditorStateVisualDataUpdate;
    scheduleFullEditorStateUpdate();
    if (!hadPendingUpdate)
        m_pendingEditorStateUpdateIsForSelectionGeometry = true;
#else
    scheduleFullEditorStateUpdate();
#endif
}

void WebPage::scheduleEditorStateUpdateAfterAnimationIfNeeded(const Element& animatedElement)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    auto& selection = frame->selection().selection();
    if (selection.isNoneOrOrphaned())
        return;

    if (selection.isCaret() && !selection.hasEditableStyle())
        return;

    auto scheduleEditorStateUpdateForStartOrEndContainerNodeIfNeeded = [&](const Node* container) {
        if (!animatedElement.isShadowIncludingInclusiveAncestorOf(container))
            return false;

        frame->selection().setCaretRectNeedsUpdate();
        scheduleEditorStateUpdateForSelectionGeometry();
        return true;
    };

    RefPtr startContainer = selection.start().containerNode();
    if (scheduleEditorStateUpdateForStartOrEndContainerNodeIfNeeded(startContainer.get()))
        return;

    RefPtr endContainer = selection.end().containerNode();
    if (startContainer != endContainer)
        scheduleEditorStateUpdateForStartOrEndContainerNodeIfNeeded(endContainer.get());
}

#if PLATFORM(MAC)
// AppKit's selection gestures have no edge-autoscroll equivalent to UIKit's `UITextAutoscrolling`,
// so the web process owns the decision: start autoscrolling toward `pointInRootView` while it sits in the
// visible-edge band, and stop once the drag returns to the middle. Re-evaluated on every extent or
// selection handle update (including the re-extensions the UI process issues as the page scrolls), so
// holding near the edge keeps scrolling and dragging back stops it.
//
// Capture the drag's first point as its origin (cleared in `cancelAutoscroll` at gesture begin/end)
// and pass it to the edge check, which only autoscrolls once the drag has moved toward an edge by a
// threshold - so a selection that merely originates near an edge doesn't scroll. The origin survives
// hot-zone enter/exit within a drag because the else branch cancels via the EventHandler, not
// `WebPage::cancelAutoscroll`.
void WebPage::updateSelectionAutoscroll(LocalFrame& frame, const IntPoint& pointInRootView)
{
    if (!m_selectionAutoscrollDragOrigin)
        m_selectionAutoscrollDragOrigin = pointInRootView;

    if (frame.eventHandler().isPointNearSelectionAutoscrollEdge(pointInRootView, *m_selectionAutoscrollDragOrigin)) {
        if (CheckedPtr renderer = rendererForSelectionAutoscroll(frame))
            frame.eventHandler().startSelectionAutoscroll(renderer.get(), pointInRootView);
    } else
        frame.eventHandler().cancelSelectionAutoscroll();
}
#endif

void WebPage::cancelAutoscroll()
{
    if (RefPtr frame = m_page->focusController().focusedOrMainFrame())
        frame->eventHandler().cancelSelectionAutoscroll();

#if PLATFORM(MAC)
    // Reset the drag-origin so the next gesture's edge check starts measuring from its own first extent.
    m_selectionAutoscrollDragOrigin = std::nullopt;
#endif
}

void WebPage::selectTextWithGranularityAtPoint(std::optional<WebCore::FrameIdentifier> frameID, WebCore::IntPoint point, WebCore::TextGranularity granularity, bool isInteractingWithFocusedElement, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>, bool preventedByPage)>&& completionHandler)
{
    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    RefPtr localRootFrame = this->localRootFrame(frameID);

    if (auto remoteUserInputEventData = remoteUserInputEventDataForSelectionGesture(localRootFrame.get(), point)) {
        completionHandler(WTF::move(remoteUserInputEventData), false);
        return;
    }

#if PLATFORM(IOS_FAMILY)
    if (!m_potentialTapNode) {
        setSelectionRange(frameID, point, granularity, isInteractingWithFocusedElement);
        completionHandler(std::nullopt, false);
        return;
    }

    if (auto selectionChangedHandler = std::exchange(m_selectionChangedHandler, { }))
        selectionChangedHandler();

    m_selectionChangedHandler = [frameID, point, granularity, isInteractingWithFocusedElement, completionHandler = WTF::move(completionHandler), weakThis = WeakPtr { *this }]() mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis) {
            completionHandler(std::nullopt, false);
            return;
        }
        protectedThis->setSelectionRange(frameID, point, granularity, isInteractingWithFocusedElement);
        completionHandler(std::nullopt, false);
    };
#else
#if HAVE(APPKIT_GESTURES_SUPPORT)
    // AppKit begins word and paragraph selections for gesture double clicks on its own. A page keeps a mouse double
    // click from selecting by preventing the default action of its mouse press, so honor the latest synthetic press.
    // Clicks are committed before AppKit begins the selection, so this is the double click's first press (or its
    // second, when it is delivered as a double click).
    if (granularity != TextGranularity::CharacterGranularity) {
        if (m_lastSyntheticMousePressPreventedSelection) {
            // Keep the rest of the gesture from extending a selection that it never made.
            m_initialSelection = std::nullopt;
            completionHandler(std::nullopt, true);
            return;
        }

        // Otherwise, the second press's pending tap would land on the new selection.
        cancelPotentialTap();
    }
#endif
    setSelectionRange(frameID, point, granularity, isInteractingWithFocusedElement);
    completionHandler(std::nullopt, false);
#endif
}

#if ENABLE(TWO_PHASE_CLICKS)

static IntPoint globalPositionForSyntheticMouseEvent(LocalFrame& localRootFrame, FloatPoint pointInLocalRootView)
{
    ASSERT(localRootFrame.isRootFrame());
    RefPtr view = localRootFrame.view();
    if (!view)
        return roundedIntPoint(pointInLocalRootView);
    return roundedIntPoint(view->convertToRootViewAcrossIsolatedFrames(pointInLocalRootView));
}

static void dispatchSyntheticMouseMove(LocalFrame& localFrame, const WebCore::FloatPoint& location, OptionSet<WebEventModifier> modifiers, WebCore::PointerID pointerId, WebCore::MouseEventInputSource inputSource)
{
    auto movementDelta = [&] -> WebCore::DoublePoint {
        if (inputSource != WebCore::MouseEventInputSource::Touch)
            return { };
        auto lastKnownPosition = localFrame.eventHandler().lastKnownMousePosition();
        return WebCore::DoublePoint(location - lastKnownPosition);
    }();
    auto mouseEvent = PlatformMouseEvent(
        roundedIntPoint(location), globalPositionForSyntheticMouseEvent(localFrame, location),
        std::unexpected { MouseButtonState::None }, PlatformEvent::Type::MouseMoved, 0,
        platform(modifiers), MonotonicTime::now(),
        WebCore::ForceAtClick, WebCore::SyntheticClickType::OneFingerTap,
        inputSource,
        pointerId,
        movementDelta
    );
    localFrame.eventHandler().dispatchSyntheticMouseMove(mouseEvent);
}

void WebPage::handleSyntheticClick(std::optional<WebCore::FrameIdentifier> frameID, Node& nodeRespondingToClick, const WebCore::FloatPoint& location, OptionSet<WebEventModifier> modifiers, WebCore::PointerID pointerId)
{
    Ref respondingDocument = nodeRespondingToClick.document();
    m_hasHandledSyntheticClick = true;

    if (!respondingDocument->settings().contentChangeObserverEnabled() || respondingDocument->quirks().shouldIgnoreContentObservationForClick(nodeRespondingToClick)) {
        completeSyntheticClick(frameID, nodeRespondingToClick, location, modifiers, WebCore::SyntheticClickType::OneFingerTap, pointerId);
        return;
    }

    Ref contentChangeObserver = respondingDocument->contentChangeObserver();
    contentChangeObserver->setClickTarget(nodeRespondingToClick);
    auto targetNodeWentFromHiddenToVisible = contentChangeObserver->hiddenTouchTarget() == &nodeRespondingToClick && ContentChangeObserver::isConsideredVisible(nodeRespondingToClick);
    {
        LOG_WITH_STREAM(ContentObservation, stream << "handleSyntheticClick: node(" << &nodeRespondingToClick << ") " << location);
        ContentChangeObserver::MouseMovedScope observingScope(respondingDocument);
        RefPtr localRootFrame = this->localRootFrame(frameID);
        if (!localRootFrame)
            return;
        dispatchSyntheticMouseMove(*localRootFrame, location, modifiers, pointerId, m_potentialTapInputSource);
        protect(localRootFrame->document())->updateStyleIfNeeded();
        respondingDocument->updateStyleIfNeeded();
        if (m_isClosed)
            return;
    }

    if (targetNodeWentFromHiddenToVisible) {
        LOG(ContentObservation, "handleSyntheticClick: target node was hidden and now is visible -> hover.");
        didHandleTapAsHover(nodeRespondingToClick);
        return;
    }

    auto nodeTriggersFastPath = [&](auto& targetNode) {
        RefPtr element = dynamicDowncast<Element>(targetNode);
        if (!element)
            return false;
        if (is<HTMLFormControlElement>(*element))
            return true;
        if (element->document().quirks().shouldIgnoreAriaForFastPathContentObservationCheck())
            return false;
        auto ariaRole = AccessibilityObject::ariaRoleToWebCoreRole(element->getAttribute(HTMLNames::roleAttr));
        return AccessibilityObject::isARIAControl(ariaRole);
    };
    auto targetNodeTriggersFastPath = nodeTriggersFastPath(nodeRespondingToClick);

    auto observedContentChange = contentChangeObserver->observedContentChange();
    auto continueContentObservation = !(observedContentChange == WebCore::ContentChange::Visibility || targetNodeTriggersFastPath);
    if (continueContentObservation) {
        // Wait for callback to didFinishContentChangeObserving() to decide whether to send the click event.
        const Seconds observationDuration = 32_ms;
        contentChangeObserver->startContentObservationForDuration(observationDuration);
        LOG(ContentObservation, "handleSyntheticClick: Can't decide it yet -> wait.");
        m_pendingSyntheticClickNode = nodeRespondingToClick;
        m_pendingSyntheticClickLocation = location;
        m_pendingSyntheticClickModifiers = modifiers;
        m_pendingSyntheticClickPointerId = pointerId;
        return;
    }
    contentChangeObserver->stopContentObservation();
    dispatchDeferredSyntheticClickIfNeeded();
    m_deferredSyntheticClick = [protectedThis = Ref { *this }, targetNode = Ref<Node>(nodeRespondingToClick), location, modifiers, observedContentChange, pointerId, frameID] {
        if (protectedThis->m_isClosed || !protectedThis->corePage())
            return;

        auto shouldStayAtHoverState = observedContentChange == WebCore::ContentChange::Visibility;
        if (shouldStayAtHoverState) {
            // The move event caused new contents to appear. Don't send synthetic click event, but just ensure that the mouse is on the most recent content.
            if (RefPtr localRootFrame = protectedThis->localRootFrame(frameID))
                dispatchSyntheticMouseMove(*localRootFrame, location, modifiers, pointerId, protectedThis->m_potentialTapInputSource);
            LOG(ContentObservation, "handleSyntheticClick: Observed meaningful visible change -> hover.");
            protectedThis->didHandleTapAsHover(targetNode);
            return;
        }
        LOG(ContentObservation, "handleSyntheticClick: calling completeSyntheticClick -> click.");
        protectedThis->completeSyntheticClick(frameID, targetNode, location, modifiers, WebCore::SyntheticClickType::OneFingerTap, pointerId);
    };
    callOnMainRunLoop([protectedThis = Ref { *this }, generation = ++m_deferredSyntheticClickGeneration] {
        if (generation == protectedThis->m_deferredSyntheticClickGeneration)
            protectedThis->dispatchDeferredSyntheticClickIfNeeded();
    });
}

void WebPage::dispatchDeferredSyntheticClickIfNeeded()
{
    if (auto dispatch = std::exchange(m_deferredSyntheticClick, { }))
        dispatch();
}

static RefPtr<RemoteFrame> remoteFrameForTapTarget(LocalFrame* localRootFrame, Node* tapTarget, const FloatPoint& tapLocationInRootView)
{
    RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(tapTarget);
    RefPtr remoteFrame = frameOwner ? dynamicDowncast<RemoteFrame>(frameOwner->contentFrame()) : nullptr;
    if (!remoteFrame || !localRootFrame)
        return nullptr;

    RefPtr view = localRootFrame->view();
    if (!view)
        return nullptr;

    // Like EventHandler::subframeForHitTestResult, only route the tap into the frame if it lands on the frame's
    // content. A tap on the owner element's border or padding is dispatched to the owner element in this frame.
    constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    auto result = localRootFrame->eventHandler().hitTestResultAtPoint(view->windowToContents(roundedIntPoint(tapLocationInRootView)), hitType);
    if (result.innerNode() != frameOwner || !result.isOverWidget())
        return nullptr;

    return remoteFrame;
}

std::optional<WebCore::RemoteUserInputEventData> WebPage::remoteUserInputEventDataForTapTarget(LocalFrame* localRootFrame, Node* tapTarget, const FloatPoint& tapLocationInRootView)
{
    RefPtr remoteFrame = remoteFrameForTapTarget(localRootFrame, tapTarget, tapLocationInRootView);
    if (!remoteFrame)
        return std::nullopt;

    RefPtr localRootView = localRootFrame->view();
    RefPtr remoteFrameView = remoteFrame->view();
    if (!localRootView || !remoteFrameView)
        return std::nullopt;

    RemoteFrameGeometryTransformer transformer(remoteFrameView.releaseNonNull(), localRootView.releaseNonNull(), remoteFrame->frameID());
    return WebCore::RemoteUserInputEventData { remoteFrame->frameID(), transformer.transformToRemoteFrameCoordinates(tapLocationInRootView) };
}

RefPtr<WebCore::SecurityOrigin> WebPage::potentialTapSecurityOrigin(const WebCore::LocalFrame& localRootFrame) const
{
    if (m_potentialTapSecurityOriginRootFrameID != localRootFrame.frameID())
        return nullptr;
    return m_potentialTapSecurityOrigin;
}

Awaitable<std::optional<WebCore::RemoteUserInputEventData>> WebPage::potentialTapAtPosition(std::optional<WebCore::FrameIdentifier> frameID, WebKit::TapIdentifier requestID, WebCore::FloatPoint positionInRootView, bool shouldRequestMagnificationInformation, WebKit::WebEventInputSource inputSource)
{
    m_potentialTapInputSource = platform(inputSource);

    RefPtr localRootFrame = this->localRootFrame(frameID);
    if (localRootFrame)
        m_potentialTapNode = localRootFrame->nodeRespondingToClickEvents(positionInRootView, m_potentialTapLocation, potentialTapSecurityOrigin(*localRootFrame));

    if (auto remoteUserInputEventData = remoteUserInputEventDataForTapTarget(localRootFrame.get(), protect(m_potentialTapNode).get(), m_potentialTapLocation))
        co_return remoteUserInputEventData;

#if PLATFORM(IOS_FAMILY)
    std::optional<FloatPoint> lastTouchLocation;
    if (auto lastTouchLocationInMainFrameRootView = std::exchange(m_lastTouchLocationBeforeTap, { }); lastTouchLocationInMainFrameRootView && localRootFrame) {
        if (RefPtr localRootView = localRootFrame->view())
            lastTouchLocation = localRootView->convertFromRootViewAcrossIsolatedFrames(*lastTouchLocationInMainFrameRootView);
    }

    bool ignorePotentialTap = [&] {
        if (!m_potentialTapNode)
            return false;

        if (!localRootFrame)
            return false;

        if (!lastTouchLocation)
            return false;

        static constexpr auto maxAllowedMovementSquared = 200 * 200;
        if ((positionInRootView - *lastTouchLocation).diagonalLengthSquared() <= maxAllowedMovementSquared)
            return false;

        FloatPoint adjustedLocation;
        RefPtr lastTouchedNode = localRootFrame->nodeRespondingToClickEvents(*lastTouchLocation, adjustedLocation, potentialTapSecurityOrigin(*localRootFrame));
        return lastTouchedNode != m_potentialTapNode;
    }();

    if (ignorePotentialTap) {
        RELEASE_LOG(ViewGestures, "Ignoring potential tap (distance from last touch: %.0f)", (positionInRootView - *lastTouchLocation).diagonalLength());
        m_potentialTapNode = nullptr;
        co_return std::nullopt;
    }

    m_wasShowingInputViewForFocusedElementDuringLastPotentialTap = m_isShowingInputViewForFocusedElement;

    RefPtr viewGestureGeometryCollector = m_viewGestureGeometryCollector;

    if (shouldRequestMagnificationInformation && m_potentialTapNode && viewGestureGeometryCollector) {
        FloatPoint origin = positionInRootView;
        FloatRect absoluteBoundingRect;
        bool fitEntireRect;
        double viewportMinimumScale;
        double viewportMaximumScale;

        viewGestureGeometryCollector->computeZoomInformationForNode(*protect(m_potentialTapNode), origin, absoluteBoundingRect, fitEntireRect, viewportMinimumScale, viewportMaximumScale);

        bool nodeIsRootLevel = is<WebCore::Document>(*m_potentialTapNode) || is<WebCore::HTMLBodyElement>(*m_potentialTapNode);
        bool nodeIsPluginElement = is<WebCore::HTMLPlugInElement>(*m_potentialTapNode);
        send(Messages::WebPageProxy::HandleSmartMagnificationInformationForPotentialTap(requestID, absoluteBoundingRect, fitEntireRect, viewportMinimumScale, viewportMaximumScale, nodeIsRootLevel, nodeIsPluginElement));
    }
#endif // PLATFORM(IOS_FAMILY)

    sendTapHighlightForNodeIfNecessary(requestID, protect(m_potentialTapNode).get(), positionInRootView);

#if PLATFORM(IOS_FAMILY)
    if (RefPtr potentialTapNode = m_potentialTapNode; potentialTapNode && !potentialTapNode->allowsDoubleTapGesture())
        send(Messages::WebPageProxy::DisableDoubleTapGesturesDuringTapIfNecessary(requestID));
#endif

    co_return std::nullopt;
}

Awaitable<std::optional<WebCore::FrameIdentifier>> WebPage::commitPotentialTap(std::optional<WebCore::FrameIdentifier> frameID, OptionSet<WebEventModifier> modifiers, TransactionID lastLayerTreeTransactionId, WebCore::PointerID pointerId, CompletesDoubleClick completesDoubleClick)
{
    if (RefPtr remoteFrame = remoteFrameForTapTarget(this->localRootFrame(frameID).get(), protect(m_potentialTapNode).get(), m_potentialTapLocation)) {
        if (auto selectionChangedHandler = std::exchange(m_selectionChangedHandler, { }))
            selectionChangedHandler();
        clearPotentialTap();
        co_return remoteFrame->frameID();
    }

#if ENABLE(TWO_PHASE_CLICKS)
    auto invalidTargetForSingleClick = !m_potentialTapNode;
    if (!invalidTargetForSingleClick) {
        bool targetRenders = m_potentialTapNode->renderer();
        if (RefPtr element = dynamicDowncast<Element>(m_potentialTapNode); element && !targetRenders)
            targetRenders = element->renderOrDisplayContentsStyle();
        if (RefPtr shadowRoot = dynamicDowncast<ShadowRoot>(m_potentialTapNode); shadowRoot && !targetRenders)
            targetRenders = protect(shadowRoot->host())->renderOrDisplayContentsStyle();
        invalidTargetForSingleClick = !targetRenders && !is<HTMLAreaElement>(m_potentialTapNode);
    }

    RefPtr localRootFrame = this->localRootFrame(frameID);

    auto reportFailedTap = [&] {
        if (localRootFrame) {
            if (RefPtr focusedFrame = m_page->focusController().focusedFrame(); focusedFrame && focusedFrame->frameType() == WebCore::Frame::FrameType::Remote) {
                protect(m_page->focusController())->setFocusedFrame(localRootFrame.get());
                if (m_isClosed)
                    return;
            }
        }
#if HAVE(APPKIT_GESTURES_SUPPORT)
        if (localRootFrame) {
            protect(m_page->focusController())->setFocusedElement(nullptr, localRootFrame.get(), { .trigger = FocusTrigger::Click });

            // Clearing the focused element can run script that closes the page.
            if (m_isClosed)
                return;
        }
#endif // HAVE(APPKIT_GESTURES_SUPPORT)
        commitPotentialTapFailed(localRootFrame.get());
    };

    if (invalidTargetForSingleClick) {
#if PLATFORM(IOS_FAMILY)
        if (localRootFrame) {
            constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
            auto roundedPoint = IntPoint { m_potentialTapLocation };
            auto result = localRootFrame->eventHandler().hitTestResultAtPoint(roundedPoint, hitType);
            localRootFrame->eventHandler().setLastTouchedNode(protect(result.innerNode()));
        }
#endif

        reportFailedTap();
        co_return std::nullopt;
    }

#if PLATFORM(IOS_FAMILY)
    if (localRootFrame)
        localRootFrame->eventHandler().setLastTouchedNode(nullptr);
#endif

    FloatPoint adjustedPoint;
    RefPtr nodeRespondingToClick = localRootFrame ? localRootFrame->nodeRespondingToClickEvents(m_potentialTapLocation, adjustedPoint, potentialTapSecurityOrigin(*localRootFrame)) : nullptr;
    RefPtr frameRespondingToClick = nodeRespondingToClick ? nodeRespondingToClick->document().frame() : nullptr;

    if (!frameRespondingToClick) {
        reportFailedTap();
        co_return std::nullopt;
    }

    auto firstTransactionID = WebFrame::fromCoreFrame(*frameRespondingToClick)->firstLayerTreeTransactionIDAfterDidCommitLoad();
    if (firstTransactionID
        && lastLayerTreeTransactionId.processIdentifier() == firstTransactionID->processIdentifier()
        && lastLayerTreeTransactionId.lessThanSameProcess(*firstTransactionID)) {
        commitPotentialTapFailed(localRootFrame.get());
        co_return std::nullopt;
    }

    auto respondsToDoubleClick = [&] {
        FloatPoint adjustedDoubleClickPoint;
        return localRootFrame->nodeRespondingToDoubleClickEvent(m_potentialTapLocation, adjustedDoubleClickPoint) || localRootFrame->windowWithDoubleClickEventListener();
    };

    bool syntheticClickMayBeHandledAsDoubleClick = m_potentialTapInputSource == WebCore::MouseEventInputSource::Touch;

    if (m_potentialTapNode != nodeRespondingToClick)
        commitPotentialTapFailed(localRootFrame.get());
    else if (completesDoubleClick == CompletesDoubleClick::Yes && syntheticClickMayBeHandledAsDoubleClick && respondsToDoubleClick()) {
        dispatchDeferredSyntheticClickIfNeeded();
        completeSyntheticClick(frameID, *nodeRespondingToClick, adjustedPoint, modifiers, WebCore::SyntheticClickType::OneFingerTap, pointerId, 2);
    } else
        handleSyntheticClick(frameID, *nodeRespondingToClick, adjustedPoint, modifiers, pointerId);
#endif // ENABLE(TWO_PHASE_CLICKS)

    clearPotentialTap();

    co_return std::nullopt;
}

void WebPage::clearPotentialTap()
{
    m_potentialTapNode = nullptr;
    m_potentialTapLocation = FloatPoint();
    m_potentialTapSecurityOrigin = nullptr;
    m_potentialTapSecurityOriginRootFrameID = std::nullopt;
}

#if ENABLE(CONTENT_CHANGE_OBSERVER)
static void notifyContentChangeObserversOfCancelledPotentialTap(Page& page)
{
    for (Ref rootFrame : copyToVectorOf<Ref<LocalFrame>>(page.rootFrames()))
        ContentChangeObserver::didCancelPotentialTap(rootFrame);
}
#endif

void WebPage::cancelPotentialTapInFrame(WebFrame& frame)
{
    if (auto selectionChangedHandler = std::exchange(m_selectionChangedHandler, { }))
        selectionChangedHandler();

    if (m_potentialTapNode) {
        RefPtr potentialTapFrame = m_potentialTapNode->document().frame();
        if (potentialTapFrame && !potentialTapFrame->tree().isDescendantOf(protect(frame.coreLocalFrame())))
            return;
    }

    clearPotentialTap();
}

void WebPage::cancelPotentialTap()
{
#if ENABLE(CONTENT_CHANGE_OBSERVER)
    notifyContentChangeObserversOfCancelledPotentialTap(protect(*m_page));
#endif

    if (auto selectionChangedHandler = std::exchange(m_selectionChangedHandler, { }))
        selectionChangedHandler();
    clearPotentialTap();

#if HAVE(APPKIT_GESTURES_SUPPORT)
    dispatchDeferredSyntheticClickIfNeeded();
#endif
}

#if HAVE(APPKIT_GESTURES_SUPPORT)
static bool coversMostOfTheViewport(const Element& element, const IntRect& boundsInRootView)
{
    RefPtr frame = element.document().frame();
    if (!frame)
        return true;

    RefPtr rootView = frame->rootFrame().view();
    if (!rootView)
        return true;

    auto visibleRect = rootView->contentsToRootView(rootView->visibleContentRect());
    auto overlap = intersection(boundsInRootView, visibleRect);
    uint64_t overlapArea = static_cast<uint64_t>(overlap.width()) * overlap.height();
    uint64_t visibleArea = static_cast<uint64_t>(visibleRect.width()) * visibleRect.height();
    return overlapArea * 2 > visibleArea;
}

// A pan over a scroller should scroll it, even inside the tracked element.
static bool hasUserScrollableBoxBetween(const Node& hitNode, const Element& outermostElement)
{
    RefPtr<const Element> current = dynamicDowncast<Element>(hitNode);
    if (!current)
        current = hitNode.parentElementInComposedTree();
    for (; current; current = current->parentElementInComposedTree()) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(current->renderer()); box && box->hasScrollableOverflow())
            return true;
        if (current == &outermostElement)
            break;
    }
    return false;
}
#endif

void WebPage::didHandleTapAsHover(Node& nodeRespondingToClick)
{
#if HAVE(APPKIT_GESTURES_SUPPORT)
    m_lastSyntheticMousePressPreventedSelection = false;
    RefPtr element = dynamicDowncast<Element>(nodeRespondingToClick);
    if (!element)
        element = nodeRespondingToClick.parentElement();
    Ref document = nodeRespondingToClick.document();
    if (element == document->documentElement() || element == document->bodyOrFrameset())
        element = nullptr;
    std::optional<IntRect> boundsInMainFrameView;
    if (element) {
        if (coversMostOfTheViewport(*element, element->boundingBoxInRootViewCoordinates())) {
            WEBPAGE_RELEASE_LOG(ViewGestures, "didHandleTapAsHover: not tracking the element whose click was handled as hover because it covers most of the viewport");
            element = nullptr;
        } else {
            WEBPAGE_RELEASE_LOG(ViewGestures, "didHandleTapAsHover: tracking the element whose click was handled as hover");
            boundsInMainFrameView = element->boundingBoxInMainFrameViewCoordinates();
        }
    }
    m_elementHoverActivatedByClick = element.get();
    send(Messages::WebPageProxy::SetHoverActivatedByClickBounds(boundsInMainFrameView));
#else
    UNUSED_PARAM(nodeRespondingToClick);
#endif
    invokePendingSyntheticClickCallback(SyntheticClickResult::Hover);
    send(Messages::WebPageProxy::DidHandleTapAsHover());
}

#if HAVE(APPKIT_GESTURES_SUPPORT)
bool WebPage::isHoverActivatedByClick(const Node& hitNode, const IntPoint& locationInRootView) const
{
    RefPtr element = m_elementHoverActivatedByClick;
    if (!element || !element->isConnected() || !element->renderer() || &element->document() != &hitNode.document())
        return false;

    if (element->isShadowIncludingInclusiveAncestorOf(hitNode))
        return !hasUserScrollableBoxBetween(hitNode, *element);

    auto elementBounds = element->boundingBoxInRootViewCoordinates();
    if (!elementBounds.contains(locationInRootView))
        return false;

    Vector<Ref<const Element>> elementAncestors;
    for (RefPtr ancestor = element->parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree())
        elementAncestors.append(*ancestor);

    RefPtr<const Element> branchRoot;
    RefPtr<const Element> current = dynamicDowncast<Element>(hitNode);
    if (!current)
        current = hitNode.parentElementInComposedTree();
    for (; current; current = current->parentElementInComposedTree()) {
        if (elementAncestors.containsIf([&](auto& ancestor) { return ancestor.ptr() == current.get(); }))
            break;
        branchRoot = current;
    }
    if (!branchRoot || hasUserScrollableBoxBetween(hitNode, *branchRoot))
        return false;

    auto branchBounds = branchRoot->boundingBoxInRootViewCoordinates();
    if (branchBounds.isEmpty())
        return false;

    auto overlap = intersection(branchBounds, elementBounds);
    uint64_t overlapArea = static_cast<uint64_t>(overlap.width()) * overlap.height();
    uint64_t branchArea = static_cast<uint64_t>(branchBounds.width()) * branchBounds.height();
    return overlapArea * 4 >= branchArea * 3;
}
#endif

void WebPage::sendTapHighlightForNodeIfNecessary(WebKit::TapIdentifier requestID, Node* node, FloatPoint point)
{
#if ENABLE(TWO_PHASE_CLICKS)
    if (!node)
        return;

    if (RefPtr localMainFrame = m_page->localMainFrame()) {
        if (m_page->isEditable() && node == protect(localMainFrame->document())->body())
            return;
    }

    if (RefPtr element = dynamicDowncast<Element>(*node)) {
        if (RefPtr frame = element->document().frame())
            frame->loader().prefetchDNSIfNeeded(element->absoluteLinkURL());
    }

#if PLATFORM(MAC)
    // FIXME: The UI process only knows the focused element's input type, not which element
    // it is, so it can't skip highlighting the focused element like on iOS. We can move this
    // to the UI process once ElementDidFocus is brought to macOS.
    if (node == m_focusedElement)
        return;
#endif

    RefPtr updatedNode = node;
    if (RefPtr area = dynamicDowncast<HTMLAreaElement>(*node)) {
        updatedNode = area->imageElement();
        if (!updatedNode)
            return;
    }

    // Pages often stack an invisible form control over a label to make the whole label clickable.
    // Highlight the label the user sees instead of the control.
    if (RefPtr control = dynamicDowncast<HTMLElement>(*updatedNode); control && control->isLabelable() && isTransparentOrFullyClipped(*control)) {
        if (RefPtr labels = control->labels()) {
            for (unsigned i = 0; i < labels->length(); ++i) {
                RefPtr label = labels->item(i);
                if (label->renderer() && !isTransparentOrFullyClipped(*label)) {
                    updatedNode = WTF::move(label);
                    break;
                }
            }
        }
    }

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = pluginViewForFrame(protect(updatedNode->document().frame()))) {
        if (auto rect = pluginView->highlightRectForTapAtPoint(point)) {
#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
            auto highlightColor = RenderTheme::singleton().platformTapHighlightColor();
#else
            auto highlightColor = Color::transparentBlack;
#endif
            auto highlightQuads = Vector { FloatQuad { WTF::move(*rect) } };
            send(Messages::WebPageProxy::DidGetTapHighlightGeometries(requestID, WTF::move(highlightColor), WTF::move(highlightQuads), { }, true));
            return;
        }
    }
#endif // ENABLE(PDF_PLUGIN)

    Vector<FloatQuad> quads;
    if (CheckedPtr renderer = updatedNode->renderer()) {
        renderer->absoluteQuads(quads);
#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
        auto highlightColor = WebCore::tapHighlightColor(*renderer);
#else
        auto highlightColor = Color::transparentBlack;
#endif
        if (RefPtr view = updatedNode->document().frame()->view()) {
            for (auto& quad : borrow(quads))
                quad = view->contentsToMainFrameView(quad);
        }

        CornerRadii cornerRadii;
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(*renderer))
            cornerRadii = renderBox->borderRadii();

        RefPtr element = dynamicDowncast<Element>(*updatedNode);
        bool nodeHasBuiltInClickHandling = element && (is<HTMLFormControlElement>(*element) || is<HTMLAnchorElement>(*element) || is<HTMLLabelElement>(*element) || is<HTMLSummaryElement>(*element) || element->isLink());
        send(Messages::WebPageProxy::DidGetTapHighlightGeometries(requestID, highlightColor, quads, WTF::move(cornerRadii), nodeHasBuiltInClickHandling));
    }
#else
    UNUSED_PARAM(requestID);
    UNUSED_PARAM(node);
    UNUSED_PARAM(point);
#endif
}

#if ENABLE(CONTENT_CHANGE_OBSERVER)
void WebPage::didFinishContentChangeObserving(WebCore::FrameIdentifier frameID, WebCore::ContentChange observedContentChange)
{
    LOG_WITH_STREAM(ContentObservation, stream << "didFinishContentChangeObserving: pending target node(" << m_pendingSyntheticClickNode << ")");
    if (!m_pendingSyntheticClickNode)
        return;
    callOnMainRunLoop([
        protectedThis = Ref { *this },
        targetNode = Ref<Node>(*m_pendingSyntheticClickNode),
        originalDocument = WeakPtr<Document, WeakPtrImplWithEventTargetData> { m_pendingSyntheticClickNode->document() },
        observedContentChange,
        location = m_pendingSyntheticClickLocation,
        modifiers = m_pendingSyntheticClickModifiers,
        pointerId = m_pendingSyntheticClickPointerId,
        inputSource = m_potentialTapInputSource,
        frameID
    ] {
        if (protectedThis->m_isClosed || !protectedThis->corePage())
            return;
        if (!originalDocument || &targetNode->document() != originalDocument)
            return;

        // Only dispatch the click if the document didn't get changed by any timers started by the move event.
        if (observedContentChange == WebCore::ContentChange::None) {
            LOG(ContentObservation, "No change was observed -> click.");
            protectedThis->completeSyntheticClick(frameID, targetNode, location, modifiers, WebCore::SyntheticClickType::OneFingerTap, pointerId);
            return;
        }
        // Ensure that the mouse is on the most recent content.
        LOG(ContentObservation, "Observed meaningful visible change -> hover.");
        if (RefPtr localRootFrame = protectedThis->localRootFrame(frameID))
            dispatchSyntheticMouseMove(*localRootFrame, location, modifiers, pointerId, inputSource);

        protectedThis->didHandleTapAsHover(targetNode);
    });
    m_pendingSyntheticClickNode = nullptr;
    m_pendingSyntheticClickLocation = { };
    m_pendingSyntheticClickModifiers = { };
    m_pendingSyntheticClickPointerId = 0;
}
#endif // ENABLE(CONTENT_CHANGE_OBSERVER)

void WebPage::invokePendingSyntheticClickCallback(SyntheticClickResult result)
{
    if (auto callback = std::exchange(m_pendingSyntheticClickCallback, { }))
        callback(result);
}

void WebPage::commitPotentialTapFailed(LocalFrame* localRootFrame)
{
#if HAVE(APPKIT_GESTURES_SUPPORT)
    m_lastSyntheticMousePressPreventedSelection = false;
#endif

    if (auto selectionChangedHandler = std::exchange(m_selectionChangedHandler, { }))
        selectionChangedHandler();

#if ENABLE(CONTENT_CHANGE_OBSERVER)
    notifyContentChangeObserversOfCancelledPotentialTap(protect(*m_page));
#endif
#if PLATFORM(IOS_FAMILY)
    clearSelectionAfterTapIfNeeded();
#endif
    invokePendingSyntheticClickCallback(SyntheticClickResult::Failed);

    send(Messages::WebPageProxy::CommitPotentialTapFailed());
    sendDidNotHandleTapAsClick(localRootFrame, m_potentialTapLocation);
}

void WebPage::sendDidNotHandleTapAsClick(LocalFrame* localRootFrame, FloatPoint pointInLocalRootView)
{
    RefPtr localRootView = localRootFrame ? localRootFrame->view() : nullptr;
    auto pointInMainFrameView = localRootView ? localRootView->convertToRootViewAcrossIsolatedFrames(pointInLocalRootView) : pointInLocalRootView;
    send(Messages::WebPageProxy::DidNotHandleTapAsClick(roundedIntPoint(pointInMainFrameView)));
}

void WebPage::completeSyntheticClick(std::optional<WebCore::FrameIdentifier> frameID, Node& nodeRespondingToClick, const WebCore::FloatPoint& location, OptionSet<WebEventModifier> modifiers, SyntheticClickType syntheticClickType, WebCore::PointerID pointerId, int clickCount)
{
    SetForScope completeSyntheticClickScope { m_completingSyntheticClick, true };
    IntPoint roundedAdjustedPoint = roundedIntPoint(location);

#if HAVE(APPKIT_GESTURES_SUPPORT)
    if (m_elementHoverActivatedByClick && !isHoverActivatedByClick(nodeRespondingToClick, roundedAdjustedPoint)) {
        WEBPAGE_RELEASE_LOG(ViewGestures, "completeSyntheticClick: no longer tracking the element whose click was handled as hover");
        m_elementHoverActivatedByClick = nullptr;
        send(Messages::WebPageProxy::SetHoverActivatedByClickBounds(std::nullopt));
    }
#endif

    // FIXME: Make this function take a root frame's ID instead of taking a frame ID of a non-root frame and replacing it with the root frame.
    auto rootFrameID = frameID;
    if (RefPtr webFrame = WebProcess::singleton().webFrame(frameID)) {
        if (RefPtr frame = webFrame->coreLocalFrame(); frame && !frame->isRootFrame())
            rootFrameID = WebFrame::fromCoreFrame(protect(frame->rootFrame()))->frameID();
    }

    RefPtr localRootFrame = this->localRootFrame(rootFrameID);
    if (!localRootFrame) {
        invokePendingSyntheticClickCallback(SyntheticClickResult::PageInvalid);
        return;
    }

    RefPtr oldFocusedFrame = m_page->focusController().localFocusedFrame();
    RefPtr<Element> oldFocusedElement = oldFocusedFrame ? oldFocusedFrame->document()->focusedElement() : nullptr;

    SetForScope userIsInteractingChange { m_userIsInteracting, true };

#if PLATFORM(IOS_FAMILY)
    m_lastInteractionLocation = roundedAdjustedPoint;
#endif

    // FIXME: Pass caps lock state.
    auto platformModifiers = platform(modifiers);
    auto globalPoint = globalPositionForSyntheticMouseEvent(*localRootFrame, location);

#if HAVE(APPKIT_GESTURES_SUPPORT)
    RefPtr<HTMLImageElement> imageThatMayZoomInPlace;
    Vector<String> imageZoomStateBeforeClick;
    if (!m_elementHoverActivatedByClick) {
        imageThatMayZoomInPlace = imageThatMayZoomInPlaceAtPointInRootView(*localRootFrame, roundedAdjustedPoint);
        if (imageThatMayZoomInPlace)
            imageZoomStateBeforeClick = zoomStateForImage(*imageThatMayZoomInPlace);
    }
#endif

    auto pressEvent = PlatformMouseEvent { roundedAdjustedPoint, globalPoint, MouseButton::Left, PlatformEvent::Type::MousePressed, clickCount, platformModifiers, MonotonicTime::now(), WebCore::ForceAtClick, syntheticClickType, m_potentialTapInputSource, pointerId };

    // FIXME: <https://webkit.org/b/314881> For input sources where pointer events may not have already been
    // dispatched upstream by other compat paths, the pointer events that are dispatched in response to this
    // synthetic click will not carry the correct `buttons` value, so we account for that here.
    bool becomesPointerEvents = m_potentialTapInputSource == WebCore::MouseEventInputSource::Touch;
    if (becomesPointerEvents)
        pressEvent.setButtons(1);
    bool handledPress = localRootFrame->eventHandler().handleMousePressEvent(pressEvent).wasHandled();
    if (m_isClosed)
        return;

#if HAVE(APPKIT_GESTURES_SUPPORT)
    RefPtr frameRespondingToClick = nodeRespondingToClick.document().frame();
    m_lastSyntheticMousePressPreventedSelection = frameRespondingToClick && !frameRespondingToClick->eventHandler().mouseDownMayStartSelect();
#endif

    if (auto selectionChangedHandler = std::exchange(m_selectionChangedHandler, { }))
        selectionChangedHandler();
#if PLATFORM(IOS_FAMILY)
    else if (!handledPress)
        clearSelectionAfterTapIfNeeded();
#endif

    auto releaseEvent = PlatformMouseEvent { roundedAdjustedPoint, globalPoint, MouseButton::Left, PlatformEvent::Type::MouseReleased, clickCount, platformModifiers, MonotonicTime::now(), 0.0, syntheticClickType, m_potentialTapInputSource, pointerId };
    bool handledRelease = localRootFrame->eventHandler().handleMouseReleaseEvent(releaseEvent).wasHandled();
    if (m_isClosed)
        return;

#if HAVE(APPKIT_GESTURES_SUPPORT)
    if (imageThatMayZoomInPlace && imageThatMayZoomInPlace->isConnected()) {
        RefPtr hitNode = hitNodeAtPointInRootView(*localRootFrame, roundedAdjustedPoint);
        bool clickChangedImage = hitNode.get() != imageThatMayZoomInPlace.get() || zoomStateForImage(*imageThatMayZoomInPlace) != imageZoomStateBeforeClick;
        if (hitNode && clickChangedImage) {
            m_elementHoverActivatedByClick = imageThatMayZoomInPlace.get();
            if (!coversMostOfTheViewport(*imageThatMayZoomInPlace, imageThatMayZoomInPlace->boundingBoxInRootViewCoordinates()) && isHoverActivatedByClick(*hitNode, roundedAdjustedPoint)) {
                WEBPAGE_RELEASE_LOG(ViewGestures, "completeSyntheticClick: tracking an image that stayed under the click location after the click");
                send(Messages::WebPageProxy::SetHoverActivatedByClickBounds(imageThatMayZoomInPlace->boundingBoxInMainFrameViewCoordinates()));
            } else
                m_elementHoverActivatedByClick = nullptr;
        }
    }
#endif

    RefPtr newFocusedFrame = m_page->focusController().localFocusedFrame();
    RefPtr<Element> newFocusedElement = newFocusedFrame ? newFocusedFrame->document()->focusedElement() : nullptr;

    if (nodeRespondingToClick.document().settings().contentChangeObserverEnabled()) {
        Ref document = nodeRespondingToClick.document();
        // Dispatch mouseOut to dismiss tooltip content when tapping on the control bar buttons (cc, settings).
        RefPtr mediaElement = dynamicDowncast<HTMLMediaElement>(nodeRespondingToClick);
        bool isShowingNativeMediaControls = mediaElement && (mediaElement->controls() || mediaElement->shouldForceControlsDisplay());
        if (document->quirks().needsYouTubeMouseOutQuirk() && !isShowingNativeMediaControls) {
            if (RefPtr frame = document->frame()) {
                PlatformMouseEvent event { roundedAdjustedPoint, globalPoint, MouseButton::Left, PlatformEvent::Type::NoType, 0, platformModifiers, MonotonicTime::now(), 0, WebCore::SyntheticClickType::NoTap, m_potentialTapInputSource, pointerId };
                RefPtr<Element> newHoveredNode;
                if (!nodeRespondingToClick.isConnected())
                    frame->eventHandler().dispatchSyntheticMouseMove(event);
                else
                    newHoveredNode = nodeRespondingToClick.parentElementInComposedTree();
                frame->eventHandler().dispatchSyntheticMouseOut(event, newHoveredNode.get());
            }
        }
    }

    if (m_isClosed)
        return;

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(nodeRespondingToClick)) {
        if (RefPtr pluginWidget = downcast<PluginView>(pluginElement->pluginWidget())) {
            pluginWidget->handleSyntheticClick(WTF::move(pressEvent));
            pluginWidget->handleSyntheticClick(WTF::move(releaseEvent));
        }
    }
#endif

    invokePendingSyntheticClickCallback(SyntheticClickResult::Click);

    if ((!handledPress && !handledRelease) || !nodeRespondingToClick.isElementNode())
        sendDidNotHandleTapAsClick(localRootFrame.get(), location);

#if PLATFORM(IOS_FAMILY)
    flushPendingFocusedElementUpdateIfNeeded();
#endif
    send(Messages::WebPageProxy::DidCompleteSyntheticClick());

#if PLATFORM(IOS_FAMILY)
    scheduleLayoutViewportHeightExpansionUpdate();
#endif
}

Awaitable<std::optional<WebCore::RemoteUserInputEventData>> WebPage::handleDoubleTapForDoubleClickAtPoint(std::optional<WebCore::FrameIdentifier> frameID, WebCore::IntPoint point, OptionSet<WebEventModifier> modifiers, TransactionID lastLayerTreeTransactionId, WebEventInputSource inputSource, WebMouseEventSyntheticClickType webSyntheticClickType)
{
    if (frameID && !WebProcess::singleton().webFrame(*frameID))
        co_return std::nullopt;

    RefPtr localRoot = localRootFrame(frameID);
    RefPtr localRootView = localRoot ? localRoot->view() : nullptr;
    if (!localRootView)
        co_return std::nullopt;

    if (localRoot->tree().hasRemoteFrameDescendant()) {
        static constexpr OptionSet hitTestRequestTypes { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::AllowFrameScrollbars, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
        auto hitTestResult = localRoot->eventHandler().hitTestResultAtPoint(localRootView->rootViewToContents(point), hitTestRequestTypes);
        if (auto remoteUserInputEventData = remoteUserInputEventDataForHitTestResult(hitTestResult, *localRootView, point))
            co_return remoteUserInputEventData;
    }

    FloatPoint adjustedPoint;
    RefPtr nodeRespondingToDoubleClick = localRoot->nodeRespondingToDoubleClickEvent(point, adjustedPoint);
    RefPtr windowListeningToDoubleClickEvents = localRoot->windowWithDoubleClickEventListener();

    if (!nodeRespondingToDoubleClick && !windowListeningToDoubleClickEvents)
        co_return std::nullopt;

    RefPtr<LocalFrame> frameRespondingToDoubleClick;
    if (nodeRespondingToDoubleClick)
        frameRespondingToDoubleClick = nodeRespondingToDoubleClick->document().frame();
    else if (windowListeningToDoubleClickEvents) {
        RefPtr document = windowListeningToDoubleClickEvents->documentIfLocal();
        frameRespondingToDoubleClick = document ? document->frame() : nullptr;
    }

    if (!frameRespondingToDoubleClick)
        co_return std::nullopt;

    auto firstTransactionID = WebFrame::fromCoreFrame(*frameRespondingToDoubleClick)->firstLayerTreeTransactionIDAfterDidCommitLoad();
    if (!firstTransactionID)
        co_return std::nullopt;
    if (lastLayerTreeTransactionId.processIdentifier() == firstTransactionID->processIdentifier()
        && lastLayerTreeTransactionId.lessThanSameProcess(*firstTransactionID))
        co_return std::nullopt;

    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    auto platformModifiers = platform(modifiers);
    auto platformInputSource = platform(inputSource);
    auto syntheticClickType = coreSyntheticClickType(webSyntheticClickType);
    auto roundedAdjustedPoint = roundedIntPoint(adjustedPoint);
    auto globalPoint = globalPositionForSyntheticMouseEvent(*localRoot, adjustedPoint);

    bool becomesPointerEvents = platformInputSource == WebCore::MouseEventInputSource::Touch;
    auto pressEvent = PlatformMouseEvent { roundedAdjustedPoint, globalPoint, MouseButton::Left, PlatformEvent::Type::MousePressed, 2, platformModifiers, MonotonicTime::now(), becomesPointerEvents ? WebCore::ForceAtClick : 0.0, syntheticClickType, platformInputSource };
    if (becomesPointerEvents)
        pressEvent.setButtons(1);

    frameRespondingToDoubleClick->eventHandler().handleMousePressEvent(pressEvent);
    if (m_isClosed)
        co_return std::nullopt;
    frameRespondingToDoubleClick->eventHandler().handleMouseReleaseEvent(PlatformMouseEvent(roundedAdjustedPoint, globalPoint, MouseButton::Left, PlatformEvent::Type::MouseReleased, 2, platformModifiers, MonotonicTime::now(), 0, syntheticClickType, platformInputSource));

    co_return std::nullopt;
}

#endif // ENABLE(TWO_PHASE_CLICKS)

#if ENABLE(UI_SIDE_COMPOSITING)

void WebPage::platformDidScalePage()
{
    // UI_SIDE_COMPOSITING is compiled in on macOS, but the drawing area is only a RemoteLayerTreeDrawingArea when
    // it's also enabled at runtime. There are no layer tree transactions otherwise.
    // This is NODELETE, so hold the drawing area with a raw pointer; nothing here can drop its last reference.
    auto* remoteLayerTreeDrawingArea = dynamicDowncast<RemoteLayerTreeDrawingArea>(m_drawingArea.get());
    if (!remoteLayerTreeDrawingArea)
        return;

    m_internals->lastLayerTreeTransactionIdAndPageScaleBeforeScalingPage = { { remoteLayerTreeDrawingArea->lastCommittedTransactionID(), m_lastTransactionPageScaleFactor } };
}

static inline FloatRect adjustExposedRectForNewScale(const FloatRect& exposedRect, double exposedRectScale, double newScale)
{
    if (exposedRectScale == newScale)
        return exposedRect;

    float horizontalChange = exposedRect.width() * exposedRectScale / newScale - exposedRect.width();
    float verticalChange = exposedRect.height() * exposedRectScale / newScale - exposedRect.height();

    auto adjustedRect = exposedRect;
    adjustedRect.inflate({ horizontalChange / 2, verticalChange / 2 });
    return adjustedRect;
}

// Bounds for clamping a scale from the UI process. iOS takes these from the meta viewport; macOS has no viewport,
// so they match ViewGestureController's magnification limits.
double WebPage::minimumPageScaleFactorForUIProcessScale() const
{
#if ENABLE(META_VIEWPORT)
    return m_viewportConfiguration.minimumScale();
#else
    return 1;
#endif
}

double WebPage::maximumPageScaleFactorForUIProcessScale() const
{
#if ENABLE(META_VIEWPORT)
    return m_viewportConfiguration.maximumScale();
#else
    return 3;
#endif
}

static inline void adjustVelocityDataForBoundedScale(VelocityData& velocityData, double exposedRectScale, double minimumScale, double maximumScale)
{
    if (velocityData.scaleChangeRate) {
        velocityData.horizontalVelocity = 0;
        velocityData.verticalVelocity = 0;
    }

    if (exposedRectScale >= maximumScale || exposedRectScale <= minimumScale || scalesAreEssentiallyEqual(exposedRectScale, minimumScale) || scalesAreEssentiallyEqual(exposedRectScale, maximumScale))
        velocityData.scaleChangeRate = 0;
}

std::optional<float> WebPage::scaleFromUIProcess(const VisibleContentRectUpdateInfo& visibleContentRectUpdateInfo) const
{
    auto transactionIDForLastScaleFromUIProcess = visibleContentRectUpdateInfo.lastLayerTreeTransactionID();
    if (m_internals->lastTransactionIDWithScaleChange && m_internals->lastTransactionIDWithScaleChange->greaterThanSameProcess(transactionIDForLastScaleFromUIProcess))
        return std::nullopt;

    float scaleFromUIProcess = visibleContentRectUpdateInfo.scale();
    float currentScale = m_page->pageScaleFactor();

    double scaleNoiseThreshold = 0.005;
    if (!m_isInStableState && std::abs(scaleFromUIProcess - currentScale) < scaleNoiseThreshold) {
        // Tiny changes of scale during interactive zoom cause content to jump by one pixel, creating
        // visual noise. We filter those useless updates.
        scaleFromUIProcess = currentScale;
    }

    double minimumScale = minimumPageScaleFactorForUIProcessScale();
    double maximumScale = maximumPageScaleFactorForUIProcessScale();

#if PLATFORM(MAC)
    if (m_page->delegatesScaling()) {
        // Every update from the UI process carries the scale it is currently showing, even when only scrolling.
        // That scale may be outside the clamp range below, for example when a link preview shrinks the page to fit.
        // Clamping an unchanged scale would undo it, so only clamp a scale that actually changes.
        if (scaleFromUIProcess == currentScale)
            return std::nullopt;

        // The scale from the UI process includes the view scale, but the clamp range is in page scale.
        minimumScale *= viewScaleFactor();
        maximumScale *= viewScaleFactor();
    }
#endif

    scaleFromUIProcess = std::min<float>(maximumScale, std::max<float>(minimumScale, scaleFromUIProcess));
    if (scalesAreEssentiallyEqual(currentScale, scaleFromUIProcess)) {
        // The epsilon filter is what we want mid-gesture, but not at the hand-off, where dropping the final
        // scale would leave the visual transform and the tile rasterization permanently disagreeing.
#if PLATFORM(MAC)
        bool mustReconcileForDelegatedScaling = m_isInStableState && m_page->delegatesScaling() && currentScale != scaleFromUIProcess;
#else
        bool mustReconcileForDelegatedScaling = false;
#endif
        if (!mustReconcileForDelegatedScaling)
            return std::nullopt;
    }

    // The UI process terminates us for an invalid scale, which the clamp above does not rule out.
    if (!isValidScaleFactor(scaleFromUIProcess)) [[unlikely]] {
        WEBPAGE_RELEASE_LOG_ERROR(ViewState, "scaleFromUIProcess: ignoring out-of-range scale factor %f (clamp range [%f, %f])", scaleFromUIProcess, minimumScale, maximumScale);
        return std::nullopt;
    }

    return scaleFromUIProcess;
}

static bool selectionIsInsideFixedPositionContainer(LocalFrame& frame)
{
    auto& selection = frame.selection().selection();
    if (selection.isNone())
        return false;

    bool isInsideFixedPosition = false;
    if (selection.isCaret()) {
        protect(frame.selection())->absoluteCaretBounds(&isInsideFixedPosition);
        return isInsideFixedPosition;
    }

    selection.visibleStart().absoluteCaretBounds(&isInsideFixedPosition);
    if (isInsideFixedPosition)
        return true;

    selection.visibleEnd().absoluteCaretBounds(&isInsideFixedPosition);
    return isInsideFixedPosition;
}

void WebPage::updateVisibleContentRects(const VisibleContentRectUpdateInfo& visibleContentRectUpdateInfo, MonotonicTime oldestTimestamp)
{
    LOG_WITH_STREAM(VisibleRects, stream << "\nWebPage " << m_identifier << " updateVisibleContentRects " << visibleContentRectUpdateInfo);

    RefPtr localMainFrame = protect(m_page)->localMainFrame();
    RefPtr frameView = localMainFrame ? localMainFrame->view() : nullptr;
    bool delegatesScrollingToNativeView = frameView && frameView->delegatesScrollingToNativeView();
    bool delegatesPageScaleWithoutNativeScrollView = frameView && m_page->delegatesScaling() && !delegatesScrollingToNativeView;

    // Skip any VisibleContentRectUpdate that have been queued before DidCommitLoad suppresses the updates in the UIProcess.
    if (m_mainFrame->firstLayerTreeTransactionIDAfterDidCommitLoad() && visibleContentRectUpdateInfo.lastLayerTreeTransactionID().lessThanSameProcess(*m_mainFrame->firstLayerTreeTransactionIDAfterDidCommitLoad()) && !visibleContentRectUpdateInfo.isFirstUpdateForNewViewSize()) {
        if (delegatesPageScaleWithoutNativeScrollView && visibleContentRectUpdateInfo.inStableState())
            protect(m_drawingArea)->triggerRenderingUpdate();
        return;
    }

    m_hasReceivedVisibleContentRectsAfterDidCommitLoad = true;
    m_isInStableState = visibleContentRectUpdateInfo.inStableState();

    auto scaleFromUIProcess = this->scaleFromUIProcess(visibleContentRectUpdateInfo);

    // Skip progressively redrawing tiles if pinch-zooming while the system is under memory pressure.
    if (scaleFromUIProcess && !m_isInStableState && MemoryPressureHandler::singleton().isUnderMemoryPressure())
        return;

    // Without a native scroll view we skip setExposedContentRect() below, which is what otherwise schedules
    // rendering updates during unstable zoom updates as well as stable commits.
    auto triggerRenderingUpdate = makeScopeExit([this, protectedThis = Ref { *this }, delegatesPageScaleWithoutNativeScrollView] {
        if (delegatesPageScaleWithoutNativeScrollView)
            protect(m_drawingArea)->triggerRenderingUpdate();
    });

    if (m_isInStableState)
        m_hasStablePageScaleFactor = true;
    else {
        if (!m_oldestNonStableUpdateVisibleContentRectsTimestamp)
            m_oldestNonStableUpdateVisibleContentRectsTimestamp = oldestTimestamp;
    }

    if (!localMainFrame || !frameView)
        return;

    float scaleToUse = scaleFromUIProcess.value_or(m_page->pageScaleFactor());
    if (delegatesScrollingToNativeView) {
        FloatRect exposedContentRect = visibleContentRectUpdateInfo.exposedContentRect();
        FloatRect adjustedExposedContentRect = adjustExposedRectForNewScale(exposedContentRect, visibleContentRectUpdateInfo.scale(), scaleToUse);
        protect(m_drawingArea)->setExposedContentRect(adjustedExposedContentRect);
    }

    // The frame view keeps its old scroll position until applyScrollUpdate() below gives it this update's, and by then
    // the new scale and viewport size are already in. If ScrollView::updateScrollbars() clamped the old position
    // against those, the clamped scroll would go back to the UI process as a programmatic scroll, land after this
    // update, and undo its scroll position.
    std::optional<ScrollClamping> scrollClampingBeforeUpdate;
    if (delegatesPageScaleWithoutNativeScrollView && m_isInStableState) {
        scrollClampingBeforeUpdate = frameView->scrollClamping();
        frameView->setScrollClamping(ScrollClamping::Unclamped);
    }
    auto restoreScrollClamping = makeScopeExit([frameView, scrollClampingBeforeUpdate] {
        if (scrollClampingBeforeUpdate)
            frameView->setScrollClamping(*scrollClampingBeforeUpdate);
    });

#if ENABLE(PDF_PLUGIN) && PLATFORM(MAC)
    auto updatePluginTransformsIfStable = makeScopeExit([this, protectedThis = Ref { *this }] {
        if (!m_isInStableState)
            return;
        for (Ref pluginView : m_pluginViews) {
            if (!pluginView->pluginHandlesPageScaleFactor())
                pluginView->pageScaleFactorDidChange();
        }
    });
#endif

    if (RefPtr scrollingCoordinator = this->scrollingCoordinator()) {
        Ref remoteScrollingCoordinator = downcast<RemoteScrollingCoordinator>(*scrollingCoordinator);
        if (auto mainFrameScrollingNodeID = frameView->scrollingNodeID()) {
            if (visibleContentRectUpdateInfo.viewStability().contains(ViewStabilityFlag::ScrollViewRubberBanding))
                remoteScrollingCoordinator->addNodeWithActiveRubberBanding(*mainFrameScrollingNodeID);
            else
                remoteScrollingCoordinator->removeNodeWithActiveRubberBanding(*mainFrameScrollingNodeID);
        }
    }

    auto layoutViewportRect = visibleContentRectUpdateInfo.layoutViewportRect();
    auto unobscuredContentRect = visibleContentRectUpdateInfo.unobscuredContentRect();
    auto scrollPosition = roundedIntPoint(unobscuredContentRect.location());

    // Computation of layoutViewportRect is done in LayoutUnits which loses some precision, so test with an epsilon.
    // FIXME (302123): The loss of precision when converting floating point values to LayoutUnit does not, by itself, explain
    // the differences between the `layoutViewportRect` and `unobscuredContentRect`'s locations. While scrolling on iOS,
    // the absolute differences can sometimes exceed 3px, which is well over this fractional error threshold.
    // For now, we maintain behavior shipped in iOS 26 by snapping to the unobscured content rect location as long as
    // the difference is fairly small (~45 px).
    static constexpr auto maxEpsilon = 45.0;
    static constexpr auto epsilonRatio = 1.0 / (2 * kFixedPointDenominator);
    auto unobscuredContentRectLocation = unobscuredContentRect.location();
    auto epsilonX = std::min(maxEpsilon, epsilonRatio * std::abs(unobscuredContentRectLocation.x()));
    auto epsilonY = std::min(maxEpsilon, epsilonRatio * std::abs(unobscuredContentRectLocation.y()));
    auto layoutViewportRectLocation = layoutViewportRect.location();
    if (std::abs(unobscuredContentRectLocation.x() - layoutViewportRectLocation.x()) <= epsilonX && std::abs(unobscuredContentRectLocation.y() - layoutViewportRectLocation.y()) <= epsilonY)
        layoutViewportRect.setLocation(scrollPosition);

    bool isAtUnityForDelegatedScaling = delegatesPageScaleWithoutNativeScrollView
        && scalesAreEssentiallyEqual(visibleContentRectUpdateInfo.scale(), 1)
        && scalesAreEssentiallyEqual(scaleToUse, 1);

    bool pageHasBeenScaledSinceLastLayerTreeCommitThatChangedPageScale = ([&] {
        if (!m_internals->lastLayerTreeTransactionIdAndPageScaleBeforeScalingPage)
            return false;

        if (scalesAreEssentiallyEqual(scaleToUse, m_page->pageScaleFactor()))
            return false;

        auto [transactionIdBeforeScalingPage, scaleBeforeScalingPage] = *m_internals->lastLayerTreeTransactionIdAndPageScaleBeforeScalingPage;
        if (!scalesAreEssentiallyEqual(scaleBeforeScalingPage, scaleToUse))
            return false;

        return transactionIdBeforeScalingPage.greaterThanOrEqualSameProcess( visibleContentRectUpdateInfo.lastLayerTreeTransactionID());
    })();

    bool shouldSetCorePageScale = [this, protectedThis = Ref { *this }] {
#if ENABLE(PDF_PLUGIN)
        RefPtr pluginView = mainFramePlugIn();
        if (!pluginView)
            return true;
        return !pluginView->pluginHandlesPageScaleFactor();
#else
        UNUSED_PARAM(this);
        return true;
#endif
    }();

    if (delegatesPageScaleWithoutNativeScrollView) {
        // Clear the stored unobscured size whenever pageScaleFactor() matches this update's scale so ScrollView
        // derives unobscuredContentRect() from its frame, scrollbars, and obscured insets directly (including
        // during Page::setPageScaleFactor() below). Keep it only while the UI process's scale diverges from
        // pageScaleFactor() (e.g. elastic zoom-out below unity or a plug-in handling page scale).
        float resultingPageScaleFactor = (!pageHasBeenScaledSinceLastLayerTreeCommitThatChangedPageScale && shouldSetCorePageScale) ? scaleToUse : m_page->pageScaleFactor();
        if (pageHasBeenScaledSinceLastLayerTreeCommitThatChangedPageScale || scalesAreEssentiallyEqual(visibleContentRectUpdateInfo.scale(), resultingPageScaleFactor))
            frameView->clearDelegatedScrollingGeometry();
        else
            frameView->setUnobscuredContentSize(unobscuredContentRect.size());
    }

    if (!pageHasBeenScaledSinceLastLayerTreeCommitThatChangedPageScale) {
        auto setCorePageScaleFactor = [this, protectedThis = Ref { *this }](float scale, const auto& origin, bool inStableState) {
            protect(m_page)->setPageScaleFactor(scale, origin, inStableState);
#if ENABLE(PDF_PLUGIN)
            if (RefPtr pluginView = mainFramePlugIn())
                pluginView->mainFramePageScaleFactorDidChange();
#endif
        };

        bool hasSetPageScale = false;
        if (scaleFromUIProcess) {
            m_scaleWasSetByUIProcess = true;
            m_hasStablePageScaleFactor = m_isInStableState;

            m_internals->dynamicSizeUpdateHistory.clear();

            if (shouldSetCorePageScale)
                setCorePageScaleFactor(scaleFromUIProcess.value(), scrollPosition, m_isInStableState);

            hasSetPageScale = true;
            send(Messages::WebPageProxy::DidSetPageScaleFactor(scaleFromUIProcess.value()));
        }

        // scrollPosition would scroll the page to it, stopping a rubber band; applyScrollUpdate() below applies it instead.
        if (!hasSetPageScale && m_isInStableState && shouldSetCorePageScale)
            setCorePageScaleFactor(scaleToUse, frameView->scrollPosition(), true);
    }

    if (scrollPosition != frameView->scrollPosition())
        m_internals->dynamicSizeUpdateHistory.clear();

#if ENABLE(META_VIEWPORT)
    if (m_viewportConfiguration.setCanIgnoreScalingConstraints(visibleContentRectUpdateInfo.allowShrinkToFit()))
        viewportConfigurationChanged();

    double minimumEffectiveDeviceWidthWhenIgnoringScalingConstraints = ([&] {
        RefPtr document = localMainFrame->document();
        if (!document)
            return 0;

        if (!document->quirks().shouldLayOutAtMinimumWindowWidthWhenIgnoringScalingConstraints())
            return 0;

        // This value is chosen to be close to the minimum width of a Safari window on macOS.
        return 500;
    })();

    if (m_viewportConfiguration.setMinimumEffectiveDeviceWidthWhenIgnoringScalingConstraints(minimumEffectiveDeviceWidthWhenIgnoringScalingConstraints))
        viewportConfigurationChanged();
#endif // ENABLE(META_VIEWPORT)

    frameView->clearObscuredInsetsAdjustmentsIfNeeded();

    Ref page = *m_page;
    if (!delegatesPageScaleWithoutNativeScrollView) {
        // FIXME: unobscuredContentSize has two incompatible callers. Scroll limits want the zoomed size, while layout
        // and scrollbars want the unzoomed view size. We pass the zoomed size to keep scrolling correct and fix up
        // the callers that need the other one.
        auto unobscuredContentSize = unobscuredContentRect.size();
#if ENABLE(META_VIEWPORT)
        if (m_viewportConfiguration.viewportArguments().interactiveWidgetValue == InteractiveWidgetValue::ResizesContent)
            unobscuredContentSize = visibleContentRectUpdateInfo.unobscuredContentRectRespectingInputViewBounds().size();
#endif
        frameView->setUnobscuredContentSize(unobscuredContentSize);
    }
    page->setContentInsets(visibleContentRectUpdateInfo.contentInsets());
    page->setUnobscuredSafeAreaInsets(visibleContentRectUpdateInfo.unobscuredSafeAreaInsets());
#if PLATFORM(IOS_FAMILY)
    // Page::obscuredInsets() is the iOS counterpart of obscuredContentInsets, which macOS sets from
    // WebPage::setObscuredContentInsets(). Setting both would give the layout viewport two sources.
    page->setObscuredInsets(visibleContentRectUpdateInfo.obscuredInsets());
    page->setEnclosedInScrollableAncestorView(visibleContentRectUpdateInfo.enclosedInScrollableAncestorView());
#endif

    VelocityData scrollVelocity = visibleContentRectUpdateInfo.scrollVelocity();
    adjustVelocityDataForBoundedScale(scrollVelocity, visibleContentRectUpdateInfo.scale(), minimumPageScaleFactorForUIProcessScale(), maximumPageScaleFactorForUIProcessScale());
#if PLATFORM(IOS_FAMILY)
    frameView->setScrollVelocity(scrollVelocity);
#else
    // FIXME: macOS should give the tiled backing scroll and zoom velocity too, so tile coverage can get ahead of
    // the gesture. The UI process sends zero velocity for unified zoom today.
    UNUSED_VARIABLE(scrollVelocity);
#endif

    // The visual viewport override is how the zoomed rect from the tree gets to WebCore. Without it the web
    // process computes its own from an unscaled view size.
    bool visualViewportChanged = unobscuredContentRect != visibleContentRectUpdateInfo.unobscuredContentRectRespectingInputViewBounds();
    if (delegatesPageScaleWithoutNativeScrollView) {
        // Use the scale this update carries; pageScaleFactor() may not have it yet, and a stale value leaves the
        // override installed at the wrong size.
        if (scalesAreEssentiallyEqual(scaleToUse, 1))
            frameView->setVisualViewportOverrideRect(std::nullopt);
        else
            frameView->setVisualViewportOverrideRect(LayoutRect(unobscuredContentRect));
        visualViewportChanged = true;
    } else if (visualViewportChanged)
        frameView->setVisualViewportOverrideRect(LayoutRect(visibleContentRectUpdateInfo.unobscuredContentRectRespectingInputViewBounds()));
    else if (m_isInStableState) {
        frameView->setVisualViewportOverrideRect(std::nullopt);
        visualViewportChanged = true;
    }

    bool isChangingObscuredInsetsInteractively = visibleContentRectUpdateInfo.viewStability().contains(ViewStabilityFlag::ChangingObscuredInsetsInteractively);
    bool shouldPerformLayout = m_isInStableState && !isChangingObscuredInsetsInteractively;

    LOG_WITH_STREAM(VisibleRects, stream << "WebPage::updateVisibleContentRects - setLayoutViewportOverrideRect " << layoutViewportRect);

    auto previousLayoutViewportRect = frameView->layoutViewportRect();

    // Clear the override at unity when scrolling isn't delegated to a native scroll view. The UI process stops
    // sending layout viewport updates there, so one left behind would stay stuck where the un-zoom ended and cull
    // content away as the page scrolls.
    if (isAtUnityForDelegatedScaling)
        frameView->setLayoutViewportOverrideRect(std::nullopt, shouldPerformLayout ? LocalFrameView::TriggerLayoutOrNot::Yes : LocalFrameView::TriggerLayoutOrNot::No);
    else
        frameView->setLayoutViewportOverrideRect(LayoutRect(layoutViewportRect), shouldPerformLayout ? LocalFrameView::TriggerLayoutOrNot::Yes : LocalFrameView::TriggerLayoutOrNot::No);

    if (m_isInStableState) {
        if (selectionIsInsideFixedPositionContainer(*localMainFrame)) {
            // Ensure that the next layer tree commit contains up-to-date caret/selection rects.
            frameView->frame().selection().setCaretRectNeedsUpdate();
            scheduleFullEditorStateUpdate();
        }
    }

    if (visualViewportChanged)
        frameView->layoutOrVisualViewportChanged();

    // Size this from the scroll-view rect when scrolling is delegated to a native view, since LocalFrameView's frame
    // rect isn't the scroll view's bounds. Without a native scroll view, sizeForResizeEvent() uses
    // sizeForUnobscuredContent() directly so resizing updates the baseline without leaving it pinned.
    if (delegatesScrollingToNativeView && !isChangingObscuredInsetsInteractively)
        frameView->setCustomSizeForResizeEvent(expandedIntSize(visibleContentRectUpdateInfo.unobscuredRectInScrollViewCoordinates().size()));

    if (RefPtr scrollingCoordinator = this->scrollingCoordinator()) {
        // Without a native scroll view, the UI process owns the scroll position mid-gesture, so echoing it back
        // starts a round trip whose reply lands a few frames later and clobbers the newer value in the tree.
        // Native scroll views do need these unstable updates for momentum scrolling and rubber-banding.
        if (delegatesPageScaleWithoutNativeScrollView && !m_isInStableState) {
            if (previousLayoutViewportRect != frameView->layoutViewportRect())
                frameView->updateLayerPositionsAfterScrolling();
            return;
        }

        auto viewportStability = ViewportRectStability::Stable;
        auto layerAction = ScrollingLayerPositionAction::Sync;

        if (isChangingObscuredInsetsInteractively) {
            viewportStability = ViewportRectStability::ChangingObscuredInsetsInteractively;
            layerAction = ScrollingLayerPositionAction::SetApproximate;
        } else if (!m_isInStableState) {
            viewportStability = ViewportRectStability::Unstable;
            layerAction = ScrollingLayerPositionAction::SetApproximate;
        }

        auto mainFrameScrollingNodeID = frameView->scrollingNodeID();
        if (!mainFrameScrollingNodeID) {
            ASSERT_NOT_REACHED();
            return;
        }

        auto scrollUpdate = ScrollUpdate {
            .nodeID = *mainFrameScrollingNodeID,
            .scrollPosition = scrollPosition,
            .data = ScrollUpdateData {
                .updateType = ScrollUpdateType::PositionUpdate,
                .updateLayerPositionAction = layerAction,
                .layoutViewportOriginOrOverrideRect = visibleContentRectUpdateInfo.layoutViewportRect()
            }
        };

        // We don't actually know that these are user scrolls; we get here for all kinds of state changes.
        scrollingCoordinator->applyScrollUpdate(WTF::move(scrollUpdate), ScrollType::User, viewportStability);

        if (visibleContentRectUpdateInfo.needsScrollend() && frameView->scrollingNodeID()) {
            auto scrollUpdate = ScrollUpdate {
                .nodeID = *frameView->scrollingNodeID(),
                .scrollPosition = { },
                .data = ScrollUpdateData {
                    .updateType = ScrollUpdateType::WheelEventScrollDidEnd,
                }
            };
            scrollingCoordinator->applyScrollUpdate(WTF::move(scrollUpdate), ScrollType::User);
        }
    }
}

#endif // ENABLE(UI_SIDE_COMPOSITING)

} // namespace WebKit

#endif // PLATFORM(COCOA)
