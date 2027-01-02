/*
 * Copyright (C) 1998, 1999 Torben Weis <weis@kde.org>
 *                     1999 Lars Knoll <knoll@kde.org>
 *                     1999 Antti Koivisto <koivisto@kde.org>
 *                     2000 Simon Hausmann <hausmann@kde.org>
 *                     2000 Stefan Schimanski <1Stein@gmx.de>
 *                     2001 George Staikos <staikos@kde.org>
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2005 Alexey Proskuryakov <ap@nypop.com>
 * Copyright (C) 2008 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2008 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2008 Google Inc.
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
#include "LocalFrame.h"

#include "AdjustViewSize.h"
#include "AnimationTimelinesController.h"
#include "ApplyStyleCommand.h"
#include "BackForwardCache.h"
#include "BackForwardController.h"
#include "CSSComputedStyleDeclaration.h"
#include "CSSPropertyNames.h"
#include "CSSValuePool.h"
#include "CachedCSSStyleSheet.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ComposedTreeIterator.h"
#include "ContentSecurityPolicy.h"
#include "DiagnosticLoggingClient.h"
#include "DiagnosticLoggingKeys.h"
#include "DocumentLoader.h"
#include "DocumentPrefetcher.h"
#include "DocumentQuirks.h"
#include "DocumentResourceLoader.h"
#include "DocumentSecurityPolicy.h"
#include "DocumentSyncClient.h"
#include "DocumentType.h"
#include "DocumentView.h"
#include "EditingInlines.h"
#include "Editor.h"
#include "EditorClient.h"
#include "ElementInlines.h"
#include "Event.h"
#include "EventHandler.h"
#include "EventNames.h"
#include "FloatQuad.h"
#include "FocusController.h"
#include "FrameConsoleClient.h"
#include "FrameDestructionObserver.h"
#include "FrameInlines.h"
#include "FrameInspectorController.h"
#include "FrameLoader.h"
#include "FrameSelection.h"
#include "GraphicsContext.h"
#include "GraphicsLayer.h"
#include "HTMLAreaElement.h"
#include "HTMLAttachmentElement.h"
#include "HTMLFormControlElement.h"
#include "HTMLFormElement.h"
#include "HTMLFrameElementBase.h"
#include "HTMLIFrameElement.h"
#include "HTMLNames.h"
#include "HTMLObjectElement.h"
#include "HTMLTableCellElement.h"
#include "HTMLTableRowElement.h"
#include "HitTestResult.h"
#include "ImageBuffer.h"
#include "InspectorInstrumentation.h"
#include "JSDOMWindow.h"
#include "JSNode.h"
#include "JSServiceWorkerGlobalScope.h"
#include "JSWindowProxy.h"
#include "LocalDOMWindow.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "LocalizedStrings.h"
#include "Logging.h"
#include "MixedContentChecker.h"
#include "Navigation.h"
#include "Navigator.h"
#include "NodeList.h"
#include "NodeTraversal.h"
#include "Page.h"
#include "PaymentSession.h"
#include "ProcessWarming.h"
#include "RemoteFrame.h"
#include "RenderElementInlines.h"
#include "RenderLayerCompositor.h"
#include "RenderObjectInlines.h"
#include "RenderTableCell.h"
#include "RenderText.h"
#include "RenderTextControl.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "RenderWidgetInlines.h"
#include "ResourceMonitor.h"
#include "SVGDocument.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementTypeHelpers.h"
#include "ScriptController.h"
#include "ScriptSourceCode.h"
#include "ScrollingCoordinator.h"
#include "SecurityOrigin.h"
#include "SecurityOriginPolicy.h"
#include "ServiceWorkerGlobalScope.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleDocumentScope.h"
#include "StyleProperties.h"
#include "TextNodeTraversal.h"
#include "TextResourceDecoder.h"
#include "UserContentController.h"
#include "UserContentURLPattern.h"
#include "UserGestureIndicator.h"
#include "UserScript.h"
#include "UserTypingGestureIndicator.h"
#include "VisibleUnits.h"
#include "WindowProxy.h"
#include "markup.h"
#include "runtime_root.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/RegularExpression.h>
#include <wtf/Borrow.h>
#include <wtf/HexNumber.h>
#include <wtf/StdLibExtras.h>
#include <wtf/SystemTracing.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextStream.h>

#if ENABLE(DATA_DETECTION)
#include "DataDetectionResultsStorage.h"
#endif

#define FRAME_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - Frame::" fmt, this, ##__VA_ARGS__)
#define FRAME_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - Frame::" fmt, this, ##__VA_ARGS__)

namespace WebCore {

using namespace HTMLNames;

struct OverrideScreenSize {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(OverrideScreenSize);

    FloatSize size;
};

NODELETE static const LocalFrame& rootFrame(const LocalFrame& frame, Frame* parent)
{
    SUPPRESS_UNCOUNTED_LOCAL auto* localParent = dynamicDowncast<LocalFrame>(parent);
    if (localParent)
        return localParent->rootFrame();
    ASSERT(is<RemoteFrame>(parent) || frame.isMainFrame());
    return frame;
}

LocalFrame::LocalFrame(Page& page, ClientCreator&& clientCreator, FrameIdentifier identifier, SandboxFlags sandboxFlags, ReferrerPolicy referrerPolicy, std::optional<ScrollbarMode> scrollingMode, HTMLFrameOwnerElement* ownerElement, Frame* parent, Frame* opener, Ref<FrameTreeSyncData>&& frameTreeSyncData, float pageZoomFactor, float textZoomFactor, AddToFrameTree addToFrameTree)
    : Frame(page, identifier, FrameType::Local, ownerElement, parent, opener, WTF::move(frameTreeSyncData), addToFrameTree)
    , m_loader(makeUniqueRefWithoutRefCountedCheck<FrameLoader>(*this, WTF::move(clientCreator)))
    , m_script(makeUniqueRef<ScriptController>(*this))
#if PLATFORM(IOS_FAMILY)
    , m_viewportArguments(makeUniqueRef<ViewportArguments>())
    , m_rangedSelectionBase(makeUniqueRef<VisibleSelection>())
    , m_rangedSelectionInitialExtent(makeUniqueRef<VisibleSelection>())
#endif
    , m_pageZoomFactor(pageZoomFactor)
    , m_textZoomFactor(textZoomFactor)
    , m_rootFrame(WebCore::rootFrame(*this, parent))
    , m_sandboxFlags(sandboxFlags)
    , m_parentFrameOrOpenerReferrerPolicy(referrerPolicy)
    , m_eventHandler(makeUniqueRef<EventHandler>(*this))
    , m_inspectorController(makeUniqueRefWithoutRefCountedCheck<FrameInspectorController>(*this, page.inspectorController()))
    , m_consoleClient(makeUniqueRef<FrameConsoleClient>(*this))
{
    ProcessWarming::initializeNames();
    StaticCSSValuePool::init();

    if (RefPtr localMainFrame = this->localMainFrame(); localMainFrame && parent)
        localMainFrame->selfOnlyRef();

    ASSERT(scrollingMode.has_value() ^ !!ownerElement);
    m_scrollingMode = scrollingMode ? *scrollingMode : ownerElement->scrollingMode();

    // Pause future ActiveDOMObjects if this frame is being created while the page is in a paused state.
    if (RefPtr parent = dynamicDowncast<LocalFrame>(tree().parent()); parent && parent->activeDOMObjectsAndAnimationsSuspended())
        suspendActiveDOMObjectsAndAnimations();

    if (isRootFrame())
        page.addRootFrame(*this);

    ASSERT(isRootFrameIdentifier(frameID()) == isRootFrame());
}

void LocalFrame::init()
{
    InspectorInstrumentation::frameAttached(*this);
    loader().init();
}

Ref<LocalFrame> LocalFrame::createMainFrame(Page& page, ClientCreator&& clientCreator, FrameIdentifier identifier, SandboxFlags effectiveSandboxFlags, ReferrerPolicy effectiveReferrerPolicy, Frame* opener, Ref<FrameTreeSyncData>&& frameTreeSyncData, float pageZoomFactor, float textZoomFactor)
{
    return adoptRef(*new LocalFrame(page, WTF::move(clientCreator), identifier, effectiveSandboxFlags, effectiveReferrerPolicy, ScrollbarMode::Auto, nullptr, nullptr, opener, WTF::move(frameTreeSyncData), pageZoomFactor, textZoomFactor));
}

Ref<LocalFrame> LocalFrame::createSubframe(Page& page, ClientCreator&& clientCreator, FrameIdentifier identifier, SandboxFlags effectiveSandboxFlags, ReferrerPolicy effectiveReferrerPolicy, HTMLFrameOwnerElement& ownerElement, Ref<FrameTreeSyncData>&& frameTreeSyncData)
{
    RefPtr parent { ownerElement.document().frame() };
    return adoptRef(*new LocalFrame(page, WTF::move(clientCreator), identifier, effectiveSandboxFlags, effectiveReferrerPolicy, std::nullopt, &ownerElement, parent.get(), nullptr, WTF::move(frameTreeSyncData), parent ? parent->pageZoomFactor() : 1, parent ? parent->textZoomFactor() : 1));
}

Ref<LocalFrame> LocalFrame::createProvisionalSubframe(Page& page, ClientCreator&& clientCreator, FrameIdentifier identifier, SandboxFlags effectiveSandboxFlags, ReferrerPolicy effectiveReferrerPolicy, ScrollbarMode scrollingMode, Frame& parent, Ref<FrameTreeSyncData>&& frameTreeSyncData, float pageZoomFactor, float textZoomFactor)
{
    return adoptRef(*new LocalFrame(page, WTF::move(clientCreator), identifier, effectiveSandboxFlags, effectiveReferrerPolicy, scrollingMode, nullptr, &parent, nullptr, WTF::move(frameTreeSyncData), pageZoomFactor, textZoomFactor, AddToFrameTree::No));
}

LocalFrame::~LocalFrame()
{
    setView(nullptr);

    m_inspectorController->inspectedFrameDestroyed(*this);

    // Clear prefetched resources before the FrameLoader is torn down. In-flight
    // prefetch loads trigger a cancel chain (allClientsRemoved -> cancelLoad ->
    // activeDocumentLoader) that requires a fully valid FrameLoader.
    Ref loader = this->loader();
    loader->documentPrefetcher().clear();
    if (!loader->isComplete())
        loader->closeURL();

    loader->detachCurrentDocument(nullptr, ClearWindowProperties::No);
    protect(script())->updatePlatformScriptObjects();

    // FIXME: We should not be doing all this work inside the destructor

    disconnectOwnerElement();

    while (RefPtr destructionObserver = m_destructionObservers.takeAny())
        destructionObserver->frameDestroyed();

    RefPtr localMainFrame = this->localMainFrame();
    if (!isMainFrame() && localMainFrame)
        localMainFrame->selfOnlyDeref();

    detachFromPage();
}

RefPtr<const LocalFrame> LocalFrame::localMainFrame() const
{
    return dynamicDowncast<const LocalFrame>(mainFrameIfExists());
}

RefPtr<LocalFrame> LocalFrame::localMainFrame()
{
    return dynamicDowncast<LocalFrame>(mainFrameIfExists());
}

JSC::Debugger* LocalFrame::debugger() const
{
    // FrameInspectorController holds the frame's own debugger, which only exists under site
    // isolation and only once something is debugging this frame.
    if (auto* frameDebugger = m_inspectorController->attachedDebugger())
        return frameDebugger;

    if (auto* page = this->page())
        return page->debugger();
    return nullptr;
}

void LocalFrame::addDestructionObserver(FrameDestructionObserver& observer)
{
    m_destructionObservers.add(observer);
}

void LocalFrame::removeDestructionObserver(FrameDestructionObserver& observer)
{
    m_destructionObservers.remove(observer);
}

void LocalFrame::setView(RefPtr<LocalFrameView>&& view)
{
    // We the custom scroll bars as early as possible to prevent m_doc->detach()
    // from messing with the view such that its scroll bars won't be torn down.
    // FIXME: We should revisit this.
    if (RefPtr view = m_view)
        view->prepareForDetach();

    // Prepare for destruction now, so any unload event handlers get run and the LocalDOMWindow is
    // notified. If we wait until the view is destroyed, then things won't be hooked up enough for
    // these calls to work.
    if (!view && m_doc && m_doc->backForwardCacheState() != Document::InBackForwardCache)
        protect(document())->willBeRemovedFromFrame();
    
    if (RefPtr view = m_view)
        protect(view->layoutContext())->unscheduleLayout();
    
    m_eventHandler->clear();

    RELEASE_ASSERT(!m_doc || m_doc->renderTreeState() != Document::RenderTreeState::Built);

    m_view = WTF::move(view);
    
    // Only one form submission is allowed per view of a part.
    // Since this part may be getting reused as a result of being
    // pulled from the back/forward cache, reset this flag.
    loader().resetMultipleFormSubmissionProtection();
}

void LocalFrame::setDocument(RefPtr<Document>&& newDocumentMoveIn)
{
    const RefPtr newDocument = WTF::move(newDocumentMoveIn);
    ASSERT(!newDocument || newDocument->frame() == this);

    if (m_documentIsBeingReplaced)
        return;

    m_documentIsBeingReplaced = true;

    if (isMainFrame()) {
        if (RefPtr page = this->page())
            page->didChangeMainDocument(newDocument.get());
        loader().client().dispatchDidChangeMainDocument();
    }

    if (RefPtr previousDocument = m_doc) {
#if ENABLE(ATTACHMENT_ELEMENT)
        for (Ref attachment : previousDocument->attachmentElementsByIdentifier().values())
            protect(editor())->didRemoveAttachmentElement(attachment);
#endif

        if (previousDocument->backForwardCacheState() != Document::InBackForwardCache)
            previousDocument->willBeRemovedFromFrame();
    }

    m_doc = newDocument.copyRef();
    ASSERT(!m_doc || m_doc->window());
    ASSERT(!m_doc || m_doc->window()->frame() == this);

    if (newDocument && newDocument->firstPartyForCookies().isEmpty())
        loader().updateFirstPartyForCookies();

    // Don't use m_doc because it can be overwritten and we want to guarantee
    // that the document is not destroyed during this function call.
    if (newDocument)
        newDocument->didBecomeCurrentDocumentInFrame();

#if ENABLE(ATTACHMENT_ELEMENT)
    if (RefPtr document = m_doc) {
        Ref editor = this->editor();
        for (Ref attachment : document->attachmentElementsByIdentifier().values())
            editor->didInsertAttachmentElement(attachment);
    }
#endif

    if (RefPtr page = this->page(); page && isMainFrame()) {
        if (m_doc && !loader().stateMachine().isDisplayingInitialEmptyDocument())
            page->mainFrameDidChangeToNonInitialEmptyDocument();
        page->clearAXObjectCache();
    }

    InspectorInstrumentation::frameDocumentUpdated(*this);

    m_documentIsBeingReplaced = false;
}

void LocalFrame::frameDetached()
{
    loader().frameDetached();
}

bool LocalFrame::renderFallbackContentInOwnerElement(ShouldFireErrorEvent shouldFireErrorEvent)
{
    if (RefPtr owner = dynamicDowncast<HTMLObjectElement>(ownerElement())) {
        owner->renderFallbackContent(shouldFireErrorEvent);
        return true;
    }

    RefPtr parentFrame = tree().parent();
    if (!parentFrame)
        parentFrame = protect(loader().client())->provisionalParentFrame();
    if (is<RemoteFrame>(parentFrame))
        protect(loader().client())->renderFallbackContentInOwnerElementInAnotherProcess(shouldFireErrorEvent);
    return false;
}

bool LocalFrame::preventsParentFromBeingComplete() const
{
    Ref loader = this->loader();
    if (loader->isWaitingForDelegatedBackForwardLoad())
        return true;
    if (RefPtr ownerElement = this->ownerElement(); ownerElement && !ownerElement->shouldDelayOwnerDocumentLoadEvent())
        return false;
    return !loader->isComplete() || loader->hasInFlightLoadDelayingOwnerDocumentLoadEvent();
}

void LocalFrame::changeLocation(FrameLoadRequest&& request)
{
    loader().changeLocation(WTF::move(request));
}

void LocalFrame::loadFrameRequest(FrameLoadRequest&& request, Event* event)
{
    loader().loadFrameRequest(WTF::move(request), event, { });
}

void LocalFrame::didFinishLoadInAnotherProcess()
{
    loader().provisionalLoadFailedInAnotherProcess();
}

void LocalFrame::invalidateContentEventRegionsIfNeeded(InvalidateContentEventRegionsReason reason)
{
    if (!page() || !m_doc || !m_doc->renderView())
        return;

    Ref document = *m_doc;

    bool needsUpdateForTouchEventHandlers = false;
    bool needsUpdateForWheelEventHandlers = false;
    bool needsUpdateForTouchActionElements = false;
    bool needsUpdateForEditableElements = false;
    bool needsUpdateForInteractionRegions = false;
#if ENABLE(WHEEL_EVENT_REGIONS)
    needsUpdateForWheelEventHandlers = document->hasWheelEventHandlers() || document->mayHaveListBoxes() || reason == InvalidateContentEventRegionsReason::EventHandlerChange;
#else
    UNUSED_PARAM(reason);
#endif
#if ENABLE(TOUCH_EVENT_REGIONS)
    if (document->shouldUseTouchEventRegions())
        needsUpdateForTouchEventHandlers = document->hasTouchEventHandlers() || reason == InvalidateContentEventRegionsReason::EventHandlerChange;
#else
    UNUSED_PARAM(reason);
#endif

#if ENABLE(TOUCH_ACTION_REGIONS)
    // Document::mayHaveElementsWithNonAutoTouchAction never changes from true to false currently.
    needsUpdateForTouchActionElements = document->mayHaveElementsWithNonAutoTouchAction();
#endif
#if ENABLE(EDITABLE_REGION)
    // Document::mayHaveEditableElements never changes from true to false currently.
    needsUpdateForEditableElements = document->mayHaveEditableElements() && protect(page())->shouldBuildEditableRegion();
#endif
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    needsUpdateForInteractionRegions = page()->shouldBuildInteractionRegions();
#endif

    if (!needsUpdateForTouchActionElements && !needsUpdateForEditableElements && !needsUpdateForWheelEventHandlers && !needsUpdateForInteractionRegions && !needsUpdateForTouchEventHandlers)
        return;

    if (!protect(protect(document->renderView())->compositor())->viewNeedsToInvalidateEventRegionOfEnclosingCompositingLayerForRepaint())
        return;

    if (RefPtr ownerElement = this->ownerElement())
        protect(ownerElement->document())->invalidateEventRegionsForFrame(*ownerElement);
}

#if ENABLE(ORIENTATION_EVENTS)
void LocalFrame::orientationChanged()
{
    forEachDocument([newOrientation = orientation()](Document& document) {
        document.orientationChanged(newOrientation);
    });
}

IntDegrees LocalFrame::orientation() const
{
    if (RefPtr page = this->page())
        return page->chrome().client().deviceOrientation();
    return 0;
}
#endif // ENABLE(ORIENTATION_EVENTS)

static JSC::Yarr::RegularExpression createRegExpForLabels(const Vector<String>& labels)
{
    // REVIEW- version of this call in FrameMac.mm caches based on the NSArray ptrs being
    // the same across calls.  We can't do that.

    static NeverDestroyed<JSC::Yarr::RegularExpression> wordRegExp("\\w"_s);
    StringBuilder pattern;
    pattern.append('(');
    Borrow borrowedLabels = labels;
    for (unsigned i = 0, numLabels = labels.size(); i < numLabels; i++) {
        auto& label = borrowedLabels[i];

        bool startsWithWordCharacter = false;
        bool endsWithWordCharacter = false;
        if (label.length()) {
            StringView labelView { label };
            startsWithWordCharacter = wordRegExp.get().match(labelView.left(1)) >= 0;
            endsWithWordCharacter = wordRegExp.get().match(labelView.right(1)) >= 0;
        }

        // Search for word boundaries only if label starts/ends with "word characters".
        // If we always searched for word boundaries, this wouldn't work for languages such as Japanese.
        pattern.append(i ? "|"_s : ""_s, startsWithWordCharacter ? "\\b"_s : ""_s, label, endsWithWordCharacter ? "\\b"_s : ""_s);
    }
    pattern.append(')');
    return JSC::Yarr::RegularExpression(pattern.toString(), { JSC::Yarr::Flags::IgnoreCase });
}

String LocalFrame::searchForLabelsAboveCell(const JSC::Yarr::RegularExpression& regExp, HTMLTableCellElement* cell, size_t* resultDistanceFromStartOfCell)
{
    if (RefPtr aboveCell = cell->cellAbove()) {
        // search within the above cell we found for a match
        size_t lengthSearched = 0;
        for (RefPtr textNode = TextNodeTraversal::firstWithin(*aboveCell); textNode; textNode = TextNodeTraversal::next(*textNode, aboveCell.get())) {
            if (!textNode->renderer() || textNode->renderer()->usedStyle().visibility() != UsedVisibility::Visible)
                continue;
            // For each text chunk, run the regexp
            String nodeString = textNode->data();
            int pos = regExp.searchRev(nodeString);
            if (pos >= 0) {
                if (resultDistanceFromStartOfCell)
                    *resultDistanceFromStartOfCell = lengthSearched;
                return nodeString.substring(pos, regExp.matchedLength());
            }
            lengthSearched += nodeString.length();
        }
    }

    // Any reason in practice to search all cells in that are above cell?
    if (resultDistanceFromStartOfCell)
        *resultDistanceFromStartOfCell = notFound;
    return String();
}

// FIXME: This should take an Element&.
String LocalFrame::searchForLabelsBeforeElement(const Vector<String>& labels, Element* element, size_t* resultDistance, bool* resultIsInCellAbove)
{
    ASSERT(element);
    JSC::Yarr::RegularExpression regExp = createRegExpForLabels(labels);
    // We stop searching after we've seen this many chars
    const unsigned int charsSearchedThreshold = 500;
    // This is the absolute max we search.  We allow a little more slop than
    // charsSearchedThreshold, to make it more likely that we'll search whole nodes.
    const unsigned int maxCharsSearched = 600;
    // If the starting element is within a table, the cell that contains it
    RefPtr<HTMLTableCellElement> startingTableCell;
    bool searchedCellAbove = false;

    if (resultDistance)
        *resultDistance = notFound;
    if (resultIsInCellAbove)
        *resultIsInCellAbove = false;
    
    // walk backwards in the node tree, until another element, or form, or end of tree
    int unsigned lengthSearched = 0;
    RefPtr<Node> n;
    for (n = NodeTraversal::previous(*element); n && lengthSearched < charsSearchedThreshold; n = NodeTraversal::previous(*n)) {
        // We hit another form element or the start of the form - bail out
        if (is<HTMLFormElement>(*n))
            break;

        if (auto* element = dynamicDowncast<Element>(*n); element && element->isValidatedFormListedElement())
            break;

        if (n->hasTagName(tdTag) && !startingTableCell)
            startingTableCell = downcast<HTMLTableCellElement>(n);
        else if (is<HTMLTableRowElement>(*n) && startingTableCell) {
            String result = searchForLabelsAboveCell(regExp, startingTableCell.get(), resultDistance);
            if (!result.isEmpty()) {
                if (resultIsInCellAbove)
                    *resultIsInCellAbove = true;
                return result;
            }
            searchedCellAbove = true;
        } else if (CheckedPtr renderText = dynamicDowncast<RenderText>(n->renderer()); renderText && renderText->usedStyle().visibility() == UsedVisibility::Visible) {
            // For each text chunk, run the regexp
            String nodeString = n->nodeValue();
            // add 100 for slop, to make it more likely that we'll search whole nodes
            if (lengthSearched + nodeString.length() > maxCharsSearched)
                nodeString = nodeString.right(charsSearchedThreshold - lengthSearched);
            int pos = regExp.searchRev(nodeString);
            if (pos >= 0) {
                if (resultDistance)
                    *resultDistance = lengthSearched;
                return nodeString.substring(pos, regExp.matchedLength());
            }
            lengthSearched += nodeString.length();
        }
    }

    // If we started in a cell, but bailed because we found the start of the form or the
    // previous element, we still might need to search the row above us for a label.
    if (startingTableCell && !searchedCellAbove) {
        String result = searchForLabelsAboveCell(regExp, startingTableCell.get(), resultDistance);
        if (!result.isEmpty()) {
            if (resultIsInCellAbove)
                *resultIsInCellAbove = true;
            return result;
        }
    }
    return String();
}

static String matchLabelsAgainstString(const Vector<String>& labels, const String& stringToMatch)
{
    if (stringToMatch.isEmpty())
        return String();

    RefPtr<StringImpl> mutableStringToMatch = stringToMatch.impl();

    // Make numbers and _'s in field names behave like word boundaries, e.g., "address2"
    replace(mutableStringToMatch, JSC::Yarr::RegularExpression("\\d"_s), " "_s);
    mutableStringToMatch = makeStringByReplacingAll(mutableStringToMatch, '_', ' ');
    
    JSC::Yarr::RegularExpression regExp = createRegExpForLabels(labels);
    // Use the largest match we can find in the whole string
    int pos;
    int length;
    int bestPos = -1;
    int bestLength = -1;
    int start = 0;
    do {
        pos = regExp.match(mutableStringToMatch, start);
        if (pos != -1) {
            length = regExp.matchedLength();
            if (length >= bestLength) {
                bestPos = pos;
                bestLength = length;
            }
            start = pos + 1;
        }
    } while (pos != -1);
    
    if (bestPos != -1)
        return substring(mutableStringToMatch, bestPos, bestLength);
    return String();
}
    
String LocalFrame::matchLabelsAgainstElement(const Vector<String>& labels, Element* element)
{
    // Match against the name element, then against the id element if no match is found for the name element.
    // See 7538330 for one popular site that benefits from the id element check.
    // FIXME: This code is mirrored in FrameMac.mm. It would be nice to make the Mac code call the platform-agnostic
    // code, which would require converting the NSArray of NSStrings to a Vector of Strings somewhere along the way.
    String resultFromNameAttribute = matchLabelsAgainstString(labels, element->getNameAttribute());
    if (!resultFromNameAttribute.isEmpty())
        return resultFromNameAttribute;
    
    return matchLabelsAgainstString(labels, element->attributeWithoutSynchronization(idAttr));
}

#if PLATFORM(IOS_FAMILY)

void LocalFrame::setSelectionChangeCallbacksDisabled(bool selectionChangeCallbacksDisabled)
{
    m_selectionChangeCallbacksDisabled = selectionChangeCallbacksDisabled;
}

bool LocalFrame::selectionChangeCallbacksDisabled() const
{
    return m_selectionChangeCallbacksDisabled;
}
#endif // PLATFORM(IOS_FAMILY)

bool LocalFrame::requestDOMPasteAccess(DOMPasteAccessCategory pasteAccessCategory)
{
    if (settings().javaScriptCanAccessClipboard() && settings().domPasteAllowed())
        return true;

    if (!m_doc)
        return false;

    if (editor().isPastingFromMenuOrKeyBinding())
        return true;

    if (!settings().domPasteAccessRequestsEnabled())
        return false;

    auto gestureToken = UserGestureIndicator::currentUserGesture();
    if (!gestureToken || !gestureToken->processingUserGesture() || !gestureToken->canRequestDOMPaste())
        return false;

    switch (gestureToken->domPasteAccessPolicy()) {
    case DOMPasteAccessPolicy::Granted:
        return true;
    case DOMPasteAccessPolicy::Denied:
        return false;
    case DOMPasteAccessPolicy::NotRequestedYet: {
        CheckedPtr client = editor().client();
        if (!client)
            return false;

        auto response = client->requestDOMPasteAccess(pasteAccessCategory, frameID(), protect(m_doc)->originIdentifierForPasteboard());
        gestureToken->didRequestDOMPasteAccess(response);
        switch (response) {
        case DOMPasteAccessResponse::GrantedForCommand:
        case DOMPasteAccessResponse::GrantedForGesture:
            return true;
        case DOMPasteAccessResponse::DeniedForGesture:
            return false;
        }
    }
    }

    ASSERT_NOT_REACHED();
    return false;
}

void LocalFrame::setPrinting(bool printing, FloatSize pageSize, FloatSize originalPageSize, float maximumShrinkRatio, AdjustViewSize shouldAdjustViewSize, NotifyUIProcess notifyUIProcess)
{
    if (!view() || !document())
        return;

    Frame::setPrinting(printing, pageSize, originalPageSize, maximumShrinkRatio, shouldAdjustViewSize, notifyUIProcess);

    RefPtr document = m_doc;
    document->updateRenderTreeForOwnerElementBox();
    // In setting printing, we should not validate resources already cached for the document.
    // See https://bugs.webkit.org/show_bug.cgi?id=43704
    ResourceCacheValidationSuppressor validationSuppressor(document->cachedResourceLoader());

    protect(view())->adjustMediaTypeForPrinting(printing);
    document->updateRenderViewState();

    // FIXME: Consider invoking Page::updateRendering or an equivalent.
    document->styleScope().didChangeStyleSheetEnvironment();
    document->evaluateMediaQueriesAndReportChanges();
    if (!view())
        return;

    // The forced layout below doesn't update style, so transfer the printing state to the render tree first.
    document->updateStyleIfNeeded();
    if (!view())
        return;

    Ref frameView = *view();
    // A zero pageSize.width() means the caller is entering printing state without a known
    // page geometry (e.g. WebKitLegacy's -[WebHTMLView adjustPageHeightNew:...] path used
    // when the view participates in a larger enclosing NSPrintOperation). In that case we
    // must not run pagination layout, since forceLayoutForPagination -> resizePageRectsKeepingRatio
    // asserts on a zero original width (and in release produces a degenerate layout that
    // drops text runs). Height may legitimately be zero here (e.g. the render-tree dump path
    // in RenderTreeAsText passes only a width), so don't treat that as "no geometry".
    if (shouldUsePrintingLayout() && pageSize.width() > 0)
        frameView->forceLayoutForPagination(pageSize, originalPageSize, maximumShrinkRatio, shouldAdjustViewSize);
    else {
        frameView->forceLayout();
        if (shouldAdjustViewSize == AdjustViewSize::Yes)
            frameView->adjustViewSize();
    }

    // Subframes of the one we're printing don't lay out to the page size.
    for (RefPtr child = tree().firstChild(); child; child = child->tree().nextSibling())
        child->setPrinting(printing, FloatSize(), FloatSize(), 0, shouldAdjustViewSize);
}

bool LocalFrame::shouldUsePrintingLayout() const
{
    // Only top frame being printed should be fit to page size.
    // Subframes should be constrained by parents only.
    return isPrinting() && (!tree().parent() || !tree().parent()->isPrinting());
}

FloatSize LocalFrame::resizePageRectsKeepingRatio(const FloatSize& originalSize, const FloatSize& expectedSize)
{
    FloatSize resultSize;
    if (!contentRenderer())
        return FloatSize();

    if (contentRenderer()->writingMode().isHorizontal()) {
        ASSERT(std::abs(originalSize.width()) > std::numeric_limits<float>::epsilon());
        float ratio = originalSize.height() / originalSize.width();
        resultSize.setWidth(floorf(expectedSize.width()));
        resultSize.setHeight(floorf(resultSize.width() * ratio));
    } else {
        ASSERT(std::abs(originalSize.height()) > std::numeric_limits<float>::epsilon());
        float ratio = originalSize.width() / originalSize.height();
        resultSize.setHeight(floorf(expectedSize.height()));
        resultSize.setWidth(floorf(resultSize.height() * ratio));
    }
    return resultSize;
}

const UserContentProvider* LocalFrame::userContentProvider() const
{
    auto* document = this->document();
    if (auto* documentLoader = document ? document->loader() : nullptr) {
        if (auto* userContentProvider = documentLoader->preferences().userContentProvider.get())
            return userContentProvider;
    }
    if (auto* page = this->page())
        return &page->userContentProviderForFrame();
    return nullptr;
}

UserContentProvider* LocalFrame::userContentProvider()
{
    auto* document = this->document();
    if (auto* documentLoader = document ? document->loader() : nullptr) {
        if (auto* userContentProvider = documentLoader->preferences().userContentProvider.get())
            return userContentProvider;
    }
    if (auto* page = this->page())
        return &page->userContentProviderForFrame();
    return nullptr;
}

bool LocalFrame::hasUserContentProvider(const UserContentProvider& provider)
{
    return userContentProvider() == &provider;
}

void LocalFrame::injectUserScripts(UserScriptInjectionTime injectionTime)
{
    if (loader().stateMachine().creatingInitialEmptyDocument() && !settings().shouldInjectUserScriptsInInitialEmptyDocument())
        return;

    RefPtr userContentProvider = this->userContentProvider();
    if (!userContentProvider)
        return;

    RefPtr document = this->document();
    if (!document)
        return;

#if ENABLE(APP_BOUND_DOMAINS)
    // Any user script counts as app-bound behavior, including one that can't match this document.
    if (Ref loader = this->loader(); isMainFrame() && !loader->client().shouldEnableInAppBrowserPrivacyProtections() && userContentProvider->hasUserScripts(injectionTime))
        loader->client().notifyPageOfAppBoundBehavior();
#endif

    userContentProvider->forEachUserScriptForDocument(*document, injectionTime, [this](DOMWrapperWorld& world, const UserScript& script) {
        injectUserScriptImmediately(world, script);
    });
}

void LocalFrame::injectUserScriptImmediately(DOMWrapperWorld& world, const UserScript& script)
{
    Ref loader = this->loader();

#if ENABLE(APP_BOUND_DOMAINS)
    if (loader->client().shouldEnableInAppBrowserPrivacyProtections()) {
        if (RefPtr document = this->document())
            document->addConsoleMessage(MessageSource::Security, MessageLevel::Warning, "Ignoring user script injection for non-app bound domain."_s);
        FRAME_RELEASE_LOG_ERROR(Loading, "injectUserScriptImmediately: Ignoring user script injection for non app-bound domain");
        return;
    }

    loader->client().notifyPageOfAppBoundBehavior();
#endif

    RefPtr document = this->document();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    if (script.pageID() && script.pageID() != page->identifier())
        return;

    if (script.injectedFrames() == UserContentInjectedFrames::InjectInTopFrameOnly && !isMainFrame())
        return;

    if (!script.matchesURL(UserContentURLPattern::urlForMatching(*document, script.matchParentFrame())))
        return;

    // We may attempt to add the same script more than once, so ensure it's only added once per document in a world.
    if (!document->recordInjectedUserScript(world, script))
        return;

    page->setHasInjectedUserScript();
    loader->client().willInjectUserScript(world);

    WTFBeginSignpost(this, UserScript, "injectUserScript: %" PRIVATE_LOG_STRING " (%u bytes, top frame only %d, doc start %d)", makeUTF8CString(script.debugDescription()), script.source().length(), script.injectedFrames() == UserContentInjectedFrames::InjectInTopFrameOnly, script.injectionTime() == UserScriptInjectionTime::DocumentStart);
    protect(this->script())->evaluateInWorldIgnoringException(ScriptSourceCode(script.source(), JSC::SourceTaintedOrigin::Untainted, URL(script.url())), world);
    WTFEndSignpost(this, UserScript);
}

NODELETE RenderView* LocalFrame::contentRenderer() const
{
    return document() ? document()->renderView() : nullptr;
}

LocalFrame* LocalFrame::frameForWidget(const Widget& widget)
{
    SUPPRESS_UNCOUNTED_LOCAL auto* renderer = RenderWidget::find(widget);
    if (renderer)
        return renderer->frameOwnerElement().document().frame();

    // Assume all widgets are either a FrameView or owned by a RenderWidget.
    // FIXME: That assumption is not right for scroll bars!
    return &downcast<LocalFrameView>(widget).frame();
}

void LocalFrame::clearTimers(LocalFrameView *view, Document *document)
{
    if (!view)
        return;
    protect(view->layoutContext())->unscheduleLayout();
    if (CheckedPtr timelines = document->timelinesController())
        timelines->suspendAnimations();
    view->frame().eventHandler().stopAutoscrollTimer();
}

void LocalFrame::clearTimers()
{
    clearTimers(protect(view()).get(), protect(document()).get());
}

void LocalFrame::willDetachPage()
{
    for (Ref observer : m_destructionObservers)
        observer->willDetachPage();

    // FIXME: It's unclear as to why this is called more than once, but it is,
    // so page() could be NULL.
    if (RefPtr<Page> page = this->page()) {
        CheckedRef focusController = page->focusController();
        if (focusController->focusedFrame() == this)
            focusController->setFocusedFrame(nullptr);
    }

    CheckedRef script = this->script();
    script->clearScriptObjects();
    script->updatePlatformScriptObjects();

    // We promise that the Frame is always connected to a Page while the render tree is live.
    //
    // The render tree can be torn down in a few different ways, but the two important ones are:
    //
    // - When calling Frame::setView() with a null FrameView*. This is always done before calling
    //   Frame::willDetachPage (this function.) Hence the assertion below.
    //
    // - When adding a document to the back/forward cache, the tree is torn down before instantiating
    //   the CachedPage+CachedFrame object tree.
    ASSERT(!document() || !document()->renderView());
}

void LocalFrame::willBeReplacedByRemoteFrame()
{
    if (!m_cachedPageCount) {
        loader().detachFromParent();
        return;
    }

    ASSERT(isMainFrame());
    ASSERT(m_doc && m_doc->backForwardCacheState() == Document::InBackForwardCache);
    ASSERT(!tree().firstChild());
    ASSERT(!m_existsOnlyForCachedPages);
    m_existsOnlyForCachedPages = true;

    InspectorInstrumentation::frameDetachedFromParent(*this);

    if (RefPtr page = this->page()) {
        page->removeRootFrame(*this);
        if (RefPtr scrollingCoordinator = page->scrollingCoordinator())
            scrollingCoordinator->rootFrameWasRemoved(frameID());
    }

#if ASSERT_ENABLED
    setFrameExistsOnlyForCachedPages(*this, true);
#endif
}

void LocalFrame::willReplaceRemoteFrame()
{
    ASSERT(isMainFrame());
    ASSERT(m_existsOnlyForCachedPages);
    m_existsOnlyForCachedPages = false;

#if ASSERT_ENABLED
    setFrameExistsOnlyForCachedPages(*this, false);
#endif

    if (RefPtr page = this->page())
        page->addRootFrame(*this);
}

String LocalFrame::displayStringModifiedByEncoding(const String& str) const
{
    return document() ? protect(document())->displayStringModifiedByEncoding(str) : str;
}

VisiblePosition LocalFrame::visiblePositionForPoint(const IntPoint& framePoint) const
{
    constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    HitTestResult result = eventHandler().hitTestResultAtPoint(framePoint, hitType);
    RefPtr node = result.innerNonSharedNode();
    if (!node)
        return VisiblePosition();
    CheckedPtr renderer = node->renderer();
    if (!renderer)
        return VisiblePosition();
    auto visiblePos = renderer->visiblePositionForPoint(result.localPoint(), HitTestSource::User);
    if (visiblePos.isNull())
        visiblePos = firstPositionInOrBeforeNode(node.get());
    return visiblePos;
}

HitTestResult LocalFrame::hitTestResultAtPoint(IntPoint point, OptionSet<HitTestRequest::Type> hitType)
{
    IntPoint pointInContents = protect(view())->windowToContents(point);

    if (hitType.isEmpty())
        return HitTestResult { pointInContents };

    return eventHandler().hitTestResultAtPoint(pointInContents, hitType);
}

Document* LocalFrame::documentAtPoint(const IntPoint& point)
{
    if (!view())
        return nullptr;

    OptionSet<HitTestRequest::Type> hitType;
    if (contentRenderer()) {
        hitType = { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowChildFrameContent };
    }

    auto result = hitTestResultAtPoint(point, hitType);

    return result.innerNode() ? &result.innerNode()->document() : 0;
}

std::optional<SimpleRange> LocalFrame::rangeForPoint(const IntPoint& framePoint)
{
    auto position = visiblePositionForPoint(framePoint);

    SUPPRESS_UNCOUNTED_LOCAL auto containerText = position.deepEquivalent().containerText();
    if (!containerText || !containerText->renderer() || containerText->renderer()->style().usedUserSelect() == UserSelect::None)
        return std::nullopt;

    if (auto previousCharacterRange = makeSimpleRange(position.previous(), position)) {
        if (protect(editor())->firstRectForRange(*previousCharacterRange).contains(framePoint))
            return *previousCharacterRange;
    }

    if (auto nextCharacterRange = makeSimpleRange(position, position.next())) {
        if (protect(editor())->firstRectForRange(*nextCharacterRange).contains(framePoint))
            return *nextCharacterRange;
    }

    return std::nullopt;
}

void LocalFrame::createView(const IntSize& viewportSize, const std::optional<Color>& backgroundColor, const IntSize& fixedLayoutSize, bool useFixedLayout, ScrollbarMode horizontalScrollbarMode, bool horizontalLock, ScrollbarMode verticalScrollbarMode, bool verticalLock)
{
    ASSERT(page());

    bool isRootFrame = this->isRootFrame();

    if (isRootFrame && view())
        protect(view())->setParentVisible(false);

    setView(nullptr);

    RefPtr<LocalFrameView> frameView;
    if (isRootFrame) {
        frameView = LocalFrameView::create(*this, viewportSize);
        frameView->setFixedLayoutSize(fixedLayoutSize);
        frameView->setUseFixedLayout(useFixedLayout);
    } else
        frameView = LocalFrameView::create(*this);

    frameView->setScrollbarModes(horizontalScrollbarMode, verticalScrollbarMode, horizontalLock, verticalLock);

    setView(frameView.copyRef());

    frameView->updateBackgroundRecursively(backgroundColor);

    if (isRootFrame)
        frameView->setParentVisible(true);

    if (CheckedPtr ownerRenderer = this->ownerRenderer())
        ownerRenderer->setWidget(frameView);

    protect(view())->setCanHaveScrollbars(scrollingMode() != ScrollbarMode::AlwaysOff);
}

LocalDOMWindow* LocalFrame::window() const
{
    return document() ? document()->window() : nullptr;
}

void LocalFrame::disposeOfForwardNavigationEntriesInParents(FrameIdentifier navigatedFrameID, BackForwardItemIdentifier itemID)
{
    if (RefPtr window = this->window())
        protect(window->navigation())->recursivelyDisposeOfForwardEntriesInParents(itemID, navigatedFrameID);
}

DOMWindow* LocalFrame::virtualWindow() const
{
    return window();
}

void LocalFrame::reinitializeDocumentSecurityContext()
{
    if (RefPtr document = this->document())
        document->initSecurityContext();
}

void LocalFrame::disconnectView()
{
    setView(nullptr);
}

FrameView* LocalFrame::virtualView() const
{
    return m_view.get();
}

FrameLoaderClient& LocalFrame::loaderClient()
{
    return loader().client();
}

URL LocalFrame::urlForConsoleLog() const
{
    RefPtr document = this->document();
    if (!document)
        return { };
    return document->url();
}

String LocalFrame::trackedRepaintRectsAsText() const
{
    if (!m_view)
        return String();
    return protect(view())->trackedRepaintRectsAsText();
}

void LocalFrame::setPageZoomFactor(float factor)
{
    setPageAndTextZoomFactors(factor, m_textZoomFactor);
}

void LocalFrame::setTextZoomFactor(float factor)
{
    setPageAndTextZoomFactors(m_pageZoomFactor, factor);
}

void LocalFrame::setPageAndTextZoomFactors(float pageZoomFactor, float textZoomFactor)
{
    if (m_pageZoomFactor == pageZoomFactor && m_textZoomFactor == textZoomFactor)
        return;

    RefPtr page = this->page();
    if (!page)
        return;

    RefPtr document = this->document();
    if (!document)
        return;

    protect(editor())->dismissCorrectionPanelAsIgnored();

    // Respect SVGs zoomAndPan="disabled" property in standalone SVG documents.
    // FIXME: How to handle compound documents + zoomAndPan="disabled"? Needs SVG WG clarification.
    if (RefPtr svgDocument = dynamicDowncast<SVGDocument>(*document); svgDocument && !svgDocument->zoomAndPanEnabled())
        return;

    std::optional<ScrollPosition> scrollPositionAfterZoomed;
    if (m_pageZoomFactor != pageZoomFactor) {
        // Compute the scroll position with scale after zooming to stay the same position in the content.
        if (RefPtr view = this->view()) {
            scrollPositionAfterZoomed = view->scrollPosition();
            scrollPositionAfterZoomed->scale(pageZoomFactor / m_pageZoomFactor);
        }
    }
    m_pageZoomFactor = pageZoomFactor;
    m_textZoomFactor = textZoomFactor;

    // The Style::ComputedStyle cached on Document for initial value fallback must be invalidated on
    // text zoom changes to ensure default font sizes are updated appropriately.
    document->invalidateCachedInitialStyle();

    document->resolveStyle(Document::ResolveStyleType::Rebuild);

    for (RefPtr child = tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(child.get()))
            localFrame->setPageAndTextZoomFactors(m_pageZoomFactor, m_textZoomFactor);
    }

    if (RefPtr view = this->view()) {
        if (document->renderView() && document->renderView()->needsLayout() && view->didFirstLayout())
            protect(view->layoutContext())->layout();

        // Scrolling to the calculated position must be done after the layout.
        if (scrollPositionAfterZoomed)
            view->setScrollPosition(scrollPositionAfterZoomed.value());
    }
}

void LocalFrame::frameOwnerZoomDidChange()
{
    // https://github.com/w3c/csswg-drafts/issues/9644
    RefPtr parentFrame = tree().parent();
    auto frameOwnerZoomFactor = parentFrame ? parentFrame->frameOwnerZoomFactorForChild(*this) : 1.0f;
    if (frameOwnerZoomFactor == m_frameOwnerZoomFactor)
        return;
    m_frameOwnerZoomFactor = frameOwnerZoomFactor;
    if (RefPtr document = this->document())
        document->scheduleFullStyleRebuild();
}

float LocalFrame::frameOwnerZoomFactorForChild(const Frame& child) const
{
    // The frame owner zoom factor for a child frame is the accumulated CSS zoom
    // applied to the frame element. On the ComputedStyle, the used zoom also
    // includes the page zoom factor, so we must divide it out to get back to
    // the accumulated CSS zoom value.
    if (CheckedPtr ownerRenderer = child.ownerRenderer())
        return ownerRenderer->style().usedZoom() / m_pageZoomFactor;

    return 1.0;
}

void LocalFrame::suspendActiveDOMObjectsAndAnimations()
{
    bool wasSuspended = activeDOMObjectsAndAnimationsSuspended();

    m_activeDOMObjectsAndAnimationsSuspendedCount++;

    if (wasSuspended)
        return;

    // FIXME: Suspend/resume calls will not match if the frame is navigated, and gets a new document.
    clearTimers(); // Suspends animations and pending relayouts.
    if (RefPtr document = m_doc)
        document->suspendScheduledTasks(ReasonForSuspension::PageWillBeSuspended);
}

void LocalFrame::resumeActiveDOMObjectsAndAnimations()
{
    if (!activeDOMObjectsAndAnimationsSuspended())
        return;

    m_activeDOMObjectsAndAnimationsSuspendedCount--;

    if (activeDOMObjectsAndAnimationsSuspended())
        return;

    if (!m_doc)
        return;

    Ref document = *m_doc;
    // FIXME: Suspend/resume calls will not match if the frame is navigated, and gets a new document.
    document->resumeScheduledTasks(ReasonForSuspension::PageWillBeSuspended);

    // Frame::clearTimers() suspended animations and pending relayouts.

    if (CheckedPtr timelines = document->timelinesController())
        timelines->resumeAnimations();
    if (RefPtr view = m_view)
        protect(view->layoutContext())->scheduleLayout();
}

void LocalFrame::deviceOrPageScaleFactorChanged()
{
    for (auto* child = tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (auto* localFrame = dynamicDowncast<LocalFrame>(child))
            localFrame->deviceOrPageScaleFactorChanged();
    }

    if (RefPtr document = this->document())
        document->updateRenderViewState();

    if (CheckedPtr root = contentRenderer())
        protect(root->compositor())->deviceOrPageScaleFactorChanged();
}

void LocalFrame::dropChildren()
{
    ASSERT(isMainFrame());
    while (RefPtr child = tree().firstChild())
        tree().removeChild(*child);
}

FloatSize LocalFrame::screenSize() const
{
    if (m_overrideScreenSize)
        return m_overrideScreenSize->size;

    auto defaultSize = screenRect(protect(view()).get()).size();

    if (settings().shouldReportViewportSizeAsScreenSize()) {
        if (RefPtr view = this->view()) {
            auto unobscuredSize = view->unobscuredContentRectIncludingScrollbars().size();
            return {
                static_cast<float>(view->mapFromLayoutToCSSUnits(unobscuredSize.width())),
                static_cast<float>(view->mapFromLayoutToCSSUnits(unobscuredSize.height()))
            };
        }
        return defaultSize;
    }

    RefPtr document = this->document();
    if (!document)
        return defaultSize;

    RefPtr page = this->page();
    if (!page)
        return defaultSize;

    if (page->shouldApplyScreenFingerprintingProtections(*document))
        return page->chrome().client().screenSizeForFingerprintingProtections(*this, defaultSize);

    return defaultSize;
}

void LocalFrame::setOverrideScreenSize(FloatSize&& screenSize)
{
    if (m_overrideScreenSize && m_overrideScreenSize->size == screenSize)
        return;

    m_overrideScreenSize = makeUnique<OverrideScreenSize>(OverrideScreenSize { WTF::move(screenSize) });
    if (RefPtr document = this->document())
        document->updateViewportArguments();
}

void LocalFrame::selfOnlyRef()
{
    ASSERT(isMainFrame());
    if (m_selfOnlyRefCount++)
        return;

    ref();
}

void LocalFrame::selfOnlyDeref()
{
    ASSERT(isMainFrame());
    ASSERT(m_selfOnlyRefCount);
    if (--m_selfOnlyRefCount)
        return;

    if (hasOneRef())
        dropChildren();

    deref();
}

String LocalFrame::debugDescription() const
{
    StringBuilder builder;

    builder.append("Frame 0x"_s, hex(reinterpret_cast<uintptr_t>(this), Lowercase));
    if (isMainFrame())
        builder.append(" (main frame)"_s);

    if (RefPtr document = this->document())
        builder.append(' ', document->documentURI());
    
    return builder.toString();
}

TextStream& operator<<(TextStream& ts, const LocalFrame& frame)
{
    ts << frame.debugDescription();
    return ts;
}

void LocalFrame::resetScript()
{
    ASSERT(windowProxy().frame() == this);
    protect(windowProxy())->detachFromFrame();
    resetWindowProxy();
    m_script = makeUniqueRef<ScriptController>(*this);
}

LocalFrame* LocalFrame::fromJSContext(JSContextRef context)
{
    JSC::JSGlobalObject* globalObjectObj = toJS(context);
    if (auto* window = dynamicDowncast<JSDOMWindow>(globalObjectObj))
        return dynamicDowncast<LocalFrame>(window->wrapped().frame());
    if (auto* serviceWorkerGlobalScope = dynamicDowncast<JSServiceWorkerGlobalScope>(globalObjectObj))
        return protect(serviceWorkerGlobalScope->wrapped())->serviceWorkerPage() ? dynamicDowncast<LocalFrame>(protect(serviceWorkerGlobalScope->wrapped())->serviceWorkerPage()->mainFrame()) : nullptr;
    return nullptr;
}

Frame* LocalFrame::contentFrameFromWindowOrFrameElement(JSContextRef context, JSValueRef valueRef)
{
    ASSERT(context);
    ASSERT(valueRef);

    JSC::JSGlobalObject* globalObject = toJS(context);
    JSC::JSValue value = toJS(globalObject, valueRef);

    if (RefPtr window = JSDOMWindow::toWrapped(globalObject->vm(), value))
        return window->frame();

    auto* jsNode = dynamicDowncast<JSNode>(value);
    if (!jsNode)
        return nullptr;

    RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(jsNode->wrapped());
    return frameOwner ? frameOwner->contentFrame() : nullptr;
}

bool LocalFrame::isWindowOrFrameElement(JSContextRef context, JSValueRef valueRef)
{
    ASSERT(context);
    ASSERT(valueRef);

    JSC::JSGlobalObject* globalObject = toJS(context);
    JSC::JSValue value = toJS(globalObject, valueRef);

    if (JSDOMWindow::toWrapped(globalObject->vm(), value))
        return true;

    auto* jsNode = dynamicDowncast<JSNode>(value);
    return jsNode && is<HTMLFrameOwnerElement>(jsNode->wrapped());
}

void LocalFrame::documentURLOrOriginDidChange()
{
    if (!isMainFrame())
        return;

    RefPtr page = this->page();
    RefPtr document = this->document();
    if (page && document)
        page->setMainFrameURLAndOrigin(document->url(), protect(document->securityOrigin()));
}

bool LocalFrame::dispatchLoadEventToRemoteParent()
{
    if (!is<RemoteFrame>(tree().parent()))
        return false;
    loader().client().dispatchLoadEventToOwnerElementInAnotherProcess();
    return true;
}

void LocalFrame::dispatchLoadEventToParent()
{
    if (dispatchLoadEventToRemoteParent())
        return;
    if (RefPtr owner = ownerElement())
        owner->dispatchEvent(Event::create(eventNames().loadEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

#if ENABLE(DATA_DETECTION)

DataDetectionResultsStorage& LocalFrame::dataDetectionResults()
{
    if (!m_dataDetectionResults)
        lazyInitialize(m_dataDetectionResults, makeUnique<DataDetectionResultsStorage>());
    return *m_dataDetectionResults;
}

#endif

void LocalFrame::frameWasDisconnectedFromOwner() const
{
    if (!m_doc)
        return;

    for (auto& jsWindowProxy : protect(windowProxy())->jsWindowProxiesAsVector()) {
        if (auto* jsDOMWindow = dynamicDowncast<JSDOMWindowBase>(jsWindowProxy->window()))
            jsDOMWindow->setAssociatedContextIsFullyActive(false);
    }

    // Skip while in the back/forward cache: such a document is cleared and removed by
    // CachedFrame::destroy, so running willBeRemovedFromFrame here would fire it while still
    // cached (matches the guards in setView() and setDocument()).
    if (m_doc->backForwardCacheState() != Document::InBackForwardCache)
        protect(document())->willBeRemovedFromFrame();
}

void LocalFrame::storageAccessExceptionReceivedForDomain(const RegistrableDomain& domain)
{
    if (!m_storageAccessExceptionDomains)
        lazyInitialize(m_storageAccessExceptionDomains, makeUnique<HashSet<RegistrableDomain>>());
    m_storageAccessExceptionDomains->add(domain);
}

bool LocalFrame::requestSkipUserActivationCheckForStorageAccess(const RegistrableDomain& domain)
{
    if (!m_storageAccessExceptionDomains)
        return false;

    auto iter = m_storageAccessExceptionDomains->find(domain);
    if (iter == m_storageAccessExceptionDomains->end())
        return false;

    // We only allow the domain to skip check once.
    m_storageAccessExceptionDomains->remove(iter);
    return true;
}

String LocalFrame::customUserAgent() const
{
    if (auto* documentLoader = loader().activeDocumentLoader())
        return documentLoader->customUserAgent();
    return { };
}

String LocalFrame::customUserAgentAsSiteSpecificQuirks() const
{
    if (auto* documentLoader = loader().activeDocumentLoader())
        return documentLoader->customUserAgentAsSiteSpecificQuirks();
    return { };
}

String LocalFrame::customNavigatorPlatform() const
{
    if (auto* documentLoader = loader().activeDocumentLoader())
        return documentLoader->customNavigatorPlatform();
    return { };
}

OptionSet<AdvancedPrivacyProtections> LocalFrame::advancedPrivacyProtections() const
{
    if (auto* documentLoader = loader().activeDocumentLoader())
        return documentLoader->advancedPrivacyProtections();
    return { };
}

bool LocalFrame::allowPrivacyProxy() const
{
    if (RefPtr documentLoader = loader().activeDocumentLoader())
        return documentLoader->allowPrivacyProxy();
    return true;
}

AutoplayPolicy LocalFrame::autoplayPolicy() const
{
    if (auto* documentLoader = loader().activeDocumentLoader())
        return documentLoader->autoplayPolicy();
    return AutoplayPolicy::Default;
}

ColorSchemePreference LocalFrame::colorSchemePreference() const
{
    if (auto* documentLoader = loader().documentLoader())
        return documentLoader->colorSchemePreference();
    return ColorSchemePreference::NoPreference;
}

SandboxFlags LocalFrame::effectiveSandboxFlags() const
{
    auto effectiveSandboxFlags = m_sandboxFlags;
    if (auto* document = this->document())
        effectiveSandboxFlags.add(document->sandboxFlags());
    return effectiveSandboxFlags;
}

void LocalFrame::updateSandboxFlags(SandboxFlags flags, NotifyUIProcess notifyUIProcess)
{
    Frame::updateSandboxFlags(flags, notifyUIProcess);
    m_sandboxFlags = flags;
}

ReferrerPolicy LocalFrame::effectiveReferrerPolicy() const
{
    // Policy will be the one passed in from parent frame or opener.
    // Otherwise, use default.
    return resolveEmptyReferrerPolicy(m_parentFrameOrOpenerReferrerPolicy);
}

void LocalFrame::updateReferrerPolicy(ReferrerPolicy referrerPolicy)
{
    m_parentFrameOrOpenerReferrerPolicy = referrerPolicy;
    m_doc->setReferrerPolicy(referrerPolicy);
}

void LocalFrame::updateScrollingMode()
{
    if (!ownerElement())
        return;
    m_scrollingMode = protect(ownerElement())->scrollingMode();
    if (RefPtr view = this->view())
        view->setCanHaveScrollbars(m_scrollingMode != ScrollbarMode::AlwaysOff);
}

void LocalFrame::setScrollingMode(ScrollbarMode scrollingMode)
{
    m_scrollingMode = scrollingMode;
    if (RefPtr view = this->view())
        view->setCanHaveScrollbars(m_scrollingMode != ScrollbarMode::AlwaysOff);
}

void LocalFrame::reportMixedContentViolation(bool blocked, const URL& target) const
{
    RefPtr document = this->document();
    if (!document)
        return;

    auto message = MixedContentChecker::mixedContentViolationMessage(document->settings().iPAddressAndLocalhostMixedContentUpgradeTestingEnabled(), blocked, document->url(), target);

    document->addConsoleMessage(MessageSource::Security, MessageLevel::Warning, message);
}

#if ENABLE(CONTENT_EXTENSIONS)

static String generateResourceMonitorErrorHTML(OptionSet<ColorScheme> colorScheme)
{
#if ENABLE(HEAVY_AD_UNLOADING)
    constexpr auto shieldIconSvg = R"(
        <svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 94.63 100" style="overflow: visible">
            <rect x="0" y="-15" width="94.63" height="120" fill-opacity="0" />
            <g>
                <path
                d="M46.387 84.785C46.924 84.785 47.9 84.59 48.975 84.004C70.898 71.992 78.662 66.523 78.662 52.07L78.662 22.676C78.662 18.672 76.758 17.451 73.731 16.133C69.775 14.424 53.613 8.711 49.658 7.344C48.633 7.002 47.51 6.758 46.387 6.758C45.264 6.758 44.092 7.1 43.115 7.344C39.16 8.32 22.998 14.473 19.043 16.133C16.016 17.402 14.111 18.672 14.111 22.676L14.111 52.07C14.111 66.523 21.875 71.943 43.799 84.004C44.873 84.59 45.85 84.785 46.387 84.785ZM46.387 76.777C45.801 76.777 45.215 76.631 43.897 75.898C26.27 65.352 21.045 62.227 21.045 50.361L21.045 23.994C21.045 23.115 21.24 22.725 22.022 22.383C28.272 19.941 38.818 16.572 45.068 14.082C45.557 13.887 45.996 13.838 46.387 13.838C46.777 13.838 47.217 13.887 47.705 14.082C53.906 16.572 64.307 20.234 70.703 22.383C71.533 22.676 71.68 23.115 71.68 23.994L71.68 50.361C71.68 62.227 66.455 65.352 48.828 75.898C47.559 76.631 46.973 76.777 46.387 76.777Z"
                fill="#7d7d7d"
                fill-opacity="1"
                />
                <path
                d="M33.545 60.371C34.473 60.371 35.352 60.029 35.986 59.346L46.387 48.897L56.836 59.346C57.422 59.981 58.301 60.371 59.277 60.371C61.231 60.371 62.744 58.809 62.744 56.856C62.744 55.879 62.402 55.049 61.719 54.414L51.318 44.014L61.768 33.516C62.5 32.783 62.793 32.051 62.793 31.123C62.793 29.17 61.231 27.607 59.326 27.607C58.447 27.607 57.666 27.949 56.982 28.682L46.387 39.18L35.889 28.731C35.254 28.047 34.473 27.705 33.545 27.705C31.592 27.705 30.029 29.219 30.029 31.172C30.029 32.1 30.42 32.93 31.104 33.565L41.504 44.014L31.104 54.463C30.42 55.049 30.029 55.928 30.029 56.856C30.029 58.809 31.592 60.371 33.545 60.371Z"
                fill="#7d7d7d"
                fill-opacity="1"
                />
            </g>
        </svg>
    )"_s;

    constexpr auto lightAndDarkColorScheme = ":root { color-scheme: only dark }"_s;
    constexpr auto darkOnlyColorScheme = ":root { color-scheme: only dark }"_s;
    constexpr auto empty = ""_s;

    bool needDarkStyle = colorScheme.contains(ColorScheme::Dark);
    bool needLightStyle = !needDarkStyle || colorScheme.contains(ColorScheme::Light);
    bool conditionalStyle = needDarkStyle && needLightStyle;

    const auto& colorSchemeStyle = conditionalStyle ? lightAndDarkColorScheme : needDarkStyle ? darkOnlyColorScheme : empty;
    const auto& darkStyleOpen = conditionalStyle ? "@media (prefers-color-scheme: dark) { "_s : empty;
    const auto& darkStyleClose = conditionalStyle ? "} "_s : empty;

    const auto darkStyle = R"(
        a {
            color: #EBEBF599;
            background-color: #1C1C1EFF;
            border: 0.5px solid #3A3A3CFF;
        }
        p { color: white }
    )"_s;

    const auto helpMessage = WEB_UI_STRING("Ad hidden for using significant resources", "Heavy Ad Unloaded frame: description html");

    return makeString(R"(
        <meta charset="utf8" />
        <style>
            * { box-sizing: border-box; }
            )"_s,
            colorSchemeStyle,
            R"(
            html,body { height: 100vh; margin: 0; padding: 0; }
            a, div {
                width: 100%;
                height: 100%;
                padding: 2px;

                font-family: system-ui;
                font-size: 0.8rem;
                text-align: center;

                display: flex;
                justify-content: center;
                align-items: center;
                cursor: default;

                color: #3C3C4399 /* -apple-system-secondary-label */;
                background-color: #F2F2F7FF /* systemGray6 rgb(242, 242, 247) */;
                border: 0.5px solid #D1D1D6FF /* systemGray4 rgb(198, 198, 203) */;
            }
            svg {
                width: 20px;
                height: 20px;
                vertical-align: middle;
            }
            p { display: none; color: black }
            )"_s,
            darkStyleOpen,
            (needDarkStyle ? darkStyle : empty),
            darkStyleClose,
            R"(
            @media (width < 60px)          { .L, .M { display: none; } }
            @media (60px <= width < 160px) { .L, .S { display: none; } }
            @media (width >= 160px)        { .S, .M { display: none; } }
        </style>
        <div class="L"><span>)"_s,
            shieldIconSvg,
            helpMessage,
        R"(<span></div>
        <a class="M" title=")"_s, helpMessage, R"("><span>)"_s,
            shieldIconSvg,
            R"(<br />)"_s,
            WEB_UI_STRING("Ad hidden", "Heavy Ad Unloaded frame: short description html"),
        R"(</span></a>
        <a class="S"title=")"_s, helpMessage, R"(">)"_s,
            shieldIconSvg,
        R"(</a>)"_s,
        "<p></p>"_s // This empty <p> tag is required for LayoutTest
    );
