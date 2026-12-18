/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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
#import "WebFrameProxy.h"
#import "WebPageProxy.h"

#if PLATFORM(MAC)

#import "APIUIClient.h"
#import "APIWebsitePolicies.h"
#import "AppKitSPI.h"
#import "CocoaImage.h"
#import "Connection.h"
#import "FrameInfoData.h"
#import "ImageAnalysisUtilities.h"
#import "InsertTextOptions.h"
#import "Logging.h"
#import "MenuUtilities.h"
#import "MessageSenderInlines.h"
#import "NativeWebKeyboardEvent.h"
#import "NativeWebWheelEvent.h"
#import "NetworkProcessMessages.h"
#import "PDFContextMenu.h"
#import "PageClient.h"
#import "PageClientImplMac.h"
#import "PlatformFontInfo.h"
#import "PlatformWritingToolsUtilities.h"
#import "RemoteLayerTreeHost.h"
#import "RemoteLayerTreeNode.h"
#import "TextChecker.h"
#import "WKQuickLookPreviewController.h"
#import "WKSharingServicePickerDelegate.h"
#import "WebContextMenuProxyMac.h"
#import "WebPageInspectorController.h"
#import <WebCore/ColorSpace.h>
#import "WebPageMessages.h"
#import "WebPageProxyInternals.h"
#import "WebPageProxyMessages.h"
#import "WebPasteboardProxy.h"
#import "WebPreferencesKeys.h"
#import "WebProcessProxy.h"
#import <WebCore/AXObjectCache.h>
#import <WebCore/AttributedString.h>
#import <WebCore/CornerRadii.h>
#import <WebCore/DictionaryLookup.h>
#import <WebCore/DragItem.h>
#import <WebCore/GraphicsLayer.h>
#import <WebCore/LegacyNSPasteboardTypes.h>
#import <WebCore/LocalizedStrings.h>
#import <WebCore/NullGraphicsContext.h>
#import <WebCore/Pasteboard.h>
#import <WebCore/PathElement.h>
#import <WebCore/PlatformEventFactoryMac.h>
#import <WebCore/Quirks.h>
#import <WebCore/RemoteUserInputEventData.h>
#import <WebCore/SharedBuffer.h>
#import <WebCore/TextAlternativeWithRange.h>
#import <WebCore/UniversalAccessZoom.h>
#import <WebCore/UserAgent.h>
#import <WebCore/ValidationBubble.h>
#import <mach-o/dyld.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <pal/spi/cocoa/WritingToolsSPI.h>
#import <pal/spi/mac/NSApplicationSPI.h>
#import <pal/spi/mac/NSMenuSPI.h>
#import <pal/spi/mac/NSPasteboardSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/FileHandle.h>
#import <wtf/FileSystem.h>
#import <wtf/ProcessPrivilege.h>
#import <wtf/UUID.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/text/cf/StringConcatenateCF.h>

#define MESSAGE_CHECK(assertion, connection) MESSAGE_CHECK_BASE(assertion, connection)
#define MESSAGE_CHECK_COMPLETION(assertion, connection, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, connection, completion)
#define MESSAGE_CHECK_URL(url) MESSAGE_CHECK_BASE(checkURLReceivedFromCurrentOrPreviousWebProcess(process, url), connection)

#define WEBPAGEPROXY_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", PID=%i] WebPageProxy::" fmt, this, identifier().toUInt64(), m_webPageID.toUInt64(), m_legacyMainFrameProcess->processID(), ##__VA_ARGS__)

@interface NSApplication ()
- (BOOL)isSpeaking;
- (void)speakString:(NSString *)string;
- (void)stopSpeaking:(id)sender;
@end

#if ENABLE(PDF_PLUGIN)
@interface WKPDFMenuTarget : NSObject {
    WeakObjCPtr<NSMenuItem> _selectedMenuItem;
}
- (RetainPtr<NSMenuItem>)selectedMenuItem;
- (void)contextMenuAction:(NSMenuItem *)sender;
@end

@implementation WKPDFMenuTarget
- (instancetype)init
{
    self = [super init];
    if (!self)
        return nil;
    
    _selectedMenuItem = nil;
    return self;
}

- (RetainPtr<NSMenuItem>)selectedMenuItem
{
    return _selectedMenuItem.get();
}

- (void)contextMenuAction:(NSMenuItem *)sender
{
    _selectedMenuItem = sender;
}
@end // implementation WKPDFMenuTarget
#endif

#import <pal/mac/QuickLookUISoftLink.h>

namespace WebKit {
using namespace WebCore;

static inline bool expectsLegacyImplicitRubberBandControl()
{
    if (WTF::MacApplication::isSafari()) {
        const int32_t firstVersionOfSafariNotExpectingImplicitRubberBandControl = 0x021A0F00; // 538.15.0
        bool linkedAgainstSafariExpectingImplicitRubberBandControl = NSVersionOfLinkTimeLibrary("Safari") < firstVersionOfSafariNotExpectingImplicitRubberBandControl;
        return linkedAgainstSafariExpectingImplicitRubberBandControl;
    }

    const int32_t firstVersionOfWebKit2WithNoImplicitRubberBandControl = 0x021A0200; // 538.2.0
    int32_t linkedWebKit2Version = NSVersionOfLinkTimeLibrary("WebKit2");
    return linkedWebKit2Version != -1 && linkedWebKit2Version < firstVersionOfWebKit2WithNoImplicitRubberBandControl;
}

void WebPageProxy::platformInitialize()
{
    static bool clientExpectsLegacyImplicitRubberBandControl = expectsLegacyImplicitRubberBandControl();
    setShouldUseImplicitRubberBandControl(clientExpectsLegacyImplicitRubberBandControl);
}

String WebPageProxy::userAgentForURL(const URL&)
{
    return userAgent();
}

String WebPageProxy::standardUserAgent(const String& applicationNameForUserAgent)
{
    return standardUserAgentWithApplicationName(applicationNameForUserAgent);
}

void WebPageProxy::getIsSpeaking(CompletionHandler<void(bool)>&& completionHandler)
{
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer));
    completionHandler([NSApp isSpeaking]);
}

void WebPageProxy::speak(const String& string)
{
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer));
    [NSApp speakString:string.createNSString().get()];
}

void WebPageProxy::stopSpeaking()
{
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer));
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnonnull"
    // Work around incorrect nullability annotation in the internal SDK, cf. rdar://179681908
    [NSApp stopSpeaking:nil];
#pragma clang diagnostic pop
}

void WebPageProxy::searchTheWeb(const String& string)
{
    RetainPtr pasteboard = [NSPasteboard pasteboardWithUniqueName];
    [pasteboard clearContents];
    if (sessionID().isEphemeral())
        [pasteboard _setExpirationDate:[NSDate dateWithTimeIntervalSinceNow:pasteboardExpirationDelay.seconds()]];
    [pasteboard addTypes:@[legacyStringPasteboardTypeSingleton()] owner:nil];
    [pasteboard setString:string.createNSString().get() forType:legacyStringPasteboardTypeSingleton()];

    NSPerformService(@"Search With %WebSearchProvider@", pasteboard.get());
}

void WebPageProxy::windowAndViewFramesChanged(const FloatRect& viewFrameInWindowCoordinates, const FloatPoint& accessibilityViewCoordinates)
{
    // In case the UI client overrides getWindowFrame(), we call it here to make sure we send the appropriate window frame.
    m_uiClient->windowFrame(*this, [this, protectedThis = Ref { *this }, viewFrameInWindowCoordinates, accessibilityViewCoordinates] (std::optional<FloatRect> frameFromUIClient) {
        RefPtr pageClient = this->pageClient();
        if (!pageClient)
            return;

        FloatRect windowFrameInScreenCoordinates = windowFrameRespectingHostingWindow(*pageClient, frameFromUIClient);
        FloatRect windowFrameInUnflippedScreenCoordinates = pageClient->convertToUserSpace(windowFrameInScreenCoordinates);

        m_viewWindowCoordinates = makeUnique<ViewWindowCoordinates>();
        auto& coordinates = *m_viewWindowCoordinates;
        coordinates.windowFrameInScreenCoordinates = windowFrameInScreenCoordinates;
        coordinates.windowFrameInUnflippedScreenCoordinates = windowFrameInUnflippedScreenCoordinates;
        coordinates.viewFrameInWindowCoordinates = viewFrameInWindowCoordinates;
        coordinates.accessibilityViewCoordinates = accessibilityViewCoordinates;

        if (!hasRunningProcess())
            return;

        forEachWebContentProcess([&](auto& webProcess, auto pageID) {
            if (&webProcess == &legacyMainFrameProcess()) {
                webProcess.sendWithAsyncReply(Messages::WebPage::WindowAndViewFramesChanged(*m_viewWindowCoordinates), [this, protectedThis] {
                    updateMouseEventTargetAfterWindowAndViewFramesChanged();
                }, pageID);
                return;
            }
            webProcess.sendWithAsyncReply(Messages::WebPage::WindowAndViewFramesChanged(*m_viewWindowCoordinates), [] { }, pageID);
        });
    });
}

