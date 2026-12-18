/*
 * Copyright (C) 2010-2023 Apple Inc. All rights reserved.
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

#if PLATFORM(MAC)

#import "ContextMenuContextData.h"
#import "EditingRange.h"
#import "EditorState.h"
#import "FrameInfoData.h"
#import "InjectedBundleHitTestResult.h"
#import "InjectedBundlePageContextMenuClient.h"
#import "LaunchServicesDatabaseManager.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "PDFPluginBase.h"
#import "PageBanner.h"
#import "PlatformFontInfo.h"
#import "PluginView.h"
#import "PrintInfo.h"
#import "UserData.h"
#import "WKAccessibilityWebPageObjectMac.h"
#import "WebEventConversion.h"
#import "WebEventPhase.h"
#import "WebFrame.h"
#import "WebHitTestResultDataWebProcess.h"
#import "WebImage.h"
#import "WebInspectorBackend.h"
#import "WebKeyboardEvent.h"
#import "WebMouseEvent.h"
#import "MessageSenderInlines.h"
#import "WebPageOverlay.h"
#import "WebPageProxyMessages.h"
#import "WebPasteboardOverrides.h"
#import "WebPreferencesStore.h"
#import "WebProcess.h"
#import <Quartz/Quartz.h>
#import <QuartzCore/QuartzCore.h>
#import <WebCore/AXIsolatedTree.h>
#import <WebCore/AXObjectCache.h>
#import <WebCore/BackForwardController.h>
#import <WebCore/BoundaryPointInlines.h>
#import <WebCore/ColorMac.h>
#import <WebCore/ContainerNodeInlines.h>
#import <WebCore/DataDetection.h>
#import <WebCore/DictionaryLookup.h>
#import <WebCore/DocumentPage.h>
#import <WebCore/DocumentQuirks.h>
#import <WebCore/DocumentView.h>
#import <WebCore/Editing.h>
#import <WebCore/EditingHTMLConverter.h>
#import <WebCore/Editor.h>
#import <WebCore/EventHandler.h>
#import <WebCore/FocusController.h>
#import <WebCore/FrameDestructionObserverInlines.h>
#import <WebCore/FrameInspectorController.h>
#import <WebCore/FrameLoader.h>
#import <WebCore/FrameLoaderTypes.h>
#import <WebCore/GraphicsContext.h>
#import <WebCore/GraphicsLayer.h>
#import <WebCore/HTMLAttachmentElement.h>
#import <WebCore/HTMLImageElement.h>
#import <WebCore/HTMLPlugInElement.h>
#import <WebCore/HandleUserInputEventResult.h>
#import <WebCore/HitTestResult.h>
#import <WebCore/ImageOverlay.h>
#import <WebCore/ImmediateActionStage.h>
#import <WebCore/KeyboardEvent.h>
#import <WebCore/LocalFrame.h>
#import <WebCore/LocalFrameInlines.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/MIMETypeRegistry.h>
#import <WebCore/NSScrollerImpDetails.h>
#import <WebCore/NodeHTMLConverter.h>
#import <WebCore/NodeRenderStyle.h>
#import <WebCore/Page.h>
#import <WebCore/PageInspectorController.h>
#import <WebCore/PageOverlayController.h>
#import <WebCore/PlatformKeyboardEvent.h>
#import <WebCore/PlatformRenderTheme.h>
#import <WebCore/PluginDocument.h>
#import <WebCore/PointerCharacteristics.h>
#import <WebCore/Quirks.h>
#import <WebCore/RemoteFrameView.h>
#import <WebCore/RemoteUserInputEventData.h>
#import <WebCore/RenderElement.h>
#import <WebCore/RenderImage.h>
#import <WebCore/RenderObject.h>
#import <WebCore/RenderView.h>
#import <WebCore/ScrollView.h>
#import <WebCore/Settings.h>
#import <WebCore/StyleComputedStyle.h>
#import <WebCore/TextIterator.h>
#import <WebCore/VisibleUnits.h>
#import <WebCore/WindowsKeyboardCodes.h>
#import <WebCore/markup.h>
#import <pal/spi/cocoa/LaunchServicesSPI.h>
#import <pal/spi/cocoa/NSAccessibilitySPI.h>
#import <pal/spi/mac/NSApplicationSPI.h>
#import <pal/spi/mac/NSScrollerImpSPI.h>
#import <wtf/Borrow.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/SetForScope.h>
#import <wtf/SortedArrayMap.h>
#import <wtf/cocoa/VectorCocoa.h>

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
#import "MediaPlaybackTargetContextSerialized.h"
#import "MediaPlaybackTargetSerialized.h"
#endif

#import <pal/cocoa/PDFKitSoftLink.h>

namespace WebKit {
using namespace WebCore;

void WebPage::platformInitializeAccessibility(ShouldInitializeNSAccessibility shouldInitializeNSAccessibility)
{
    RELEASE_LOG(Process, "WebPage::platformInitializeAccessibility shouldInitializeNSAccessibility = %d", shouldInitializeNSAccessibility == ShouldInitializeNSAccessibility::Yes);

    // Wait for the LaunchServices database before initializing NSApplication, since it is needed
    // for accessibility initialization. Normally this has already been received, but in rare cases
    // (e.g. process restart after network process termination) there can be a race where CreateWebPage
    // arrives before the database XPC message is processed.
    LaunchServicesDatabaseManager::singleton().waitForDatabaseUpdate();

    // Need to initialize accessibility for VoiceOver to work when the WebContent process is using NSRunLoop.
    // Currently, it is also needed to allocate and initialize an NSApplication object.
    if (shouldInitializeNSAccessibility == ShouldInitializeNSAccessibility::Yes)
        [NSApplication _accessibilityInitialize];

    // Get the pid for the starting process.
    pid_t pid = legacyPresentingApplicationPID();
    createMockAccessibilityElement(pid);

    if (shouldInitializeNSAccessibility == ShouldInitializeNSAccessibility::No) {
        // The accessibility server hasn't been initialized yet. Defer sending
        // the remote token until WebProcess::initializeAccessibility completes,
        // otherwise the UI process will have a remote element that can't resolve.
        m_needsAccessibilityTokenTransfer = true;
        RELEASE_LOG(Process, "WebPage::platformInitializeAccessibility deferring token transfer for pageID=%" PRIu64, identifier().toUInt64());
    } else if (corePage()->localMainFrame())
        accessibilityTransferRemoteToken(accessibilityRemoteTokenData());

    // Close Mach connection to Launch Services.
    _LSSetApplicationLaunchServicesServerConnectionStatus(kLSServerConnectionStatusDoNotConnectToServerMask | kLSServerConnectionStatusReleaseNotificationsMask, nullptr);

    WebProcess::singleton().revokeLaunchServicesSandboxExtension();
}

void WebPage::updateScrollerPairsForScrollbarStyleOverride()
{
    // Page::setScrollbarStyleOverride() doesn't update the scroller pairs of the scroll bars that this process draws.
    // Each pair takes the style of its own area, so other pages' scroll bars don't change.
    [NSScrollerImpPair _updateAllScrollerImpPairsForNewRecommendedScrollerStyle:ScrollerStyle::recommendedScrollerStyle()];
}

RetainPtr<WKAccessibilityWebPageObject> WebPage::createMockAccessibilityElementWithPresenter(pid_t pid)
{
    auto mockAccessibilityElement = adoptNS([[WKAccessibilityWebPageObject alloc] init]);

    if ([mockAccessibilityElement respondsToSelector:@selector(accessibilitySetPresenterProcessIdentifier:)])
        [(id)mockAccessibilityElement.get() accessibilitySetPresenterProcessIdentifier:pid];
    [mockAccessibilityElement setWebPage:this];
    return mockAccessibilityElement;
}

void WebPage::createMockAccessibilityElement(pid_t pid)
{
    m_mockAccessibilityElement = createMockAccessibilityElementWithPresenter(pid);
}

void WebPage::platformReinitializeAccessibilityToken()
{
    // platformInitializeAccessibility will transfer the token once the mock element is created.
    if (!m_mockAccessibilityElement)
        return;

    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return;
    accessibilityTransferRemoteToken(accessibilityRemoteTokenData());
}

void WebPage::sendAccessibilityTokenIfNeeded()
{
    if (!m_needsAccessibilityTokenTransfer)
        return;
    m_needsAccessibilityTokenTransfer = false;

    if (corePage()->localMainFrame()) {
        RELEASE_LOG(Process, "WebPage::sendAccessibilityTokenIfNeeded sending deferred token for pageID=%" PRIu64, identifier().toUInt64());
        accessibilityTransferRemoteToken(accessibilityRemoteTokenData());
    }
}

RetainPtr<NSData> WebPage::accessibilityRemoteTokenData() const
{
    ASSERT(m_mockAccessibilityElement);
    return [NSAccessibilityRemoteUIElement remoteTokenForLocalUIElement:m_mockAccessibilityElement.get()];
}

RetainPtr<NSData> WebPage::accessibilityRemoteTokenDataForFrame(WebCore::FrameIdentifier frameID) const
{
    RetainPtr element = m_remoteFrameAccessibilityElements.get(frameID);
    if (!element)
        return accessibilityRemoteTokenData();
    return [NSAccessibilityRemoteUIElement remoteTokenForLocalUIElement:element.get()];
}

void WebPage::platformDetach()
{
    [m_mockAccessibilityElement setWebPage:nullptr];
}

void WebPage::getPlatformEditorState(LocalFrame& frame, EditorState& result) const
{
    getPlatformEditorStateCommon(frame, result);
    if (result.hasPostLayoutAndVisualData() && !frame.selection().selection().isNone())
        clipAndMapSelectionClipRectsForSubframe(frame, result);

    result.canEnableAutomaticSpellingCorrection = result.isContentEditable && protect(frame.editor())->canEnableAutomaticSpellingCorrection();
    RefPtr document = frame.document();
    result.inputMethodUsesCorrectKeyEventOrder = frame.settings().inputMethodUsesCorrectKeyEventOrder() || (document && document->quirks().inputMethodUsesCorrectKeyEventOrder());
    result.inputMethodMustUseCompositionEvents = document && document->quirks().inputMethodMustUseCompositionEvents();

    if (!result.hasPostLayoutAndVisualData())
        return;

    auto& selection = frame.selection().selection();
    auto selectedRange = selection.toNormalizedRange();
    if (!selectedRange)
        return;

    auto& postLayoutData = *result.postLayoutData;
    VisiblePosition selectionStart = selection.visibleStart();
    auto selectionStartBoundary = makeBoundaryPoint(selectionStart);
    auto selectionEnd = makeBoundaryPoint(selection.visibleEnd());
    auto paragraphStart = makeBoundaryPoint(startOfParagraph(selectionStart));

    if (!selectionStartBoundary || !selectionEnd || !paragraphStart)
        return;

    auto contextRangeForCandidateRequest = protect(frame.editor())->contextRangeForCandidateRequest();

    postLayoutData.candidateRequestStartPosition = characterCount({ *paragraphStart, *selectionStartBoundary });
    postLayoutData.selectedTextLength = characterCount({ *selectionStartBoundary, *selectionEnd });
    postLayoutData.paragraphContextForCandidateRequest = contextRangeForCandidateRequest ? plainText(*contextRangeForCandidateRequest) : String();
    postLayoutData.stringForCandidateRequest = protect(frame.editor())->stringForCandidateRequest();

    auto quads = RenderObject::absoluteTextQuads(*selectedRange);
    if (!quads.isEmpty())
        postLayoutData.selectionBoundingRect = protect(frame.view())->contentsToMainFrameView(enclosingIntRect(unitedBoundingBoxes(quads)));
    else if (selection.isCaret()) {
        // Quads will be empty at the start of a paragraph.
        postLayoutData.selectionBoundingRect = protect(frame.view())->contentsToMainFrameView(protect(frame.selection())->absoluteCaretBounds());
    }
}

void WebPage::handleAcceptedCandidate(WebCore::TextCheckingResult acceptedCandidate)
{
    if (RefPtr frame = m_page->focusController().localFocusedFrame())
        protect(frame->editor())->handleAcceptedCandidate(acceptedCandidate);
}

static String commandNameForSelectorName(const String& selectorName)
{
    // Map selectors into Editor command names.
    // This is not needed for any selectors that have the same name as the Editor command.
    static constexpr SortedArrayMap map { WTF::toArray<std::pair<ComparableASCIILiteral, ASCIILiteral>>({
        { "insertNewlineIgnoringFieldEditor:"_s, "InsertNewline"_s },
        { "insertParagraphSeparator:"_s, "InsertNewline"_s },
        { "insertTabIgnoringFieldEditor:"_s, "InsertTab"_s },
        { "pageDown:"_s, "MovePageDown"_s },
        { "pageDownAndModifySelection:"_s, "MovePageDownAndModifySelection"_s },
        { "pageUp:"_s, "MovePageUp"_s },
        { "pageUpAndModifySelection:"_s, "MovePageUpAndModifySelection"_s },
    }) };
    if (auto commandName = map.tryGet(selectorName))
        return *commandName;

    // Remove the trailing colon.
    // No need to capitalize the command name since Editor command names are not case sensitive.
    size_t selectorNameLength = selectorName.length();
    if (selectorNameLength < 2 || selectorName[selectorNameLength - 1] != ':')
        return String();
    return selectorName.left(selectorNameLength - 1);
}

NODELETE static LocalFrame* frameForEvent(KeyboardEvent* event)
{
    ASSERT(event->target());
    ASSERT(downcast<Node>(event->target())->document().frame());
    return downcast<Node>(event->target())->document().frame();
}

bool WebPage::executeKeypressCommandsInternal(const Vector<WebCore::KeypressCommand>& passedCommands, KeyboardEvent* event)
{
    RefPtr frame = event ? frameForEvent(event) : m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return false;
    ASSERT(frame->page() == corePage());

    auto commands = passedCommands;

    Ref editor = frame->editor();
    bool eventWasHandled = false;
    Borrow borrowedCommands = commands;
    for (size_t i = 0; i < borrowedCommands->size(); ++i) {
        auto& currentCommand = borrowedCommands[i];
        if (currentCommand.commandName == "insertText:"_s) {
            if (editor->hasComposition()) {
                eventWasHandled = true;
                editor->confirmComposition(currentCommand.text);
            } else {
                if (!editor->canEdit())
                    continue;

                // Modeless input methods (Vietnamese Simple Telex, Korean Hangul) call insertText:
                // with a replacementRange to commit a previously-inserted character into a longer
                // sequence (e.g. replace 'v' with 'vi'). Set the selection to the replacement range
                // first so editor->insertText replaces it, mirroring insertTextAsync.
                if (currentCommand.replacementRange.location != WTF::notFound) {
                    if (auto replacementSimpleRange = EditingRange::toRange(*frame, EditingRange { currentCommand.replacementRange }))
                        protect(frame->selection())->setSelection(VisibleSelection(*replacementSimpleRange));
                }

                // An insertText: might be handled by other responders in the chain if we don't handle it.
                // One example is space bar that results in scrolling down the page.
                eventWasHandled |= editor->insertText(currentCommand.text, event);
            }
        } else if (currentCommand.commandName == "setMarkedText:"_s) {
            setCompositionAsync(currentCommand.text, currentCommand.underlines, currentCommand.highlights, { },
                EditingRange { currentCommand.selectedRange }, EditingRange { currentCommand.replacementRange });
        } else {
            if (currentCommand.commandName == "scrollPageDown:"_s || currentCommand.commandName == "scrollPageUp:"_s)
                frame->eventHandler().setProcessingKeyRepeatForPotentialScroll(event && event->repeat());

            Editor::Command command = editor->command(commandNameForSelectorName(currentCommand.commandName));
            if (command.isSupported()) {
                bool commandExecutedByEditor = command.execute(event);
                eventWasHandled |= commandExecutedByEditor;
                if (!commandExecutedByEditor) {
                    bool performedNonEditingBehavior = event->underlyingPlatformEvent()->type() == PlatformEvent::Type::RawKeyDown && performNonEditingBehaviorForSelector(borrowedCommands[i].commandName, event);
                    eventWasHandled |= performedNonEditingBehavior;
                }
            } else {
                auto sendResult = protect(WebProcess::singleton().parentProcessConnection())->sendSync(Messages::WebPageProxy::ExecuteSavedCommandBySelector(borrowedCommands[i].commandName), m_identifier);
                auto [commandWasHandledByUIProcess] = sendResult.takeReplyOr(false);
                eventWasHandled |= commandWasHandledByUIProcess;
            }
        }
    }
    return eventWasHandled;
}

bool WebPage::handleEditingKeyboardEvent(KeyboardEvent& event)
{
    RefPtr frame = frameForEvent(&event);
    
    auto* platformEvent = event.underlyingPlatformEvent();
    if (!platformEvent)
        return false;
    auto& commands = event.keypressCommands();

    ASSERT(!platformEvent->macEvent()); // Cannot have a native event in WebProcess.

    // Don't handle Esc while handling keydown event, we need to dispatch a keypress first.
    if (platformEvent->type() != PlatformEvent::Type::Char && platformEvent->windowsVirtualKeyCode() == VK_ESCAPE && commands.size() == 1 && commandNameForSelectorName(commands[0].commandName) == "cancelOperation"_s)
        return false;

    if (handleKeyEventByRelinquishingFocusToChrome(event))
        return true;

    updateLastNodeBeforeWritingSuggestions(event);

    bool eventWasHandled = false;

    // Are there commands that could just cause text insertion if executed via Editor?
    // WebKit doesn't have enough information about mode to decide how they should be treated, so we leave it upon WebCore
    // to either handle them immediately (e.g. Tab that changes focus) or let a keypress event be generated
    // (e.g. Tab that inserts a Tab character, or Enter).
    bool haveTextInsertionCommands = false;
    Ref editor = frame->editor();
    for (auto& command : borrow(commands)) {
        if (editor->command(commandNameForSelectorName(command.commandName)).isTextInsertion())
            haveTextInsertionCommands = true;
    }
    // If there are no text insertion commands, default keydown handler is the right time to execute the commands.
    // Keypress (Char event) handler is the latest opportunity to execute. When the input method handled the
    // keydown, no keypress will be dispatched, so text insertion commands must be executed here.
    if (!haveTextInsertionCommands || platformEvent->type() == PlatformEvent::Type::Char || event.handledByInputMethod()) {
        eventWasHandled = executeKeypressCommandsInternal(commands, &event);
        commands.clear();
    }

    return eventWasHandled;
}

void WebPage::attributedSubstringForCharacterRangeAsync(const EditingRange& editingRange, CompletionHandler<void(const WebCore::AttributedString&, const EditingRange&)>&& completionHandler)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ }, { });

    const VisibleSelection& selection = frame->selection().selection();
    if (selection.isNone() || selection.isInPasswordField()) {
        completionHandler({ }, { });
        return;
    }

    auto range = EditingRange::toRange(*frame, editingRange);
    if (!range) {
        completionHandler({ }, { });
        return;
    }

    auto attributedString = editingAttributedString(*range, { });

    // WebCore::editingAttributedString() insists on inserting a trailing
    // whitespace at the end of the string which breaks the ATOK input method.  <rdar://problem/5400551>
    // To work around this we truncate the resultant string to the correct length.
    if (attributedString.string.length() > editingRange.length) {
        ASSERT(attributedString.string.length() == editingRange.length + 1);
        ASSERT(attributedString.string[static_cast<unsigned>(editingRange.length)] == '\n' || attributedString.string[static_cast<unsigned>(editingRange.length)] == ' ');
        attributedString.truncate(editingRange.length);
    }

    EditingRange rangeToSend(editingRange.location, attributedString.string.length());
    ASSERT(rangeToSend.isValid());
    if (!rangeToSend.isValid()) {
        // Send an empty EditingRange as a last resort for <rdar://problem/27078089>.
        completionHandler(attributedString, EditingRange());
        return;
    }

    completionHandler(attributedString, rangeToSend);
}

bool WebPage::performNonEditingBehaviorForSelector(const String& selector, KeyboardEvent* event)
{
    // First give accessibility a chance to handle the event.
    RefPtr frame = frameForEvent(event);
    frame->eventHandler().handleKeyboardSelectionMovementForAccessibility(*event);
    if (event->defaultHandled())
        return true;

    // FIXME: All these selectors have corresponding Editor commands, but the commands only work in editable content.
    // Should such non-editing behaviors be implemented in Editor or EventHandler::defaultArrowEventHandler() perhaps?
    
    bool didPerformAction = false;
    
    RefPtr page = m_page;
    if (!frame->eventHandler().shouldUseSmoothKeyboardScrollingForFocusedScrollableArea()) {
        if (selector == "moveUp:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollUp, ScrollGranularity::Line);
        else if (selector == "moveToBeginningOfParagraph:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollUp, ScrollGranularity::Page);
        else if (selector == "moveToBeginningOfDocument:"_s) {
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollUp, ScrollGranularity::Document);
            didPerformAction |= scroll(page.get(), ScrollDirection::ScrollLeft, ScrollGranularity::Document);
        } else if (selector == "moveDown:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollDown, ScrollGranularity::Line);
        else if (selector == "moveToEndOfParagraph:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollDown, ScrollGranularity::Page);
        else if (selector == "moveToEndOfDocument:"_s) {
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollDown, ScrollGranularity::Document);
            didPerformAction |= scroll(page.get(), ScrollDirection::ScrollLeft, ScrollGranularity::Document);
        } else if (selector == "moveLeft:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollLeft, ScrollGranularity::Line);
        else if (selector == "moveWordLeft:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollLeft, ScrollGranularity::Page);
        else if (selector == "moveRight:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollRight, ScrollGranularity::Line);
        else if (selector == "moveWordRight:"_s)
            didPerformAction = scroll(page.get(), ScrollDirection::ScrollRight, ScrollGranularity::Page);
    }

    if (selector == "moveToLeftEndOfLine:"_s)
        didPerformAction = m_userInterfaceLayoutDirection == WebCore::UserInterfaceLayoutDirection::LTR ? protect(page->backForward())->goBack() : protect(page->backForward())->goForward();
    else if (selector == "moveToRightEndOfLine:"_s)
        didPerformAction = m_userInterfaceLayoutDirection == WebCore::UserInterfaceLayoutDirection::LTR ? protect(page->backForward())->goForward() : protect(page->backForward())->goBack();

    return didPerformAction;
}

void WebPage::updateRemotePageOffsetInMainFrame(WebCore::FrameIdentifier, WebCore::IntPoint offset)
{
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    // With local frame support, position data is sent from the UI process in frameScreenPosition.
    UNUSED_PARAM(offset);
#else
    [protect(accessibilityRemoteObject()) setRemoteFrameOffset:offset];
#endif
}

void WebPage::registerRemoteFrameAccessibilityTokens(pid_t pid, WebCore::AccessibilityRemoteToken elementToken, WebCore::FrameIdentifier frameID)
{
    RetainPtr elementTokenData = toNSData(borrow(elementToken.bytes)->span());
    auto remoteElement = [elementTokenData length] ? adoptNS([[NSAccessibilityRemoteUIElement alloc] initWithRemoteToken:elementTokenData.get()]) : nil;

    // Each local root frame gets a mock accessibility element that serves as the target for the
    // remote accessibility element in the parent process.
    RetainPtr frameElement = ensureRemoteFrameAccessibilityElement(frameID);

    if ([frameElement respondsToSelector:@selector(accessibilitySetPresenterProcessIdentifier:)])
        [(id)frameElement.get() accessibilitySetPresenterProcessIdentifier:pid];

    [frameElement setRemoteParent:remoteElement.get() token:elementTokenData.get()];
    [frameElement setFrameIdentifier:frameID];
}

void WebPage::registerUIProcessAccessibilityTokens(WebCore::AccessibilityRemoteToken elementToken, WebCore::AccessibilityRemoteToken windowToken)
{
    RetainPtr elementTokenData = toNSData(borrow(elementToken.bytes)->span());
    RetainPtr windowTokenData = toNSData(borrow(windowToken.bytes)->span());
    auto remoteElement = [elementTokenData length] ? adoptNS([[NSAccessibilityRemoteUIElement alloc] initWithRemoteToken:elementTokenData.get()]) : nil;
    auto remoteWindow = [windowTokenData length] ? adoptNS([[NSAccessibilityRemoteUIElement alloc] initWithRemoteToken:windowTokenData.get()]) : nil;

    [remoteElement setWindowUIElement:remoteWindow.get()];
    [remoteElement setTopLevelUIElement:remoteWindow.get()];
    RetainPtr accessibilityRemoteObject = this->accessibilityRemoteObject();
    [accessibilityRemoteObject setWindow:remoteWindow.get()];
    [accessibilityRemoteObject setRemoteParent:remoteElement.get() token:elementTokenData.get()];
}

void WebPage::getStringSelectionForPasteboard(CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ });

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = focusedPluginViewForFrame(*frame)) {
        String selection = pluginView->selectionString();
        if (!selection.isNull())
            return completionHandler(WTF::move(selection));
    }
#endif

    if (frame->selection().isNone())
        return completionHandler({ });

    completionHandler(protect(frame->editor())->stringSelectionForPasteboard());
}

void WebPage::getDataSelectionForPasteboard(const String pasteboardType, CompletionHandler<void(RefPtr<SharedBuffer>&&)>&& completionHandler)
{
    RefPtr frame = m_page->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ });
    if (frame->selection().isNone())
        return completionHandler({ });

    auto buffer = protect(frame->editor())->dataSelectionForPasteboard(pasteboardType);
    if (!buffer)
        return completionHandler({ });
    completionHandler(buffer.releaseNonNull());
}

WebCore::IntPoint WebPage::remoteFrameOffsetInMainFrame()
{
    return [m_mockAccessibilityElement accessibilityRemoteFrameOffset];
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
void WebPage::cacheAXPosition(const WebCore::FloatPoint& point)
{
    [m_mockAccessibilityElement setPosition:point];
}

void WebPage::cacheAXSize(const WebCore::IntSize& size)
{
    [m_mockAccessibilityElement setSize:size];
}

void WebPage::setIsolatedTreeForFrame(WebCore::LocalFrame& frame, Ref<WebCore::AXIsolatedTree>&& tree)
{
    [protect(accessibilityRemoteObjectForFrame(frame)) setIsolatedTree:WTF::move(tree)];
}

RefPtr<AXIsolatedTree> WebPage::isolatedTreeForFrame(WebCore::LocalFrame& frame)
{
    return [protect(accessibilityRemoteObjectForFrame(frame)) isolatedTree];
}
#endif

bool WebPage::platformCanHandleRequest(const WebCore::ResourceRequest& request)
{
    // CFNetwork's built-in protocols always handle these schemes, and a custom NSURLProtocol can
    // only add handling, never take it away. Materializing the NSURLRequest just to ask is very
    // expensive for URLs with a long query.
    auto& url = request.url();
    if (url.protocolIsInHTTPFamily() || url.protocolIsFile() || url.protocolIsData() || url.protocolIsAbout())
        return true;

    RetainPtr nsRequest = request.nsURLRequest(HTTPBodyUpdatePolicy::DoNotUpdateHTTPBody);
    if (!nsRequest.get().URL)
        return false;
    if ([NSURLConnection canHandleRequest:nsRequest.get()])
        return true;

    // FIXME: Return true if this scheme is any one WebKit2 knows how to handle.
    return url.protocolIs("applewebdata"_s);
}

static RefPtr<LocalFrame> frameForFirstMouseHitTest(Page& page, std::optional<FrameIdentifier> frameID)
{
    if (!frameID)
        return page.focusController().focusedOrMainFrame();
    RefPtr webFrame = WebFrame::webFrame(*frameID);
    return webFrame ? webFrame->coreLocalFrame() : nullptr;
}

static std::optional<RemoteUserInputEventData> remoteUserInputEventDataForHitInRemoteFrame(const HitTestResult& hitResult, const WebMouseEvent& event)
{
    RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(EventHandler::subframeForTargetNode(protect(hitResult.targetNode()).get()));
    if (!remoteFrame)
        return std::nullopt;
    RefPtr remoteFrameView = remoteFrame->view();
    if (!remoteFrameView)
        return std::nullopt;
    return RemoteUserInputEventData { remoteFrame->frameID(), remoteFrameView->convertFromRootView(flooredIntPoint(event.position())) };
}

void WebPage::shouldDelayWindowOrderingEvent(std::optional<FrameIdentifier> frameID, Ref<WebKit::WebMouseEvent>&& eventRefMoveIn, CompletionHandler<void(Variant<bool, RemoteUserInputEventData>&&)>&& completionHandler)
{
    const Ref event = WTF::move(eventRefMoveIn);
    RefPtr frame = frameForFirstMouseHitTest(*protect(m_page), frameID);
    if (!frame)
        return completionHandler({ });

    bool result = false;
#if ENABLE(DRAG_SUPPORT)
    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowChildFrameContent };
    HitTestResult hitResult = frame->eventHandler().hitTestResultAtPoint(protect(frame->view())->windowToContents(flooredIntPoint(event->position())), hitType);
    if (auto remoteUserInputEventData = remoteUserInputEventDataForHitInRemoteFrame(hitResult, event))
        return completionHandler(WTF::move(*remoteUserInputEventData));
    if (hitResult.isSelected())
        result = frame->eventHandler().eventMayStartDrag(platform(event));
#endif
    completionHandler(result);
}

void WebPage::requestAcceptsFirstMouse(std::optional<FrameIdentifier> frameID, int eventNumber, Ref<WebKit::WebMouseEvent>&& eventRefMoveIn)
{
    const Ref event = WTF::move(eventRefMoveIn);
    if (WebProcess::singleton().parentProcessConnection()->inSendSync()) {
        // In case we're already inside a sendSync message, it's possible that the page is in a
        // transitionary state, so any hit-testing could cause crashes  so we just return early in that case.
        send(Messages::WebPageProxy::HandleAcceptsFirstMouse(false));
        return;
    }

    RefPtr frame = frameForFirstMouseHitTest(*protect(m_page), frameID);
    if (!frame)
        return;

    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowChildFrameContent };
    HitTestResult hitResult = frame->eventHandler().hitTestResultAtPoint(protect(frame->view())->windowToContents(flooredIntPoint(event->position())), hitType);
    frame->eventHandler().setActivationEventNumber(eventNumber);
    if (auto remoteUserInputEventData = remoteUserInputEventDataForHitInRemoteFrame(hitResult, event)) {
        send(Messages::WebPageProxy::HandleAcceptsFirstMouse(WTF::move(*remoteUserInputEventData)));
        return;
    }
    bool result = false;
#if ENABLE(DRAG_SUPPORT)
    if (hitResult.isSelected())
        result = frame->eventHandler().eventMayStartDrag(platform(event));
    else
#endif
        result = !!hitResult.scrollbar();

    send(Messages::WebPageProxy::HandleAcceptsFirstMouse(result));
}

void WebPage::setTopOverhangImage(WebImage* image)
{
    RefPtr frameView = m_mainFrame->coreLocalFrame()->view();
    if (!frameView)
        return;

    RefPtr layer = frameView->setWantsLayerForTopOverhangImage(image);
    if (!layer)
        return;

    auto nativeImage = image->copyNativeImage();
    if (!nativeImage)
        return;

    layer->setSize(image->size());
    layer->setPosition(FloatPoint(0, -image->size().height()));
    protect(layer->platformLayer()).get().contents = (__bridge id)nativeImage->platformImage().get();
}

void WebPage::setBottomOverhangImage(WebImage* image)
{
    RefPtr frameView = m_mainFrame->coreLocalFrame()->view();
    if (!frameView)
        return;

    RefPtr layer = frameView->setWantsLayerForBottomOverHangArea(image);
    if (!layer)
        return;

    auto nativeImage = image->copyNativeImage();
    if (!nativeImage)
        return;

    layer->setSize(image->size());
    protect(layer->platformLayer()).get().contents = (__bridge id)nativeImage->platformImage().get();
}

void WebPage::setUseFormSemanticContext(bool useFormSemanticContext)
{
    RenderTheme::singleton().setUseFormSemanticContext(useFormSemanticContext);
}

void WebPage::semanticContextDidChange(bool useFormSemanticContext)
{
    setUseFormSemanticContext(useFormSemanticContext);
    protect(corePage())->scheduleRenderingUpdate({ });
}

void WebPage::updateHeaderAndFooterLayersForDeviceScaleChange(float scaleFactor)
{    
    if (RefPtr banner = m_headerBanner)
        banner->didChangeDeviceScaleFactor(scaleFactor);
    if (RefPtr banner = m_footerBanner)
        banner->didChangeDeviceScaleFactor(scaleFactor);
}

#if ENABLE(TELEPHONE_NUMBER_DETECTION)
void WebPage::handleTelephoneNumberClick(const String& number, const IntPoint& point, const IntRect& rect)
{
    send(Messages::WebPageProxy::ShowTelephoneNumberMenu(number, point, rect));
}
#endif

#if ENABLE(SERVICE_CONTROLS)

void WebPage::handleSelectionServiceClick(WebCore::FrameIdentifier frameID, FrameSelection& selection, const Vector<String>& phoneNumbers, const IntPoint& point)
{
    auto range = selection.selection().firstRange();
    if (!range)
        return;

    auto selectionString = attributedString(*range, IgnoreUserSelectNone::Yes);
    if (selectionString.isNull())
        return;

    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return;

    flushPendingEditorStateUpdate();
    send(Messages::WebPageProxy::ShowContextMenuFromFrame(webFrame->info(), ContextMenuContextData(point, WTF::move(selectionString), phoneNumbers, selection.selection().isContentEditable()), UserData()));
}

bool WebPage::handleImageServiceClick(WebCore::FrameIdentifier frameID, const IntPoint& point, HTMLImageElement& element)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return false;

    CheckedPtr renderImage = dynamicDowncast<RenderImage>(element.renderer());
    if (!renderImage)
        return false;
    RefPtr cachedImage = renderImage->cachedImage();
    if (!cachedImage || cachedImage->errorOccurred())
        return false;

    auto elementAbsoluteBox = renderImage->absoluteContentQuad().enclosingBoundingBox();
    auto elementBoxInMainFrameView = protect(protect(webFrame->coreFrame())->virtualView())->contentsToMainFrameView(elementAbsoluteBox);

    send(Messages::WebPageProxy::ShowContextMenuFromFrame(webFrame->info(), ContextMenuContextData {
        point,
        renderImage->createShareableBitmapForImageServices(),
        element.isContentEditable(),
        elementBoxInMainFrameView,
        HTMLAttachmentElement::getAttachmentIdentifier(element),
        contextForElement(element),
        cachedImage->mimeType(),
    }, { }));
    return true;
}

bool WebPage::handlePDFServiceClick(WebCore::FrameIdentifier frameID, const IntPoint& point, HTMLAttachmentElement& element)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return false;

    auto elementAbsoluteBox = protect(element.renderBox())->absoluteContentQuad().enclosingBoundingBox();
    auto elementBoxInMainFrameView = protect(protect(webFrame->coreFrame())->virtualView())->contentsToMainFrameView(elementAbsoluteBox);

    send(Messages::WebPageProxy::ShowContextMenuFromFrame(webFrame->info(), ContextMenuContextData {
        point,
        element.isContentEditable(),
        elementBoxInMainFrameView,
        element.uniqueIdentifier(),
        "application/pdf"_s
    }, { }));
    return true;
}

#endif

String WebPage::platformUserAgent(const URL&) const
{
    return String();
}

bool WebPage::hoverSupportedByPrimaryPointingDevice() const
{
    return true;
}

bool WebPage::hoverSupportedByAnyAvailablePointingDevice() const
{
    return true;
}

std::optional<PointerCharacteristics> WebPage::pointerCharacteristicsOfPrimaryPointingDevice() const
{
    return PointerCharacteristics::Fine;
}

OptionSet<PointerCharacteristics> WebPage::pointerCharacteristicsOfAllAvailablePointingDevices() const
{
    return PointerCharacteristics::Fine;
}

void WebPage::performImmediateActionHitTestAtLocation(WebCore::FrameIdentifier frameID, WebCore::FloatPoint locationInViewCoordinates, CompletionHandler<void(Variant<WebHitTestResultData, RemoteUserInputEventData>&&, bool, UserData&&)>&& completionHandler)
{
    layoutIfNeeded();

    RefPtr currentFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr localCurrentFrame = currentFrame ? currentFrame->coreLocalFrame() : nullptr;
    RefPtr currentFrameView = localCurrentFrame ? localCurrentFrame->view() : nullptr;
    if (!currentFrameView || !currentFrameView->renderView())
        return completionHandler(WebHitTestResultData(), false, UserData());

    auto locationInContentCoordinates = protect(localCurrentFrame->view())->rootViewToContents(roundedIntPoint(locationInViewCoordinates));
    auto hitTestResult = localCurrentFrame->eventHandler().hitTestResultAtPoint(locationInContentCoordinates, {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::Active,
        HitTestRequest::Type::DisallowUserAgentShadowContentExceptForImageOverlays,
        HitTestRequest::Type::AllowChildFrameContent,
    });

    auto immediateActionResult = makeWebHitTestResultData(hitTestResult, false);

    // The UI process will hit-test again in the remote frame's process, so this one must not act on the hit test.
    auto subframe = EventHandler::subframeForTargetNode(protect(hitTestResult.targetNode()).get());
    if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(subframe)) {
        if (RefPtr remoteFrameView = remoteFrame->view()) {
            return completionHandler(RemoteUserInputEventData {
                remoteFrame->frameID(),
                remoteFrameView->convertFromRootView(roundedIntPoint(locationInViewCoordinates))
            }, false, UserData());
        }
    }

    bool immediateActionHitTestPreventsDefault = false;

    RefPtr element = hitTestResult.targetElement();

    localCurrentFrame->eventHandler().setImmediateActionStage(ImmediateActionStage::PerformedHitTest);
    if (element)
        immediateActionHitTestPreventsDefault = element->dispatchMouseForceWillBegin();

    auto indicatorOptions = [&](const SimpleRange& range) {
        OptionSet<TextIndicatorOption> options { TextIndicatorOption::UseBoundingRectAndPaintAllContentForComplexRanges, TextIndicatorOption::UseUserSelectAllCommonAncestor };
        if (ImageOverlay::isInsideOverlay(range))
            options.add({ TextIndicatorOption::PaintAllContent, TextIndicatorOption::PaintBackgrounds });
        return options;
    };

    URL absoluteLinkURL = hitTestResult.absoluteLinkURL();
    if (auto urlElement = RefPtr { hitTestResult.URLElement() }; !absoluteLinkURL.isEmpty() && urlElement) {
        auto elementRange = makeRangeSelectingNodeContents(*urlElement);
        immediateActionResult.linkTextIndicator = TextIndicator::createWithRange(elementRange, indicatorOptions(elementRange), TextIndicatorPresentationTransition::FadeIn);
    }

    if (auto lookupResult = lookupTextAtLocation(frameID, locationInViewCoordinates)) {
        auto lookupRange = WTF::move(*lookupResult);
        immediateActionResult.lookupText = plainText(lookupRange);
        if (RefPtr node = hitTestResult.innerNode()) {
            if (RefPtr frame = node->document().frame())
                immediateActionResult.dictionaryPopupInfo = dictionaryPopupInfoForRange(*frame, lookupRange, TextIndicatorPresentationTransition::FadeIn);
        }
    }

    bool pageOverlayDidOverrideDataDetectors = false;
    for (auto& overlay : corePage()->pageOverlayController().pageOverlays()) {
        RefPtr webOverlay = WebPageOverlay::fromCoreOverlay(overlay);
        if (!webOverlay)
            continue;

        auto actionContext = webOverlay->actionContextForResultAtPoint(locationInContentCoordinates);
        if (!actionContext)
            continue;

        RefPtr view = actionContext->range.start.document().view();
        if (!view)
            continue;

        pageOverlayDidOverrideDataDetectors = true;
        if (RetainPtr detectedContext = actionContext->context.get())
            immediateActionResult.platformData.detectedDataActionContext = { { detectedContext.get() } };
        immediateActionResult.platformData.detectedDataBoundingBox = view->contentsToMainFrameView(enclosingIntRect(unitedBoundingBoxes(RenderObject::absoluteTextQuads(actionContext->range))));
        immediateActionResult.platformData.detectedDataTextIndicator = TextIndicator::createWithRange(actionContext->range, indicatorOptions(actionContext->range), TextIndicatorPresentationTransition::FadeIn);
        immediateActionResult.platformData.detectedDataOriginatingPageOverlay = overlay->pageOverlayID();
        break;
    }

    // FIXME: Avoid scanning if we will just throw away the result (e.g. we're over a link).
    if (!pageOverlayDidOverrideDataDetectors && (is<Text>(hitTestResult.innerNode()) || hitTestResult.isOverTextInsideFormControlElement())) {
        if (auto result = DataDetection::detectItemAroundHitTestResult(hitTestResult)) {
            if (auto detectedContext = WTF::move(result->actionContext))
                immediateActionResult.platformData.detectedDataActionContext = { { WTF::move(detectedContext) } };
            immediateActionResult.platformData.detectedDataBoundingBox = currentFrameView->convertToRootViewAcrossIsolatedFrames(result->boundingBox);
            immediateActionResult.platformData.detectedDataTextIndicator = TextIndicator::createWithRange(result->range, indicatorOptions(result->range), TextIndicatorPresentationTransition::FadeIn);
        }
    }

#if ENABLE(PDF_PLUGIN)
    if (RefPtr embedOrObject = dynamicDowncast<HTMLPlugInElement>(element)) {
        if (RefPtr pluginView = downcast<PluginView>(embedOrObject->pluginWidget())) {
            if (pluginView->performImmediateActionHitTestAtLocation(locationInViewCoordinates, immediateActionResult)) {
                // FIXME (144030): Focus does not seem to get set to the PDF when invoking the menu.
                RefPtr pluginDocument = dynamicDowncast<PluginDocument>(element->document());
                auto shouldFocusPluginDocument = [&pluginDocument, &immediateActionResult] {
                    if (!pluginDocument)
                        return false;
                    return !immediateActionResult.isActivePDFAnnotation;
                }();

                if (shouldFocusPluginDocument)
                    pluginDocument->setFocusedElement(element.get());
            }
        }
    }
#endif

    RefPtr<API::Object> userData;
    injectedBundleContextMenuClient().prepareForImmediateAction(*this, hitTestResult, userData);

    immediateActionResult.elementBoundingBox = immediateActionResult.elementBoundingBox.toRectWithExtentsClippedToNumericLimits();
    completionHandler(WTF::move(immediateActionResult), immediateActionHitTestPreventsDefault, UserData(WebProcess::singleton().transformObjectsToHandles(userData.get()).get()));
}

std::optional<WebCore::SimpleRange> WebPage::lookupTextAtLocation(FrameIdentifier frameID, FloatPoint locationInViewCoordinates)
{
    RefPtr currentFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr localCurrentFrame = dynamicDowncast<LocalFrame>(currentFrame->coreFrame());
    if (!localCurrentFrame || !localCurrentFrame->view() || !localCurrentFrame->view()->renderView())
        return std::nullopt;

    return DictionaryLookup::rangeAtHitTestResult(localCurrentFrame->eventHandler().hitTestResultAtPoint(protect(localCurrentFrame->view())->windowToContents(roundedIntPoint(locationInViewCoordinates)), {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::Active,
        HitTestRequest::Type::DisallowUserAgentShadowContentExceptForImageOverlays,
        HitTestRequest::Type::AllowChildFrameContent,
    }));
}

static RefPtr<LocalFrame> immediateActionFrame(WebPage& page, FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame || frame->page() != &page)
        return nullptr;
    return frame->coreLocalFrame();
}

void WebPage::immediateActionDidUpdate(FrameIdentifier frameID)
{
    if (RefPtr frame = immediateActionFrame(*this, frameID))
        frame->eventHandler().setImmediateActionStage(ImmediateActionStage::ActionUpdated);
}

void WebPage::immediateActionDidCancel(FrameIdentifier frameID)
{
    RefPtr frame = immediateActionFrame(*this, frameID);
    if (!frame)
        return;
    ImmediateActionStage lastStage = frame->eventHandler().immediateActionStage();
    if (lastStage == ImmediateActionStage::ActionUpdated)
        frame->eventHandler().setImmediateActionStage(ImmediateActionStage::ActionCancelledAfterUpdate);
    else
        frame->eventHandler().setImmediateActionStage(ImmediateActionStage::ActionCancelledWithoutUpdate);
}

void WebPage::immediateActionDidComplete(FrameIdentifier frameID)
{
    if (RefPtr frame = immediateActionFrame(*this, frameID))
        frame->eventHandler().setImmediateActionStage(ImmediateActionStage::ActionCompleted);
}

void WebPage::dataDetectorsDidPresentUI(PageOverlay::PageOverlayID overlayID)
{
    for (const auto& overlay : corePage()->pageOverlayController().pageOverlays()) {
        if (overlay->pageOverlayID() == overlayID) {
            if (RefPtr webOverlay = WebPageOverlay::fromCoreOverlay(overlay))
                webOverlay->dataDetectorsDidPresentUI();
            return;
        }
    }
}

void WebPage::dataDetectorsDidChangeUI(PageOverlay::PageOverlayID overlayID)
{
    for (const auto& overlay : corePage()->pageOverlayController().pageOverlays()) {
        if (overlay->pageOverlayID() == overlayID) {
            if (RefPtr webOverlay = WebPageOverlay::fromCoreOverlay(overlay))
                webOverlay->dataDetectorsDidChangeUI();
            return;
        }
    }
}

void WebPage::dataDetectorsDidHideUI(FrameIdentifier frameID, PageOverlay::PageOverlayID overlayID)
{
    // Dispatching a fake mouse event will allow clients to display any UI that is normally displayed on hover.
    if (RefPtr frame = immediateActionFrame(*this, frameID))
        frame->eventHandler().dispatchFakeMouseMoveEventSoon();

    for (const auto& overlay : corePage()->pageOverlayController().pageOverlays()) {
        if (overlay->pageOverlayID() == overlayID) {
            if (RefPtr webOverlay = WebPageOverlay::fromCoreOverlay(overlay))
                webOverlay->dataDetectorsDidHideUI();
            return;
        }
    }
}

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
void WebPage::playbackTargetSelected(PlaybackTargetClientContextIdentifier contextId, MediaPlaybackTargetContextSerialized&& targetContext) const
{
    protect(corePage())->setPlaybackTarget(contextId, MediaPlaybackTargetSerialized::create(WTF::move(targetContext)));
}

void WebPage::playbackTargetAvailabilityDidChange(PlaybackTargetClientContextIdentifier contextId, bool changed)
{
    protect(corePage())->playbackTargetAvailabilityDidChange(contextId, changed);
}

void WebPage::setShouldPlayToPlaybackTarget(PlaybackTargetClientContextIdentifier contextId, bool shouldPlay)
{
    protect(corePage())->setShouldPlayToPlaybackTarget(contextId, shouldPlay);
}

void WebPage::playbackTargetPickerWasDismissed(PlaybackTargetClientContextIdentifier contextId)
{
    protect(corePage())->playbackTargetPickerWasDismissed(contextId);
}
#endif

void WebPage::didBeginMagnificationGesture()
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn())
        pluginView->didBeginMagnificationGesture();
#endif
}

void WebPage::didEndMagnificationGesture()
{
#if ENABLE(MAC_GESTURE_EVENTS)
    // Gestures over a subframe are tracked by that subframe's EventHandler, so reset every local frame,
    // not just the main frame or local roots.
    protect(corePage())->forEachLocalFrame([](auto& frame) {
        frame.eventHandler().didEndMagnificationGesture();
    });
#endif
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn())
        pluginView->didEndMagnificationGesture();
#endif
}

bool WebPage::shouldAvoidComputingPostLayoutDataForEditorState() const
{
    if (m_needsFontAttributes) {
        // Font attribute information is propagated to the UI process through post-layout data on EditorState.
        return false;
    }

    if (!m_requiresUserActionForEditingControlsManager || !m_userInteractionsSincePageTransition.isEmpty()) {
        // Text editing controls on the touch bar depend on having post-layout editor state data.
        return false;
    }

    if (m_hasEverDisplayedContextMenu) {
        // Some context menu items (like Writing Tools) depend on having post-layout editor state data.
        return false;
    }

    return true;
}

#if HAVE(APP_ACCENT_COLORS)

void WebPage::setAccentColor(WebCore::Color color)
{
    if (!color.isValid())
        return;
    [NSApplication.sharedApplication _setAccentColor:cocoaColorOrNil(color).get()];
}

#if PLATFORM(MAC)
void WebPage::setAppUsesCustomAccentColor(bool appUsesCustomAccentColor)
{
    corePage()->setAppUsesCustomAccentColor(appUsesCustomAccentColor);
}
#endif

#endif // HAVE(APP_ACCENT_COLORS)

#if HAVE(NSVIEW_CORNER_CONFIGURATION)
void WebPage::setScrollbarAvoidanceCornerRadii(CornerRadii&& cornerRadii)
{
    m_scrollbarAvoidanceCornerRadii = WTF::move(cornerRadii);

    if (RefPtr localMainFrame = dynamicDowncast<LocalFrame>(m_page->mainFrame())) {
        if (RefPtr frameView = localMainFrame->view())
            frameView->updateScrollbars(frameView->scrollPosition());
    }
}
#endif

#if ENABLE(PDF_PLUGIN)

void WebPage::zoomPDFIn(PDFPluginIdentifier identifier)
{
    RefPtr pdfPlugin = m_pdfPlugInsWithHUD.get(identifier);
    if (!pdfPlugin)
        return;
    pdfPlugin->zoomIn();
}

void WebPage::zoomPDFOut(PDFPluginIdentifier identifier)
{
    RefPtr pdfPlugin = m_pdfPlugInsWithHUD.get(identifier);
    if (!pdfPlugin)
        return;
    pdfPlugin->zoomOut();
}

#if ENABLE(AX_PDF_SUPPORT)

void WebPage::togglePDFAccessibilityDisplayMode(PDFPluginIdentifier identifier)
{
    if (RefPtr pdfPlugin = m_pdfPlugInsWithHUD.get(identifier))
        pdfPlugin->toggleAccessibilityDisplayMode();
}

#endif // ENABLE(AX_PDF_SUPPORT)

void WebPage::savePDF(PDFPluginIdentifier identifier, CompletionHandler<void(const String&, const URL&, std::span<const uint8_t>)>&& completionHandler)
{
    RefPtr pdfPlugin = m_pdfPlugInsWithHUD.get(identifier);
    if (!pdfPlugin)
        return completionHandler({ }, { }, { });
    pdfPlugin->save(WTF::move(completionHandler));
}

void WebPage::openPDFWithPreview(PDFPluginIdentifier identifier, CompletionHandler<void(const String&, std::optional<FrameInfoData>&&, std::span<const uint8_t>)>&& completionHandler)
{
    for (Ref pluginView : m_pluginViews) {
        if (pluginView->pdfPluginIdentifier() == identifier)
            return pluginView->openWithPreview(WTF::move(completionHandler));
    }

    completionHandler({ }, { }, { });
}

void WebPage::createPDFHUD(PDFPluginBase& plugin, WebCore::FrameIdentifier frameID, const IntRect& boundingBox)
{
    if (!m_pdfPlugInsWithHUD.add(plugin.identifier(), plugin).isNewEntry)
        return;

    send(Messages::WebPageProxy::CreatePDFHUD(plugin.identifier(), frameID, boundingBox));
#if ENABLE(AX_PDF_SUPPORT)
    updatePDFHUDAccessibilityDisplayMode(plugin);
#endif
}

void WebPage::updatePDFHUDLocation(PDFPluginBase& plugin, const IntRect& boundingBox)
{
    if (m_pdfPlugInsWithHUD.contains(plugin.identifier()))
        send(Messages::WebPageProxy::UpdatePDFHUDLocation(plugin.identifier(), boundingBox));
}

#if ENABLE(AX_PDF_SUPPORT)

void WebPage::updatePDFHUDAccessibilityDisplayMode(PDFPluginBase& plugin)
{
    if (m_pdfPlugInsWithHUD.contains(plugin.identifier()))
        send(Messages::WebPageProxy::UpdatePDFHUDAccessibilityDisplayMode(plugin.identifier(), plugin.accessibilityDisplayModeState()));
}

#endif // ENABLE(AX_PDF_SUPPORT)

void WebPage::removePDFHUD(PDFPluginBase& plugin)
{
    if (m_pdfPlugInsWithHUD.remove(plugin.identifier()))
        send(Messages::WebPageProxy::RemovePDFHUD(plugin.identifier()));
}

void WebPage::showPDFHUD(PDFPluginBase& plugin)
{
    if (m_pdfPlugInsWithHUD.contains(plugin.identifier()))
        send(Messages::WebPageProxy::ShowPDFHUD(plugin.identifier()));
}

void WebPage::updatePDFHUDLocationsAfterRemoteFrameGeometryChange()
{
    // A remote parent's geometry changes but a cross-origin <iframe> plugin's
    // local root view transform stays unchanged, so we ask the plugin to re-report
    // its HUD location in main frame view coordinates with newer geometry.
    for (WeakPtr weakPlugin : m_pdfPlugInsWithHUD.values()) {
        if (RefPtr plugin = weakPlugin.get())
            plugin->updateHUDLocation();
    }
}

#endif // ENABLE(PDF_PLUGIN)

void WebPage::frameInspectorHighlightNeedsUpdate(LocalFrame& frame)
{
    m_frameInspectorHighlightsNeedingUpdate.add(frame.frameID());
    protect(corePage())->scheduleRenderingUpdate(RenderingUpdateStep::LayerFlush);
}

void WebPage::frameInspectorHighlightsNeedUpdate()
{
    if (m_frameInspectorHighlights.isEmpty())
        return;

    for (auto frameID : m_frameInspectorHighlights.keys())
        m_frameInspectorHighlightsNeedingUpdate.add(frameID);
    protect(corePage())->scheduleRenderingUpdate(RenderingUpdateStep::LayerFlush);
}

// A node without a renderer, such as <head> or one with display: none, is highlighted with no quads, which draws nothing.
static bool hasContentToDraw(const InspectorOverlay::Highlight& highlight)
{
    return !highlight.quads.isEmpty() || !highlight.gridHighlightOverlays.isEmpty() || !highlight.flexHighlightOverlays.isEmpty()
        || std::ranges::any_of(highlight.nodeInfos, [](auto& nodeInfo) {
            return !nodeInfo.quads.isEmpty() || nodeInfo.gridHighlightOverlay || nodeInfo.flexHighlightOverlay;
        });
}

void WebPage::hideFrameInspectorHighlight(FrameIdentifier frameID)
{
    m_frameInspectorHighlightsNeedingUpdate.remove(frameID);
    if (auto highlight { m_frameInspectorHighlights.take(frameID) }; highlight && hasContentToDraw(*highlight))
        send(Messages::WebPageProxy::HideFrameInspectorHighlight(frameID));
}

void WebPage::setInspectorRulerBarsSuppressed(bool suppressed)
{
    if (RefPtr page = corePage())
        protect(page->inspectorController())->setRulerBarsSuppressed(suppressed);
}

// After layout, so the highlight matches what this rendering update commits. Layout, scrolls and style changes
// ask for an update whether or not they move the highlight, so only a highlight that changed is sent.
void WebPage::sendFrameInspectorHighlights()
{
    for (auto frameID : std::exchange(m_frameInspectorHighlightsNeedingUpdate, { })) {
        RefPtr webFrame { WebProcess::singleton().webFrame(frameID) };
        RefPtr frame { webFrame ? webFrame->coreLocalFrame() : nullptr };
        if (!frame)
            continue;

        InspectorOverlay::Highlight highlight;
        frame->inspectorController().getHighlight(highlight, InspectorOverlay::CoordinateSystem::MainFrameView);

        // NaN never compares equal, so a highlight with NaN geometry would be resent, and rejected by the
        // UI process, on every update. Treat it as nothing to draw.
        if (!(highlight == highlight))
            highlight = { };

        // Kept while it draws nothing, so the frame is still updated and shows it once its node renders.
        bool wasShown { false };
        auto result { m_frameInspectorHighlights.ensure(frameID, [&] {
            return makeUniqueRef<InspectorOverlay::Highlight>(highlight);
        }) };
        if (!result.isNewEntry) {
            auto& shownHighlight { result.iterator->value.get() };
            if (shownHighlight == highlight)
                continue;
            wasShown = hasContentToDraw(shownHighlight);
            shownHighlight = highlight;
        }

        if (hasContentToDraw(highlight))
            send(Messages::WebPageProxy::ShowFrameInspectorHighlight(frameID, highlight));
        else if (wasShown)
            send(Messages::WebPageProxy::HideFrameInspectorHighlight(frameID));
    }
}

void WebPage::dispatchTrackedPointerEvent(std::optional<FrameIdentifier> frameID, WebEventPhase phase, FloatPoint locationInRootView, OptionSet<WebEventModifier> modifiers, CompletionHandler<void(bool, std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    RefPtr localRootFrame = this->localRootFrame(frameID);
    if (!localRootFrame)
        return completionHandler(false, std::nullopt);

    bool isPressed = phase == WebEventPhase::Began || phase == WebEventPhase::Changed;
    auto previousLocation = std::exchange(m_lastTrackedPointerLocation, isPressed ? std::optional { locationInRootView } : std::nullopt);

    DoublePoint position { locationInRootView.x(), locationInRootView.y() };
    if (phase == WebEventPhase::Cancelled) {
        auto result = localRootFrame->eventHandler().cancelTrackedPointer(position, mousePointerID);
        return completionHandler(false, result.remoteUserInputEventData());
    }

    auto type = [&] {
        switch (phase) {
        case WebEventPhase::Began:
            return PlatformEvent::Type::MousePressed;
        case WebEventPhase::Changed:
            return PlatformEvent::Type::MouseMoved;
        case WebEventPhase::Ended:
            return PlatformEvent::Type::MouseReleased;
        default:
            return PlatformEvent::Type::NoType;
        }
    }();

    if (type == PlatformEvent::Type::NoType)
        return completionHandler(false, std::nullopt);

    DoublePoint globalPosition = position;
    if (RefPtr view = localRootFrame->view()) {
        auto locationAcrossIsolatedFrames = view->convertToRootViewAcrossIsolatedFrames(locationInRootView);
        globalPosition = { locationAcrossIsolatedFrames.x(), locationAcrossIsolatedFrames.y() };
    }

    DoublePoint movementDelta;
    if (type == PlatformEvent::Type::MouseMoved && previousLocation)
        movementDelta = { locationInRootView.x() - previousLocation->x(), locationInRootView.y() - previousLocation->y() };

    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    PlatformMouseEvent platformEvent { position, globalPosition, MouseButton::Left, type, 1, platform(modifiers), MonotonicTime::now(), isPressed ? ForceAtClick : 0, SyntheticClickType::NoTap, MouseEventInputSource::Touch, mousePointerID, movementDelta };
    // Pointer events report `buttons`, and a mouse pointer's `pressure`, from this.
    platformEvent.setButtons(isPressed ? 1 : 0);

    auto result = localRootFrame->eventHandler().dispatchTrackedPointerEvent(platformEvent);
    completionHandler(result.wasHandled(), result.remoteUserInputEventData());
}

} // namespace WebKit

#endif // PLATFORM(MAC)