#else
    constexpr auto lightAndDarkColorScheme = ":root { color-scheme: light dark } "_s;
    constexpr auto darkOnlyColorScheme = ":root { color-scheme: only dark } "_s;
    constexpr auto lightStyle = "p { color: black } "_s;
    constexpr auto darkStyle = "p { color: white } "_s;
    constexpr auto empty = ""_s;

    bool needDarkStyle = colorScheme.contains(ColorScheme::Dark);
    bool needLightStyle = !needDarkStyle || colorScheme.contains(ColorScheme::Light);
    bool conditionalStyle = needDarkStyle && needLightStyle;

    const auto& colorSchemeStyle = conditionalStyle ? lightAndDarkColorScheme : needDarkStyle ? darkOnlyColorScheme : empty;
    const auto& darkStyleOpen = conditionalStyle ? "@media (prefers-color-scheme: dark) { "_s : empty;
    const auto& darkStyleClose = conditionalStyle ? "} "_s : empty;

    return makeString(
        "<style> body { background-color: gray }"_s,
        colorSchemeStyle,
        lightStyle,
        darkStyleOpen,
        (needDarkStyle ? darkStyle : empty),
        darkStyleClose,
        "</style><p>"_s,
        WEB_UI_STRING("This frame is hidden for using too many system resources.", "Description HTML for frame unloaded by ResourceMonitor"),
        "</p>"_s
    );
