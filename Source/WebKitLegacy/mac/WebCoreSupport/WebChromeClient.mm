/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2008, 2010 Nokia Corporation and/or its subsidiary(-ies)
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "WebChromeClient.h"

#import "DOMElementInternal.h"
#import "DOMHTMLInputElementInternal.h"
#import "DOMNodeInternal.h"
#import "PopupMenuMac.h"
#import "SearchPopupMenuMac.h"
#import "WebBasePluginPackage.h"
#import "WebDefaultUIDelegate.h"
#import "WebDelegateImplementationCaching.h"
#import "WebElementDictionary.h"
#import "WebFormDelegate.h"
#import "WebFrameInternal.h"
#import "WebFrameView.h"
#import "WebHTMLViewInternal.h"
#import "WebHistoryInternal.h"
#import "WebKitFullScreenListener.h"
#import "WebKitLegacyPrefix.h"
#import "WebNSURLRequestExtras.h"
#import "WebOpenPanelResultListener.h"
#import "WebPlugin.h"
#import "WebQuotaManager.h"
#import "WebSecurityOriginInternal.h"
#import "WebSelectionServiceController.h"
#import "WebUIDelegatePrivate.h"
#if PLATFORM(IOS_FAMILY)
#import "WebUIKitDelegate.h"
#endif
#import "WebView.h"
#import "WebViewInternal.h"
#import <Foundation/Foundation.h>
#import <JavaScriptCore/ConsoleTypes.h>
#import <WebCore/Chrome.h>
#import <WebCore/ColorChooser.h>
#if ENABLE(CONTENT_CHANGE_OBSERVER)
#import <WebCore/ContentChangeObserver.h>
#endif
#import <WebCore/ContextMenu.h>
#import <WebCore/ContextMenuController.h>
#import <WebCore/Cursor.h>
#import <WebCore/DataListSuggestionPicker.h>
#import <WebCore/DocumentFullscreen.h>
#import <WebCore/Element.h>
#import <WebCore/FileChooser.h>
#import <WebCore/FileIconLoader.h>
#import <WebCore/FloatRect.h>
#import <WebCore/FocusControllerTypes.h>
#import <WebCore/FocusOptions.h>
#import <WebCore/Frame.h>
#import <WebCore/FrameDestructionObserverInlines.h>
#import <WebCore/GraphicsLayer.h>
#import <WebCore/HTMLInputElement.h>
#import <WebCore/HTMLNames.h>
#import <WebCore/HTMLPlugInElement.h>
#import <WebCore/HTMLVideoElement.h>
#import <WebCore/HitTestResult.h>
#import <WebCore/Icon.h>
#import <WebCore/IntPoint.h>
#import <WebCore/IntRect.h>
#import <WebCore/LocalFrame.h>
#import <WebCore/LocalFrameInlines.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/ModalContainerTypes.h>
#import <WebCore/NavigationAction.h>
#import <WebCore/NodeDocument.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/Page.h>
#import <WebCore/PlatformScreen.h>
#import <WebCore/ResourceRequest.h>
#import <WebCore/SerializedCryptoKeyWrap.h>
#import <WebCore/StorageNamespaceProvider.h>
#import <WebCore/UniversalAccessZoom.h>
#import <WebCore/WKContentObservation.h>
#import <WebCore/Widget.h>
#import <WebCore/WindowFeatures.h>
#import <pal/spi/mac/NSViewSPI.h>
#import <wtf/BlockObjCExceptions.h>
#import <wtf/RefPtr.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/Vector.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/WTFString.h>

#if HAVE(WEBGPU_IMPLEMENTATION)
#import <WebCore/WebGPU.h>
#import <WebCore/WebGPUCreateImpl.h>
#endif

#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
#import <WebCore/BarcodeDetectorImplementation.h>
#import <WebCore/FaceDetectorImplementation.h>
#import <WebCore/TextDetectorImplementation.h>
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(GEOLOCATION)
#import <WebCore/Geolocation.h>
#endif

#if ENABLE(POINTER_LOCK)
#import <WebCore/PointerLockController.h>
#endif

#if PLATFORM(IOS_FAMILY)
#import <WebCore/WAKClipView.h>
#import <WebCore/WAKWindow.h>
#import <WebCore/WebCoreThreadMessage.h>
#endif

NSString *WebConsoleMessageXMLMessageSource = @"XMLMessageSource";
NSString *WebConsoleMessageJSMessageSource = @"JSMessageSource";
NSString *WebConsoleMessageNetworkMessageSource = @"NetworkMessageSource";
NSString *WebConsoleMessageConsoleAPIMessageSource = @"ConsoleAPIMessageSource";
NSString *WebConsoleMessageStorageMessageSource = @"StorageMessageSource";
NSString *WebConsoleMessageRenderingMessageSource = @"RenderingMessageSource";
NSString *WebConsoleMessageCSSMessageSource = @"CSSMessageSource";
NSString *WebConsoleMessageAccessibilityMessageSource = @"AccessibilityMessageSource";
NSString *WebConsoleMessageSecurityMessageSource = @"SecurityMessageSource";
NSString *WebConsoleMessageContentBlockerMessageSource = @"ContentBlockerMessageSource";
NSString *WebConsoleMessageMediaMessageSource = @"MediaMessageSource";
NSString *WebConsoleMessageMediaSourceMessageSource = @"MediaSourceMessageSource";
NSString *WebConsoleMessageWebRTCMessageSource = @"WebRTCMessageSource";
NSString *WebConsoleMessageITPDebugMessageSource = @"ITPDebugMessageSource";
NSString *WebConsoleMessagePrivateClickMeasurementMessageSource = @"PrivateClickMeasurementMessageSource";
NSString *WebConsoleMessagePaymentRequestMessageSource = @"PaymentRequestMessageSource";
NSString *WebConsoleMessageOtherMessageSource = @"OtherMessageSource";

NSString *WebConsoleMessageDebugMessageLevel = @"DebugMessageLevel";
NSString *WebConsoleMessageLogMessageLevel = @"LogMessageLevel";
NSString *WebConsoleMessageInfoMessageLevel = @"InfoMessageLevel";
NSString *WebConsoleMessageWarningMessageLevel = @"WarningMessageLevel";
NSString *WebConsoleMessageErrorMessageLevel = @"ErrorMessageLevel";