void WebPageProxy::updateMouseEventTargetAfterWindowAndViewFramesChanged()
{
    RetainPtr window = platformWindow();
    // Only report global cursor location when the window is focused and the cursor is within the view
    RefPtr pageClient = this->pageClient();
    if (!pageClient || ![window isKeyWindow])
        return;

    NSPoint macMouseLocationInWindow = [window mouseLocationOutsideOfEventStream];
    NSPoint macMouseLocationInScreen = [window convertPointToScreen:macMouseLocationInWindow];
    if (!pageClient->rootViewToScreen(WebCore::IntRect({ }, viewSize())).contains(WebCore::IntPoint(macMouseLocationInScreen)))
        return;
    // The origin of mac coordinate system is the bottom left corner. We need to convert
    // the point to the web coordinate system which has an origin of the top left corner.
    auto webMouseLocationInWindow = DoublePoint(macMouseLocationInWindow.x, [window frame].size.height - macMouseLocationInWindow.y);

    // do same coordinate system conversion from bottom left corner to top left corner origin
    auto webMouseLocationInScreen = DoublePoint(macMouseLocationInScreen.x, [[NSScreen mainScreen] frame].size.height - macMouseLocationInScreen.y);
    protect(legacyMainFrameProcess())->send(Messages::WebPage::UpdateMouseEventTargetAfterWindowAndViewFramesChanged(webMouseLocationInWindow, webMouseLocationInScreen), webPageIDInMainFrameProcess());
}

void WebPageProxy::setMainFrameIsScrollable(bool isScrollable)
{
    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetMainFrameIsScrollable(isScrollable), webPageIDInMainFrameProcess());
}

void WebPageProxy::attributedSubstringForCharacterRangeAsync(const EditingRange& range, CompletionHandler<void(const WebCore::AttributedString&, const EditingRange&)>&& callbackFunction)
{
    if (!hasRunningProcess()) {
        callbackFunction({ }, { });
        return;
    }

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::AttributedSubstringForCharacterRangeAsync(range), Messages::WebPage::AttributedSubstringForCharacterRangeAsync::Reply { WTF::move(callbackFunction) });
}

static constexpr auto timeoutForPasteboardSyncIPC = 5_s;

String WebPageProxy::stringSelectionForPasteboard()
{
    if (!hasRunningProcess())
        return { };

    if (editorState().selectionType != WebCore::SelectionType::Range)
        return { };

    auto sendResult = sendSyncToFocusedOrMainFrameProcess(Messages::WebPage::GetStringSelectionForPasteboard(), timeoutForPasteboardSyncIPC);
    auto [value] = sendResult.takeReplyOr(String { });
    return value;
}

RefPtr<WebCore::SharedBuffer> WebPageProxy::dataSelectionForPasteboard(const String& pasteboardType)
{
    if (!hasRunningProcess())
        return nullptr;

    if (editorState().selectionType != WebCore::SelectionType::Range)
        return nullptr;

    auto sendResult = sendSyncToFocusedOrMainFrameProcess(Messages::WebPage::GetDataSelectionForPasteboard(pasteboardType), timeoutForPasteboardSyncIPC);
    auto [buffer] = sendResult.takeReplyOr(nullptr);
    return buffer;
}

bool WebPageProxy::readSelectionFromPasteboard(const String& pasteboardName)
{
    if (!hasRunningProcess())
        return false;

    // The focused frame's process reads the pasteboard, so that's the process that needs access to it.
    RefPtr frame = focusedOrMainFrame();
    auto frameID = frame ? std::optional(frame->frameID()) : std::nullopt;
    if (auto replyID = grantAccessToCurrentPasteboardData(pasteboardName, [] () { }, frameID))
        protect(protect(protect(websiteDataStore())->networkProcess())->connection())->waitForAsyncReplyAndDispatchImmediately<Messages::NetworkProcess::AllowFilesAccessFromWebProcess>(*replyID, 100_ms);

    const Seconds messageTimeout(20);
    auto sendResult = sendSyncToProcessContainingFrame(frameID, Messages::WebPage::ReadSelectionFromPasteboard(pasteboardName), messageTimeout);
    auto [result] = sendResult.takeReplyOr(false);
    return result;
}

#if ENABLE(DRAG_SUPPORT)

static bool isPromisedImageDragExtension(const String& extension)
{
    if (extension.isEmpty())
        return false;

    RetainPtr type = [UTType typeWithFilenameExtension:extension.createNSString()];

    return [type conformsToType:UTTypeImage] || [type conformsToType:UTTypePDF];
}

void WebPageProxy::setPromisedDataForImage(IPC::Connection& connection, const String& pasteboardName, Ref<SharedBuffer>&& imageData, const String& imageUTI, RefPtr<SharedBuffer>&& tiffData, const String& filename, const String& extension,
    const String& title, const String& url, const String& visibleURL, RefPtr<SharedBuffer>&& archiveData, const String& originIdentifier)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_URL(url);
    MESSAGE_CHECK_URL(visibleURL);
    MESSAGE_CHECK(equal(extension.impl(), FileSystem::lastComponentOfPathIgnoringTrailingSlash(extension.impl())), connection);
    MESSAGE_CHECK(isPromisedImageDragExtension(extension), connection);
    MESSAGE_CHECK(imageUTI.isEmpty() || [[UTType typeWithIdentifier:imageUTI.createNSString().get()] conformsToType:UTTypeImage], connection);

    if (RefPtr pageClient = this->pageClient())
        pageClient->setPromisedDataForImage(pasteboardName, WTF::move(imageData), imageUTI, WTF::move(tiffData), ResourceResponseBase::sanitizeSuggestedFilename(filename), extension, title, url, visibleURL, WTF::move(archiveData), originIdentifier);
}

#endif

void WebPageProxy::setWantsSelectionGeometryUpdates(bool wantsUpdates)
{
    if (m_wantsSelectionGeometryUpdates == wantsUpdates)
        return;

    m_wantsSelectionGeometryUpdates = wantsUpdates;
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetWantsSelectionGeometryUpdates(wantsUpdates), pageID);
    });
}

void WebPageProxy::setSmartInsertDeleteEnabled(bool isSmartInsertDeleteEnabled)
{
    if (m_isSmartInsertDeleteEnabled == isSmartInsertDeleteEnabled)
        return;

    TextChecker::setSmartInsertDeleteEnabled(isSmartInsertDeleteEnabled);
    m_isSmartInsertDeleteEnabled = isSmartInsertDeleteEnabled;
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetSmartInsertDeleteEnabled(isSmartInsertDeleteEnabled), pageID);
    });
}

void WebPageProxy::didPerformDictionaryLookup(const DictionaryPopupInfo& dictionaryPopupInfo)
{
    if (m_didPerformDictionaryLookupCallbackForTesting)
        m_didPerformDictionaryLookupCallbackForTesting(dictionaryPopupInfo);

    if (RefPtr pageClient = this->pageClient()) {
        pageClient->didPerformDictionaryLookup(dictionaryPopupInfo);

        DictionaryLookup::showPopup(dictionaryPopupInfo, protect(pageClient->viewForPresentingRevealPopover()).get(), [this](TextIndicator& textIndicator) {
            setTextIndicator(textIndicator, WebCore::TextIndicatorLifetime::Permanent);
        }, nullptr, [weakThis = WeakPtr { *this }] {
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->clearTextIndicatorWithAnimation(WebCore::TextIndicatorDismissalAnimation::None);
        });
    }
}

void WebPageProxy::registerWebProcessAccessibilityToken(std::span<const uint8_t> data)
{
    if (!hasRunningProcess())
        return;

    // Note: The WebFrameProxy with this FrameIdentifier might not exist in the UI process. See rdar://130998804.
    if (RefPtr pageClient = this->pageClient())
        pageClient->accessibilityWebProcessTokenReceived(data, protect(protect(legacyMainFrameProcess())->connection())->remoteProcessID());
}

void WebPageProxy::makeFirstResponder()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->makeFirstResponder();
}

void WebPageProxy::assistiveTechnologyMakeFirstResponder()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->assistiveTechnologyMakeFirstResponder();
}

bool WebPageProxy::useFormSemanticContext() const
{
    RefPtr pageClient = this->pageClient();
    return pageClient && pageClient->useFormSemanticContext();
}

void WebPageProxy::semanticContextDidChange()
{
    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::SemanticContextDidChange(useFormSemanticContext()), webPageIDInMainFrameProcess());
}

void WebPageProxy::registerUIProcessAccessibilityTokens(WebCore::AccessibilityRemoteToken elementToken, WebCore::AccessibilityRemoteToken windowToken)
{
    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::RegisterUIProcessAccessibilityTokens(elementToken, windowToken), webPageIDInMainFrameProcess());
}

void WebPageProxy::executeSavedCommandBySelector(IPC::Connection& connection, const String& selector, CompletionHandler<void(bool)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(isValidKeypressCommandName(selector), connection, completionHandler(false));

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return completionHandler(false);
    completionHandler(pageClient->executeSavedCommandBySelector(selector));
}