#endif
}

static DiagnosticLoggingClient::ValueDictionary valueDictionaryForResult(bool unloaded)
{
    DiagnosticLoggingClient::ValueDictionary dictionary;
    dictionary.set(DiagnosticLoggingKeys::unloadCountKey(), (unloaded ? 1 : 0));
    dictionary.set(DiagnosticLoggingKeys::unloadPreventedByThrottlerCountKey(), unloaded ? 0 : 1);
    dictionary.set(DiagnosticLoggingKeys::unloadPreventedByStickyActivationCountKey(), 0);
    return dictionary;
}

void LocalFrame::applyResourceMonitorErrorToIFrameElement(HTMLIFrameElement& iframeElement)
{
    OptionSet<ColorScheme> colorScheme { ColorScheme::Light };

#if ENABLE(DARK_MODE_CSS)
    if (CheckedPtr style = iframeElement.existingComputedStyle())
        colorScheme = protect(iframeElement.document())->resolvedColorScheme(style);
#endif

    iframeElement.setSrcdoc(generateResourceMonitorErrorHTML(colorScheme), SubstituteData::SessionHistoryVisibility::Hidden);
}

void LocalFrame::showResourceMonitoringError()
{
    RefPtr document = this->document();
    if (!document)
        return;

    URL url = document->url();
    URL mainFrameURL;
    if (RefPtr page = this->page()) {
        mainFrameURL = page->mainFrameURL();
        protect(page->diagnosticLoggingClient())->logDiagnosticMessageWithValueDictionary(DiagnosticLoggingKeys::iframeResourceMonitoringKey(), "IFrame ResourceMonitoring Unloaded"_s, valueDictionaryForResult(true), ShouldSample::No);
    }

    FRAME_RELEASE_LOG(ResourceMonitoring, "Detected excessive network usage in frame at %" SENSITIVE_LOG_STRING " and main frame at %" SENSITIVE_LOG_STRING ": unloading", url.isValid() ? protect(url.string()) : "invalid"_si, mainFrameURL.isValid() ? protect(mainFrameURL.string()) : "invalid"_si);

    document->addConsoleMessage(MessageSource::ContentBlocker, MessageLevel::Error, makeString("Frame was unloaded because its network usage exceeded the limit: "_s, ResourceMonitorChecker::singleton().networkUsageThreshold(), " bytes, url="_s, protect(url.string())));

    for (RefPtr<Frame> frame = this; frame; frame = frame->tree().traverseNext()) {
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame)) {
            if (RefPtr window = localFrame->window())
                window->removeAllEventListeners();
        }
    }

    if (RefPtr iframeElement = dynamicDowncast<HTMLIFrameElement>(ownerElement())) {
        applyResourceMonitorErrorToIFrameElement(*iframeElement);
        return;
    }

    // Owner element lives in another process under site isolation; route the unload via the loader client.
    loader().client().applyMonitorUnloadToOwnerFrame(IFrameUnloadReason::ResourceMonitor);
}