#if !PLATFORM(IOS_FAMILY)
@interface NSApplication (WebNSApplicationDetails)
- (NSCursor *)_cursorRectCursor;
@end
#endif

// For compatibility with old SPI.
@interface NSView (WebOldWebKitPlugInDetails)
- (void)setIsSelected:(BOOL)isSelected;
@end

using namespace WebCore::HTMLNames;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebChromeClient);

WebChromeClient::WebChromeClient(WebView *webView) 
    : m_webView(webView)
{
}

void WebChromeClient::chromeDestroyed()
{
}

// These functions scale between window and WebView coordinates because JavaScript/DOM operations 
// assume that the WebView and the window share the same coordinate system.

void WebChromeClient::setWindowRect(const WebCore::FloatRect& rect)
{
#if !PLATFORM(IOS_FAMILY)
    RetainPtr webView = m_webView;
    NSRect windowRect = toDeviceSpace(rect, [webView window]);
    [[webView _UIDelegateForwarder] webView:webView setFrame:windowRect];
#endif
}

WebCore::FloatRect WebChromeClient::windowRect() const
{
#if !PLATFORM(IOS_FAMILY)
    RetainPtr webView = m_webView;
    NSRect windowRect = [[webView _UIDelegateForwarder] webViewFrame:webView];
    return WebCore::toUserSpace(windowRect, [webView window]);
#else
    return WebCore::FloatRect();
#endif
}

// FIXME: We need to add API for setting and getting this.
WebCore::FloatRect WebChromeClient::pageRect() const
{
    return [protect(m_webView) frame];
}

void WebChromeClient::focus()
{
    RetainPtr webView = m_webView;
    [[webView _UIDelegateForwarder] webViewFocus:webView];
}

void WebChromeClient::unfocus()
{
    RetainPtr webView = m_webView;
    [[webView _UIDelegateForwarder] webViewUnfocus:webView];
}

bool WebChromeClient::canTakeFocus(WebCore::FocusDirection) const
{
    // There's unfortunately no way to determine if we will become first responder again
    // once we give it up, so we just have to guess that we won't.
    return true;
}

void WebChromeClient::takeFocus(WebCore::FocusDirection direction)
{
    RetainPtr webView = m_webView;
#if !PLATFORM(IOS_FAMILY)
    if (direction == WebCore::FocusDirection::Forward) {
        // Since we're trying to move focus out of m_webView, and because
        // m_webView may contain subviews within it, we ask it for the next key
        // view of the last view in its key view loop. This makes m_webView
        // behave as if it had no subviews, which is the behavior we want.
        RetainPtr lastView = [webView _findLastViewInKeyViewLoop];
        // avoid triggering assertions if the WebView is the only thing in the key loop
        if ([webView _becomingFirstResponderFromOutside] && m_webView == [lastView.get() nextValidKeyView])
            return;
        [[webView window] selectKeyViewFollowingView:lastView.get()];
    } else {
        // avoid triggering assertions if the WebView is the only thing in the key loop
        if ([webView _becomingFirstResponderFromOutside] && m_webView == [webView previousValidKeyView])
            return;
        [[webView window] selectKeyViewPrecedingView:webView];
    }
#endif
}

void WebChromeClient::focusedElementChanged(WebCore::Element* element, WebCore::LocalFrame*, WebCore::FocusOptions)
{
    if (!is<WebCore::HTMLInputElement>(element))
        return;

    auto& inputElement = downcast<WebCore::HTMLInputElement>(*element);
    if (!inputElement.isText())
        return;

    CallFormDelegate(protect(m_webView), @selector(didFocusTextField:inFrame:), protect(kit(&inputElement)), protect(kit(protect(inputElement.document().frame()))));
}

void WebChromeClient::focusedFrameChanged(WebCore::Frame*)
{
}

RefPtr<WebCore::Page> WebChromeClient::createWindow(WebCore::LocalFrame& frame, StringImpl* openedMainFrameName, const WebCore::WindowFeatures& features, const WebCore::NavigationAction&)
{
    RetainPtr webView = m_webView;
    RetainPtr<id> delegate = [webView UIDelegate];
    RetainPtr<WebView> newWebView;

#if ENABLE(FULLSCREEN_API)
    if (RefPtr document = frame.document()) {
        if (RefPtr documentFullscreen = document->fullscreenIfExists()) {
            if (documentFullscreen->fullscreenElement())
                documentFullscreen->fullyExitFullscreen();
        }
    }
#endif

    if ([delegate.get() respondsToSelector:@selector(webView:createWebViewWithRequest:windowFeatures:)]) {
        auto dictFeatures = adoptNS([[NSMutableDictionary alloc] initWithObjectsAndKeys:
            @(features.wantsPopup()), @"wantsPopup",
            @(features.hasAdditionalFeatures), @"hasAdditionalFeatures",
            nil]);
        
        if (features.x)
            [dictFeatures setObject:@(*features.x) forKey:@"x"];
        if (features.y)
            [dictFeatures setObject:@(*features.y) forKey:@"y"];
        if (features.width)
            [dictFeatures setObject:@(*features.width) forKey:@"width"];
        if (features.height)
            [dictFeatures setObject:@(*features.height) forKey:@"height"];
        if (features.popup)
            [dictFeatures setObject:@(*features.dialog) forKey:@"popup"];
        if (features.menuBarVisible)
            [dictFeatures setObject:@(*features.menuBarVisible) forKey:@"menuBarVisible"];
        if (features.statusBarVisible)
            [dictFeatures setObject:@(*features.statusBarVisible) forKey:@"statusBarVisible"];
        if (features.toolBarVisible)
            [dictFeatures setObject:@(*features.toolBarVisible) forKey:@"toolBarVisible"];
        if (features.scrollbarsVisible)
            [dictFeatures setObject:@(*features.scrollbarsVisible) forKey:@"scrollbarsVisible"];
        if (features.resizable)
            [dictFeatures setObject:@(*features.resizable) forKey:@"resizable"];
        if (features.fullscreen)
            [dictFeatures setObject:@(*features.fullscreen) forKey:@"fullscreen"];
        if (features.dialog)
            [dictFeatures setObject:@(*features.dialog) forKey:@"dialog"];

        newWebView = dynamic_objc_cast<WebView>(CallUIDelegate(webView, @selector(webView:createWebViewWithRequest:windowFeatures:), nil, dictFeatures.get()));
    } else if (features.dialog && [delegate.get() respondsToSelector:@selector(webView:createWebViewModalDialogWithRequest:)])
        newWebView = dynamic_objc_cast<WebView>(CallUIDelegate(webView, @selector(webView:createWebViewModalDialogWithRequest:), nil));
    else
        newWebView = dynamic_objc_cast<WebView>(CallUIDelegate(webView, @selector(webView:createWebViewWithRequest:), nil));

    RefPtr newPage = core(newWebView.get());
    if (newPage) {
        Ref mainFrame = newPage->mainFrame();
        if (!features.wantsNoOpener()) {
            RefPtr page = [webView page].get();
            protect(page->storageNamespaceProvider())->cloneSessionStorageNamespaceForPage(*page, *newPage);
            mainFrame->setOpenerForWebKitLegacy(&frame);
            newPage->applyWindowFeatures(features);
        }

        auto effectiveSandboxFlags = frame.effectiveSandboxFlags();
        if (!effectiveSandboxFlags.contains(WebCore::SandboxFlag::PropagatesToAuxiliaryBrowsingContexts))
            effectiveSandboxFlags = { };
        mainFrame->updateSandboxFlags(effectiveSandboxFlags, WebCore::Frame::NotifyUIProcess::No);
        auto effectiveReferrerPolicy = frame.document()->referrerPolicy();
        mainFrame->updateReferrerPolicy(effectiveReferrerPolicy);
        newPage->chrome().show();
        mainFrame->tree().setSpecifiedName(AtomStringImpl::add(openedMainFrameName).get());
    }

    return newPage;
}