bool WebPageProxy::shouldDelayWindowOrderingForEvent(Ref<WebKit::WebMouseEvent>&& eventMoveIn)
{
    const Ref event = WTF::move(eventMoveIn);
    if (legacyMainFrameProcess().state() != WebProcessProxy::State::Running)
        return false;

    const Seconds messageTimeout(3);
    return askFramesUnderMouseEvent(event, Messages::WebPage::ShouldDelayWindowOrderingEvent::name(), [&](WebProcessProxy& process, std::optional<FrameIdentifier> frameID) -> std::optional<Variant<bool, RemoteUserInputEventData>> {
        auto sendResult = process.sendSync(Messages::WebPage::ShouldDelayWindowOrderingEvent(frameID, event), webPageIDInProcessForFrame(frameID), messageTimeout);
        auto [result] = sendResult.takeReplyOr(false);
        return WTF::move(result);
    });
}

bool WebPageProxy::acceptsFirstMouse(int eventNumber, Ref<WebKit::WebMouseEvent>&& eventMoveIn)
{
    const Ref event = WTF::move(eventMoveIn);
    if (!hasRunningProcess())
        return false;

    if (shouldAvoidSynchronouslyWaitingToPreventDeadlock())
        return false;

    return askFramesUnderMouseEvent(event, Messages::WebPageProxy::HandleAcceptsFirstMouse::name(), [&](WebProcessProxy& process, std::optional<FrameIdentifier> frameID) -> std::optional<Variant<bool, RemoteUserInputEventData>> {
        if (!process.hasConnection())
            return std::nullopt;

        auto pageID = webPageIDInProcessForFrame(frameID);
        internals().acceptsFirstMouseRemoteUserInputEventData = std::nullopt;
        process.send(Messages::WebPage::RequestAcceptsFirstMouse(frameID, eventNumber, event), pageID, IPC::SendOption::DispatchMessageEvenWhenWaitingForUnboundedSyncReply);
        if (protect(process.connection())->waitForAndDispatchImmediately<Messages::WebPageProxy::HandleAcceptsFirstMouse>(pageID, 250_ms, IPC::WaitForOption::InterruptWaitingIfSyncMessageArrives) != IPC::Error::NoError) {
            WEBPAGEPROXY_RELEASE_LOG_ERROR(MouseHandling, "acceptsFirstMouse: associated WebContent failed to process RequestAcceptsFirstMouse within 250 ms");
            return std::nullopt;
        }

        if (auto remoteUserInputEventData = std::exchange(internals().acceptsFirstMouseRemoteUserInputEventData, std::nullopt))
            return Variant<bool, RemoteUserInputEventData> { WTF::move(*remoteUserInputEventData) };
        return Variant<bool, RemoteUserInputEventData> { m_acceptsFirstMouse };
    });
}

// Asks the main frame's process, then each cross-site frame a reply hands the event to, until one of them answers.
// `ask` returns std::nullopt if a process doesn't answer at all.
bool WebPageProxy::askFramesUnderMouseEvent(WebMouseEvent& event, IPC::MessageName messageName, NOESCAPE const Function<std::optional<Variant<bool, RemoteUserInputEventData>>(WebProcessProxy&, std::optional<FrameIdentifier>)>& ask)
{
    std::optional<FrameIdentifier> frameID;
    while (true) {
        Ref process = processContainingFrame(frameID);
        auto reply = ask(process, frameID);
        if (!reply)
            return false;

        auto* remoteUserInputEventData = std::get_if<RemoteUserInputEventData>(&*reply);
        if (!remoteUserInputEventData)
            return std::get<bool>(*reply);

        // These replies aren't dispatched as messages, so give the message checks a scope to report to.
        Ref connection = process->connection();
        RefPtr<WebFrameProxy> targetFrame;
        bool replyIsInvalid = false;
        {
            IPC::Connection::MessageDispatchScope dispatchScope { connection };
            targetFrame = frameForRemoteUserInputEventRedispatch(connection.ptr(), frameID, remoteUserInputEventData->targetFrameID);
            replyIsInvalid = dispatchScope.didReceiveInvalidMessage();
        }
        if (replyIsInvalid)
            connection->dispatchDidReceiveInvalidMessage(messageName, { });
        if (!targetFrame)
            return false;

        event.setPosition(remoteUserInputEventData->transformedPoint);
        frameID = targetFrame->frameID();
    }
}

void WebPageProxy::handleAcceptsFirstMouse(Variant<bool, RemoteUserInputEventData>&& result)
{
    WTF::switchOn(WTF::move(result), [&](bool acceptsFirstMouse) {
        m_acceptsFirstMouse = acceptsFirstMouse;
    }, [&](RemoteUserInputEventData&& remoteUserInputEventData) {
        internals().acceptsFirstMouseRemoteUserInputEventData = WTF::move(remoteUserInputEventData);
    });
}

void WebPageProxy::setAutomaticallyAdjustsContentInsets(bool automaticallyAdjustsContentInsets)
{
    if (m_automaticallyAdjustsContentInsets == automaticallyAdjustsContentInsets)
        return;

    m_automaticallyAdjustsContentInsets = automaticallyAdjustsContentInsets;
    updateContentInsetsIfAutomatic();
}

void WebPageProxy::updateContentInsetsIfAutomatic()
{
    if (!m_automaticallyAdjustsContentInsets)
        return;

    m_internals->pendingObscuredContentInsets = std::nullopt;

    scheduleSetObscuredContentInsetsDispatch();
}

void WebPageProxy::setOverflowHeightForTopScrollEdgeEffect(double value)
{
    if (m_overflowHeightForTopScrollEdgeEffect == value)
        return;

    m_overflowHeightForTopScrollEdgeEffect = value;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetOverflowHeightForTopScrollEdgeEffect(value), webPageIDInMainFrameProcess());
}

#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)

void WebPageProxy::setWindowIsInNativeFullScreen(WindowIsInNativeFullScreen windowIsInNativeFullScreen)
{
    auto isInFullScreen = windowIsInNativeFullScreen == WindowIsInNativeFullScreen::Yes;
    if (m_windowIsInNativeFullScreen == isInFullScreen)
        return;

    m_windowIsInNativeFullScreen = isInFullScreen;

    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetFullScreenTitlebarOverlayIsDisplayed(fullScreenTitlebarOverlayIsDisplayed()), webPageIDInMainFrameProcess());
}

void WebPageProxy::setFullScreenTitlebarOverlayIsRevealed(bool fullScreenTitlebarOverlayIsRevealed)
{
    if (m_fullScreenTitlebarOverlayIsRevealed == fullScreenTitlebarOverlayIsRevealed)
        return;

    m_fullScreenTitlebarOverlayIsRevealed = fullScreenTitlebarOverlayIsRevealed;

    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetFullScreenTitlebarOverlayIsDisplayed(fullScreenTitlebarOverlayIsDisplayed()), webPageIDInMainFrameProcess());
}

#endif

void WebPageProxy::setObscuredContentInsetsAsync(const FloatBoxExtent& obscuredContentInsets)
{
    m_internals->pendingObscuredContentInsets = obscuredContentInsets;
    scheduleSetObscuredContentInsetsDispatch();
}

FloatBoxExtent WebPageProxy::pendingOrActualObscuredContentInsets() const
{
    return m_internals->pendingObscuredContentInsets.value_or(m_internals->obscuredContentInsets);
}

void WebPageProxy::scheduleSetObscuredContentInsetsDispatch()
{
    if (m_didScheduleSetObscuredContentInsetsDispatch)
        return;

    m_didScheduleSetObscuredContentInsetsDispatch = true;

    callOnMainRunLoop([weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->dispatchSetObscuredContentInsets();
    });
}

void WebPageProxy::dispatchSetObscuredContentInsets()
{
    bool wasScheduled = std::exchange(m_didScheduleSetObscuredContentInsetsDispatch, false);
    if (!wasScheduled)
        return;

    if (!m_internals->pendingObscuredContentInsets) {
        if (!m_automaticallyAdjustsContentInsets)
            return;

        if (RefPtr pageClient = this->pageClient()) {
            if (auto automaticTopInset = pageClient->computeAutomaticTopObscuredInset()) {
                m_internals->pendingObscuredContentInsets = m_internals->obscuredContentInsets;
                m_internals->pendingObscuredContentInsets->setTop(*automaticTopInset);
            }
        }

        if (!m_internals->pendingObscuredContentInsets)
            m_internals->pendingObscuredContentInsets = FloatBoxExtent { };
    }

    setObscuredContentInsets(*m_internals->pendingObscuredContentInsets);
    m_internals->pendingObscuredContentInsets = std::nullopt;
}

void WebPageProxy::setRemoteLayerTreeRootNode(RemoteLayerTreeNode* rootNode)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->setRemoteLayerTreeRootNode(rootNode);
    m_frozenRemoteLayerTreeHost = nullptr;
}

CALayer *WebPageProxy::acceleratedCompositingRootLayer() const
{
    RefPtr pageClient = this->pageClient();
    return pageClient ? pageClient->acceleratedCompositingRootLayer() : nullptr;
}

CALayer *WebPageProxy::headerBannerLayer() const
{
    RefPtr pageClient = this->pageClient();
    return pageClient ? pageClient->headerBannerLayer() : nullptr;
}

CALayer *WebPageProxy::footerBannerLayer() const
{
    RefPtr pageClient = this->pageClient();
    return pageClient ? pageClient->footerBannerLayer() : nullptr;
}

int WebPageProxy::headerBannerHeight() const
{
    if (RetainPtr headerBannerLayer = this->headerBannerLayer())
        return headerBannerLayer.get().frame.size.height;
    return 0;
}