void LocalFrame::reportResourceMonitoringWarning()
{
    URL url;
    URL mainFrameURL;
    if (RefPtr document = this->document())
        url = document->url();
    if (RefPtr page = this->page()) {
        mainFrameURL = page->mainFrameURL();
        protect(page->diagnosticLoggingClient())->logDiagnosticMessageWithValueDictionary(DiagnosticLoggingKeys::iframeResourceMonitoringKey(), "IFrame ResourceMonitoring Throttled"_s, valueDictionaryForResult(false), ShouldSample::No);
    }

    FRAME_RELEASE_LOG(ResourceMonitoring, "Detected excessive network usage in frame at %" SENSITIVE_LOG_STRING " and main frame at %" SENSITIVE_LOG_STRING ": not unloading due to global limits", url.isValid() ? protect(url.string()) : "invalid"_si, mainFrameURL.isValid() ? protect(mainFrameURL.string()) : "invalid"_si);

    if (RefPtr document = this->document())
        document->addConsoleMessage(MessageSource::ContentBlocker, MessageLevel::Warning, "Frame's network usage exceeded the limit."_s);
}

#endif

static String generateFrameMemoryMonitorErrorHTML(OptionSet<ColorScheme> colorScheme)
{
    constexpr auto lightAndDarkColorScheme = ":root { color-scheme: light dark } "_s;
    constexpr auto darkOnlyColorScheme = ":root { color-scheme: only dark } "_s;
    constexpr auto lightStyle = "p { color: black } "_s;
    constexpr auto darkStyle = "p { color: white } "_s;
    constexpr auto empty = ""_s;

    bool needDarkStyle = colorScheme.contains(ColorScheme::Dark);
    bool needLightStyle = !needDarkStyle || colorScheme.contains(ColorScheme::Light);
    bool conditionalStyle = needDarkStyle && needLightStyle;

    const auto& colorSchemeStyle = conditionalStyle ? lightAndDarkColorScheme : needDarkStyle ? darkOnlyColorScheme : empty;
    const auto& darkStyleOpen = conditionalStyle ? "@media (prefers-color-scheme: dark) { "_s : empty;
    const auto& darkStyleClose = conditionalStyle ? "} "_s : empty;

    return makeString(
        "<style> body { background-color: gray }"_s,
        colorSchemeStyle,
        lightStyle,
        darkStyleOpen,
        (needDarkStyle ? darkStyle : empty),
        darkStyleClose,
        "</style><p>"_s,
        WEB_UI_STRING("This frame is hidden for using too many system resources.", "Description HTML for frame unloaded by ResourceMonitor"),
        "</p>"_s
    );
}