void WebChromeClient::show()
{
    RetainPtr webView = m_webView;
    [[webView _UIDelegateForwarder] webViewShow:webView];
}

bool WebChromeClient::canRunModal() const
{
    return [[protect(m_webView) UIDelegate] respondsToSelector:@selector(webViewRunModal:)];
}

void WebChromeClient::runModal()
{
    CallUIDelegate(protect(m_webView), @selector(webViewRunModal:));
}

bool WebChromeClient::isPopup() const
{
    return NO;
}

void WebChromeClient::setResizable(bool b)
{
    RetainPtr webView = m_webView;
    [[webView _UIDelegateForwarder] webView:webView setResizable:b];
}

inline static NSString *stringForMessageSource(MessageSource source)
{
    switch (source) {
    case MessageSource::XML:
        return WebConsoleMessageXMLMessageSource;
    case MessageSource::JS:
        return WebConsoleMessageJSMessageSource;
    case MessageSource::Network:
        return WebConsoleMessageNetworkMessageSource;
    case MessageSource::ConsoleAPI:
        return WebConsoleMessageConsoleAPIMessageSource;
    case MessageSource::Storage:
        return WebConsoleMessageStorageMessageSource;
    case MessageSource::Rendering:
        return WebConsoleMessageRenderingMessageSource;
    case MessageSource::CSS:
        return WebConsoleMessageCSSMessageSource;
    case MessageSource::Accessibility:
        return WebConsoleMessageAccessibilityMessageSource;
    case MessageSource::Security:
        return WebConsoleMessageSecurityMessageSource;
    case MessageSource::ContentBlocker:
        return WebConsoleMessageContentBlockerMessageSource;
    case MessageSource::Media:
        return WebConsoleMessageMediaMessageSource;
    case MessageSource::MediaSource:
        return WebConsoleMessageMediaSourceMessageSource;
    case MessageSource::WebRTC:
        return WebConsoleMessageWebRTCMessageSource;
    case MessageSource::ITPDebug:
        return WebConsoleMessageITPDebugMessageSource;
    case MessageSource::PrivateClickMeasurement:
        return WebConsoleMessagePrivateClickMeasurementMessageSource;
    case MessageSource::PaymentRequest:
        return WebConsoleMessagePaymentRequestMessageSource;
    case MessageSource::Other:
        return WebConsoleMessageOtherMessageSource;
    }
    ASSERT_NOT_REACHED();
    return @"";
}

inline static NSString *stringForMessageLevel(MessageLevel level)
{
    switch (level) {
    case MessageLevel::Debug:
        return WebConsoleMessageDebugMessageLevel;
    case MessageLevel::Log:
        return WebConsoleMessageLogMessageLevel;
    case MessageLevel::Info:
        return WebConsoleMessageInfoMessageLevel;
    case MessageLevel::Warning:
        return WebConsoleMessageWarningMessageLevel;
    case MessageLevel::Error:
        return WebConsoleMessageErrorMessageLevel;
    }
    ASSERT_NOT_REACHED();
    return @"";
}

void WebChromeClient::addMessageToConsole(MessageSource source, MessageLevel level, StringImpl* message, unsigned lineNumber, unsigned columnNumber, StringImpl* sourceURL)
{
    RetainPtr webView = m_webView;
#if !PLATFORM(IOS_FAMILY)
    RetainPtr<id> delegate = [webView UIDelegate];
#else
    if (![webView _allowsMessaging])
        return;

    RetainPtr<id> delegate = [webView _UIKitDelegate];
    // No delegate means nothing to send this data to so bail.
    if (!delegate)
        return;
#endif

    BOOL respondsToNewSelector = NO;

    SEL selector = @selector(webView:addMessageToConsole:withSource:);
    if ([delegate.get() respondsToSelector:selector])
        respondsToNewSelector = YES;
    else {
        // The old selector only takes JSMessageSource messages.
        if (source != MessageSource::JS)
            return;
        selector = @selector(webView:addMessageToConsole:);
        if (![delegate.get() respondsToSelector:selector])
            return;
    }

    RetainPtr messageSource = stringForMessageSource(source);
    RetainPtr dictionary = @{
        @"message": createNSString(message).get(),
        @"lineNumber": @(lineNumber),
        @"columnNumber": @(columnNumber),
        @"sourceURL": createNSString(sourceURL).get(),
        @"MessageSource": messageSource.get(),
        @"MessageLevel": stringForMessageLevel(level),
    };

#if PLATFORM(IOS_FAMILY)
    [[[webView _UIKitDelegateForwarder] asyncForwarder] webView:webView addMessageToConsole:dictionary.get() withSource:messageSource.get()];
    UNUSED_VARIABLE(respondsToNewSelector);
#else
    if (respondsToNewSelector)
        CallUIDelegate(webView, selector, dictionary.get(), messageSource.get());
    else
        CallUIDelegate(webView, selector, dictionary.get());
#endif
}