int WebPageProxy::footerBannerHeight() const
{
    if (RetainPtr footerBannerLayer = this->footerBannerLayer())
        return footerBannerLayer.get().frame.size.height;
    return 0;
}

static NSString *temporaryPDFDirectoryPath()
{
    static NeverDestroyed path = [] {
        RetainPtr temporaryDirectory = NSTemporaryDirectory();
        RetainPtr temporaryDirectoryTemplate = [temporaryDirectory stringByAppendingPathComponent:@"WebKitPDFs-XXXXXX"];
        auto templateRepresentation = UTF8CString::unsafeFromUTF8([temporaryDirectoryTemplate fileSystemRepresentation]);
        if (mkdtemp(byteCast<char>(templateRepresentation.mutableSpanIncludingNullTerminator()).data()))
            return adoptNS((NSString *)[[[NSFileManager defaultManager] stringWithFileSystemRepresentation:templateRepresentation.legacyCStringPointer() length:templateRepresentation.length()] copy]);
        return RetainPtr<NSString> { };
    }();
    return path.get().get();
}

static RetainPtr<NSString> pathToPDFOnDisk(const String& suggestedFilename)
{
    RetainPtr pdfDirectoryPath = temporaryPDFDirectoryPath();
    if (!pdfDirectoryPath) {
        WTFLogAlways("Cannot create temporary PDF download directory.");
        return nil;
    }

    RetainPtr path = [pdfDirectoryPath stringByAppendingPathComponent:suggestedFilename.createNSString().get()];

    RetainPtr fileManager = [NSFileManager defaultManager];
    if ([fileManager fileExistsAtPath:path.get()]) {
        auto [fileHandle, temporaryFilePath] = FileSystem::createTemporaryFileInDirectory(StringImpl::create(pdfDirectoryPath.get()).get(), makeString('-', suggestedFilename).impl());
        if (!fileHandle) {
            SAFE_WTFLOGALWAYS("Cannot create PDF file in the temporary directory (%s).", suggestedFilename);
            return nil;
        }

        fileHandle = { };
        path = createNSString(temporaryFilePath);
    }

    // Reject any path that resolves outside the temporary PDF directory.
    if (![[path stringByStandardizingPath] hasPrefix:[pdfDirectoryPath stringByStandardizingPath]])
        return nil;

    return path;
}

void WebPageProxy::savePDFToTemporaryFolderAndOpenWithNativeApplication(const String& suggestedFilename, FrameInfoData&& frameInfo, std::span<const uint8_t> data)
{
    if (data.empty()) {
        WTFLogAlways("Cannot save empty PDF file to the temporary directory.");
        return;
    }

    // Encoded path separator should get stripped rather than decoded into the assembled path after sanitisation.
    // Otherwise, any encoded slash produces a path traversal on post-join decodes. (rdar://174079512)
    RetainPtr nsSuggestedFilename = suggestedFilename.createNSString();
    if (RetainPtr decoded = [nsSuggestedFilename stringByRemovingPercentEncoding])
        nsSuggestedFilename = WTF::move(decoded);

    auto sanitizedFilename = ResourceResponseBase::sanitizeSuggestedFilename(nsSuggestedFilename.get());
    if (!sanitizedFilename.endsWithIgnoringASCIICase(".pdf"_s)) {
        WTFLogAlways("Cannot save file without .pdf extension to the temporary directory.");
        return;
    }

    if (!equal(sanitizedFilename.impl(), FileSystem::lastComponentOfPathIgnoringTrailingSlash(sanitizedFilename.impl()))) {
        RELEASE_LOG(PDF, "Cannot save PDF whose sanitized filename is not a single path component.");
        return;
    }

    RetainPtr nsPath = pathToPDFOnDisk(sanitizedFilename);

    if (!nsPath)
        return;

    auto permissions = adoptNS([[NSNumber alloc] initWithInt:S_IRUSR]);
    auto fileAttributes = adoptNS([[NSDictionary alloc] initWithObjectsAndKeys:permissions.get(), NSFilePosixPermissions, nil]);
    RetainPtr nsData = toNSDataNoCopy(data, FreeWhenDone::No);

    if (![[NSFileManager defaultManager] createFileAtPath:nsPath.get() contents:nsData.get() attributes:fileAttributes.get()]) {
        SAFE_WTFLOGALWAYS("Cannot create PDF file in the temporary directory (%s).", sanitizedFilename);
        return;
    }
    RefPtr originatingFrame = WebFrameProxy::webFrame(frameInfo.frameID);
    auto originatingURLString = originatingFrame ? originatingFrame->url().string() : String { };
    FileSystem::setMetadataURL(StringImpl::create(nsPath.get()).get(), originatingURLString.impl());

    auto pdfFileURL = URL::fileURLWithFileSystemPath(String(nsPath.get()));
    m_uiClient->confirmPDFOpening(*this, pdfFileURL, WTF::move(frameInfo), [pdfFileURL] (bool allowed) {
        if (!allowed)
            return;
        [[NSWorkspace sharedWorkspace] openURL:pdfFileURL.createNSURL().get()];
    });
}

#if ENABLE(PDF_PLUGIN)
void WebPageProxy::showPDFContextMenu(const WebKit::PDFContextMenu& contextMenu, PDFPluginIdentifier identifier, WebCore::FrameIdentifier frameID, CompletionHandler<void(std::optional<int32_t>&&)>&& completionHandler)
{
    const Vector items = [&] {
        auto items = contextMenu.items;
#if HAVE(TRANSLATION_UI_SERVICES) && ENABLE(CONTEXT_MENUS)
        if (!canHandleContextMenuTranslation()) {
            items.removeAllMatching([](auto& item) {
                return item.action == WebCore::ContextMenuItemTagTranslate;
            });
        }
#endif
        return items;
    }();

    if (items.isEmpty())
        return completionHandler(std::nullopt);

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return completionHandler(std::nullopt);
    
    RetainPtr menuTarget = adoptNS([[WKPDFMenuTarget alloc] init]);
    RetainPtr nsMenu = adoptNS([[NSMenu alloc] init]);
    [nsMenu setAllowsContextMenuPlugIns:false];
    for (unsigned i = 0; i < items.size(); i++) {
        auto& item = items[i];
        auto isOpenWithDefaultViewerItem = item.action == WebCore::ContextMenuItemTagOpenWithDefaultApplication;

        if (item.separator == ContextMenuItemIsSeparator::Yes) {
            [nsMenu insertItem:[NSMenuItem separatorItem] atIndex:i];
            continue;
        }

        RetainPtr nsItem = adoptNS([[NSMenuItem alloc] init]);

        if (isOpenWithDefaultViewerItem) {
            RetainPtr defaultPDFViewerPath = [[[NSWorkspace sharedWorkspace] URLForApplicationToOpenContentType:UTTypePDF] path];
            RetainPtr defaultPDFViewerName = [[NSFileManager defaultManager] displayNameAtPath:defaultPDFViewerPath.get()];

            String itemTitle = contextMenuItemPDFOpenWithDefaultViewer(defaultPDFViewerName.get());
            [nsItem setTitle:itemTitle.createNSString().get()];
#if ENABLE(CONTEXT_MENU_IMAGES_ON_MAC)
            RetainPtr icon = [[NSWorkspace sharedWorkspace] iconForFile:defaultPDFViewerPath.get()];
            [icon setSize:NSMakeSize(16.f, 16.f)];
            [nsItem _setActionImage:icon.get()];
#endif
        } else
            [nsItem setTitle:item.title.createNSString().get()];

        [nsItem setEnabled:item.enabled == ContextMenuItemEnablement::Enabled];
        [nsItem setState:item.state];
#if ENABLE(CONTEXT_MENU_IMAGES_ON_MAC)
        if (![nsItem _hasActionImage])
            addImageToMenuItem(nsItem.get(), item.action, false);
#endif
        if (item.hasAction == ContextMenuItemHasAction::Yes) {
            [nsItem setTarget:menuTarget.get()];
            [nsItem setAction:@selector(contextMenuAction:)];
        }
        [nsItem setTag:item.tag];
        [nsMenu insertItem:nsItem.get() atIndex:i];
    }
    RetainPtr window = pageClient->platformWindow();

    RetainPtr<NSView> view = window.get().contentView;
    auto locationInWindowCoordinates = [window convertRectFromScreen: { contextMenu.point, NSZeroSize }].origin;

    auto handleSelectedMenuItem = [this, protectedThis = Ref { *this }, menuTarget, contextMenu, frameID, identifier, completionHandler = WTF::move(completionHandler)] mutable {
        if (RetainPtr selectedMenuItem = [menuTarget selectedMenuItem]) {
            NSInteger tag = [selectedMenuItem tag];
            if (contextMenu.openInDefaultViewerTag == tag)
                pdfOpenWithPreview(identifier, frameID);

            completionHandler(tag);
            return;
        }

        completionHandler(std::nullopt);
    };

    if (contextMenu.inputSource == WebEventInputSource::Touch) {
#if HAVE(APPKIT_GESTURES_SUPPORT)
        NSPoint locationInScreenCoordinates = [window convertPointToScreen:locationInWindowCoordinates];
        RetainPtr screenRelativeContext = [_NSViewMenuContext menuContextWithLocation:locationInScreenCoordinates source:_NSViewMenuRequestSourceTouch];
        [NSMenu _popUpContextMenu:nsMenu.get() withContext:screenRelativeContext.get() forView:view.get() completionBlock:makeBlockPtr(WTF::move(handleSelectedMenuItem)).get()];
#else
        RELEASE_ASSERT_NOT_REACHED();
#endif
    } else {
        RetainPtr event = createSyntheticEventForContextMenu(locationInWindowCoordinates);
        [NSMenu popUpContextMenu:nsMenu.get() withEvent:event.get() forView:view.get()];
        handleSelectedMenuItem();
    }
}
#endif