void LocalFrame::applyMemoryMonitorErrorToIFrameElement(HTMLIFrameElement& iframeElement)
{
    OptionSet<ColorScheme> colorScheme { ColorScheme::Light };

#if ENABLE(DARK_MODE_CSS)
    if (CheckedPtr style = iframeElement.existingComputedStyle())
        colorScheme = protect(iframeElement.document())->resolvedColorScheme(style);
#endif

    iframeElement.setSrcdoc(generateFrameMemoryMonitorErrorHTML(colorScheme), SubstituteData::SessionHistoryVisibility::Hidden);
}

void LocalFrame::showMemoryMonitorError()
{
    if (!this->document())
        return;

    for (RefPtr<Frame> frame = this; frame; frame = frame->tree().traverseNext()) {
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame)) {
            if (RefPtr window = localFrame->window())
                window->removeAllEventListeners();
        }
    }

    if (RefPtr iframeElement = dynamicDowncast<HTMLIFrameElement>(ownerElement())) {
        applyMemoryMonitorErrorToIFrameElement(*iframeElement);
        return;
    }

    // Owner element lives in another process under site isolation; route the unload via the loader client.
    loader().client().applyMonitorUnloadToOwnerFrame(IFrameUnloadReason::MemoryMonitor);
}

bool LocalFrame::frameCanCreatePaymentSession() const
{
#if ENABLE(APPLE_PAY)
    if (RefPtr documentLoader = loader().activeDocumentLoader())
        return PaymentSession::isSecureForSession(documentLoader->response().url(), documentLoader->response().certificateInfo());
    return false;
#else
    return false;
#endif
}