bool WebChromeClient::canRunBeforeUnloadConfirmPanel()
{
    return [[protect(m_webView) UIDelegate] respondsToSelector:@selector(webView:runBeforeUnloadConfirmPanelWithMessage:initiatedByFrame:)];
}

bool WebChromeClient::runBeforeUnloadConfirmPanel(RefPtr<StringImpl>&& message, WebCore::LocalFrame& frame)
{
    return CallUIDelegateReturningBoolean(true, protect(m_webView), @selector(webView:runBeforeUnloadConfirmPanelWithMessage:initiatedByFrame:), createNSString(message).get(), protect(kit(&frame)));
}

void WebChromeClient::closeWindow()
{
    // We need to remove the parent WebView from WebViewSets here, before it actually
    // closes, to make sure that JavaScript code that executes before it closes
    // can't find it. Otherwise, window.open will select a closed WebView instead of 
    // opening a new one <rdar://problem/3572585>.

    // We also need to stop the load to prevent further parsing or JavaScript execution
    // after the window has torn down <rdar://problem/4161660>.
  
    // FIXME: This code assumes that the UI delegate will respond to a webViewClose
    // message by actually closing the WebView. Safari guarantees this behavior, but other apps might not.
    // This approach is an inherent limitation of not making a close execute immediately
    // after a call to window.close.

    RetainPtr webView = m_webView;
    [webView setGroupName:nil];
    [webView stopLoading:nil];
    [webView _closeWindow];
}

void WebChromeClient::runJavaScriptAlert(WebCore::LocalFrame& frame, StringImpl* message)
{
    RetainPtr webView = m_webView;
    RetainPtr<id> delegate = [webView UIDelegate];
    SEL selector = @selector(webView:runJavaScriptAlertPanelWithMessage:initiatedByFrame:);
    if ([delegate.get() respondsToSelector:selector]) {
        CallUIDelegate(webView, selector, createNSString(message).get(), protect(kit(&frame)));
        return;
    }

    // Call the old version of the delegate method if it is implemented.
    selector = @selector(webView:runJavaScriptAlertPanelWithMessage:);
    if ([delegate.get() respondsToSelector:selector]) {
        CallUIDelegate(webView, selector, createNSString(message).get());
        return;
    }
}

bool WebChromeClient::runJavaScriptConfirm(WebCore::LocalFrame& frame, StringImpl* message)
{
    RetainPtr webView = m_webView;
    RetainPtr<id> delegate = [webView UIDelegate];
    SEL selector = @selector(webView:runJavaScriptConfirmPanelWithMessage:initiatedByFrame:);
    if ([delegate.get() respondsToSelector:selector])
        return CallUIDelegateReturningBoolean(NO, webView, selector, createNSString(message).get(), protect(kit(&frame)));

    // Call the old version of the delegate method if it is implemented.
    selector = @selector(webView:runJavaScriptConfirmPanelWithMessage:);
    if ([delegate.get() respondsToSelector:selector])
        return CallUIDelegateReturningBoolean(NO, webView, selector, createNSString(message).get());

    return NO;
}

bool WebChromeClient::runJavaScriptPrompt(WebCore::LocalFrame& frame, StringImpl* prompt, StringImpl* defaultText, RefPtr<StringImpl>& result)
{
    RetainPtr webView = m_webView;
    RetainPtr webFrame = kit(&frame);
    RetainPtr<id> delegate = [webView UIDelegate];
    SEL selector = @selector(webView:runJavaScriptTextInputPanelWithPrompt:defaultText:initiatedByFrame:);
    RetainPtr defaultString = createNSString(defaultText);
    if ([delegate.get() respondsToSelector:selector]) {
        result = StringImpl::create(protect((NSString *)CallUIDelegate(webView, selector, createNSString(prompt).get(), defaultString.get(), webFrame)).get());
        return !!result;
    }

    // Call the old version of the delegate method if it is implemented.
    selector = @selector(webView:runJavaScriptTextInputPanelWithPrompt:defaultText:);
    if ([delegate.get() respondsToSelector:selector]) {
        result = StringImpl::create(protect((NSString *)CallUIDelegate(webView, selector, createNSString(prompt).get(), defaultString.get())).get());
        return !!result;
    }

    result = StringImpl::create([[WebDefaultUIDelegate sharedUIDelegate] webView:webView runJavaScriptTextInputPanelWithPrompt:createNSString(prompt).get() defaultText:defaultString.get() initiatedByFrame:webFrame]);
    return !!result;
}

void WebChromeClient::invalidateRootView(const WebCore::IntRect&)
{
}

void WebChromeClient::invalidateContentsAndRootView(const WebCore::IntRect& rect)
{
}

void WebChromeClient::invalidateContentsForSlowScroll(const WebCore::IntRect& rect)
{
    invalidateContentsAndRootView(rect);
}

void WebChromeClient::scroll(const WebCore::IntSize&, const WebCore::IntRect&, const WebCore::IntRect&)
{
}

WebCore::IntPoint WebChromeClient::screenToRootView(const WebCore::IntPoint& p) const
{
    // FIXME: Implement this.
    return p;
}

WebCore::IntPoint WebChromeClient::rootViewToScreen(const WebCore::IntPoint& p) const
{
    // FIXME: Implement this.
    return p;
}

WebCore::IntRect WebChromeClient::rootViewToScreen(const WebCore::IntRect& r) const
{
    // FIXME: Implement this.
    return r;
}

WebCore::IntPoint WebChromeClient::accessibilityScreenToRootView(const WebCore::IntPoint& p) const
{
    return screenToRootView(p);
}