#if ENABLE(TELEPHONE_NUMBER_DETECTION)
void WebPageProxy::showTelephoneNumberMenu(IPC::Connection& connection, const String& telephoneNumber, const WebCore::IntPoint& point, const WebCore::IntRect& rect)
{
    // The sender may not know yet that it no longer hosts a frame in this page.
    if (!hasCommittedFrameInProcess(WebProcessProxy::fromConnection(connection)))
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    RetainPtr menu = menuForTelephoneNumber(telephoneNumber, protect(pageClient->viewForPresentingRevealPopover()).get(), rect);
    pageClient->showPlatformContextMenu(menu.get(), point);
}
#endif

CGRect WebPageProxy::boundsOfLayerInLayerBackedWindowCoordinates(CALayer *layer) const
{
    RefPtr pageClient = this->pageClient();
    return pageClient ? pageClient->boundsOfLayerInLayerBackedWindowCoordinates(layer) : CGRect { };
}

void WebPageProxy::didUpdateEditorState(const EditorState& oldEditorState, const EditorState& newEditorState)
{
    bool couldChangeSecureInputState = newEditorState.isInPasswordField != oldEditorState.isInPasswordField || oldEditorState.selectionType == WebCore::SelectionType::None;

    // FIXME: <rdar://175390893> WebPageProxy::didUpdateEditorState only updates
    // the secure input state if `isInPasswordField` changed across EditorStates, or
    // if the select type is `None`. If a frame autofocuses a password input,
    // `isInPasswordField` may be true for both the old and new state and the selection
    // type may be `None` and thus fail to update the state even though we just reset it.
    // We force a reevaluation as a workaround.
    if (std::exchange(internals().forceNeedsSecureInputReevaluation, false))
        couldChangeSecureInputState = true;

    // Selection being none is a temporary state when editing. Flipping secure input state too quickly was causing trouble (not fully understood).
    if (couldChangeSecureInputState && newEditorState.selectionType != WebCore::SelectionType::None) {
        if (RefPtr pageClient = this->pageClient())
            pageClient->updateSecureInputState();
    }
    
    if (newEditorState.shouldIgnoreSelectionChanges)
        return;

    if (!newEditorState.triggeredBySelectionGeometryChange)
        updateFontAttributesAfterEditorStateChange();
    if (RefPtr pageClient = this->pageClient())
        pageClient->selectionDidChange();
}

void WebPageProxy::startWindowDrag()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->startWindowDrag();
}

#if ENABLE(DOCUMENT_PIP)
void WebPageProxy::startDocumentPictureInPictureWindowDrag(IPC::Connection& connection)
{
    MESSAGE_CHECK_BASE(isDocumentPictureInPicture(), connection);
    startWindowDrag();
}
#endif

NSWindow *WebPageProxy::platformWindow()
{
    RefPtr pageClient = m_pageClient.get();
    return pageClient ? pageClient->platformWindow() : nullptr;
}

void WebPageProxy::rootViewToWindow(const WebCore::IntRect& viewRect, WebCore::IntRect& windowRect)
{
    RefPtr pageClient = this->pageClient();
    windowRect = pageClient ? pageClient->rootViewToWindow(viewRect) : WebCore::IntRect { };
}

void WebPageProxy::showValidationMessageWithMainFrameRect(const IntRect& mainFrameAnchorRect)
{
    if (RefPtr bubble = m_validationBubble)
        bubble->showRelativeTo(mainFrameAnchorRect);
}

RetainPtr<NSView> WebPageProxy::inspectorAttachmentView()
{
    RefPtr pageClient = this->pageClient();
    return pageClient ? pageClient->inspectorAttachmentView() : nullptr;
}

#if ENABLE(CONTEXT_MENUS)

NSMenu *WebPageProxy::activeContextMenu() const
{
    if (RefPtr activeContextMenu = m_activeContextMenu)
        return activeContextMenu->platformMenu();
    return nil;
}

RetainPtr<NSEvent> WebPageProxy::createSyntheticEventForContextMenu(FloatPoint location) const
{
    RetainPtr window = protect(pageClient())->platformWindow();
    return [NSEvent mouseEventWithType:NSEventTypeRightMouseUp location:location modifierFlags:0 timestamp:0 windowNumber:[window windowNumber] context:nil eventNumber:0 clickCount:0 pressure:0];
}

void WebPageProxy::platformDidSelectItemFromActiveContextMenu(const WebContextMenuItemData& item, std::optional<FrameIdentifier> frameID, CompletionHandler<void()>&& completionHandler)
{
    if (item.action() == ContextMenuItemTagPaste)
        grantAccessToCurrentPasteboardData(NSPasteboardNameGeneral, WTF::move(completionHandler), frameID);
    else
        completionHandler();
}

#if HAVE(APPKIT_GESTURES_SUPPORT)

void WebPageProxy::requestContextMenuForDrag(const IntPoint& locationInRootView, CompletionHandler<void(RetainPtr<NSMenu>)>&& completionHandler)
{
    auto frameID = m_dragSourceFrameID;
    Ref process = processContainingFrame(frameID);

    RefPtr pageClient = this->pageClient();
    bool hasDragSource = frameID || m_dragSourceProcess;
    if (!hasRunningProcess() || !pageClient || (hasDragSource && process.ptr() != m_dragSourceProcess.get()))
        return completionHandler(nullptr);

    // AppKit only asks again once it's done with the earlier menu.
    internals().contextMenuProxyForDrag = nullptr;

    // A newer request answers one that no menu has taken yet with nil.
    auto previousRequest = std::exchange(internals().contextMenuForDragRequest, std::nullopt);

    auto requestID = ContextMenuForDragRequestIdentifier::generate();
    auto locationInWindow = pageClient->rootViewToWindow(IntRect { locationInRootView, { } }).location();
    RetainPtr window = pageClient->platformWindow();
    IntPoint locationInScreen { globalPoint(locationInWindow, window.get()) };
    internals().contextMenuForDragRequest.emplace(requestID, WeakPtr { process }, WTF::move(completionHandler));
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::RequestContextMenuForDrag(frameID, locationInRootView, locationInScreen, requestID), Messages::WebPage::RequestContextMenuForDrag::Reply { [weakThis = WeakPtr { *this }, requestID] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;

        // A menu for this request arrives before the reply and takes the handler, so a handler still here got no menu.
        auto& request = protectedThis->internals().contextMenuForDragRequest;
        if (request && request->identifier == requestID)
            std::exchange(request, std::nullopt)->completionHandler(nullptr);
    } });

    if (previousRequest)
        previousRequest->completionHandler(nullptr);
}

CompletionHandler<void(RetainPtr<NSMenu>)> WebPageProxy::takeContextMenuForDragCompletionHandler(WebContextMenuProxy& proxy)
{
    // showContextMenuFromFrame has checked that the menu is for this request.
    auto& request = internals().contextMenuForDragRequest;
    if (!request)
        return { };

    internals().contextMenuProxyForDrag = proxy;
    auto takenRequest = std::exchange(request, std::nullopt);
    return WTF::move(takenRequest->completionHandler);
}

#endif // HAVE(APPKIT_GESTURES_SUPPORT)

#endif

void WebPageProxy::executeUserInitiatedCopyCommand()
{
    if (!hasRunningProcess())
        return;

    RefPtr focusedFrame = focusedOrMainFrame();
    auto frameID = focusedFrame ? std::optional(focusedFrame->frameID()) : std::nullopt;
    executeEditCommand("copy"_s, { }, grantUserInitiatedCopy(frameID));
}

CompletionHandler<void()> WebPageProxy::grantUserInitiatedCopy(std::optional<FrameIdentifier> frameID)
{
    Ref process = processContainingFrame(frameID);
    auto grantID = WebPasteboardProxy::singleton().grantUserInitiatedCopy(process, identifier());
    return [process = WTF::move(process), grantID] {
        WebPasteboardProxy::singleton().revokeUserInitiatedCopy(process, grantID);
    };
}

std::optional<IPC::AsyncReplyID> WebPageProxy::willPerformPasteCommand(DOMPasteAccessCategory pasteAccessCategory, CompletionHandler<void()>&& completionHandler, std::optional<FrameIdentifier> frameID)
{
    switch (pasteAccessCategory) {
    case DOMPasteAccessCategory::General:
        return grantAccessToCurrentPasteboardData(NSPasteboardNameGeneral, WTF::move(completionHandler), frameID);
    case DOMPasteAccessCategory::Fonts:
        return grantAccessToCurrentPasteboardData(NSPasteboardNameFont, WTF::move(completionHandler), frameID);
    }
}