SecurityOrigin* LocalFrame::frameDocumentSecurityOrigin() const
{
    if (RefPtr document = this->document())
        return &document->securityOrigin();

    return nullptr;
}

std::optional<DocumentSecurityPolicy> LocalFrame::frameDocumentSecurityPolicy() const
{
    RefPtr document = this->document();
    if (!document)
        return std::nullopt;

    CheckedPtr contentSecurityPolicy = document->contentSecurityPolicy();
    bool hasUpgradeInsecureRequests = contentSecurityPolicy && contentSecurityPolicy->upgradeInsecureRequests();
    return DocumentSecurityPolicy { document->crossOriginEmbedderPolicy(), document->crossOriginOpenerPolicy(), document->isSecureContext() ? IsSecureContext::Yes : IsSecureContext::No, document->agentClusterIdentifier(), document->isSandboxed(SandboxFlag::Origin), document->shouldEnforceContentDispositionAttachmentSandbox(), hasUpgradeInsecureRequests };
}

std::optional<AgentClusterIdentifier> LocalFrame::frameAgentClusterIdentifier() const
{
    RefPtr document = this->document();
    return document ? document->agentClusterIdentifier() : std::nullopt;
}

String LocalFrame::frameURLProtocol() const
{
    if (RefPtr document = this->document())
        return document->url().protocol().toString();

    return ""_s;
}