WebCore::IntRect WebChromeClient::rootViewToAccessibilityScreen(const WebCore::IntRect& r) const
{
    return rootViewToScreen(r);
}

void WebChromeClient::didFinishLoadingImageForElement(WebCore::HTMLImageElement&)
{
}

PlatformPageClient WebChromeClient::platformPageClient() const
{
    return 0;
}

void WebChromeClient::contentsSizeChanged(WebCore::LocalFrame&, const WebCore::IntSize&) const
{
}

void WebChromeClient::scrollContainingScrollViewsToRevealRect(const WebCore::IntRect& r) const
{
    // FIXME: This scrolling behavior should be under the control of the embedding client,
    // perhaps in a delegate method, rather than something WebKit does unconditionally.
    RetainPtr coordinateView = [[[protect(m_webView) mainFrame] frameView] documentView];
    NSRect rect = r;
    for (RetainPtr<NSView> view = m_webView; view; view = [view.get() superview]) {
        if ([view.get() isKindOfClass:[NSClipView class]]) {
            RetainPtr clipView = (NSClipView *)view.get();
            NSView *documentView = [clipView.get() documentView];
            [documentView scrollRectToVisible:[documentView convertRect:rect fromView:coordinateView.get()]];
        }
    }
}

// End host window methods.

bool WebChromeClient::shouldUnavailablePluginMessageBeButton(WebCore::PluginUnavailabilityReason pluginUnavailabilityReason) const
{
    if (pluginUnavailabilityReason == WebCore::PluginUnavailabilityReason::PluginMissing)
        return [[protect(m_webView) UIDelegate] respondsToSelector:@selector(webView:didPressMissingPluginButton:)];

    return false;
}

void WebChromeClient::unavailablePluginButtonClicked(WebCore::Element& element, WebCore::PluginUnavailabilityReason pluginUnavailabilityReason) const
{
    ASSERT(element.hasTagName(objectTag) || element.hasTagName(embedTag) || element.hasTagName(appletTag));

    ASSERT(pluginUnavailabilityReason == WebCore::PluginUnavailabilityReason::PluginMissing);
    CallUIDelegate(protect(m_webView), @selector(webView:didPressMissingPluginButton:), protect(kit(&element)));
}

void WebChromeClient::mouseDidMoveOverElement(const WebCore::HitTestResult& result, OptionSet<WebCore::PlatformEventModifier> modifiers, StringImpl* toolTip, WebCore::TextDirection)
{
    auto element = adoptNS([[WebElementDictionary alloc] initWithHitTestResult:result]);
    [protect(m_webView) _mouseDidMoveOverElement:element.get() modifierFlags:modifiers.toRaw()];
    setToolTip(toolTip);
}

void WebChromeClient::setToolTip(StringImpl* toolTip)
{
    RetainPtr documentView = [[[protect(m_webView) _selectedOrMainFrame] frameView] documentView];
    if ([documentView.get() isKindOfClass:[WebHTMLView class]])
        [(WebHTMLView *)documentView.get() _setToolTip:createNSString(toolTip).get()];
}

void WebChromeClient::print(WebCore::LocalFrame& frame, const WebCore::StringWithDirection&)
{
    RetainPtr webFrame = kit(&frame);
    RetainPtr webView = m_webView;
    if ([[webView UIDelegate] respondsToSelector:@selector(webView:printFrame:)])
        CallUIDelegate(webView, @selector(webView:printFrame:), webFrame.get());
    else
        CallUIDelegate(webView, @selector(webView:printFrameView:), [webFrame.get() frameView]);
}

void WebChromeClient::exceededDatabaseQuota(WebCore::LocalFrame& frame, StringImpl* databaseName, WebCore::DatabaseDetails)
{
    BEGIN_BLOCK_OBJC_EXCEPTIONS

    RetainPtr webOrigin = adoptNS([[WebSecurityOrigin alloc] _initWithWebCoreSecurityOrigin:protect(protect(frame.document())->securityOrigin()).ptr()]);
    CallUIDelegate(protect(m_webView), @selector(webView:frame:exceededDatabaseQuotaForSecurityOrigin:database:), protect(kit(&frame)), webOrigin.get(), createNSString(databaseName).get());

    END_BLOCK_OBJC_EXCEPTIONS
}

RefPtr<WebCore::ColorChooser> WebChromeClient::createColorChooser(WebCore::ColorChooserClient& client, const WebCore::Color& initialColor)
{
    // FIXME: Implement <input type='color'> for WK1 (Bug 119094).
    ASSERT_NOT_REACHED();
    return nullptr;
}

RefPtr<WebCore::DataListSuggestionPicker> WebChromeClient::createDataListSuggestionPicker(WebCore::DataListSuggestionsClient& client)
{
    ASSERT_NOT_REACHED();
    return nullptr;
}

RefPtr<WebCore::DateTimeChooser> WebChromeClient::createDateTimeChooser(WebCore::DateTimeChooserClient&)
{
    ASSERT_NOT_REACHED();
    return nullptr;
}

void WebChromeClient::setTextIndicator(RefPtr<WebCore::TextIndicator>&& textIndicator) const
{
}

void WebChromeClient::updateTextIndicator(RefPtr<WebCore::TextIndicator>&& textIndicator) const
{
}

#if ENABLE(POINTER_LOCK)
void WebChromeClient::requestPointerLock(CompletionHandler<void(WebCore::PointerLockRequestResult)>&& completionHandler)
{
#if PLATFORM(MAC)
    RetainPtr webView = m_webView;
    if (![webView page]) {
        completionHandler(WebCore::PointerLockRequestResult::Failure);
        return;
    }

    CGDisplayHideCursor(CGMainDisplayID());
    CGAssociateMouseAndMouseCursorPosition(false);
    protect([webView page]->pointerLockController())->didAcquirePointerLock();
    
    completionHandler(WebCore::PointerLockRequestResult::Success);
#else
    completionHandler(WebCore::PointerLockRequestResult::Failure);
#endif
}