RetainPtr<NSView> WebPageProxy::Internals::platformView() const
{
    RefPtr pageClient = page->pageClient();
    if (!pageClient)
        return nullptr;
    RetainPtr window = pageClient->platformWindow();
    return [window contentView];
}

#if ENABLE(PDF_PLUGIN)

void WebPageProxy::createPDFHUD(PDFPluginIdentifier identifier, WebCore::FrameIdentifier frameID, const WebCore::IntRect& rect)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->createPDFHUD(identifier, frameID, rect);
}

void WebPageProxy::removePDFHUD(PDFPluginIdentifier identifier)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->removePDFHUD(identifier);
}

void WebPageProxy::updatePDFHUDLocation(PDFPluginIdentifier identifier, const WebCore::IntRect& rect)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->updatePDFHUDLocation(identifier, rect);
}

#if ENABLE(AX_PDF_SUPPORT)

void WebPageProxy::updatePDFHUDAccessibilityDisplayMode(PDFPluginIdentifier identifier, PDFAccessibilityDisplayModeState accessibilityDisplayModeState)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->updatePDFHUDAccessibilityDisplayMode(identifier, accessibilityDisplayModeState);
}

#endif // ENABLE(AX_PDF_SUPPORT)

void WebPageProxy::showPDFHUD(PDFPluginIdentifier identifier)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->showPDFHUD(identifier);
}

void WebPageProxy::pdfZoomIn(PDFPluginIdentifier identifier, WebCore::FrameIdentifier frameID)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::ZoomPDFIn(identifier));
}

void WebPageProxy::pdfZoomOut(PDFPluginIdentifier identifier, WebCore::FrameIdentifier frameID)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::ZoomPDFOut(identifier));
}

#if ENABLE(AX_PDF_SUPPORT)

void WebPageProxy::pdfToggleAccessibilityDisplayMode(PDFPluginIdentifier identifier, WebCore::FrameIdentifier frameID)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::TogglePDFAccessibilityDisplayMode(identifier));
}

#endif // ENABLE(AX_PDF_SUPPORT)

void WebPageProxy::pdfSaveToPDF(PDFPluginIdentifier identifier, WebCore::FrameIdentifier frameID)
{
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::SavePDF(identifier), Messages::WebPage::SavePDF::Reply { [this, protectedThis = Ref { *this }] (String&& suggestedFilename, URL&& originatingURL, std::span<const uint8_t> dataReference) {
        savePDFToFileInDownloadsFolder(WTF::move(suggestedFilename), WTF::move(originatingURL), dataReference);
    } });
}

// FIXME: This is a misnomer since we conflate Preview.app with the default PDF viewer. Consider renaming.
void WebPageProxy::pdfOpenWithPreview(PDFPluginIdentifier identifier, WebCore::FrameIdentifier frameID)
{
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::OpenPDFWithPreview(identifier), Messages::WebPage::OpenPDFWithPreview::Reply { [this, protectedThis = Ref { *this }](String&& suggestedFilename, std::optional<FrameInfoData>&& frameInfo, std::span<const uint8_t> data) {
        if (!frameInfo)
            return;
        savePDFToTemporaryFolderAndOpenWithNativeApplication(WTF::move(suggestedFilename), WTF::move(*frameInfo), data);
    } });
}

#endif // #if ENABLE(PDF_PLUGIN)

void WebPageProxy::changeUniversalAccessZoomFocus(const WebCore::IntRect& viewRect, const WebCore::IntRect& selectionRect)
{
    WebCore::changeUniversalAccessZoomFocus(viewRect, selectionRect);
}

void WebPageProxy::showFontPanel()
{
    // FIXME (rdar://21577518): Enable the system font panel for all web views, not just editable ones.
    if (m_isEditable)
        [[NSFontManager sharedFontManager] orderFrontFontPanel:nil];
}

void WebPageProxy::showStylesPanel()
{
    if (m_isEditable)
        [[NSFontManager sharedFontManager] orderFrontStylesPanel:nil];
}

void WebPageProxy::showColorPanel()
{
    if (m_isEditable)
        [[NSApplication sharedApplication] orderFrontColorPanel:nil];
}

Color WebPageProxy::platformUnderPageBackgroundColor() const
{
#if ENABLE(ADAPTIVE_DARK_MODE)
    if (auto color = axCustomColorModeUnderPageBackgroundColor(); color.isValid())
        return color;
#endif

#if ENABLE(DARK_MODE_CSS)
    return WebCore::roundAndClampToSRGBALossy(RetainPtr { NSColor.controlBackgroundColor.CGColor }.get());
#else
    return WebCore::Color::white;
#endif
}

void WebPageProxy::beginPreviewPanelControl(QLPreviewPanel *panel)
{
#if ENABLE(IMAGE_ANALYSIS)
    [m_quickLookPreviewController beginControl:panel];
#endif
}

void WebPageProxy::endPreviewPanelControl(QLPreviewPanel *panel)
{
#if ENABLE(IMAGE_ANALYSIS)
    if (auto controller = std::exchange(m_quickLookPreviewController, nil))
        [controller endControl:panel];
#endif
}

void WebPageProxy::closeSharedPreviewPanelIfNecessary()
{
#if ENABLE(IMAGE_ANALYSIS)
    [m_quickLookPreviewController closePanelIfNecessary];
#endif
}

#if ENABLE(IMAGE_ANALYSIS)

void WebPageProxy::handleContextMenuLookUpImage()
{
    auto result = internals().activeContextMenuContextData.webHitTestResultData().value();
    RefPtr imageBitmap = result.imageBitmap;
    if (!imageBitmap)
        return;

    showImageInQuickLookPreviewPanel(*imageBitmap, result.tooltipText, URL { result.absoluteImageURL.impl() }, QuickLookPreviewActivity::VisualSearch);
}

void WebPageProxy::showImageInQuickLookPreviewPanel(ShareableBitmap& imageBitmap, const String& tooltip, const URL& imageURL, QuickLookPreviewActivity activity)
{
    if (!PAL::isQuickLookUIFrameworkAvailable() || !PAL::getQLPreviewPanelClassSingleton() || ![PAL::getQLItemClassSingleton() instancesRespondToSelector:@selector(initWithDataProvider:contentType:previewTitle:)])
        return;

    RetainPtr image = imageBitmap.createPlatformImage(DontCopyBackingStore);
    if (!image)
        return;

    auto imageData = adoptCF(CFDataCreateMutable(kCFAllocatorDefault, 0));
    auto destination = adoptCF(CGImageDestinationCreateWithData(imageData.get(), (__bridge CFStringRef)UTTypePNG.identifier, 1, nullptr));
    if (!destination)
        return;

    CGImageDestinationAddImage(destination.get(), image.get(), nil);
    if (!CGImageDestinationFinalize(destination.get()))
        return;

    m_quickLookPreviewController = adoptNS([[WKQuickLookPreviewController alloc] initWithPage:*this imageData:(__bridge NSData *)imageData.get() title:tooltip.createNSString().get() imageURL:imageURL.createNSURL().get() activity:activity]);

    // When presenting the shared QLPreviewPanel, QuickLook will search the responder chain for a suitable panel controller.
    // Make sure that we (by default) start the search at the web view, which knows how to vend the Visual Search preview
    // controller as a delegate and data source for the preview panel.
    if (RefPtr pageClient = this->pageClient())
        pageClient->makeFirstResponder();

    RetainPtr previewPanel = [PAL::getQLPreviewPanelClassSingleton() sharedPreviewPanel];
    [previewPanel makeKeyAndOrderFront:nil];

    if (![m_quickLookPreviewController isControlling:previewPanel.get()]) {
        // The WebKit client may have overridden QLPreviewPanelController methods on the view without calling into the superclass.
        // In this case, hand over control to the client and clear out our state eagerly, since we don't expect any further delegate
        // calls once the preview panel is dismissed.
        m_quickLookPreviewController.clear();
    }
}

#endif // ENABLE(IMAGE_ANALYSIS)

#if ENABLE(IMAGE_ANALYSIS)

void WebPageProxy::handleContextMenuCopySubject(const String& preferredMIMEType)
{
    RefPtr activeContextMenu = m_activeContextMenu;
    if (!activeContextMenu)
        return;

    auto image = activeContextMenu->imageForCopySubject();
    if (!image)
        return;

    auto [data, type] = imageDataForRemoveBackground(image.get(), preferredMIMEType.createCFString().get());
    if (!data)
        return;

    RetainPtr<NSPasteboard> pasteboard = NSPasteboard.generalPasteboard;
    RetainPtr pasteboardType = bridge_cast(type.get());
    [pasteboard clearContents];
    if (sessionID().isEphemeral())
        [pasteboard _setExpirationDate:[NSDate dateWithTimeIntervalSinceNow:pasteboardExpirationDelay.seconds()]];
    [pasteboard addTypes:@[pasteboardType.get()] owner:nil];
    [pasteboard setData:data.get() forType:pasteboardType.get()];
}

#endif // ENABLE(IMAGE_ANALYSIS)

#if ENABLE(WRITING_TOOLS)

bool WebPageProxy::shouldEnableWritingToolsRequestedTool(WebCore::WritingTools::RequestedTool tool) const
{
    WTRequestedTool requestedTool = convertToPlatformRequestedTool(tool);

    if (requestedTool == WTRequestedToolIndex || requestedTool == WTRequestedToolCompose)
        return true;

    auto& editorState = this->editorState();

    if (editorState.isContentEditable)
        return editorState.hasPostLayoutData() && !editorState.postLayoutData->paragraphContextForCandidateRequest.isEmpty();

    return true;
}