FrameAncestorRange<Frame> ancestorFramesOfPossiblyProvisionalFrame(const LocalFrame& frame)
{
    if (RefPtr parent = frame.tree().parent())
        return inclusiveAncestorFrames(parent.get());
    return inclusiveAncestorFrames(protect(frame.loader().client())->provisionalParentFrame().get());
}

#if PLATFORM(COCOA)

static bool nodeIsMouseFocusable(Node& node)
{
    auto* element = dynamicDowncast<Element>(node);
    if (!element)
        return false;

    if (element->isMouseFocusable())
        return true;

    if (RefPtr shadowRoot = element->shadowRoot()) {
        if (shadowRoot->delegatesFocus()) {
            for (Ref node : composedTreeDescendants(*element)) {
                if (RefPtr element = dynamicDowncast<Element>(node); element && element->isMouseFocusable())
                    return true;
            }
        }
    }

    return false;
}

bool LocalFrame::nodeWillRespondToMouseEvents(Node& node)
{
    return node.willRespondToMouseClickEvents() || node.willRespondToMouseMoveEvents() || nodeIsMouseFocusable(node);
}

static inline NodeQualifier ancestorRespondingToClickEventsNodeQualifier(SecurityOrigin* securityOrigin = nullptr)
{
    return [securityOrigin = RefPtr { securityOrigin }](const HitTestResult& hitTestResult, Node* terminationNode, IntRect* nodeBounds) -> RefPtr<Node> {
        if (nodeBounds)
            *nodeBounds = IntRect();

        RefPtr node = hitTestResult.innerNode();
        if (!node || (securityOrigin && !securityOrigin->isSameOriginAs(protect(protect(node->document())->securityOrigin()))))
            return nullptr;

        for (; node && node.get() != terminationNode; node = node->parentInComposedTree()) {
            if (LocalFrame::nodeWillRespondToMouseEvents(*node)) {
                // If we are interested about the frame, use it.
                if (nodeBounds) {
                    // This is a check to see whether this node is an area element. The only way this can happen is if this is the first check.
                    if (node == hitTestResult.innerNode() && node != hitTestResult.innerNonSharedNode() && is<HTMLAreaElement>(*node))
                        *nodeBounds = snappedIntRect(downcast<HTMLAreaElement>(*node).computeRect(protect(hitTestResult.innerNonSharedNode()->renderer())));
                    else if (CheckedPtr renderer = node ? node->renderer() : nullptr)
                        *nodeBounds = renderer->absoluteBoundingBoxRect(true);
                }

                return node;
            }
        }

        return nullptr;
    };
}