void WebChromeClient::requestPointerUnlock(CompletionHandler<void(bool)>&& completionHandler)
{
    RetainPtr webView = m_webView;
#if PLATFORM(MAC)
    CGAssociateMouseAndMouseCursorPosition(true);
    CGDisplayShowCursor(CGMainDisplayID());
    if ([webView page]) {
        protect([webView page]->pointerLockController())->didLosePointerLock();
        completionHandler(true);
        return;
    }
#endif
    completionHandler(false);
}
#endif

void WebChromeClient::runOpenPanel(WebCore::LocalFrame&, WebCore::FileChooser& chooser)
{
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    BOOL allowMultipleFiles = chooser.settings().allowsMultipleFiles;
    auto listener = adoptNS([[WebOpenPanelResultListener alloc] initWithChooser:chooser]);
    RetainPtr webView = m_webView;
    RetainPtr<id> delegate = [webView UIDelegate];
    if ([delegate.get() respondsToSelector:@selector(webView:runOpenPanelForFileButtonWithResultListener:allowMultipleFiles:)])
        CallUIDelegate(webView, @selector(webView:runOpenPanelForFileButtonWithResultListener:allowMultipleFiles:), listener.get(), allowMultipleFiles);
    else if ([delegate.get() respondsToSelector:@selector(webView:runOpenPanelForFileButtonWithResultListener:)])
        CallUIDelegate(webView, @selector(webView:runOpenPanelForFileButtonWithResultListener:), listener.get());
    else
        [listener cancel];
    END_BLOCK_OBJC_EXCEPTIONS
}

void WebChromeClient::showShareSheet(WebCore::ShareDataWithParsedURL&&, CompletionHandler<void(bool)>&&)
{
}

void WebChromeClient::loadIconForFiles(const Vector<RefPtr<StringImpl>>& filenames, WebCore::FileIconLoader& iconLoader)
{
    iconLoader.iconLoaded(createIconForFiles(filenames));
}

RefPtr<WebCore::Icon> WebChromeClient::createIconForFiles(const Vector<RefPtr<StringImpl>>& filenames)
{
    return WebCore::Icon::createIconForFiles(filenames);
}

#if !PLATFORM(IOS_FAMILY)

void WebChromeClient::setCursor(const WebCore::Cursor& cursor)
{
    // FIXME: Would be nice to share this code with WebKit2's PageClientImpl.

    if ([NSApp _cursorRectCursor])
        return;

    if (!m_webView)
        return;

    RetainPtr window = [protect(m_webView) window];
    if (!window)
        return;

    if ([window.get() windowNumber] != [NSWindow windowNumberAtPoint:[NSEvent mouseLocation] belowWindowWithWindowNumber:0])
        return;

    RetainPtr platformCursor = cursor.platformCursor();
    if ([NSCursor currentCursor] == platformCursor.get())
        return;

    [platformCursor.get() set];
}

void WebChromeClient::setCursorHiddenUntilMouseMoves(bool hiddenUntilMouseMoves)
{
    [NSCursor setHiddenUntilMouseMoves:hiddenUntilMouseMoves];
}

#endif

WebCore::KeyboardUIMode WebChromeClient::keyboardUIMode()
{
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    return [protect(m_webView) _keyboardUIMode];
    END_BLOCK_OBJC_EXCEPTIONS
    return WebCore::KeyboardAccessDefault;
}

NSResponder *WebChromeClient::firstResponder()
{
    RetainPtr webView = m_webView;
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    return [[webView _UIDelegateForwarder] webViewFirstResponder:webView];
    END_BLOCK_OBJC_EXCEPTIONS
    return nil;
}

void WebChromeClient::makeFirstResponder(NSResponder *responder)
{
    RetainPtr webView = m_webView;
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    [webView _pushPerformingProgrammaticFocus];
    [[webView _UIDelegateForwarder] webView:webView makeFirstResponder:responder];
    [webView _popPerformingProgrammaticFocus];
    END_BLOCK_OBJC_EXCEPTIONS
}

void WebChromeClient::enableSuddenTermination()
{
#if !PLATFORM(IOS_FAMILY)
    [[NSProcessInfo processInfo] enableSuddenTermination];
#endif
}

void WebChromeClient::disableSuddenTermination()
{
#if !PLATFORM(IOS_FAMILY)
    [[NSProcessInfo processInfo] disableSuddenTermination];
#endif
}

#if !PLATFORM(IOS_FAMILY)
void WebChromeClient::elementDidFocus(WebCore::Element& element, const WebCore::FocusOptions&)
{
    CallUIDelegate(protect(m_webView), @selector(webView:formDidFocusNode:), protect(kit(&element)));
}

void WebChromeClient::elementDidBlur(WebCore::Element& element)
{
    CallUIDelegate(protect(m_webView), @selector(webView:formDidBlurNode:), protect(kit(&element)));
}
#endif

RefPtr<WebCore::PopupMenu> WebChromeClient::createPopupMenu(WebCore::PopupMenuClient& client) const
{
#if !PLATFORM(IOS_FAMILY)
    return adoptRef(*new PopupMenuMac(&client));
#else
    return nullptr;
#endif
}

RefPtr<WebCore::SearchPopupMenu> WebChromeClient::createSearchPopupMenu(WebCore::PopupMenuClient& client) const
{
#if !PLATFORM(IOS_FAMILY)
    return adoptRef(*new SearchPopupMenuMac(&client));
#else
    return nullptr;
#endif
}

bool WebChromeClient::shouldPaintEntireContents() const
{
#if PLATFORM(IOS_FAMILY)
    return false;
#else
    RetainPtr documentView = [[[protect(m_webView) mainFrame] frameView] documentView];
    return [documentView.get() layer];
#endif
}

void WebChromeClient::attachRootGraphicsLayer(WebCore::LocalFrame& frame, WebCore::GraphicsLayer* graphicsLayer)
{
#if !PLATFORM(MAC)
    UNUSED_PARAM(frame);
    UNUSED_PARAM(graphicsLayer);
#else
    BEGIN_BLOCK_OBJC_EXCEPTIONS

    RetainPtr documentView = [[protect(kit(&frame)) frameView] documentView];
    if (![documentView isKindOfClass:[WebHTMLView class]]) {
        // We should never be attaching when we don't have a WebHTMLView.
        ASSERT(!graphicsLayer);
        return;
    }

    RetainPtr webHTMLView = (WebHTMLView *)documentView.get();
    if (graphicsLayer)
        [webHTMLView.get() attachRootLayer:protect(graphicsLayer->platformLayer())];
    else
        [webHTMLView.get() detachRootLayer];
    END_BLOCK_OBJC_EXCEPTIONS
#endif
}