void WebPageProxy::handleContextMenuWritingTools(const WebContextMenuItemData& item)
{
    WTRequestedTool tool = WTRequestedToolIndex;
    switch (item.action()) {
    case ContextMenuItemTagWritingTools:
        break;
    case ContextMenuItemTagProofread:
        tool = WTRequestedToolProofread;
        break;
    case ContextMenuItemTagRewrite:
        tool = WTRequestedToolRewrite;
        break;
    case ContextMenuItemTagSummarize:
        tool = WTRequestedToolTransformSummary;
        break;
    default:
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }

    handleContextMenuWritingTools(convertToWebRequestedTool(tool));
}

void WebPageProxy::handleContextMenuWritingTools(WebCore::WritingTools::RequestedTool tool)
{
    auto& editorState = this->editorState();
    if (!editorState.hasPostLayoutData()) {
        ASSERT_NOT_REACHED();
        return;
    }
    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    auto selectionRect = editorState.postLayoutData->selectionBoundingRect;
    pageClient->handleContextMenuWritingTools(tool, selectionRect);
}

#endif

WebCore::FloatRect WebPageProxy::selectionBoundingRectInRootViewCoordinates() const
{
    if (editorState().selectionType == WebCore::SelectionType::None)
        return { };

    if (!editorState().hasPostLayoutData())
        return { };

    auto bounds = WebCore::FloatRect { editorState().postLayoutData->selectionBoundingRect };
    bounds.move(internals().scrollPositionDuringLastEditorStateUpdate - mainFrameScrollPosition());
    return bounds;
}

WebContentMode WebPageProxy::effectiveContentModeAfterAdjustingPolicies(API::WebsitePolicies& policies, const WebCore::ResourceRequest& request)
{
    Ref preferences = m_preferences;
    if (preferences->needsSiteSpecificQuirks()) {
        if (policies.customUserAgent().isEmpty()) {
            // FIXME (263619): This is done here for adding a UA override to tiktok. Should be in a common location.
            // needsCustomUserAgentOverride() is currently very generic on purpose.
            // In the future we want to pass more parameters for targeting specific domains.
            // Domain-specific quirks should take precedence over page-level defaults
            if (auto customUserAgentForQuirk = Quirks::needsCustomUserAgentOverride(request.url(), m_applicationNameForUserAgent, m_userAgent))
                policies.setCustomUserAgent(WTF::move(*customUserAgentForQuirk));
            const auto& customUserAgentAsSiteSpecificQuirks = policies.customUserAgentAsSiteSpecificQuirks();
            if (!customUserAgentAsSiteSpecificQuirks.isEmpty()) {
                if (auto correctedCustomUserAgentAsSiteSpecificQuirk = Quirks::needsCustomUserAgentOverride(request.url(), m_applicationNameForUserAgent, customUserAgentAsSiteSpecificQuirks))
                    policies.setCustomUserAgentAsSiteSpecificQuirks(WTF::move(*correctedCustomUserAgentAsSiteSpecificQuirk));
            }
        }
    }

    return WebContentMode::Recommended;
}

#if HAVE(NSVIEW_CORNER_CONFIGURATION)
void WebPageProxy::setScrollbarAvoidanceCornerRadii(CornerRadii&& cornerRadii)
{
    internals().scrollbarAvoidanceCornerRadii = WTF::move(cornerRadii);

    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetScrollbarAvoidanceCornerRadii(cornerRadii), webPageIDInMainFrameProcess());
}
#endif

#if ENABLE(POINTER_LOCK)

void WebPageProxy::platformLockPointer()
{
    CGDisplayHideCursor(CGMainDisplayID());
    CGAssociateMouseAndMouseCursorPosition(false);
}

void WebPageProxy::platformUnlockPointer()
{
    CGAssociateMouseAndMouseCursorPosition(true);
    CGDisplayShowCursor(CGMainDisplayID());
}

#endif

void WebPageProxy::interruptSyntheticMomentumScrolling()
{
    auto timestamp = MonotonicTime::now();
    Ref cancelEvent = WebWheelEvent::create({ WebEventType::Wheel, { }, timestamp }, {
        .granularity = WebWheelEvent::Granularity::ScrollByPixelWheelEvent,
        .directionInvertedFromDevice = false,
        .phase = WebWheelEvent::Phase::Cancelled,
        .momentumPhase = WebWheelEvent::Phase::None,
        .hasPreciseScrollingDeltas = true,
        .scrollCount = 1,
        .ioHIDEventTimestamp = timestamp,
        .rawPlatformDelta = std::nullopt,
        .momentumEndType = WebWheelEvent::MomentumEndType::Interrupted,
        // This is tagged as coming from a touch even when a trackpad swipe ends it, which also keeps
        // WebCore from taking the event's empty position as the mouse location.
        .inputSource = WebEventInputSource::Touch,
    });
    handleNativeWheelEvent(NativeWebWheelEvent::create(cancelEvent));
}

void WebPageProxy::dispatchTrackedPointerEvent(std::optional<FrameIdentifier> frameID, WebEventPhase phase, const FloatPoint& locationInRootView, OptionSet<WebEventModifier> modifiers, CompletionHandler<void(bool)>&& completionHandler)
{
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::DispatchTrackedPointerEvent(frameID, phase, locationInRootView, modifiers), Messages::WebPage::DispatchTrackedPointerEvent::Reply { [weakThis = WeakPtr { *this }, phase, modifiers, completionHandler = WTF::move(completionHandler)](bool wasCanceled, std::optional<RemoteUserInputEventData> remoteUserInputEventData) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !remoteUserInputEventData)
            return completionHandler(wasCanceled);

        protectedThis->dispatchTrackedPointerEvent(remoteUserInputEventData->targetFrameID, phase, FloatPoint { remoteUserInputEventData->transformedPoint }, modifiers, WTF::move(completionHandler));
    } });
}

// A frame's process, which its page can compromise, sends highlights that the UI process draws over the page on every
// redraw, so they are limited. A highlight of a real page needs far less, but an extreme transform or a huge node list
// can exceed these, so a highlight past them is dropped like one that cannot apply, rather than failing a MESSAGE_CHECK.
// The drawing code also expects finite geometry, and geometry this far off the page is never visible.
static constexpr float maximumFrameHighlightCoordinate { 1e9 };
static constexpr size_t maximumFrameHighlightItemCount { 50000 };
static constexpr size_t maximumFrameHighlightStringLength { 1000 };
static constexpr size_t maximumFrameHighlightTextLength { 1000000 };

struct FrameHighlightSize {
    size_t itemCount { 0 };
    size_t textLength { 0 };
};

static bool isWithinLimits(const FloatPoint& point, FrameHighlightSize&)
{
    return std::abs(point.x()) <= maximumFrameHighlightCoordinate && std::abs(point.y()) <= maximumFrameHighlightCoordinate;
}

static bool isWithinLimits(const FloatQuad& quad, FrameHighlightSize& size)
{
    return isWithinLimits(quad.p1(), size) && isWithinLimits(quad.p2(), size) && isWithinLimits(quad.p3(), size) && isWithinLimits(quad.p4(), size);
}

static bool isWithinLimits(const FloatLine& line, FrameHighlightSize& size)
{
    return isWithinLimits(line.start(), size) && isWithinLimits(line.end(), size);
}

static bool isWithinLimits(const String& string, FrameHighlightSize& size)
{
    size.textLength += string.length();
    return string.length() <= maximumFrameHighlightStringLength && size.textLength <= maximumFrameHighlightTextLength;
}

static bool isWithinLimits(const InspectorOverlayLabel::Content& content, FrameHighlightSize& size)
{
    return isWithinLimits(content.text, size);
}

static bool isWithinLimits(const InspectorOverlayHighlight::GridHighlightOverlay::Area& area, FrameHighlightSize& size)
{
    return isWithinLimits(area.name, size) && isWithinLimits(area.quad, size);
}

static bool isWithinLimits(const Path& path, FrameHighlightSize& size)
{
    bool allPointsAreWithinLimits { true };
    path.applyElements([&](const PathElement& element) {
        ++size.itemCount;
        std::span<const FloatPoint> points { element.points };
        switch (element.type) {
        case PathElement::Type::MoveToPoint:
        case PathElement::Type::AddLineToPoint:
            points = points.first(1);
            break;
        case PathElement::Type::AddQuadCurveToPoint:
            points = points.first(2);
            break;
        case PathElement::Type::AddCurveToPoint:
            break;
        case PathElement::Type::CloseSubpath:
            points = { };
            break;
        }
        for (auto& point : points)
            allPointsAreWithinLimits = allPointsAreWithinLimits && isWithinLimits(point, size);
    });
    return allPointsAreWithinLimits && size.itemCount <= maximumFrameHighlightItemCount;
}

static bool isWithinLimits(const InspectorOverlayLabel&, FrameHighlightSize&);
static bool isWithinLimits(const InspectorOverlayHighlight::GridHighlightOverlay&, FrameHighlightSize&);
static bool isWithinLimits(const InspectorOverlayHighlight::FlexHighlightOverlay&, FrameHighlightSize&);
static bool isWithinLimits(const InspectorOverlayHighlight::NodeInfo&, FrameHighlightSize&);