RefPtr<Node> LocalFrame::betterApproximateNode(const IntPoint& testPoint, const NodeQualifier& nodeQualifierFunction, Node* best, Node* failedNode, IntPoint& bestPoint, IntRect& bestRect, const IntRect& testRect)
{
    IntRect candidateRect;
    constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    RefPtr candidate = nodeQualifierFunction(eventHandler().hitTestResultAtPoint(testPoint, hitType), failedNode, &candidateRect);

    // Bail if we have no candidate, or the candidate is already equal to our current best node,
    // or our candidate is the avoidedNode and there is a current best node.
    if (!candidate || candidate == best)
        return best;

    // The document should never be considered the best alternative.
    if (candidate->isDocumentNode())
        return best;

    if (best) {
        IntRect bestIntersect = intersection(testRect, bestRect);
        IntRect candidateIntersect = intersection(testRect, candidateRect);
        // if the candidate intersection is smaller than the current best intersection, bail.
        if (candidateIntersect.width() * candidateIntersect.height() <= bestIntersect.width() * bestIntersect.height())
            return best;
    }

    // At this point we either don't have a previous best, or our current candidate has a better intersection.
    bestPoint = testPoint;
    bestRect = candidateRect;
    return candidate;
}

RefPtr<Node> LocalFrame::nodeRespondingToInteraction(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation)
{
    return qualifyingNodeAtViewportLocation(viewportLocation, adjustedViewportLocation, ancestorRespondingToClickEventsNodeQualifier(), ShouldApproximate::Yes, ShouldFindRootEditableElement::No);
}

bool LocalFrame::hitTestResultAtViewportLocation(const FloatPoint& viewportLocation, HitTestResult& hitTestResult, IntPoint& center)
{
    if (!m_doc || !m_doc->renderView())
        return false;

    RefPtr view = m_view.get();
    if (!view)
        return false;

    center = view->windowToContents(roundedIntPoint(viewportLocation));
    constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowVisibleChildFrameContentOnly };
    hitTestResult = eventHandler().hitTestResultAtPoint(center, hitType);
    return true;
}

RefPtr<Node> LocalFrame::qualifyingNodeAtViewportLocation(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation, const NodeQualifier& nodeQualifierFunction, ShouldApproximate shouldApproximate, ShouldFindRootEditableElement shouldFindRootEditableElement)
{
    adjustedViewportLocation = viewportLocation;

    IntPoint testCenter;
    HitTestResult candidateInfo;
    if (!hitTestResultAtViewportLocation(viewportLocation, candidateInfo, testCenter))
        return nullptr;

    IntPoint bestPoint = testCenter;

    // We have the candidate node at the location, check whether it or one of its ancestors passes
    // the qualifier function, which typically checks if the node responds to a particular event type.
    RefPtr approximateNode = nodeQualifierFunction(candidateInfo, nullptr, nullptr);

    if (shouldFindRootEditableElement == ShouldFindRootEditableElement::Yes && approximateNode && approximateNode->isContentEditable()) {
        // If we are in editable content, we look for the root editable element.
        approximateNode = approximateNode->rootEditableElement();
        // If we have a focusable node, there is no need to approximate.
        if (approximateNode)
            shouldApproximate = ShouldApproximate::No;
    }

    float scale = page() ? page()->pageScaleFactor() : 1;
#if PLATFORM(IOS_FAMILY)
    float ppiFactor = screenPPIFactor();
#else
    float ppiFactor = 1; // FIXME: Don't hard-code this, and use an accurate scale factor.
#endif

    static const float unscaledSearchRadius = 15;
    int searchRadius = static_cast<int>(unscaledSearchRadius * ppiFactor / scale);

    if (approximateNode && shouldApproximate == ShouldApproximate::Yes) {
        constexpr std::array testOffsets {
            -.3f, -.3f,
            -.6f, -.6f,
            +.3f, +.3f,
            -.9f, -.9f,
        };

        RefPtr originalApproximateNode = approximateNode;
        for (unsigned n = 0; n < std::size(testOffsets); n += 2) {
            IntSize testOffset(testOffsets[n] * searchRadius, testOffsets[n + 1] * searchRadius);
            IntPoint testPoint = testCenter + testOffset;

            constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowChildFrameContent };
            auto candidateInfo = eventHandler().hitTestResultAtPoint(testPoint, hitType);
            RefPtr candidateNode = nodeQualifierFunction(candidateInfo, 0, 0);
            if (candidateNode && candidateNode->isDescendantOf(originalApproximateNode)) {
                approximateNode = candidateNode;
                bestPoint = testPoint;
                break;
            }
        }
    } else if (!approximateNode && shouldApproximate == ShouldApproximate::Yes) {
        // Grab the closest parent element of our failed candidate node.
        RefPtr candidate = candidateInfo.innerNode();
        RefPtr failedNode = candidate;

        while (candidate && !candidate->isElementNode())
            candidate = candidate->parentInComposedTree();

        if (candidate)
            failedNode = candidate;

        // The center point was tested earlier.
        constexpr std::array testOffsets {
            -.3f, -.3f,
            +.3f, -.3f,
            -.3f, +.3f,
            +.3f, +.3f,
            -.6f, -.6f,
            +.6f, -.6f,
            -.6f, +.6f,
            +.6f, +.6f,
            -1.f, 0.f,
            +1.f, 0.f,
            0.f, +1.f,
            0.f, -1.f,
        };
        IntRect bestFrame;
        IntRect testRect(testCenter, IntSize());
        testRect.inflate(searchRadius);
        int currentTestRadius = 0;
        for (unsigned n = 0; n < std::size(testOffsets); n += 2) {
            IntSize testOffset(testOffsets[n] * searchRadius, testOffsets[n + 1] * searchRadius);
            IntPoint testPoint = testCenter + testOffset;
            int testRadius = std::max(std::abs(testOffset.width()), std::abs(testOffset.height()));
            if (testRadius > currentTestRadius) {
                // Bail out with the best match within a radius
                currentTestRadius = testRadius;
                if (approximateNode)
                    break;
            }
            approximateNode = betterApproximateNode(testPoint, nodeQualifierFunction, approximateNode.get(), failedNode, bestPoint, bestFrame, testRect);
        }
    }

    if (approximateNode) {
        IntPoint p = protect(m_view)->contentsToWindow(bestPoint);
        adjustedViewportLocation = p;
        if (shouldFindRootEditableElement == ShouldFindRootEditableElement::Yes && approximateNode->isContentEditable()) {
            // When in editable content, look for the root editable node again,
            // since this could be the node found with the approximation.
            approximateNode = approximateNode->rootEditableElement();
        }
    }

    return approximateNode;
}

RefPtr<Node> LocalFrame::nodeRespondingToClickEvents(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation, SecurityOrigin* securityOrigin)
{
    return qualifyingNodeAtViewportLocation(viewportLocation, adjustedViewportLocation, ancestorRespondingToClickEventsNodeQualifier(securityOrigin), ShouldApproximate::Yes);
}

RefPtr<Node> LocalFrame::nodeRespondingToDoubleClickEvent(const FloatPoint& viewportLocation, FloatPoint& adjustedViewportLocation)
{
    auto&& ancestorRespondingToDoubleClickEvent = [](const HitTestResult& hitTestResult, Node* terminationNode, IntRect* nodeBounds) -> RefPtr<Node> {
        if (nodeBounds)
            *nodeBounds = IntRect();

        RefPtr node = hitTestResult.innerNode();
        if (!node)
            return nullptr;

        for (; node && node != terminationNode; node = node->parentInComposedTree()) {
            if (!node->hasEventListeners(eventNames().dblclickEvent))
                continue;
#if ENABLE(TWO_PHASE_CLICKS)
            if (!node->allowsDoubleTapGesture())
                continue;
#endif
            if (CheckedPtr renderer = nodeBounds ? node->renderer() : nullptr)
                *nodeBounds = renderer->absoluteBoundingBoxRect(true);
            return node;
        }
        return nullptr;
    };

    return qualifyingNodeAtViewportLocation(viewportLocation, adjustedViewportLocation, WTF::move(ancestorRespondingToDoubleClickEvent), ShouldApproximate::Yes);
}

RefPtr<LocalDOMWindow> LocalFrame::windowWithDoubleClickEventListener() const
{
    RefPtr window = this->window();
    if (!window || !window->hasEventListeners(eventNames().dblclickEvent))
        return nullptr;

    return window;
}

#endif // PLATFORM(COCOA)

} // namespace WebCore

#undef FRAME_RELEASE_LOG_ERROR