void WebChromeClient::attachViewOverlayGraphicsLayer(WebCore::GraphicsLayer*)
{
    // FIXME: If we want view-relative page overlays in Legacy WebKit, this would be the place to hook them up.
}

void WebChromeClient::setNeedsOneShotDrawingSynchronization()
{
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    [protect(m_webView) _setNeedsOneShotDrawingSynchronization:YES];
    END_BLOCK_OBJC_EXCEPTIONS
}

void WebChromeClient::triggerRenderingUpdate()
{
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    [protect(m_webView) _scheduleUpdateRendering];
    END_BLOCK_OBJC_EXCEPTIONS
}

#if ENABLE(VIDEO)

bool WebChromeClient::canEnterVideoFullscreen(WebCore::HTMLVideoElement&, WebCore::HTMLMediaElementEnums::VideoFullscreenMode) const
{
#if !PLATFORM(IOS_FAMILY) || HAVE(AVKIT)
    return true;
#else
    return false;
#endif
}

bool WebChromeClient::supportsVideoFullscreen(WebCore::HTMLMediaElementEnums::VideoFullscreenMode)
{
#if !PLATFORM(IOS_FAMILY) || HAVE(AVKIT)
    return true;
#else
    return false;
#endif
}

#if ENABLE(VIDEO_PRESENTATION_MODE)

void WebChromeClient::setMockVideoPresentationModeEnabled(bool enabled)
{
    m_mockVideoPresentationModeEnabled = enabled;
}

void WebChromeClient::enterVideoFullscreenForVideoElement(WebCore::HTMLVideoElement& videoElement, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode, bool standby)
{
    ASSERT_UNUSED(standby, !standby);
    ASSERT(mode != WebCore::HTMLMediaElementEnums::VideoFullscreenModeNone);
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    if (m_mockVideoPresentationModeEnabled)
        videoElement.didBecomeFullscreenElement();
    else
        [protect(m_webView) _enterVideoFullscreenForVideoElement:&videoElement mode:mode];
    END_BLOCK_OBJC_EXCEPTIONS
}

void WebChromeClient::exitVideoFullscreenForVideoElement(WebCore::HTMLVideoElement& videoElement, CompletionHandler<void(bool)>&& completionHandler)
{
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    if (m_mockVideoPresentationModeEnabled)
        videoElement.didStopBeingFullscreenElement();
    else
        [protect(m_webView) _exitVideoFullscreen];
    END_BLOCK_OBJC_EXCEPTIONS
    completionHandler(true);
}

void WebChromeClient::exitVideoFullscreenToModeWithoutAnimation(WebCore::HTMLVideoElement& videoElement, WebCore::HTMLMediaElementEnums::VideoFullscreenMode targetMode)
{
    BEGIN_BLOCK_OBJC_EXCEPTIONS
    if (m_mockVideoPresentationModeEnabled)
        videoElement.didStopBeingFullscreenElement();
    else
        [protect(m_webView) _exitVideoFullscreen];
    END_BLOCK_OBJC_EXCEPTIONS
}

#endif // ENABLE(VIDEO_PRESENTATION_MODE)

#endif // ENABLE(VIDEO)

#if ENABLE(VIDEO) && PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE)

void WebChromeClient::setUpPlaybackControlsManager(WebCore::HTMLMediaElement& element)
{
    [protect(m_webView) _setUpPlaybackControlsManagerForMediaElement:element];
}

void WebChromeClient::clearPlaybackControlsManager()
{
    [protect(m_webView) _clearPlaybackControlsManager];
}

void WebChromeClient::mediaEngineChanged(WebCore::HTMLMediaElement&)
{
    [protect(m_webView) _playbackControlsMediaEngineChanged];
}

#endif

#if ENABLE(FULLSCREEN_API)

bool WebChromeClient::supportsFullScreenForElement(const WebCore::Element& element, bool withKeyboard)
{
    RetainPtr webView = m_webView;
    SEL selector = @selector(webView:supportsFullScreenForElement:withKeyboard:);
    if ([[webView UIDelegate] respondsToSelector:selector])
        return CallUIDelegateReturningBoolean(false, webView, selector, protect(kit(const_cast<WebCore::Element*>(&element))), withKeyboard);
#if !PLATFORM(IOS_FAMILY)
    return [webView _supportsFullScreenForElement:const_cast<WebCore::Element*>(&element) withKeyboard:withKeyboard];
#else
    return NO;
#endif
}

// FIXME: Remove this when rdar://144645925 is resolved.
void WebChromeClient::enterFullScreenForElement(WebCore::Element& element, WebCore::HTMLMediaElementEnums::VideoFullscreenMode, CompletionHandler<void(WebCore::ExceptionOr<void>)>&& willEnterFullscreen, CompletionHandler<bool(bool)>&& didEnterFullscreen)
{
    RetainPtr webView = m_webView;
    SEL selector = @selector(webView:enterFullScreenForElement:listener:);
    if ([[webView UIDelegate] respondsToSelector:selector]) {
        auto listener = adoptNS([[WebKitFullScreenListener alloc] initWithElement:&element initialCompletionHandler:WTF::move(willEnterFullscreen) finalCompletionHandler:[didEnterFullscreen = WTF::move(didEnterFullscreen)] (bool result) mutable {
            didEnterFullscreen(result);
        }]);
        CallUIDelegate(webView, selector, protect(kit(&element)), listener.get());
    }
#if !PLATFORM(IOS_FAMILY)
    else
        [webView _enterFullScreenForElement:&element willEnterFullscreen:WTF::move(willEnterFullscreen) didEnterFullscreen:[didEnterFullscreen = WTF::move(didEnterFullscreen)] (bool result) mutable {
            didEnterFullscreen(result);
        }];
#endif
}