template<typename T> static bool isWithinLimits(const Vector<T>& values, FrameHighlightSize& size)
{
    size.itemCount += values.size();
    return size.itemCount <= maximumFrameHighlightItemCount && std::ranges::all_of(values, [&](auto& value) {
        return isWithinLimits(value, size);
    });
}

static bool isWithinLimits(const InspectorOverlayLabel& label, FrameHighlightSize& size)
{
    return isWithinLimits(label.location(), size) && isWithinLimits(label.contents(), size);
}

static bool isWithinLimits(const InspectorOverlayHighlight::GridHighlightOverlay& overlay, FrameHighlightSize& size)
{
    return isWithinLimits(overlay.gridLines, size) && isWithinLimits(overlay.gaps, size) && isWithinLimits(overlay.areas, size) && isWithinLimits(overlay.labels, size);
}

static bool isWithinLimits(const InspectorOverlayHighlight::FlexHighlightOverlay& overlay, FrameHighlightSize& size)
{
    return isWithinLimits(overlay.containerBounds, size) && isWithinLimits(overlay.itemBounds, size) && isWithinLimits(overlay.mainAxisGaps, size) && isWithinLimits(overlay.mainAxisSpaceBetweenItemsAndGaps, size)
        && isWithinLimits(overlay.spaceBetweenItemsAndCrossAxisSpace, size) && isWithinLimits(overlay.crossAxisGaps, size) && isWithinLimits(overlay.labels, size);
}

static bool isWithinLimits(const InspectorOverlayHighlight::NodeInfo& nodeInfo, FrameHighlightSize& size)
{
    if (auto& shape { nodeInfo.shapeOutside }) {
        if ((shape->boundingQuad && !isWithinLimits(*shape->boundingQuad, size)) || (shape->marginPath && !isWithinLimits(*shape->marginPath, size)) || !isWithinLimits(shape->shapePath, size))
            return false;
    }
    return isWithinLimits(nodeInfo.quads, size) && isWithinLimits(nodeInfo.titleContents, size)
        && (!nodeInfo.gridHighlightOverlay || isWithinLimits(*nodeInfo.gridHighlightOverlay, size)) && (!nodeInfo.flexHighlightOverlay || isWithinLimits(*nodeInfo.flexHighlightOverlay, size));
}

static bool isWithinLimits(const InspectorOverlayHighlight& highlight)
{
    FrameHighlightSize size;
    return isWithinLimits(highlight.quads, size) && isWithinLimits(highlight.gridHighlightOverlays, size) && isWithinLimits(highlight.flexHighlightOverlays, size) && isWithinLimits(highlight.nodeInfos, size);
}

// A highlight can race with its frame leaving the sender's process, so drop a message that cannot
// apply rather than failing a MESSAGE_CHECK, which would terminate a web process that did nothing wrong.
void WebPageProxy::showFrameInspectorHighlight(IPC::Connection& connection, FrameIdentifier frameID, InspectorOverlayHighlight&& highlight)
{
    if (m_isClosed || !protect(preferences())->siteIsolationEnabled() || !m_inspectorController->hasFrontends())
        return;

    RefPtr frame { WebFrameProxy::webFrame(frameID) };
    Ref process { WebProcessProxy::fromConnection(connection) };
    if (!frame || frame->page() != this || &frame->process() != process.ptr())
        return;

    if (!isWithinLimits(highlight)) {
        m_inspectorController->clearFrameHighlight(frameID);
        return;
    }

    // The UI process builds frame rulers itself from showRulers, so drop rulerData rather than store it unchecked.
    highlight.rulerData = std::nullopt;
    m_inspectorController->setFrameHighlight(frameID, process->coreProcessIdentifier(), WTF::move(highlight));
}

void WebPageProxy::hideFrameInspectorHighlight(IPC::Connection& connection, FrameIdentifier frameID)
{
    RefPtr frame { WebFrameProxy::webFrame(frameID) };
    Ref process { WebProcessProxy::fromConnection(connection) };
    if (!frame || frame->page() != this || &frame->process() != process.ptr())
        return;

    m_inspectorController->clearFrameHighlight(frameID);
}

RetainPtr<NSDictionary> WebPageProxy::frameInspectorHighlightsForTesting() const
{
    auto dictionaryForRect = [](const FloatRect& rect) {
        return adoptNS([@{ @"x": @(rect.x()), @"y": @(rect.y()), @"width": @(rect.width()), @"height": @(rect.height()) } mutableCopy]);
    };

    auto pageGeometry { m_inspectorController->frameHighlightPageGeometry() };
    auto highlights { m_inspectorController->frameHighlightsForDrawing() };
    NullGraphicsContext context;
    auto geometry { InspectorOverlay::drawFrameHighlights(context, highlights, pageGeometry, m_inspectorController->showRulers()) };

    RetainPtr frames { adoptNS([[NSMutableArray alloc] init]) };
    for (size_t frameIndex = 0; frameIndex < highlights.size(); ++frameIndex) {
        auto& highlight { highlights[frameIndex].get() };
        auto& frameGeometry { geometry.frames[frameIndex] };

        RetainPtr nodes { adoptNS([[NSMutableArray alloc] init]) };
        for (size_t i = 0; i < frameGeometry.nodes.size(); ++i) {
            auto& nodeGeometry { frameGeometry.nodes[i] };
            RetainPtr node { adoptNS([[NSMutableDictionary alloc] init]) };
            [node setObject:dictionaryForRect(nodeGeometry.bounds).get() forKey:@"bounds"];
            if (!nodeGeometry.guidesBounds.isEmpty())
                [node setObject:dictionaryForRect(nodeGeometry.guidesBounds).get() forKey:@"guides"];

            if (!nodeGeometry.titleBounds.isEmpty()) {
                StringBuilder titleText;
                for (auto& content : borrow(highlight.nodeInfos[i].titleContents))
                    titleText.append(content.text);

                RetainPtr title { dictionaryForRect(nodeGeometry.titleBounds) };
                [title setObject:titleText.toString().createNSString().get() forKey:@"text"];
                [node setObject:title.get() forKey:@"title"];
            }

            [nodes addObject:node.get()];
        }

        RetainPtr quads { adoptNS([[NSMutableArray alloc] init]) };
        for (auto& quad : borrow(highlight.quads))
            [quads addObject:dictionaryForRect(quad.boundingBox()).get()];

        FloatRect gridLinesBounds { FloatRect::smallestRect() };
        RetainPtr gridLabels { adoptNS([[NSMutableArray alloc] init]) };
        auto addGridOverlay = [&](const InspectorOverlayHighlight::GridHighlightOverlay& gridOverlay) {
            for (auto& gridLine : gridOverlay.gridLines) {
                gridLinesBounds.extend(gridLine.start());
                gridLinesBounds.extend(gridLine.end());
            }
            for (auto label : gridOverlay.labels) {
                auto labelBounds { label.draw(context).boundingRect() };
                labelBounds.moveBy(label.location());
                [gridLabels addObject:dictionaryForRect(labelBounds).get()];
            }
        };
        for (auto& nodeInfo : borrow(highlight.nodeInfos)) {
            if (nodeInfo.gridHighlightOverlay)
                addGridOverlay(*nodeInfo.gridHighlightOverlay);
        }
        for (auto& gridOverlay : borrow(highlight.gridHighlightOverlays))
            addGridOverlay(gridOverlay);

        RetainPtr frame { adoptNS([@{ @"nodes": nodes.get(), @"quads": quads.get(), @"gridLabels": gridLabels.get() } mutableCopy]) };
        if (!gridLinesBounds.isSmallest()) {
            // As drawn, under the view's clip.
            gridLinesBounds.intersect({ { }, pageGeometry.viewportSize });
            [frame setObject:dictionaryForRect(gridLinesBounds).get() forKey:@"gridLines"];
        }
        [frames addObject:frame.get()];
    }

    RetainPtr result { adoptNS([@{
        @"frames": frames.get(),
        @"viewport": @{ @"width": @(pageGeometry.viewportSize.width()), @"height": @(pageGeometry.viewportSize.height()) },
    } mutableCopy]) };

    if (auto& rulers { geometry.rulers }) {
        [result setObject:@{
            @"top": @(rulers->drawTopEdge),
            @"left": @(rulers->drawLeftEdge),
            @"viewportLabel": rulers->viewportSizeText.createNSString().get(),
        } forKey:@"rulers"];
    }

    // What the view last drew against, rather than what this recomputes, so tests can check that it redraws.
    if (auto& drawnPageGeometry { m_inspectorController->drawnFrameHighlightPageGeometry() })
        [result setObject:@{ @"x": @(drawnPageGeometry->scrollOffset.x()), @"y": @(drawnPageGeometry->scrollOffset.y()) } forKey:@"drawnScrollOffset"];

    return result;
}

} // namespace WebKit

#endif // PLATFORM(MAC)

#undef MESSAGE_CHECK_URL
#undef MESSAGE_CHECK_COMPLETION
#undef MESSAGE_CHECK
#undef WEBPAGEPROXY_RELEASE_LOG_ERROR