void WebChromeClient::exitFullScreenForElement(WebCore::Element* element, CompletionHandler<void()>&& completionHandler)
{
    RetainPtr webView = m_webView;
    SEL selector = @selector(webView:exitFullScreenForElement:listener:);
    if ([[webView UIDelegate] respondsToSelector:selector]) {
        auto listener = adoptNS([[WebKitFullScreenListener alloc] initWithElement:element initialCompletionHandler:[completionHandler = WTF::move(completionHandler)] (auto) mutable {
            completionHandler();
        } finalCompletionHandler:nullptr]);
        CallUIDelegate(webView, selector, protect(kit(element)), listener.get());
    }
#if !PLATFORM(IOS_FAMILY)
    else
        [webView _exitFullScreenForElement:element completionHandler:WTF::move(completionHandler)];
#endif
}

#endif // ENABLE(FULLSCREEN_API)

#if ENABLE(SERVICE_CONTROLS)

void WebChromeClient::handleSelectionServiceClick(WebCore::FrameIdentifier, WebCore::FrameSelection& selection, const Vector<RefPtr<StringImpl>>& telephoneNumbers, const WebCore::IntPoint& point)
{
    [protect(m_webView) _selectionServiceController].handleSelectionServiceClick(selection, telephoneNumbers, point);
}

bool WebChromeClient::hasRelevantSelectionServices(bool isTextOnly) const
{
    return [protect(m_webView) _selectionServiceController].hasRelevantSelectionServices(isTextOnly);
}

#endif

#if ENABLE(WIRELESS_PLAYBACK_TARGET) && !PLATFORM(IOS_FAMILY)

void WebChromeClient::addPlaybackTargetPickerClient(WebCore::PlaybackTargetClientContextIdentifier contextId)
{
    [protect(m_webView) _addPlaybackTargetPickerClient:contextId];
}

void WebChromeClient::removePlaybackTargetPickerClient(WebCore::PlaybackTargetClientContextIdentifier contextId)
{
    [protect(m_webView) _removePlaybackTargetPickerClient:contextId];
}

void WebChromeClient::showPlaybackTargetPicker(WebCore::PlaybackTargetClientContextIdentifier contextId, const WebCore::IntPoint& positionInMainFrameView, bool hasVideo)
{
    [protect(m_webView) _showPlaybackTargetPicker:contextId location:positionInMainFrameView hasVideo:hasVideo];
}

void WebChromeClient::playbackTargetPickerClientStateDidChange(WebCore::PlaybackTargetClientContextIdentifier contextId, WebCore::MediaProducerMediaStateFlags state)
{
    [protect(m_webView) _playbackTargetPickerClientStateDidChange:contextId state:state];
}

void WebChromeClient::setMockMediaPlaybackTargetPickerEnabled(bool enabled)
{
    [protect(m_webView) _setMockMediaPlaybackTargetPickerEnabled:enabled];
}

void WebChromeClient::setMockMediaPlaybackTargetPickerState(StringImpl* name, WebCore::MediaPlaybackTargetMockState state)
{
    [protect(m_webView) _setMockMediaPlaybackTargetPickerName:createNSString(name).get() state:state];
}

void WebChromeClient::mockMediaPlaybackTargetPickerDismissPopup()
{
    [protect(m_webView) _mockMediaPlaybackTargetPickerDismissPopup];
}
#endif

#if PLATFORM(MAC)
void WebChromeClient::changeUniversalAccessZoomFocus(const WebCore::IntRect& viewRect, const WebCore::IntRect& selectionRect)
{
    WebCore::changeUniversalAccessZoomFocus(viewRect, selectionRect);
}
#endif

#if HAVE(WEBGPU_IMPLEMENTATION)
RefPtr<WebCore::WebGPUIntegration> WebChromeClient::createGPUForWebGPU() const
{
    return nullptr;
}
#endif

RefPtr<WebCore::ShapeDetection::BarcodeDetector> WebChromeClient::createBarcodeDetector(const WebCore::ShapeDetection::BarcodeDetectorOptions& barcodeDetectorOptions) const
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    return WebCore::ShapeDetection::BarcodeDetectorImpl::create(barcodeDetectorOptions);
#else
    return nullptr;
#endif
}

void WebChromeClient::getBarcodeDetectorSupportedFormats(CompletionHandler<void(Vector<WebCore::ShapeDetection::BarcodeFormat>&&)>&& completionHandler) const
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    WebCore::ShapeDetection::BarcodeDetectorImpl::getSupportedFormats(WTF::move(completionHandler));
#else
    completionHandler({ });
#endif
}

RefPtr<WebCore::ShapeDetection::FaceDetector> WebChromeClient::createFaceDetector(const WebCore::ShapeDetection::FaceDetectorOptions& faceDetectorOptions) const
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    return WebCore::ShapeDetection::FaceDetectorImpl::create(faceDetectorOptions);
#else
    return nullptr;
#endif
}

RefPtr<WebCore::ShapeDetection::TextDetector> WebChromeClient::createTextDetector() const
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    return WebCore::ShapeDetection::TextDetectorImpl::create();
#else
    return nullptr;
#endif
}

void WebChromeClient::registerBlobPathForTesting(StringImpl*, CompletionHandler<void()>&& completion)
{
    completion();
}

#if ENABLE(CONTENT_CHANGE_OBSERVER)
void WebChromeClient::didFinishContentChangeObserving(WebCore::LocalFrame& frame, WebCore::ContentChange observedContentChange)
{
#if PLATFORM(IOS_FAMILY)
    if (!frame.document())
        return;

    auto toWKContentChange = [](WebCore::ContentChange change) {
        using enum WebCore::ContentChange;
        switch (change) {
        case None:
            return WKContentNoChange;
        case Visibility:
            return WKContentVisibilityChange;
        case Indeterminate:
            return WKContentIndeterminateChange;
        }
        ASSERT_NOT_REACHED();
        return WKContentNoChange;
    };

    RetainPtr webView = this->webView();
    [[webView _UIKitDelegateForwarder] webView:webView didObserveDeferredContentChange:toWKContentChange(observedContentChange) forFrame:protect(kit(&frame))];
#else
    notImplemented();
#endif
}
#endif
