/*
 * Copyright (C) 2005-2023 Apple Inc. All rights reserved.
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

#import "WebFrameInternal.h"

#import "DOMCSSStyleDeclarationInternal.h"
#import "DOMDocumentFragmentInternal.h"
#import "DOMDocumentInternal.h"
#import "DOMElementInternal.h"
#import "DOMHTMLElementInternal.h"
#import "DOMNodeInternal.h"
#import "DOMPrivate.h"
#import "DOMRangeInternal.h"
#import "LegacyWebPageInspectorController.h"
#import "WebArchiveInternal.h"
#import "WebChromeClient.h"
#import "WebDataSourceInternal.h"
#import "WebDocumentLoaderMac.h"
#import "WebDynamicScrollBarsView.h"
#import "WebEditorClient.h"
#import "WebElementDictionary.h"
#import "WebFrameLoaderClient.h"
#import "WebFrameViewInternal.h"
#import "WebHTMLView.h"
#import "WebHTMLViewInternal.h"
#import "WebKitStatisticsPrivate.h"
#import "WebKitVersionChecks.h"
#import "WebNSObjectExtras.h"
#import "WebNSURLExtras.h"
#import "WebScriptDebugger.h"
#import "WebScriptWorldInternal.h"
#import "WebViewInternal.h"
#import <JavaScriptCore/APICast.h>
#import <JavaScriptCore/JSCJSValue.h>
#import <JavaScriptCore/JSContextInternal.h>
#import <JavaScriptCore/JSGlobalObjectInlines.h>
#import <JavaScriptCore/JSLock.h>
#import <JavaScriptCore/JSObject.h>
#import <WebCore/AXObjectCache.h>
#import <WebCore/AccessibilityObject.h>
#import <WebCore/BoundaryPointInlines.h>
#import <WebCore/CSSStyleProperties.h>
#import <WebCore/CachedResourceLoader.h>
#import <WebCore/CaptionUserPreferences.h>
#import <WebCore/Chrome.h>
#import <WebCore/ColorMac.h>
#import <WebCore/CompositionHighlight.h>
#import <WebCore/ContainerNodeInlines.h>
#import <WebCore/DatabaseManager.h>
#import <WebCore/DocumentFragment.h>
#import <WebCore/DocumentInlines.h>
#import <WebCore/DocumentLoader.h>
#import <WebCore/DocumentMarkerController.h>
#import <WebCore/DocumentMarkers.h>
#import <WebCore/DocumentPage.h>
#import <WebCore/DocumentView.h>
#import <WebCore/Editing.h>
#import <WebCore/Editor.h>
#import <WebCore/EventHandler.h>
#import <WebCore/EventNames.h>
#import <WebCore/FrameInlines.h>
#import <WebCore/FrameLoadRequest.h>
#import <WebCore/FrameLoader.h>
#import <WebCore/FrameLoaderStateMachine.h>
#import <WebCore/FrameSelection.h>
#import <WebCore/FrameTree.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/HTMLFrameOwnerElement.h>
#import <WebCore/HTMLNames.h>
#import <WebCore/HistoryItem.h>
#import <WebCore/HitTestResult.h>
#import <WebCore/JSDOMWindow.h>
#import <WebCore/JSNode.h>
#import <WebCore/LegacyWebArchive.h>
#import <WebCore/LocalFrameInlines.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/MIMETypeRegistry.h>
#import <WebCore/MouseEventTypes.h>
#import <WebCore/MutableStyleProperties.h>
#import <WebCore/OriginAccessPatterns.h>
#import <WebCore/Page.h>
#import <WebCore/PageGroup.h>
#import <WebCore/PlatformEventFactoryMac.h>
#import <WebCore/PlatformMouseEvent.h>
#import <WebCore/PluginData.h>
#import <WebCore/PrintContext.h>
#import <WebCore/Range.h>
#import <WebCore/ReferrerPolicy.h>
#import <WebCore/RemoteUserInputEventData.h>
#import <WebCore/RenderElementInlines.h>
#import <WebCore/RenderLayer.h>
#import <WebCore/RenderLayerCompositor.h>
#import <WebCore/RenderLayerScrollableArea.h>
#import <WebCore/RenderObjectStyle.h>
#import <WebCore/RenderTextControl.h>
#import <WebCore/RenderView.h>
#import <WebCore/RenderWidget.h>
#import <WebCore/RenderedDocumentMarker.h>
#import <WebCore/ReportingScope.h>
#import <WebCore/ScriptController.h>
#import <WebCore/SecurityOrigin.h>
#import <WebCore/SimpleRange.h>
#import <WebCore/SmartReplace.h>
#import <WebCore/SubframeLoader.h>
#import <WebCore/TextIterator.h>
#import <WebCore/ThreadCheck.h>
#import <WebCore/VisibleUnits.h>
#import <WebCore/markup.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <pal/text/TextEncoding.h>
#import <wtf/Borrow.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/cocoa/VectorCocoa.h>

#if PLATFORM(IOS_FAMILY)
#import "WebMailDelegate.h"
#import "WebResource.h"
#import "WebUIKitDelegate.h"
#import <WebCore/Document.h>
#import <WebCore/FocusController.h>
#import <WebCore/Font.h>
#import <WebCore/FrameSelection.h>
#import <WebCore/HistoryController.h>
#import <WebCore/NodeTraversal.h>
#import <WebCore/RenderLayer.h>
#import <WebCore/TextResourceDecoder.h>
#import <WebCore/WAKScrollView.h>
#import <WebCore/WAKWindow.h>
#import <WebCore/WKGraphics.h>
#import <WebCore/WebCoreThreadRun.h>
#endif

#if USE(QUICK_LOOK)
#import <WebCore/QuickLook.h>
#import <WebCore/WebCoreURLResponseIOS.h>
#endif

using JSC::JSGlobalObject;
using JSC::JSLock;

/*
Here is the current behavior matrix for four types of navigations:

Standard Nav:

 Restore form state:   YES
 Restore scroll and focus state:  YES
 Cache policy: NSURLRequestUseProtocolCachePolicy
 Add to back/forward list: YES
 
Back/Forward:

 Restore form state:   YES
 Restore scroll and focus state:  YES
 Cache policy: NSURLRequestReturnCacheDataElseLoad
 Add to back/forward list: NO

Reload (meaning only the reload button):

 Restore form state:   NO
 Restore scroll and focus state:  YES
 Cache policy: NSURLRequestReloadIgnoringCacheData
 Add to back/forward list: NO

Repeat load of the same URL (by any other means of navigation other than the reload button, including hitting return in the location field):

 Restore form state:   NO
 Restore scroll and focus state:  NO, reset to initial conditions
 Cache policy: NSURLRequestReloadIgnoringCacheData
 Add to back/forward list: NO
*/

NSString *WebPageCacheEntryDateKey = @"WebPageCacheEntryDateKey";
NSString *WebPageCacheDataSourceKey = @"WebPageCacheDataSourceKey";
NSString *WebPageCacheDocumentViewKey = @"WebPageCacheDocumentViewKey";

NSString * const WebFrameMainDocumentError = @"WebFrameMainDocumentErrorKey";
NSString * const WebFrameHasPlugins = @"WebFrameHasPluginsKey";
NSString * const WebFrameHasUnloadListener = @"WebFrameHasUnloadListenerKey";
NSString * const WebFrameUsesDatabases = @"WebFrameUsesDatabasesKey";
NSString *WebFrameUsesGeolocation = @"WebFrameUsesGeolocationKey";
NSString *WebFrameCanSuspendActiveDOMObjects = @"WebFrameCanSuspendActiveDOMObjectsKey";

// FIXME: Remove when this key becomes publicly defined
NSString *NSAccessibilityEnhancedUserInterfaceAttribute = @"AXEnhancedUserInterface";

@implementation WebFramePrivate

- (void)setWebFrameView:(WebFrameView *)v
{ 
    webFrameView = v;
}

@end

NODELETE WebCore::EditableLinkBehavior core(WebKitEditableLinkBehavior editableLinkBehavior)
{
    using namespace WebCore;
    switch (editableLinkBehavior) {
        case WebKitEditableLinkDefaultBehavior:
            return EditableLinkBehavior::Default;
        case WebKitEditableLinkAlwaysLive:
            return EditableLinkBehavior::AlwaysLive;
        case WebKitEditableLinkOnlyLiveWithShiftKey:
            return EditableLinkBehavior::OnlyLiveWithShiftKey;
        case WebKitEditableLinkLiveWhenNotFocused:
            return EditableLinkBehavior::LiveWhenNotFocused;
        case WebKitEditableLinkNeverLive:
            return EditableLinkBehavior::NeverLive;
    }
    ASSERT_NOT_REACHED();
    return EditableLinkBehavior::Default;
}

NODELETE WebCore::TextDirectionSubmenuInclusionBehavior core(WebTextDirectionSubmenuInclusionBehavior behavior)
{
    using namespace WebCore;
    switch (behavior) {
        case WebTextDirectionSubmenuNeverIncluded:
            return TextDirectionSubmenuInclusionBehavior::NeverIncluded;
        case WebTextDirectionSubmenuAutomaticallyIncluded:
            return TextDirectionSubmenuInclusionBehavior::AutomaticallyIncluded;
        case WebTextDirectionSubmenuAlwaysIncluded:
            return TextDirectionSubmenuInclusionBehavior::AlwaysIncluded;
    }
    ASSERT_NOT_REACHED();
    return TextDirectionSubmenuInclusionBehavior::NeverIncluded;
}

#if PLATFORM(IOS_FAMILY)

Vector<Vector<RefPtr<StringImpl>>> vectorForDictationPhrasesArray(NSArray *dictationPhrases)
{
    Vector<Vector<RefPtr<StringImpl>>> result;

    for (RetainPtr phrase : makeVector<RetainPtr<NSArray>>(dictationPhrases)) {
        result.append(makeVector(phrase.get(), [](id interpretation) -> std::optional<RefPtr<StringImpl>> {
            RetainPtr string = dynamic_objc_cast<NSString>(interpretation);
            if (!string)
                return std::nullopt;
            return StringImpl::create(string.get());
        }));
    }
    
    return result;
}

#endif

@implementation WebFrame (WebInternal)

SUPPRESS_NODELETE WebCore::LocalFrame* core(WebFrame *frame)
{
    return frame ? frame->_private->coreFrame : 0;
}

WebFrame *kit(WebCore::LocalFrame* frame)
{
    if (!frame)
        return nil;

    auto& frameLoaderClient = frame->loader().client();
    if (frameLoaderClient.isEmptyFrameLoaderClient())
        return nil;

    return downcast<WebFrameLoaderClient>(frameLoaderClient).webFrame();
}

SUPPRESS_NODELETE WebCore::Page* core(WebView *webView)
{
    return [webView page];
}

WebView *kit(WebCore::Page* page)
{
    if (!page)
        return nil;

    if (page->chrome().client().isEmptyChromeClient())
        return nil;

    return downcast<WebChromeClient>(page->chrome().client()).webView();
}

WebView *getWebView(WebFrame *webFrame)
{
    RefPtr coreFrame = core(webFrame);
    if (!coreFrame)
        return nil;
    return kit(protect(coreFrame->page()));
}

+ (Ref<WebCore::LocalFrame>)_createFrameWithPage:(WebCore::Page&)page frameName:(AtomStringImpl*)name frameView:(WebFrameView *)frameView ownerElement:(WebCore::HTMLFrameOwnerElement&)ownerElement
{
    RetainPtr webView = kit(&page);

    RetainPtr<WebFrame> frame = adoptNS([[self alloc] _initWithWebFrameView:frameView webView:webView.get()]);

    auto effectiveSandboxFlags = ownerElement.sandboxFlags();
    if (RefPtr parentLocalFrame = ownerElement.document().frame())
        effectiveSandboxFlags.add(parentLocalFrame->effectiveSandboxFlags());
    auto effectiveReferrerPolicy = WebCore::resolveEmptyReferrerPolicy(ownerElement.referrerPolicy(), protect(ownerElement.document())->referrerPolicy());

    auto coreFrame = WebCore::LocalFrame::createSubframe(page, [frame] (auto&, auto& frameLoader) {
        return makeUniqueRefWithoutRefCountedCheck<WebFrameLoaderClient>(frameLoader, frame.get());
    }, WebCore::generateFrameIdentifier(), effectiveSandboxFlags, effectiveReferrerPolicy, ownerElement, WebCore::FrameTreeSyncData::create());
    frame->_private->coreFrame = coreFrame.ptr();

    coreFrame.get().tree().setSpecifiedName(name);

    coreFrame.get().init();

    [webView.get() _setZoomMultiplier:[webView.get() _realZoomMultiplier] isTextOnly:[webView.get() _realZoomMultiplierIsTextOnly]];

    if (RefPtr controller = [webView.get() inspectorController]) {
        frame->_private->webPageInspectorController = controller.get();
        controller->frameCreated(coreFrame.get());
    }

    return coreFrame;
}

+ (void)_createMainFrameWithPage:(WebCore::Page*)page frameName:(AtomStringImpl*)name frameView:(WebFrameView *)frameView
{
    RetainPtr webView = kit(page);

    RetainPtr<WebFrame> frame = adoptNS([[self alloc] _initWithWebFrameView:frameView webView:webView.get()]);
    RefPtr localMainFrame = dynamicDowncast<WebCore::LocalFrame>(page->mainFrame());
    if (!localMainFrame)
        return;
    frame->_private->coreFrame = localMainFrame.get();
    downcast<WebFrameLoaderClient>(localMainFrame->loader().client()).setWebFrame(*frame.get());

    localMainFrame->tree().setSpecifiedName(name);
    localMainFrame->init();

    [webView.get() _setZoomMultiplier:[webView.get() _realZoomMultiplier] isTextOnly:[webView.get() _realZoomMultiplierIsTextOnly]];

    frame->_private->webPageInspectorController = [webView.get() inspectorController];
    protect([webView.get() inspectorController])->frameCreated(*localMainFrame);
}

+ (Ref<WebCore::LocalFrame>)_createSubframeWithOwnerElement:(WebCore::HTMLFrameOwnerElement&)ownerElement page:(WebCore::Page&)page frameName:(AtomStringImpl*)name frameView:(WebFrameView *)frameView
{
    return [self _createFrameWithPage:page frameName:name frameView:frameView ownerElement:ownerElement];
}

- (BOOL)_isIncludedInWebKitStatistics
{
    return _private && _private->includedInWebKitStatistics;
}

#if PLATFORM(IOS_FAMILY)
static RetainPtr<NSURL> createUniqueWebDataURL();

+ (void)_createMainFrameWithSimpleHTMLDocumentWithPage:(WebCore::Page*)page frameView:(WebFrameView *)frameView style:(NSString *)style
{
    RefPtr localMainFrame = dynamicDowncast<WebCore::LocalFrame>(page->mainFrame());
    if (!localMainFrame)
        return;
    RetainPtr webView = kit(page);
    
    RetainPtr<WebFrame> frame = adoptNS([[self alloc] _initWithWebFrameView:frameView webView:webView]);
    frame->_private->coreFrame = localMainFrame.get();
    downcast<WebFrameLoaderClient>(localMainFrame->loader().client()).setWebFrame(*frame.get());

    protect(frame.get()->_private->coreFrame.get())->initWithSimpleHTMLDocument(AtomStringImpl::add((__bridge CFStringRef)style).get(), createUniqueWebDataURL().get());
}
#endif

- (void)_attachScriptDebugger
{
    Ref windowProxy = _private->coreFrame->windowProxy();

    // Calling ScriptController::globalObject() would create a window proxy, and dispatch corresponding callbacks, which may be premature
    // if the script debugger is attached before a document is created. These calls use the debuggerWorldSingleton(), we will need to pass a world
    // to be able to debug isolated worlds.
    if (!windowProxy->existingJSWindowProxy(WebCore::debuggerWorldSingleton()))
        return;

    auto* globalObject = windowProxy->globalObject(WebCore::debuggerWorldSingleton());
    if (!globalObject)
        return;

    if (_private->scriptDebugger) {
        ASSERT(_private->scriptDebugger.get() == globalObject->debugger());
        return;
    }

    _private->scriptDebugger = makeUnique<WebScriptDebugger>(globalObject);
}

- (void)_detachScriptDebugger
{
    _private->scriptDebugger = nullptr;
}

- (id)_initWithWebFrameView:(WebFrameView *)fv webView:(WebView *)v
{
    self = [super init];
    if (!self)
        return nil;

    _private = adoptNS([[WebFramePrivate alloc] init]);

    // Set includedInWebKitStatistics before calling WebFrameView _setWebFrame, since
    // it calls WebFrame _isIncludedInWebKitStatistics.
    if ((_private->includedInWebKitStatistics = [[v class] shouldIncludeInWebKitStatistics]))
        ++WebFrameCount;

    if (fv) {
        [protect(_private) setWebFrameView:fv];
        [fv _setWebFrame:self];
    }

    _private->shouldCreateRenderers = YES;

    return self;
}

- (void)_clearCoreFrame
{
    if (RefPtr controller = _private->webPageInspectorController.get())
        controller->willDestroyFrame(protect(*_private->coreFrame));
    _private->webPageInspectorController = nullptr;

    _private->coreFrame = nullptr;
}

- (WebHTMLView *)_webHTMLDocumentView
{
    id documentView = [_private->webFrameView documentView];    
    return [documentView isKindOfClass:[WebHTMLView class]] ? (WebHTMLView *)documentView : nil;
}

- (void)_updateBackgroundAndUpdatesWhileOffscreen
{
    RetainPtr webView = getWebView(self);
    BOOL drawsBackground = [webView.get() drawsBackground];
#if !PLATFORM(IOS_FAMILY)
    NSColor *backgroundColor = [webView.get() backgroundColor];
#else
    RetainPtr backgroundColor = [webView.get() backgroundColor];
#endif

    auto coreFrame = _private->coreFrame;
    for (RefPtr<WebCore::Frame> abstractFrame = coreFrame.get(); abstractFrame; abstractFrame = abstractFrame->tree().traverseNext(coreFrame)) {
        RefPtr frame = dynamicDowncast<WebCore::LocalFrame>(abstractFrame);
        if (!frame)
            continue;
        // Don't call setDrawsBackground:YES here because it may be NO because of a load
        // in progress; WebFrameLoaderClient keeps it set to NO during the load process.
        RetainPtr webFrame = kit(frame.get());
        if (!drawsBackground)
            [[[webFrame.get() frameView] _scrollView] setDrawsBackground:NO];
#if !PLATFORM(IOS_FAMILY)
        [[[webFrame.get() frameView] _scrollView] setBackgroundColor:backgroundColor];
#endif

        if (RefPtr view = frame->view()) {
            view->setTransparent(!drawsBackground);
#if !PLATFORM(IOS_FAMILY)
            auto color = WebCore::colorFromCocoaColor([backgroundColor colorUsingColorSpace:NSColorSpace.deviceRGBColorSpace]);
#else
            WebCore::Color color(WebCore::roundAndClampToSRGBALossy(backgroundColor));
#endif
            view->setBaseBackgroundColor(color);
            view->setShouldUpdateWhileOffscreen([webView.get() shouldUpdateWhileOffscreen]);
        }
    }
}

- (void)_setInternalLoadDelegate:(id)internalLoadDelegate
{
    _private->internalLoadDelegate = internalLoadDelegate;
}

- (id)_internalLoadDelegate
{
    return _private->internalLoadDelegate;
}

- (void)_unmarkAllBadGrammar
{
    auto coreFrame = _private->coreFrame;
    for (RefPtr<WebCore::Frame> abstractFrame = coreFrame.get(); abstractFrame; abstractFrame = abstractFrame->tree().traverseNext(coreFrame)) {
        RefPtr frame = dynamicDowncast<WebCore::LocalFrame>(abstractFrame);
        if (!frame)
            continue;
        if (RefPtr document = frame->document())
            protect(document->markers())->removeMarkers(WebCore::DocumentMarkerType::Grammar);
    }
}

- (void)_unmarkAllMisspellings
{
#if !PLATFORM(IOS_FAMILY)
    auto coreFrame = _private->coreFrame;
    for (RefPtr<WebCore::Frame> abstractFrame = coreFrame.get(); abstractFrame; abstractFrame = abstractFrame->tree().traverseNext(coreFrame)) {
        RefPtr frame = dynamicDowncast<WebCore::LocalFrame>(abstractFrame);
        if (!frame)
            continue;
        if (RefPtr document = frame->document())
            protect(document->markers())->removeMarkers(WebCore::DocumentMarkerType::Spelling);
    }
#endif
}

- (BOOL)_hasSelection
{
    id documentView = [_private->webFrameView documentView];    

    // optimization for common case to avoid creating potentially large selection string
    if ([documentView isKindOfClass:[WebHTMLView class]])
        if (auto coreFrame = _private->coreFrame)
            return coreFrame->selection().isRange();

    if ([documentView conformsToProtocol:@protocol(WebDocumentText)])
        return [[documentView selectedString] length] > 0;
    
    return NO;
}

- (void)_clearSelection
{
    id documentView = [_private->webFrameView documentView];    
    if ([documentView conformsToProtocol:@protocol(WebDocumentText)])
        [documentView deselectAll];
}

#if ASSERT_ENABLED
- (BOOL)_atMostOneFrameHasSelection
{
    // FIXME: 4186050 is one known case that makes this debug check fail.
    BOOL found = NO;
    auto coreFrame = _private->coreFrame;
    for (WebCore::Frame* abstractFrame = coreFrame; abstractFrame; abstractFrame = abstractFrame->tree().traverseNext(coreFrame)) {
        auto* frame = dynamicDowncast<WebCore::LocalFrame>(abstractFrame);
        if (!frame)
            continue;
        if ([protect(kit(frame)) _hasSelection]) {
            if (found)
                return NO;
            found = YES;
        }
    }
    return YES;
}
#endif // ASSERT_ENABLED

- (WebFrame *)_findFrameWithSelection
{
    auto coreFrame = _private->coreFrame;
    for (RefPtr<WebCore::Frame> abstractFrame = coreFrame.get(); abstractFrame; abstractFrame = abstractFrame->tree().traverseNext(coreFrame)) {
        RefPtr frame = dynamicDowncast<WebCore::LocalFrame>(abstractFrame);
        if (!frame)
            continue;
        RetainPtr webFrame = kit(frame.get());
        if ([webFrame.get() _hasSelection])
            return webFrame.autorelease();
    }
    return nil;
}

- (void)_clearSelectionInOtherFrames
{
    // We rely on WebDocumentSelection protocol implementors to call this method when they become first 
    // responder. It would be nicer to just notice first responder changes here instead, but there's no 
    // notification sent when the first responder changes in general (Radar 2573089).
    RetainPtr frameWithSelection = [[protect(getWebView(self)) mainFrame] _findFrameWithSelection];
    if (frameWithSelection != self)
        [frameWithSelection _clearSelection];

    // While we're in the general area of selection and frames, check that there is only one now.
    ASSERT([[getWebView(self) mainFrame] _atMostOneFrameHasSelection]);
}

- (WebDataSource *)_dataSource
{
    return dataSource(_private->coreFrame->loader().documentLoader());
}

#if PLATFORM(IOS_FAMILY)

- (BOOL)_isCommitting
{
    return _private->isCommitting;
}

- (void)_setIsCommitting:(BOOL)value
{
    _private->isCommitting = value;
}

#endif

- (NSString *)_selectedString
{
    RefPtr coreFrame = _private->coreFrame.get();
    return createNSString(coreFrame->displayStringModifiedByEncoding(protect(coreFrame->editor())->selectedText())).autorelease();
}

- (NSString *)_stringForRange:(DOMRange *)range
{
    if (!range)
        return @"";
    return createNSString(plainText(makeSimpleRange(protect(*core(range))), { }, true)).autorelease();
}

- (OptionSet<WebCore::PaintBehavior>)_paintBehaviorForDestinationContext:(CGContextRef)context
{
#if PLATFORM(MAC)
    // -currentContextDrawingToScreen returns YES for bitmap contexts.
    BOOL isPrinting = ![NSGraphicsContext currentContextDrawingToScreen];
    if (isPrinting)
        return OptionSet<WebCore::PaintBehavior>(WebCore::PaintBehavior::FlattenCompositingLayers) | WebCore::PaintBehavior::Snapshotting;
#endif

    if (CGContextGetType(context) != kCGContextTypeBitmap && CGContextGetType(context) != kCGContextTypeDisplayList)
        return WebCore::PaintBehavior::Normal;

    // If we're drawing into a bitmap, we could be snapshotting or drawing into a layer-backed view.
    if (WebHTMLView *documentView = [self _webHTMLDocumentView]) {
#if PLATFORM(IOS_FAMILY)
        return [[documentView window] isInSnapshottingPaint] ? WebCore::PaintBehavior::Snapshotting : WebCore::PaintBehavior::Normal;
#endif
#if PLATFORM(MAC)
        // Even if we are layer-backed, we may be painting into an offscreen context.
        // We can be sure it's an offscreen context if we are not parented in a window, so exclude that case.
        // This does not cover all cases, such as a parented view being painted into an offscreen context.
        if ([documentView _web_isDrawingIntoLayer] && documentView.window)
            return WebCore::PaintBehavior::Normal;
#endif
    }

    return OptionSet<WebCore::PaintBehavior>(WebCore::PaintBehavior::FlattenCompositingLayers) | WebCore::PaintBehavior::Snapshotting;
}

- (void)_drawRect:(NSRect)rect contentsOnly:(BOOL)contentsOnly
{
#if !PLATFORM(IOS_FAMILY)
    ASSERT([[NSGraphicsContext currentContext] isFlipped]);

    RetainPtr<CGContextRef> ctx = [[NSGraphicsContext currentContext] CGContext];
#else
    RetainPtr<CGContextRef> ctx = WKGetCurrentGraphicsContext();
#endif
    WebCore::GraphicsContextCG context(ctx.get());
    RefPtr view = _private->coreFrame->view();
    
    OptionSet<WebCore::PaintBehavior> oldBehavior = view->paintBehavior();
    OptionSet<WebCore::PaintBehavior> paintBehavior = oldBehavior;
    
    if (RefPtr parentFrame = dynamicDowncast<WebCore::LocalFrame>(_private->coreFrame->tree().parent())) {
        // For subframes, we need to inherit the paint behavior from our parent
        if (RefPtr parentView = parentFrame ? parentFrame->view() : nullptr) {
            constexpr OptionSet<WebCore::PaintBehavior> flagsToCopy { WebCore::PaintBehavior::FlattenCompositingLayers, WebCore::PaintBehavior::Snapshotting, WebCore::PaintBehavior::DefaultAsynchronousImageDecode, WebCore::PaintBehavior::ForceSynchronousImageDecode };
            paintBehavior.add(parentView->paintBehavior() & flagsToCopy);
        }
    } else
        paintBehavior.add([self _paintBehaviorForDestinationContext:ctx.get()]);
        
    view->setPaintBehavior(paintBehavior);

    if (contentsOnly)
        view->paintContents(context, WebCore::enclosingIntRect(rect));
    else
        view->paint(context, WebCore::enclosingIntRect(rect));

    view->setPaintBehavior(oldBehavior);
}

- (BOOL)_getVisibleRect:(NSRect*)rect
{
    ASSERT_ARG(rect, rect);
    if (RefPtr ownerRenderer = _private->coreFrame->ownerRenderer()) {
        if (ownerRenderer->needsLayout())
            return NO;
        *rect = ownerRenderer->pixelSnappedAbsoluteClippedOverflowRect();
        return YES;
    }

    return NO;
}

- (NSString *)_stringByEvaluatingJavaScriptFromString:(NSString *)string
{
    return [self _stringByEvaluatingJavaScriptFromString:string forceUserGesture:true];
}

- (NSString *)_stringByEvaluatingJavaScriptFromString:(NSString *)string forceUserGesture:(BOOL)forceUserGesture
{
    if (!string)
        return @"";

    RELEASE_ASSERT(isMainThread());

    ASSERT(_private->coreFrame->document());
    RetainPtr<WebFrame> strongSelf(self); // Executing arbitrary JavaScript can destroy the frame.
    
#if PLATFORM(IOS_FAMILY)
    ASSERT(WebThreadIsLockedOrDisabled());
    auto* lexicalGlobalObject = protect(_private->coreFrame->script())->globalObject(WebCore::mainThreadNormalWorldSingleton());
    JSC::JSLockHolder jscLock(lexicalGlobalObject);
#endif

    JSC::JSValue result = protect(_private->coreFrame->script())->executeScriptIgnoringException(StringImpl::create(string).get(), JSC::SourceTaintedOrigin::Untainted, forceUserGesture);

    if (!_private->coreFrame) // In case the script removed our frame from the page.
        return @"";

    // This bizarre set of rules matches behavior from WebKit for Safari 2.0.
    // If you don't like it, use -[WebScriptObject evaluateWebScript:] or 
    // JSEvaluateScript instead, since they have less surprising semantics.
    if (!result || (!result.isBoolean() && !result.isString() && !result.isNumber()))
        return @"";

#if !PLATFORM(IOS_FAMILY)
    auto* lexicalGlobalObject = protect(_private->coreFrame->script())->globalObject(WebCore::mainThreadNormalWorldSingleton());
    JSC::JSLockHolder lock(lexicalGlobalObject);
#endif
    return createNSString(result.toWTFString(lexicalGlobalObject)).autorelease();
}

- (NSRect)_caretRectAtPosition:(const WebCore::Position&)pos affinity:(NSSelectionAffinity)affinity
{
    WebCore::VisiblePosition visiblePosition(pos, static_cast<WebCore::Affinity>(affinity));
    return visiblePosition.absoluteCaretBounds();
}

- (NSRect)_firstRectForDOMRange:(DOMRange *)range
{
    if (!range)
        return CGRectZero;
    return protect(protect(_private->coreFrame.get())->editor())->firstRectForRange(makeSimpleRange(protect(*core(range))));
}

- (void)_scrollDOMRangeToVisible:(DOMRange *)range
{
    bool insideFixed = false; // FIXME: get via firstRectForRange().
    NSRect rangeRect = [self _firstRectForDOMRange:range];
    RefPtr startNode = core([range startContainer]);
        
    if (CheckedPtr renderer = startNode ? startNode->renderer() : nullptr) {
#if !PLATFORM(IOS_FAMILY)
        WebCore::LocalFrameView::scrollRectToVisible(WebCore::enclosingIntRect(rangeRect), *renderer, insideFixed, { WebCore::SelectionRevealMode::Reveal, WebCore::ScrollAlignment::alignToEdgeIfNeeded, WebCore::ScrollAlignment::alignToEdgeIfNeeded, WebCore::ShouldAllowCrossOriginScrolling::Yes });
#else
        if (CheckedPtr layer = renderer->enclosingLayer()) {
            WebCore::LocalFrameView::scrollRectToVisible(WebCore::enclosingIntRect(rangeRect), *renderer, insideFixed, { WebCore::SelectionRevealMode::Reveal, WebCore::ScrollAlignment::alignToEdgeIfNeeded, WebCore::ScrollAlignment::alignToEdgeIfNeeded, WebCore::ShouldAllowCrossOriginScrolling::Yes });
            CheckedRef selection = _private->coreFrame->selection();
            selection->setCaretRectNeedsUpdate();
            selection->updateAppearance();
        }
#endif
    }
}

#if PLATFORM(IOS_FAMILY)
- (void)_scrollDOMRangeToVisible:(DOMRange *)range withInset:(CGFloat)inset
{
    bool insideFixed = false; // FIXME: get via firstRectForRange().
    NSRect rangeRect = [self _firstRectForDOMRange:range];
    rangeRect.origin.x += inset;
    rangeRect.origin.y += inset;
    rangeRect.size.width -= 2 * inset;
    rangeRect.size.height -= 2 * inset;
    RefPtr startNode = core([range startContainer]);

    if (CheckedPtr renderer = startNode ? startNode->renderer() : nullptr) {
        if (CheckedPtr layer = renderer->enclosingLayer()) {
            WebCore::LocalFrameView::scrollRectToVisible(WebCore::enclosingIntRect(rangeRect), *renderer, insideFixed, { WebCore::SelectionRevealMode::Reveal, WebCore::ScrollAlignment::alignToEdgeIfNeeded, WebCore::ScrollAlignment::alignToEdgeIfNeeded, WebCore::ShouldAllowCrossOriginScrolling::Yes });

            if (RefPtr coreFrame = core(self)) {
                CheckedRef frameSelection = coreFrame->selection();
                frameSelection->setCaretRectNeedsUpdate();
                frameSelection->updateAppearance();
            }
        }
    }
}
#endif

- (BOOL)_needsLayout
{
    return _private->coreFrame->view() ? protect(_private->coreFrame->view())->needsLayout() : false;
}

#if !PLATFORM(IOS_FAMILY)
- (DOMRange *)_rangeByAlteringCurrentSelection:(WebCore::FrameSelection::Alteration)alteration direction:(WebCore::SelectionDirection)direction granularity:(WebCore::TextGranularity)granularity
{
    if (_private->coreFrame->selection().isNone())
        return nil;

    WebCore::FrameSelection selection;
    selection.setSelection(_private->coreFrame->selection().selection());
    selection.modify(alteration, direction, granularity);
    return kit(selection.selection().toNormalizedRange());
}
#endif

- (WebCore::TextGranularity)_selectionGranularity
{
    return _private->coreFrame->selection().granularity();
}

- (NSRange)_convertToNSRange:(const WebCore::SimpleRange&)range
{
    auto frame = _private->coreFrame;
    if (!frame)
        return NSMakeRange(NSNotFound, 0);

    RefPtr element = protect(frame->selection())->rootEditableElementOrDocumentElement();
    if (!element)
        return NSMakeRange(NSNotFound, 0);

    return characterRange(makeBoundaryPointBeforeNodeContents(*element), range);
}

- (std::optional<WebCore::SimpleRange>)_convertToDOMRange:(NSRange)nsrange
{
    return [self _convertToDOMRange:nsrange rangeIsRelativeTo:WebRangeIsRelativeTo::EditableRoot];
}

- (std::optional<WebCore::SimpleRange>)_convertToDOMRange:(NSRange)range rangeIsRelativeTo:(WebRangeIsRelativeTo)rangeIsRelativeTo
{
    if (range.location == NSNotFound)
        return std::nullopt;

    if (rangeIsRelativeTo == WebRangeIsRelativeTo::EditableRoot) {
        // Our critical assumption is that this code path is only called by input methods that
        // concentrate on a given area containing the selection
        // We have to do this because of text fields and textareas. The DOM for those is not
        // directly in the document DOM, so serialization is problematic. Our solution is
        // to use the root editable element of the selection start as the positional base.
        // That fits with AppKit's idea of an input context.
        RefPtr element = protect(_private->coreFrame->selection())->rootEditableElementOrDocumentElement();
        if (!element)
            return std::nullopt;
        return resolveCharacterRange(makeRangeSelectingNodeContents(*element), range);
    }

    ASSERT(rangeIsRelativeTo == WebRangeIsRelativeTo::Paragraph);

    auto paragraphStart = makeBoundaryPoint(startOfParagraph(_private->coreFrame->selection().selection().visibleStart()));
    if (!paragraphStart)
        return std::nullopt;

    auto scopeEnd = makeBoundaryPointAfterNodeContents(protect(paragraphStart->container->treeScope().rootNode()));
    return WebCore::resolveCharacterRange({ WTF::move(*paragraphStart), WTF::move(scopeEnd) }, range);
}

- (DOMRange *)_convertNSRangeToDOMRange:(NSRange)nsrange
{
    return kit([self _convertToDOMRange:nsrange]);
}

- (NSRange)_convertDOMRangeToNSRange:(DOMRange *)range
{
    if (!range)
        return NSMakeRange(NSNotFound, 0);
    return [self _convertToNSRange:makeSimpleRange(protect(*core(range)))];
}

- (DOMRange *)_markDOMRange
{
    return kit(protect(protect(_private->coreFrame.get())->editor())->mark().toNormalizedRange());
}

- (DOMDocumentFragment *)_documentFragmentWithMarkupString:(NSString *)markupString baseURLString:(NSString *)baseURLString
{
    auto frame = _private->coreFrame;
    if (!frame)
        return nil;

    RefPtr document = frame->document();
    if (!document)
        return nil;

    return kit(createFragmentFromMarkup(*document, StringImpl::create(markupString).get(), StringImpl::create(baseURLString).get(), { }).ptr());
}

- (DOMDocumentFragment *)_documentFragmentWithNodesAsParagraphs:(NSArray *)nodes
{
    auto frame = _private->coreFrame;
    if (!frame)
        return nil;

    RefPtr document = frame->document();
    if (!document)
        return nil;

    NSEnumerator *nodeEnum = [nodes objectEnumerator];
    Vector<RefPtr<WebCore::Node>> nodesVector;
    RetainPtr<DOMNode> node;
    while ((node = checked_objc_cast<DOMNode>([nodeEnum nextObject])))
        nodesVector.append(core(node));

    auto fragment = document->createDocumentFragment();

    for (auto& node : borrow(nodesVector)) {
        auto element = createDefaultParagraphElement(*document);
        element->appendChild(*node);
        fragment->appendChild(element);
    }

    return kit(fragment.ptr());
}

- (void)_replaceSelectionWithNode:(DOMNode *)node selectReplacement:(BOOL)selectReplacement smartReplace:(BOOL)smartReplace matchStyle:(BOOL)matchStyle
{
    RetainPtr fragment = kit(protect(_private->coreFrame->document())->createDocumentFragment().ptr());
    [fragment.get() appendChild:node];
    [self _replaceSelectionWithFragment:fragment.get() selectReplacement:selectReplacement smartReplace:smartReplace matchStyle:matchStyle];
}

- (void)_insertParagraphSeparatorInQuotedContent
{
    if (_private->coreFrame->selection().isNone())
        return;

    protect(protect(_private->coreFrame.get())->editor())->insertParagraphSeparatorInQuotedContent();
}

- (WebCore::VisiblePosition)_visiblePositionForPoint:(NSPoint)point
{
    // FIXME: Someone with access to Apple's sources could remove this needless wrapper call.
    return protect(_private->coreFrame.get())->visiblePositionForPoint(WebCore::IntPoint(point));
}

- (DOMRange *)_characterRangeAtPoint:(NSPoint)point
{
    return kit(protect(_private->coreFrame.get())->rangeForPoint(WebCore::IntPoint(point)));
}

- (DOMCSSStyleDeclaration *)_typingStyle
{
    if (!_private->coreFrame)
        return nil;
    RefPtr<WebCore::MutableStyleProperties> typingStyle = protect(_private->coreFrame->selection())->copyTypingStyle();
    if (!typingStyle)
        return nil;
    return kit(&typingStyle->ensureCSSStyleProperties());
}

- (void)_setTypingStyle:(DOMCSSStyleDeclaration *)style withUndoAction:(WebCore::EditAction)undoAction
{
    if (!_private->coreFrame || !style)
        return;

    RefPtr styleProperties = dynamicDowncast<WebCore::CSSStyleProperties>(core(style));
    if (!styleProperties)
        return;

    // FIXME: We shouldn't have to create a copy here.
    Ref<WebCore::MutableStyleProperties> properties(styleProperties->copyProperties());
    protect(protect(_private->coreFrame.get())->editor())->computeAndSetTypingStyle(properties.get(), undoAction);
}

#if ENABLE(DRAG_SUPPORT) && PLATFORM(MAC)
- (void)_dragSourceEndedAt:(NSPoint)windowLoc operation:(NSDragOperation)dragOperationMask
{
    if (!_private->coreFrame)
        return;
    RefPtr view = _private->coreFrame->view();
    if (!view)
        return;
    // FIXME: These are fake modifier keys here, but they should be real ones instead.
    WebCore::PlatformMouseEvent event(WebCore::IntPoint(windowLoc), WebCore::IntPoint(WebCore::globalPoint(windowLoc, [protect(view->platformWidget()) window])),
        WebCore::MouseButton::Left, WebCore::PlatformEvent::Type::MouseMoved, 0, { }, MonotonicTime::now(), WebCore::ForceAtClick, WebCore::SyntheticClickType::NoTap, WebCore::MouseEventInputSource::Default);
    protect(_private->coreFrame->eventHandler())->dragSourceEndedAt(event, coreDragOperationMask(dragOperationMask));
}
#endif // ENABLE(DRAG_SUPPORT) && PLATFORM(MAC)

- (BOOL)_canProvideDocumentSource
{
    auto frame = _private->coreFrame;
    RefPtr<StringImpl> mimeType = frame->document()->loader()->writer().mimeType();
    RefPtr pluginData = frame->page() ? &protect(frame->page())->pluginData() : nullptr;

    if (WebCore::MIMETypeRegistry::isTextMIMEType(mimeType)
        || WebCore::Image::supportsType(mimeType)
        || (pluginData && pluginData->supportsWebVisibleMimeType(mimeType, WebCore::PluginData::AllPlugins))
        || (pluginData && pluginData->supportsWebVisibleMimeType(mimeType, WebCore::PluginData::OnlyApplicationPlugins)))
        return NO;

    return YES;
}

- (BOOL)_canSaveAsWebArchive
{
    // Currently, all documents that we can view source for
    // (HTML and XML documents) can also be saved as web archives
    return [self _canProvideDocumentSource];
}

- (void)_commitData:(NSData *)data
{
    // FIXME: This really should be a setting.
    RefPtr document = _private->coreFrame->document();
    document->setShouldCreateRenderers(_private->shouldCreateRenderers);

    protect(protect(_private->coreFrame.get())->loader().documentLoader())->commitData(WebCore::SharedBuffer::create(data));
}

@end

@implementation WebFrame (WebPrivate)

// FIXME: This exists only as a convenience for Safari, consider moving there.
- (BOOL)_isDescendantOfFrame:(WebFrame *)ancestor
{
    auto coreFrame = _private->coreFrame;
    return coreFrame && coreFrame->tree().isDescendantOf(core(ancestor));
}

- (void)_setShouldCreateRenderers:(BOOL)shouldCreateRenderers
{
    _private->shouldCreateRenderers = shouldCreateRenderers;
}

#if !PLATFORM(IOS_FAMILY)
- (NSColor *)_bodyBackgroundColor
#else
- (CGColorRef)_bodyBackgroundColor
#endif
{
    RefPtr document = _private->coreFrame->document();
    if (!document)
        return nil;
    RefPtr body = document->bodyOrFrameset();
    if (!body)
        return nil;
    CheckedPtr bodyRenderer = body->renderer();
    if (!bodyRenderer)
        return nil;
    auto color = protect(bodyRenderer->style())->visitedDependentUsedBackgroundColorApplyingColorFilter();
    if (!color.isValid())
        return nil;
#if !PLATFORM(IOS_FAMILY)
    return cocoaColor(color).autorelease();
#else
    return cachedCGColor(color).autorelease();
#endif
}

- (BOOL)_isFrameSet
{
    RefPtr document = _private->coreFrame->document();
    return document && document->isFrameSet();
}

- (BOOL)_firstLayoutDone
{
    return _private->coreFrame->loader().stateMachine().firstLayoutDone();
}

- (BOOL)_isVisuallyNonEmpty
{
    if (auto* view = _private->coreFrame->view())
        return view->isVisuallyNonEmpty();
    return NO;
}

NODELETE static WebFrameLoadType toWebFrameLoadType(WebCore::FrameLoadType frameLoadType)
{
    using namespace WebCore;
    switch (frameLoadType) {
    case FrameLoadType::Standard:
        return WebFrameLoadTypeStandard;
    case FrameLoadType::Back:
        return WebFrameLoadTypeBack;
    case FrameLoadType::Forward:
        return WebFrameLoadTypeForward;
    case FrameLoadType::IndexedBackForward:
        return WebFrameLoadTypeIndexedBackForward;
    case FrameLoadType::Reload:
        return WebFrameLoadTypeReload;
    case FrameLoadType::Same:
        return WebFrameLoadTypeSame;
    case FrameLoadType::RedirectWithLockedBackForwardList:
        return WebFrameLoadTypeInternal;
    case FrameLoadType::NavigationAPIReplace:
        // NOTE: WebKitLegacy does not support the Navigation API. This case is
        // present just to ensure a successful build.
        RELEASE_ASSERT_NOT_REACHED();
    case FrameLoadType::MultipartReplace:
        return WebFrameLoadTypeReplace;
    case FrameLoadType::ReloadFromOrigin:
    case FrameLoadType::ReloadExpiredOnly:
        // NOTE: reloading via remote inspection may trigger ReloadExpiredOnly, but otherwise
        // it is not a supported load type as it was added after WebKit1 became WebKitLegacy.
        return WebFrameLoadTypeReloadFromOrigin;
    }
}

- (WebFrameLoadType)_loadType
{
    return toWebFrameLoadType(_private->coreFrame->loader().loadType());
}

#if PLATFORM(IOS_FAMILY)

- (BOOL)needsLayout
{
    // Needed for Mail <rdar://problem/6228038>
    return _private->coreFrame ? [self _needsLayout] : NO;
}

- (void)_setLoadsSynchronously:(BOOL)flag
{
    _private->coreFrame->loader().setLoadsSynchronously(flag);
}

- (BOOL)_loadsSynchronously
{
    return _private->coreFrame->loader().loadsSynchronously();
}

- (NSArray *)_rectsForRange:(DOMRange *)range
{
    return range ? range.textRects : @[];
}

- (DOMRange *)_selectionRangeForFirstPoint:(CGPoint)first secondPoint:(CGPoint)second
{
    auto firstPosition = [self _visiblePositionForPoint:first];
    auto secondPosition = [self _visiblePositionForPoint:second];
    return kit(WebCore::VisibleSelection(firstPosition, secondPosition).toNormalizedRange());
}

- (DOMRange *)_selectionRangeForPoint:(CGPoint)point
{
    return kit(WebCore::VisibleSelection([self _visiblePositionForPoint:point]).toNormalizedRange());
}

#endif // PLATFORM(IOS_FAMILY)

- (NSRange)_selectedNSRange
{
    auto range = _private->coreFrame->selection().selection().toNormalizedRange();
    if (!range)
        return NSMakeRange(NSNotFound, 0);
    return [self _convertToNSRange:*range];
}

- (void)_selectNSRange:(NSRange)range
{
    if (auto domRange = [self _convertToDOMRange:range])
        protect(_private->coreFrame->selection())->setSelection(WebCore::VisibleSelection(*domRange));
}

- (BOOL)_isDisplayingStandaloneImage
{
    RefPtr document = _private->coreFrame->document();
    return document && document->isImageDocument();
}

- (unsigned)_pendingFrameUnloadEventCount
{
    return protect(protect(_private->coreFrame->document())->window())->pendingUnloadEventListeners();
}

#if PLATFORM(IOS_FAMILY)

- (void)setTimeoutsPaused:(BOOL)flag
{
    if ([self _webHTMLDocumentView]) {
        if (RefPtr coreFrame = _private->coreFrame.get())
            coreFrame->setTimersPaused(flag);
    }
}

- (void)setPluginsPaused:(BOOL)flag
{
    RetainPtr webView = getWebView(self);
    if (!webView)
        return;

    if (flag)
        [webView _stopAllPlugIns];
    else
        [webView _startAllPlugIns];
}

- (void)prepareForPause
{
    if ([self _webHTMLDocumentView]) {
        if (RefPtr coreFrame = _private->coreFrame.get())
            coreFrame->dispatchPageHideEventBeforePause();
    }
}

- (void)resumeFromPause
{
    if ([self _webHTMLDocumentView]) {
        if (RefPtr coreFrame = _private->coreFrame.get())
            coreFrame->dispatchPageShowEventBeforeResume();
    }
}

- (void)selectNSRange:(NSRange)range
{
    [self _selectNSRange:range];
}

- (void)selectWithoutClosingTypingNSRange:(NSRange)range
{
    if (auto domRange = [self _convertToDOMRange:range]) {
        protect(_private->coreFrame->selection())->setSelection(*domRange, { });
        protect(protect(_private->coreFrame.get())->editor())->ensureLastEditCommandHasCurrentSelectionIfOpenForMoreTyping();
    }
}

- (NSRange)selectedNSRange
{
    return [self _selectedNSRange];
}

- (void)forceLayoutAdjustingViewSize:(BOOL)adjust
{
    RefPtr view = _private->coreFrame->view();
    view->forceLayout(!adjust);
    if (adjust)
        view->adjustViewSize();
}

- (void)_handleKeyEvent:(WebEvent *)event
{
    protect(core(self)->eventHandler())->keyEvent(event);
}

- (void)_selectAll
{
    protect(core(self)->selection())->selectAll();
}

- (void)_setSelectionFromNone
{
    protect(core(self)->selection())->setSelectionFromNone();
}

- (void)_restoreViewState
{
    ASSERT(!WebThreadIsEnabled() || WebThreadIsLocked());
    protect(_private->coreFrame->loader().client())->restoreViewState();
}

- (void)_saveViewState
{
    ASSERT(!WebThreadIsEnabled() || WebThreadIsLocked());
    auto& frameLoader = _private->coreFrame->loader();
    RefPtr item = frameLoader.history().currentItem();
    if (item)
        frameLoader.client().saveViewStateToItem(*item);
}

- (void)deviceOrientationChanged
{
    WebThreadRun(^{
#if ENABLE(ORIENTATION_EVENTS)
        RetainPtr webView = getWebView(self);
        [webView _setDeviceOrientation:[[webView _UIKitDelegateForwarder] deviceOrientation]];

        if (RefPtr frame = core(self))
            frame->orientationChanged();
#endif
    });
}

- (void)setNeedsLayout
{
    RefPtr frame = core(self);
    if (frame->view())
        protect(frame->view())->setNeedsLayoutAfterViewConfigurationChange();
}

- (CGSize)renderedSizeOfNode:(DOMNode *)node constrainedToWidth:(float)width
{
    RefPtr n = core(node);
    if (!n)
        return CGSizeMake(0, 0);
    if (CheckedPtr renderBox = dynamicDowncast<WebCore::RenderBox>(n->renderer()))
        return CGSizeMake(std::min((float)renderBox->maxContentLogicalWidthContribution(), width), renderBox->borderBoxHeight());
    return CGSizeMake(0, 0);
}

- (DOMNode *)deepestNodeAtViewportLocation:(CGPoint)aViewportLocation
{
    return kit(protect(core(self))->deepestNodeAtLocation(WebCore::FloatPoint(aViewportLocation)));
}

- (DOMNode *)scrollableNodeAtViewportLocation:(CGPoint)aViewportLocation
{
    RefPtr node = protect(core(self))->nodeRespondingToScrollWheelEvents(WebCore::FloatPoint(aViewportLocation));
    return kit(node);
}

- (DOMNode *)approximateNodeAtViewportLocation:(CGPoint *)aViewportLocation
{
    WebCore::FloatPoint viewportLocation(*aViewportLocation);
    WebCore::FloatPoint adjustedLocation;
    RefPtr node = protect(core(self))->approximateNodeAtViewportLocationLegacy(viewportLocation, adjustedLocation);
    *aViewportLocation = adjustedLocation;
    return kit(node);
}

- (CGRect)renderRectForPoint:(CGPoint)point isReplaced:(BOOL *)isReplaced fontSize:(float *)fontSize
{
    bool replaced = false;
    CGRect rect = protect(core(self))->renderRectForPoint(point, &replaced, fontSize);
    *isReplaced = replaced;
    return rect;
}

- (void)_setProhibitsScrolling:(BOOL)flag
{
    WebCore::LocalFrame *frame = core(self);
    frame->view()->setProhibitsScrolling(flag);
}

- (void)revealSelectionAtExtent:(BOOL)revealExtent
{
    WebCore::RevealExtentOption revealExtentOption = revealExtent ? WebCore::RevealExtentOption::RevealExtent : WebCore::RevealExtentOption::DoNotRevealExtent;
    protect(core(self)->selection())->revealSelection({ WebCore::SelectionRevealMode::Reveal, WebCore::ScrollAlignment::alignToEdgeIfNeeded, revealExtentOption });
}

- (void)resetSelection
{
    CheckedRef frameSelection = core(self)->selection();
    frameSelection->setSelection(frameSelection->selection());
}

- (BOOL)hasEditableSelection
{
    return core(self)->selection().selection().isContentEditable();
}

- (int)preferredHeight
{
    return protect(core(self))->preferredHeight();
}

- (int)innerLineHeight:(DOMNode *)node
{
    if (!node)
        return 0;

    Ref coreNode = *core(node);

    protect(coreNode->document())->updateLayout();

    CheckedPtr renderer = coreNode->renderer();
    if (!renderer)
        return 0;

    if (CheckedPtr textControlRenderer = dynamicDowncast<WebCore::RenderTextControl>(*renderer))
        return textControlRenderer->innerLineHeight();
    return protect(renderer->style())->usedLineHeight();
}

- (void)updateLayout
{
    protect(core(self))->updateLayout();
}

- (void)setIsActive:(BOOL)flag
{
    protect(protect(core(self))->page()->focusController())->setActive(flag);
}

- (void)setSelectionChangeCallbacksDisabled:(BOOL)flag
{
    protect(core(self))->setSelectionChangeCallbacksDisabled(flag);
}

- (NSRect)caretRect
{
    return protect(core(self))->caretRect();
}

- (NSRect)rectForScrollToVisible
{
    return protect(core(self))->rectForScrollToVisible();
}

- (void)setCaretColor:(CGColorRef)color
{
    WebCore::Color qColor = color ? WebCore::Color(WebCore::roundAndClampToSRGBALossy(color)) : WebCore::Color::black;
    protect(core(self)->selection())->setCaretColor(qColor);
}

- (CGColorRef)caretColor
{
    RefPtr frame = core(self);
    if (!frame)
        return nil;
    RefPtr document = frame->document();
    if (!document)
        return nil;
    RefPtr focusedElement = document->focusedElement();
    if (!focusedElement)
        return nil;
    CheckedPtr renderer = focusedElement->renderer();
    if (!renderer)
        return nil;
    auto color = WebCore::CaretBase::computeCaretColor(protect(renderer->style()), protect(renderer->element()));
    return color.isValid() ? cachedCGColor(color).autorelease() : nil;
}

- (NSView *)documentView
{
    return [[protect(kit(protect(core(self)))) frameView] documentView];
}

- (int)layoutCount
{
    WebCore::LocalFrame *frame = core(self);
    if (!frame || !frame->view())
        return 0;
    return frame->view()->layoutUpdateCount();
}

- (BOOL)isTelephoneNumberParsingAllowed
{
    WebCore::LocalFrame *frame = core(self);
    if (!frame || !frame->document())
        return false;
    return frame->document()->isTelephoneNumberParsingAllowed();
}

- (BOOL)isTelephoneNumberParsingEnabled
{
    WebCore::LocalFrame *frame = core(self);
    if (!frame || !frame->document())
        return false;
    return frame->document()->isTelephoneNumberParsingEnabled();
}

- (DOMRange *)selectedDOMRange
{
    return kit(core(self)->selection().selection().toNormalizedRange());
}

- (void)setSelectedDOMRange:(DOMRange *)range affinity:(NSSelectionAffinity)affinity closeTyping:(BOOL)closeTyping
{
    [self setSelectedDOMRange:range affinity:affinity closeTyping:closeTyping userTriggered:NO];
}

- (void)setSelectedDOMRange:(DOMRange *)range affinity:(NSSelectionAffinity)affinity closeTyping:(BOOL)closeTyping userTriggered:(BOOL)userTriggered
{
    using namespace WebCore;

    Ref frame = *core(self);
    if (!frame->page())
        return;

    // Ensure the view becomes first responder. This does not happen automatically on iOS because
    // we don't forward all the click events to WebKit.
    if (RetainPtr documentView = protect(frame->view())->documentView())
        frame->page()->chrome().focusNSView(documentView);

    auto coreCloseTyping = closeTyping ? FrameSelection::ShouldCloseTyping::Yes : FrameSelection::ShouldCloseTyping::No;
    auto coreUserTriggered = userTriggered ? UserTriggered::Yes : UserTriggered::No;
    protect(frame->selection())->setSelectedRange(makeSimpleRange(protect(core(range))), core(affinity), coreCloseTyping, coreUserTriggered);
    if (!closeTyping)
        protect(frame->editor())->ensureLastEditCommandHasCurrentSelectionIfOpenForMoreTyping();
}

- (NSSelectionAffinity)selectionAffinity
{
    WebCore::LocalFrame *frame = core(self);
    return (NSSelectionAffinity)(frame->selection().selection().affinity());
}

- (void)expandSelectionToElementContainingCaretSelection
{
    protect(core(self)->selection())->expandSelectionToElementContainingCaretSelection();
}

- (DOMRange *)elementRangeContainingCaretSelection
{
    return kit(protect(core(self)->selection())->elementRangeContainingCaretSelection());
}

- (void)expandSelectionToWordContainingCaretSelection
{
    protect(core(self)->selection())->expandSelectionToWordContainingCaretSelection();
}

- (void)expandSelectionToStartOfWordContainingCaretSelection
{
    protect(core(self)->selection())->expandSelectionToStartOfWordContainingCaretSelection();
}

- (unichar)characterInRelationToCaretSelection:(int)amount
{
    return protect(core(self)->selection())->characterInRelationToCaretSelection(amount);
}

- (unichar)characterBeforeCaretSelection
{
    RefPtr frame = core(self);
    if (!frame)
        return 0;
    protect(frame->document())->updateLayout();
    return frame->selection().selection().visibleStart().characterBefore();
}

- (unichar)characterAfterCaretSelection
{
    RefPtr frame = core(self);
    if (!frame)
        return 0;
    protect(frame->document())->updateLayout();
    return frame->selection().selection().visibleEnd().characterAfter();
}

- (DOMRange *)wordRangeContainingCaretSelection
{
    return kit(protect(core(self)->selection())->wordRangeContainingCaretSelection());
}

- (NSString *)wordInRange:(DOMRange *)range
{
    if (!range)
        return nil;
    return [self _stringForRange:range];
}

- (int)wordOffsetInRange:(DOMRange *)range
{
    if (!range)
        return -1;

    auto selection = core(self)->selection().selection();
    if (!selection.isCaret())
        return -1;

    // FIXME: This will only work in cases where the selection remains in the same node after it is expanded.
    return std::max<int>(0, selection.start().deprecatedEditingOffset() - protect(core(range))->startOffset());
}

- (BOOL)spaceFollowsWordInRange:(DOMRange *)range
{
    return range && deprecatedIsSpaceOrNewline(WebCore::VisiblePosition(makeDeprecatedLegacyPosition(makeSimpleRange(protect(core(range)))->end)).characterAfter());
}

- (NSArray *)wordsInCurrentParagraph
{
    return protect(core(self))->wordsInCurrentParagraph();
}

- (BOOL)selectionAtDocumentStart
{
    RefPtr frame = core(self);
    if (!frame)
        return NO;
    protect(frame->document())->updateLayout();
    return isStartOfDocument(frame->selection().selection().visibleStart());
}

- (BOOL)selectionAtSentenceStart
{
    RefPtr frame = core(self);
    
    if (frame->selection().selection().isNone())
        return NO;
        
    protect(frame->document())->updateLayout();
    
    return protect(frame->selection())->selectionAtSentenceStart();
}

- (BOOL)selectionAtWordStart
{
    RefPtr frame = core(self);
    
    if (frame->selection().selection().isNone())
        return NO;
        
    protect(frame->document())->updateLayout();
    
    return protect(frame->selection())->selectionAtWordStart();
}

- (DOMRange *)rangeByMovingCurrentSelection:(int)amount
{
    return kit(protect(core(self)->selection())->rangeByMovingCurrentSelection(amount));
}

- (DOMRange *)rangeByExtendingCurrentSelection:(int)amount
{
    return kit(protect(core(self)->selection())->rangeByExtendingCurrentSelection(amount));
}

- (void)selectNSRange:(NSRange)range onElement:(DOMElement *)element
{
    // FIXME: This method does not do a useful operation: treating NSRange offsets as child node offsets does not make logical sense. Also, it's highly unlikely anyone calls it. We should delete it.
    if (!element)
        return;
    RefPtr frame = core(self);
    if (!frame)
        return;
    Ref coreElement = *core(element);
    unsigned startOffset = range.location;
    unsigned endOffset = NSMaxRange(range);
    protect(frame->selection())->setSelection(WebCore::VisibleSelection { WebCore::SimpleRange { { coreElement, startOffset }, { coreElement, endOffset } } }, { WebCore::FrameSelection::SetSelectionOption::FireSelectEvent });
}

- (DOMRange *)markedTextDOMRange
{
    RefPtr frame = core(self);
    if (!frame)
        return nil;

    return kit(protect(frame->editor())->compositionRange());
}

- (void)setMarkedText:(NSString *)text selectedRange:(NSRange)newSelRange
{
    RefPtr frame = core(self);
    if (!frame)
        return;
    
    Vector<WebCore::CompositionUnderline> underlines;
    frame->page()->chrome().client().suppressFormNotifications();
    protect(frame->editor())->setComposition(StringImpl::create(text).get(), underlines, { }, { }, newSelRange.location, NSMaxRange(newSelRange));
    frame->page()->chrome().client().restoreFormNotifications();
}

- (void)setMarkedText:(NSString *)text forCandidates:(BOOL)forCandidates
{
    RefPtr frame = core(self);
    if (!frame)
        return;

    Vector<WebCore::CompositionUnderline> underlines;
    protect(frame->editor())->setComposition(StringImpl::create(text).get(), underlines, { }, { }, 0, [text length]);
}

- (void)confirmMarkedText:(NSString *)text
{
    RefPtr frame = core(self);
    if (!frame)
        return;

    Ref editor = frame->editor();
    if (!editor->client())
        return;
    
    frame->page()->chrome().client().suppressFormNotifications();
    if (text)
        editor->confirmComposition(StringImpl::create(text).get());
    else
        editor->confirmMarkedText();
    frame->page()->chrome().client().restoreFormNotifications();
}

- (void)setText:(NSString *)text asChildOfElement:(DOMElement *)element
{
    if (!element)
        return;
        
    RefPtr frame = core(self);
    if (!frame || !frame->document())
        return;
        
    protect(frame->editor())->setTextAsChildOfElement(StringImpl::create(text), protect(*core(element)));
}

- (void)setDictationPhrases:(NSArray *)dictationPhrases metadata:(id)metadata asChildOfElement:(DOMElement *)element
{
    if (!element)
        return;
    
    RefPtr frame = core(self);
    if (!frame)
        return;
    
    protect(frame->editor())->setDictationPhrasesAsChildOfElement(vectorForDictationPhrasesArray(dictationPhrases), metadata, protect(*core(element)));
}

- (NSArray *)interpretationsForCurrentRoot
{
    return protect(core(self))->interpretationsForCurrentRoot();
}

// Collects the ranges and metadata for all of the mars voltas in the root editable element.
- (void)getDictationResultRanges:(NSArray **)outRanges andMetadatas:(NSArray **)outMetadatas
{
    ASSERT(outRanges);
    if (!outRanges)
        return;

    // *outRanges should not already point to an array.
    ASSERT(!(*outRanges));
    *outRanges = nil;

    ASSERT(outMetadatas);
    if (!outMetadatas)
        return;

    // *metadata should not already point to an array.
    ASSERT(!(*outMetadatas));
    *outMetadatas = nil;

    NSMutableArray *ranges = [NSMutableArray array];
    NSMutableArray *metadatas = [NSMutableArray array];

    RefPtr frame = core(self);
    RefPtr document = frame->document();

    auto& selection = frame->selection().selection();
    RefPtr<WebCore::Element> root = selection.isNone() ? frame->document()->bodyOrFrameset() : selection.rootEditableElement();

    RetainPtr<DOMRange> previousDOMRange;
    RetainPtr<id> previousMetadata;

    for (RefPtr<WebCore::Node> node = root; node; node = WebCore::NodeTraversal::next(*node)) {
        auto markers = protect(document->markers())->markersFor(*node, WebCore::DocumentMarkerType::DictationResult);
        for (auto& marker : borrow(markers)) {
            RetainPtr<id> metadata = std::get<RetainPtr<id>>(marker->data());

            // All result markers should have metadata.
            ASSERT(metadata);
            if (!metadata)
                continue;

            RetainPtr domRange = kit(makeSimpleRange(*node, *marker));

            if (metadata != previousMetadata) {
                [metadatas addObject:metadata];
                [ranges addObject:domRange];
                previousMetadata = metadata;
                previousDOMRange = domRange;
            } else {
                // It is possible for a DocumentMarker to be split by editing. Adjacent markers with the
                // the same metadata are for the same result. So combine their ranges.
                ASSERT(previousDOMRange == [ranges lastObject]);
                [ranges removeLastObject];
                DOMNode *startContainer = [domRange startContainer];
                int startOffset = [domRange startOffset];
                [previousDOMRange setEnd:startContainer offset:startOffset];
                [ranges addObject:previousDOMRange.get()];
            }
        }
    }
    
    *outRanges = ranges;
    *outMetadatas = metadatas;
    
    return;
}

- (id)dictationResultMetadataForRange:(DOMRange *)range
{
    if (!range)
        return nil;

    auto markers = protect(protect(protect(core(self))->document())->markers())->markersInRange(makeSimpleRange(protect(*core(range))), WebCore::DocumentMarkerType::DictationResult);

    // UIKit should only ever give us a DOMRange for a phrase with alternatives, which should not be part of more than one result.
    ASSERT(markers.size() <= 1);
    if (markers.size() == 0)
        return nil;

    return std::get<RetainPtr<id>>(borrow(markers)[0]->data()).get();
}

- (void)recursiveSetUpdateAppearanceEnabled:(BOOL)enabled
{
    RefPtr frame = core(self);
    if (frame)
        frame->recursiveSetUpdateAppearanceEnabled(enabled);
}

// WebCoreFrameBridge methods used by iOS applications and frameworks
// FIXME: WebCoreFrameBridge is long gone. Can we remove these methods?

+ (NSString *)stringWithData:(NSData *)data textEncodingName:(NSString *)textEncodingName
{
    PAL::TextEncoding encoding(StringImpl::create(textEncodingName).get());
    if (!encoding.isValid())
        encoding = PAL::WindowsLatin1Encoding();
    return createNSString(encoding.decode(span(data))).autorelease();
}

- (NSRect)caretRectAtNode:(DOMNode *)node offset:(int)offset affinity:(NSSelectionAffinity)affinity
{
    return [self _caretRectAtPosition:makeDeprecatedLegacyPosition(core(node), offset) affinity:affinity];
}

- (DOMRange *)characterRangeAtPoint:(NSPoint)point
{
    return [self _characterRangeAtPoint:point];
}

- (NSRange)convertDOMRangeToNSRange:(DOMRange *)range
{
    return [self _convertDOMRangeToNSRange:range];
}

- (DOMRange *)convertNSRangeToDOMRange:(NSRange)nsrange
{
    return [self _convertNSRangeToDOMRange:nsrange];
}

- (NSRect)firstRectForDOMRange:(DOMRange *)range
{
    return [self _firstRectForDOMRange:range];
}

- (CTFontRef)fontForSelection:(BOOL *)hasMultipleFonts
{
    bool multipleFonts = false;
    CTFontRef font = nil;
    if (_private->coreFrame) {
        if (auto coreFont = protect(protect(_private->coreFrame.get())->editor())->fontForSelection(multipleFonts))
            font = coreFont->ctFont();
    }
    
    if (hasMultipleFonts)
        *hasMultipleFonts = multipleFonts;
    return font;
}

- (void)sendScrollEvent
{
    ASSERT(WebThreadIsLockedOrDisabled());
    protect(_private->coreFrame->eventHandler())->scheduleScrollEvent();
}

- (void)_userScrolled
{
    ASSERT(WebThreadIsLockedOrDisabled());
    if (RefPtr view = _private->coreFrame->view())
        view->setLastUserScrollType(WebCore::LocalFrameView::UserScrollType::Explicit);
}

- (NSString *)stringByEvaluatingJavaScriptFromString:(NSString *)string forceUserGesture:(BOOL)forceUserGesture
{
    return [self _stringByEvaluatingJavaScriptFromString:string forceUserGesture:forceUserGesture];
}

- (NSString *)stringForRange:(DOMRange *)range
{
    return [self _stringForRange:range];
}

//
// FIXME: We needed to add this method for iOS due to the opensource version's inclusion of
// matchStyle:YES. It seems odd that we should need to explicitly match style, given that the
// fragment is being made out of plain text, which shouldn't be carrying any style of its own.
// When we paste that it will pick up its style from the surrounding content. What else would
// we expect? If we flipped that matchStyle bit to NO, we could probably just get rid
// of this method, and call the standard WebKit version.
//
// There's a second problem here, too, which is that ReplaceSelectionCommand sometimes adds
// redundant style.
// 
- (void)_replaceSelectionWithText:(NSString *)text selectReplacement:(BOOL)selectReplacement smartReplace:(BOOL)smartReplace matchStyle:(BOOL)matchStyle
{
    auto range = _private->coreFrame->selection().selection().toNormalizedRange();
    [self _replaceSelectionWithFragment:protect(range ? kit(createFragmentFromText(*range, StringImpl::create(text).get()).ptr()) : nil) selectReplacement:selectReplacement smartReplace:smartReplace matchStyle:matchStyle];
}

- (void)_replaceSelectionWithWebArchive:(WebArchive *)webArchive selectReplacement:(BOOL)selectReplacement smartReplace:(BOOL)smartReplace
{
    for (RetainPtr subresource : makeVector<RetainPtr<WebResource>>([webArchive subresources])) {
        if (![[self dataSource] subresourceForURL:[subresource URL]])
            [[self dataSource] addSubresource:subresource];
    }

    DOMDocumentFragment* fragment = [[self dataSource] _documentFragmentWithArchive:webArchive];
    [self _replaceSelectionWithFragment:fragment selectReplacement:selectReplacement smartReplace:smartReplace matchStyle:NO];
}

#endif // PLATFORM(IOS_FAMILY)

- (void)resetTextAutosizingBeforeLayout
{
    if (![self _webHTMLDocumentView])
        return;
    
    RefPtr coreFrame = core(self);
    for (RefPtr<WebCore::Frame> frame = coreFrame; frame; frame = frame->tree().traverseNext(coreFrame.get())) {
        RefPtr localFrame = dynamicDowncast<WebCore::LocalFrame>(frame);
        if (!localFrame)
            continue;
        RefPtr doc = localFrame->document();
        if (!doc || !doc->renderView())
            continue;
        protect(doc->renderView())->resetTextAutosizing();
    }
}

- (void)_setVisibleSize:(CGSize)size
{
    [self _setTextAutosizingWidth:size.width];
}

- (void)_setTextAutosizingWidth:(CGFloat)width
{
    RefPtr frame = core(self);
    RefPtr page = frame->page();
    if (!page)
        return;

    page->setTextAutosizingWidth(width);
}

- (void)_createCaptionPreferencesTestingModeToken
{
    RefPtr page = core(self)->page();
    if (!page)
        return;
    _private->captionPreferencesTestingModeToken = protect(page->group())->ensureCaptionPreferences().createTestingModeToken().moveToUniquePtr();
}

- (void)_setCaptionDisplayMode:(NSString *)mode
{
    RefPtr page = core(self)->page();
    if (!page)
        return;
    Ref captionPreferences = protect(page->group())->ensureCaptionPreferences();
    auto displayMode = WTF::EnumTraits<WebCore::CaptionUserPreferences::CaptionDisplayMode>::fromString(StringImpl::create(mode).get());
    if (displayMode.has_value())
        captionPreferences->setCaptionDisplayMode(displayMode.value());
}

- (void)_replaceSelectionWithFragment:(DOMDocumentFragment *)fragment selectReplacement:(BOOL)selectReplacement smartReplace:(BOOL)smartReplace matchStyle:(BOOL)matchStyle
{
    if (_private->coreFrame->selection().isNone() || !fragment)
        return;
    protect(protect(_private->coreFrame.get())->editor())->replaceSelectionWithFragment(protect(*core(fragment)), selectReplacement ? WebCore::Editor::SelectReplacement::Yes : WebCore::Editor::SelectReplacement::No, smartReplace ? WebCore::Editor::SmartReplace::Yes : WebCore::Editor::SmartReplace::No, matchStyle ? WebCore::Editor::MatchStyle::Yes : WebCore::Editor::MatchStyle::No);
}

#if PLATFORM(IOS_FAMILY)
- (void)removeUnchangeableStyles
{
    protect(protect(_private->coreFrame.get())->editor())->removeUnchangeableStyles();
}

- (BOOL)hasRichlyEditableSelection
{
    return _private->coreFrame->selection().selection().isContentRichlyEditable();
}
#endif

- (void)_replaceSelectionWithText:(NSString *)text selectReplacement:(BOOL)selectReplacement smartReplace:(BOOL)smartReplace
{
    auto range = _private->coreFrame->selection().selection().toNormalizedRange();
    RetainPtr<DOMDocumentFragment> fragment = range ? kit(createFragmentFromText(*range, StringImpl::create(text).get()).ptr()) : nil;
    [self _replaceSelectionWithFragment:fragment.get() selectReplacement:selectReplacement smartReplace:smartReplace matchStyle:YES];
}

- (void)_replaceSelectionWithMarkupString:(NSString *)markupString baseURLString:(NSString *)baseURLString selectReplacement:(BOOL)selectReplacement smartReplace:(BOOL)smartReplace
{
    DOMDocumentFragment *fragment = [self _documentFragmentWithMarkupString:markupString baseURLString:baseURLString];
    [self _replaceSelectionWithFragment:fragment selectReplacement:selectReplacement smartReplace:smartReplace matchStyle:NO];
}

#if PLATFORM(MAC)

// Determines whether whitespace needs to be added around aString to preserve proper spacing and
// punctuation when it's inserted into the receiver's text over charRange. Returns by reference
// in beforeString and afterString any whitespace that should be added, unless either or both are
// nil. Both are returned as nil if aString is nil or if smart insertion and deletion are disabled.
- (void)_smartInsertForString:(NSString *)pasteString replacingRange:(DOMRange *)rangeToReplace beforeString:(NSString **)beforeString afterString:(NSString **)afterString
{
    // give back nil pointers in case of early returns
    if (beforeString)
        *beforeString = nil;
    if (afterString)
        *afterString = nil;
        
    auto range = makeSimpleRange(protect(core(rangeToReplace)));
    if (!range)
        return;

    auto start = WebCore::VisiblePosition { makeContainerOffsetPosition(range->start) };
    auto end = WebCore::VisiblePosition { makeContainerOffsetPosition(range->end) };

    bool addLeadingSpace = start.deepEquivalent().leadingWhitespacePosition(WebCore::VisiblePosition::defaultAffinity, true).isNull() && !isStartOfParagraph(start);
    if (addLeadingSpace) {
        if (char16_t previousCharacter = start.previous().characterAfter())
            addLeadingSpace = !WebCore::isCharacterSmartReplaceExempt(previousCharacter, true);
    }
    
    bool addTrailingSpace = end.deepEquivalent().trailingWhitespacePosition(WebCore::VisiblePosition::defaultAffinity, true).isNull() && !isEndOfParagraph(end);
    if (addTrailingSpace) {
        if (char16_t followingCharacter = end.characterAfter())
            addTrailingSpace = !WebCore::isCharacterSmartReplaceExempt(followingCharacter, false);
    }

    // inspect source
    bool hasWhitespaceAtStart = false;
    bool hasWhitespaceAtEnd = false;
    unsigned pasteLength = [pasteString length];
    if (pasteLength > 0) {
        NSCharacterSet *whiteSet = [NSCharacterSet whitespaceAndNewlineCharacterSet];
        
        if ([whiteSet characterIsMember:[pasteString characterAtIndex:0]]) {
            hasWhitespaceAtStart = YES;
        }
        if ([whiteSet characterIsMember:[pasteString characterAtIndex:(pasteLength - 1)]]) {
            hasWhitespaceAtEnd = YES;
        }
    }

    // issue the verdict
    if (beforeString && addLeadingSpace && !hasWhitespaceAtStart)
        *beforeString = @" ";
    if (afterString && addTrailingSpace && !hasWhitespaceAtEnd)
        *afterString = @" ";
}

#endif // PLATFORM(MAC)

- (NSMutableDictionary *)_cacheabilityDictionary
{
    NSMutableDictionary *result = [NSMutableDictionary dictionary];
    
    auto& frameLoader = _private->coreFrame->loader();
    RefPtr documentLoader = frameLoader.documentLoader();
    if (documentLoader && !documentLoader->mainDocumentError().isNull())
        [result setObject:protect((NSError *)documentLoader->mainDocumentError()) forKey:WebFrameMainDocumentError];
        
    if (frameLoader.subframeLoader().containsPlugins())
        [result setObject:@YES forKey:WebFrameHasPlugins];
    
    if (RefPtr window = _private->coreFrame->document()->window()) {
        if (window->hasEventListeners(WebCore::eventNames().unloadEvent))
            [result setObject:@YES forKey:WebFrameHasUnloadListener];
    }
    
    if (RefPtr document = _private->coreFrame->document()) {
        if (WebCore::DatabaseManager::singleton().hasOpenDatabases(*document))
            [result setObject:@YES forKey:WebFrameUsesDatabases];
    }
    
    return result;
}

- (BOOL)_allowsFollowingLink:(NSURL *)URL
{
    if (!_private->coreFrame)
        return YES;
    return protect(protect(_private->coreFrame->document())->securityOrigin())->canDisplay(URL, WebCore::OriginAccessPatternsForWebProcess::singleton());
}

- (NSString *)_stringByEvaluatingJavaScriptFromString:(NSString *)string withGlobalObject:(JSObjectRef)globalObjectRef inScriptWorld:(WebScriptWorld *)world
{
    if (!string)
        return @"";

    if (!world)
        return @"";

    // Start off with some guess at a frame and a global object, we'll try to do better...!
    auto* anyWorldGlobalObject = protect(_private->coreFrame->script())->globalObject(WebCore::mainThreadNormalWorldSingleton());

    // The global object is probably a proxy object? - if so, we know how to use this!
    JSC::JSObject* globalObjectObj = toJS(globalObjectRef);
    if (!strcmp(globalObjectObj->classInfo()->className, "JSWindowProxy"))
        anyWorldGlobalObject = dynamicDowncast<WebCore::JSDOMWindow>(downcast<WebCore::JSWindowProxy>(globalObjectObj)->window());

    if (!anyWorldGlobalObject)
        return @"";

    // Get the frame frome the global object we've settled on.
    RefPtr frame = dynamicDowncast<WebCore::LocalFrame>(uncheckedDowncast<WebCore::JSDOMWindow>(anyWorldGlobalObject)->wrapped().frame());
    ASSERT(frame->document());
    RetainPtr<WebFrame> webFrame(kit(frame.get())); // Running arbitrary JavaScript can destroy the frame.

    JSC::JSValue result = protect(frame->script())->executeUserAgentScriptInWorldIgnoringException(protect(*core(world)), StringImpl::create(string).get(), true);

    if (!webFrame->_private->coreFrame) // In case the script removed our frame from the page.
        return @"";

    // This bizarre set of rules matches behavior from WebKit for Safari 2.0.
    // If you don't like it, use -[WebScriptObject evaluateWebScript:] or 
    // JSEvaluateScript instead, since they have less surprising semantics.
    if (!result || (!result.isBoolean() && !result.isString() && !result.isNumber()))
        return @"";

    auto* lexicalGlobalObject = anyWorldGlobalObject;
    JSC::JSLockHolder lock(lexicalGlobalObject);
    return createNSString(result.toWTFString(lexicalGlobalObject)).autorelease();
}

- (JSGlobalContextRef)_globalContextForScriptWorld:(WebScriptWorld *)world
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return 0;
    RefPtr coreWorld = core(world);
    if (!coreWorld)
        return 0;
    return toGlobalRef(protect(coreFrame->script())->globalObject(*coreWorld));
}

#if JSC_OBJC_API_ENABLED
- (JSContext *)_javaScriptContextForScriptWorld:(WebScriptWorld *)world
{
    JSGlobalContextRef globalContextRef = [self _globalContextForScriptWorld:world];
    if (!globalContextRef)
        return 0;
    return [JSContext contextWithJSGlobalContextRef:globalContextRef];
}
#endif

#if !PLATFORM(IOS_FAMILY)
- (void)setAllowsScrollersToOverlapContent:(BOOL)flag
{
    ASSERT([[[self frameView] _scrollView] isKindOfClass:[WebDynamicScrollBarsView class]]);
    [(WebDynamicScrollBarsView *)[[self frameView] _scrollView] setAllowsScrollersToOverlapContent:flag];
}

- (void)setAlwaysHideHorizontalScroller:(BOOL)flag
{
    ASSERT([[[self frameView] _scrollView] isKindOfClass:[WebDynamicScrollBarsView class]]);
    [(WebDynamicScrollBarsView *)[[self frameView] _scrollView] setAlwaysHideHorizontalScroller:flag];
}
- (void)setAlwaysHideVerticalScroller:(BOOL)flag
{
    ASSERT([[[self frameView] _scrollView] isKindOfClass:[WebDynamicScrollBarsView class]]);
    [(WebDynamicScrollBarsView *)[[self frameView] _scrollView] setAlwaysHideVerticalScroller:flag];
}
#endif

- (void)setAccessibleName:(NSString *)name
{
    if (!WebCore::AXObjectCache::accessibilityEnabled())
        return;
    
    if (!_private->coreFrame || !_private->coreFrame->document())
        return;
    
    RefPtr rootObject = protect(protect(_private->coreFrame->document())->axObjectCache())->rootObjectForFrame(protect(*_private->coreFrame));
    if (rootObject)
        rootObject->setAccessibleName(AtomStringImpl::add((__bridge CFStringRef)name).get());
}

- (BOOL)enhancedAccessibilityEnabled
{
    return WebCore::AXObjectCache::accessibilityEnhancedUserInterfaceEnabled();
}

- (void)setEnhancedAccessibility:(BOOL)enable
{
    WebCore::AXObjectCache::setEnhancedUserInterfaceAccessibility(enable);
}

- (NSString *)_layerTreeAsText
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return @"";

    return createNSString(protect(protect(coreFrame->contentRenderer())->compositor())->layerTreeAsText()).autorelease();
}

- (id)accessibilityRoot
{
    if (!WebCore::AXObjectCache::accessibilityEnabled()) {
        WebCore::AXObjectCache::enableAccessibility();
#if !PLATFORM(IOS_FAMILY)
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        WebCore::AXObjectCache::setEnhancedUserInterfaceAccessibility([[NSApp accessibilityAttributeValue:protect(NSAccessibilityEnhancedUserInterfaceAttribute)] boolValue]);
ALLOW_DEPRECATED_DECLARATIONS_END
#endif
    }
    
    if (!_private->coreFrame)
        return nil;
    
    RefPtr document = _private->coreFrame->document();
    if (!document || !document->axObjectCache())
        return nil;
    
    RefPtr rootObject = protect(document->axObjectCache())->rootObjectForFrame(protect(*_private->coreFrame));
    if (!rootObject)
        return nil;
    
    // The root object will be a WebCore scroll view object. In WK1, scroll views are handled
    // by the system and the root object should be the web area (instead of the scroll view).
    RefPtr rootAccessibilityObject = dynamicDowncast<WebCore::AccessibilityObject>(rootObject);
    if (rootAccessibilityObject && rootAccessibilityObject->isAttachment() && rootAccessibilityObject->firstChild())
        return rootAccessibilityObject->firstChild()->wrapper();
    
    return protect(rootObject->wrapper()).autorelease();
}

- (void)_clearOpener
{
    if (RefPtr coreFrame = _private->coreFrame.get())
        coreFrame->disownOpener();
}

- (BOOL)hasRichlyEditableDragCaret
{
    if (RefPtr page = core(self)->page())
        return page->dragCaretController().isContentRichlyEditable();
    return NO;
}

// Used by pagination code called from AppKit when a standalone web page is printed.
- (NSArray *)_computePageRectsWithPrintScaleFactor:(float)printScaleFactor pageSize:(NSSize)pageSize
{
    if (printScaleFactor <= 0) {
        LOG_ERROR("printScaleFactor has bad value %.2f", printScaleFactor);
        return @[];
    }

    if (!_private->coreFrame)
        return @[];
    if (!_private->coreFrame->document())
        return @[];
    if (!_private->coreFrame->view())
        return @[];
    if (!protect(_private->coreFrame->view())->documentView())
        return @[];

    CheckedPtr root = _private->coreFrame->document()->renderView();
    if (!root)
        return @[];

    const auto& documentRect = root->documentRect();
    float printWidth = root->writingMode().isHorizontal() ? static_cast<float>(documentRect.width()) / printScaleFactor : pageSize.width;
    float printHeight = root->writingMode().isHorizontal() ? pageSize.height : static_cast<float>(documentRect.height()) / printScaleFactor;

    Ref printContext = WebCore::PrintContext::create(protect(_private->coreFrame.get()));
    printContext->computePageRectsWithPageSize(WebCore::FloatSize(printWidth, printHeight), true);
    return createNSArray(printContext->pageRects()).autorelease();
}

#if PLATFORM(IOS_FAMILY)

- (DOMDocumentFragment *)_documentFragmentForText:(NSString *)text
{
    auto range = _private->coreFrame->selection().selection().toNormalizedRange();
    return range ? kit(createFragmentFromText(*range, StringImpl::create(text).get()).ptr()) : nil;
}

- (DOMDocumentFragment *)_documentFragmentForWebArchive:(WebArchive *)webArchive
{
    return [[self dataSource] _documentFragmentWithArchive:webArchive];
}

- (DOMDocumentFragment *)_documentFragmentForImageData:(NSData *)data withRelativeURLPart:(NSString *)relativeURLPart andMIMEType:(NSString *)mimeType
{
    auto resource = adoptNS([[WebResource alloc] initWithData:data
        URL:URL::fakeURLWithRelativePart(StringImpl::create(relativeURLPart).get()).createNSURL().get()
        MIMEType:mimeType textEncodingName:nil frameName:nil]);
    return [[self _dataSource] _documentFragmentWithImageResource:resource.get()];
}

- (BOOL)focusedNodeHasContent
{
    auto coreFrame = _private->coreFrame;
   
    RefPtr<WebCore::Element> root;
    const auto& selection = coreFrame->selection().selection();
    if (selection.isNone() || !selection.isContentEditable())
        root = coreFrame->document()->bodyOrFrameset();
    else {
        // Can't use the focusedNode here because we want the root of the shadow tree for form elements.
        root = selection.rootEditableElement();
    }
    // Early return to avoid the expense of creating VisiblePositions.
    // FIXME: We fail to compute a root for SVG, we have a null check here so that we don't crash.
    if (!root || !root->hasChildNodes())
        return NO;

    WebCore::VisiblePosition first(makeContainerOffsetPosition(root, 0));
    WebCore::VisiblePosition last(makeContainerOffsetPosition(root, root->countChildNodes()));
    return first != last;
}

- (void)_dispatchDidReceiveTitle:(NSString *)title
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return;
    protect(coreFrame->loader().client())->dispatchDidReceiveTitle({ StringImpl::create(title), WebCore::TextDirection::LTR });
}

#endif // PLATFORM(IOS_FAMILY)

- (JSValueRef)jsWrapperForNode:(DOMNode *)node inScriptWorld:(WebScriptWorld *)world
{
    RefPtr coreFrame = _private->coreFrame.get();
    if (!coreFrame)
        return 0;

    if (!world)
        return 0;

    auto* globalObject = protect(coreFrame->script())->globalObject(protect(*core(world)));
    auto* lexicalGlobalObject = globalObject;

    JSC::JSLockHolder lock(lexicalGlobalObject);
    RefPtr codeNode = core(node);
    return toRef(lexicalGlobalObject, codeNode ? toJS(lexicalGlobalObject, globalObject, codeNode.releaseNonNull()) : JSC::jsNull());
}

- (NSDictionary *)elementAtPoint:(NSPoint)point
{
    using namespace WebCore;

    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return nil;
    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::IgnoreClipping, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowChildFrameContent };
    return adoptNS([[WebElementDictionary alloc] initWithHitTestResult:protect(coreFrame->eventHandler())->hitTestResultAtPoint(WebCore::IntPoint(point), hitType)]).autorelease();
}

- (NSURL *)_unreachableURL
{
    return [[self _dataSource] unreachableURL];
}

- (void)_generateTestReport:(NSString *) message withGroup:(NSString *)group
{
    RefPtr coreFrame = _private->coreFrame.get();
    if (!coreFrame)
        return;

    if (RefPtr document = coreFrame->document())
        protect(document->reportingScope())->generateTestReport(StringImpl::create(message), StringImpl::create(group));
}

- (NSString *)_plainTextForTesting
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return @"";

    RefPtr document = coreFrame->document();
    if (!document || !document->documentElement())
        return @"";

    Ref documentElement = *document->documentElement();
    document->updateLayoutIgnorePendingStylesheets();
    if (!documentElement->renderer())
        return createNSString(documentElement->textContent(true)).autorelease();
    return createNSString(plainText(makeRangeSelectingNodeContents(documentElement))).autorelease();
}

@end

@implementation WebFrame

- (instancetype)init
{
    return nil;
}

// Should be deprecated.
- (instancetype)initWithName:(NSString *)name webFrameView:(WebFrameView *)view webView:(WebView *)webView
{
    return nil;
}

- (void)dealloc
{
    if (_private && _private->includedInWebKitStatistics)
        --WebFrameCount;

    [super dealloc];
}

- (NSString *)name
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return nil;
    return createNSString(coreFrame->tree().uniqueName()).autorelease();
}

- (WebFrameView *)frameView
{
    return _private->webFrameView.get();
}

- (WebView *)webView
{
    return getWebView(self);
}

- (DOMDocument *)DOMDocument
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return nil;
    
    // FIXME: <rdar://problem/5145841> When loading a custom view/representation 
    // into a web frame, the old document can still be around. This makes sure that
    // we'll return nil in those cases.
    if (![[self _dataSource] _isDocumentHTML]) 
        return nil; 

    RefPtr document = coreFrame->document();
    
    // According to the documentation, we should return nil if the frame doesn't have a document.
    // While full-frame images and plugins do have an underlying HTML document, we return nil here to be
    // backwards compatible.
    if (document && (document->isPluginDocument() || document->isImageDocument()))
        return nil;
    
    return kit(coreFrame->document());
}

- (DOMHTMLElement *)frameElement
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return nil;
    return kit(coreFrame->ownerElement());
}

- (WebDataSource *)provisionalDataSource
{
    auto coreFrame = _private->coreFrame;
    return coreFrame ? dataSource(coreFrame->loader().provisionalDocumentLoader()) : nil;
}

- (WebDataSource *)dataSource
{
    auto coreFrame = _private->coreFrame;
    return coreFrame && coreFrame->loader().frameHasLoaded() ? [self _dataSource] : nil;
}

- (void)loadRequest:(NSURLRequest *)request
{
    RefPtr coreFrame = _private->coreFrame.get();
    if (!coreFrame)
        return;

    WebCore::ResourceRequest resourceRequest(request);
    
    // Some users of WebKit API incorrectly use "file path as URL" style requests which are invalid.
    // By re-writing those URLs here we technically break the -[WebDataSource initialRequest] API
    // but that is necessary to implement this quirk only at the API boundary.
    // Note that other users of WebKit API use nil requests or requests with nil URLs or empty URLs, so we
    // only implement this workaround when the request had a non-nil or non-empty URL.
    if (!resourceRequest.url().isValid() && !resourceRequest.url().isEmpty())
        resourceRequest.setURL([NSURL URLWithString:[@"file:" stringByAppendingString:[[request URL] absoluteString]]]);

    protect(coreFrame->loader())->load(WebCore::FrameLoadRequest(*coreFrame, WTF::move(resourceRequest)));
}

static RetainPtr<NSURL> createUniqueWebDataURL()
{
    auto UUIDRef = adoptCF(CFUUIDCreate(kCFAllocatorDefault));
    auto UUIDString = adoptCF(CFUUIDCreateString(kCFAllocatorDefault, UUIDRef.get()));
    return [NSURL URLWithString:[NSString stringWithFormat:@"applewebdata://%@", (__bridge NSString *)UUIDString.get()]];
}

- (void)_loadData:(NSData *)data MIMEType:(NSString *)MIMEType textEncodingName:(NSString *)encodingName baseURL:(NSURL *)baseURL unreachableURL:(NSURL *)unreachableURL
{
#if PLATFORM(MAC)
    if (!pthread_main_np())
        return [[self _webkit_invokeOnMainThread] _loadData:data MIMEType:MIMEType textEncodingName:encodingName baseURL:baseURL unreachableURL:unreachableURL];
#endif

    RetainPtr<NSURL> responseURL;
    RetainPtr<NSURL> absoluteBaseURL;
    if (baseURL)
        absoluteBaseURL = [baseURL absoluteURL];
    else {
        absoluteBaseURL = aboutBlankURL().createNSURL();
        responseURL = createUniqueWebDataURL();
    }
    
#if USE(QUICK_LOOK)
    if (WebCore::shouldUseQuickLookForMIMEType(StringImpl::create(MIMEType).get())) {
        RetainPtr quickLookURL = responseURL ? responseURL : absoluteBaseURL;
        if (auto request = WebCore::registerQLPreviewConverterIfNeeded(quickLookURL.get(), MIMEType, data)) {
            RefPtr coreFrame = _private->coreFrame.get();
            protect(coreFrame->loader())->load(WebCore::FrameLoadRequest(*coreFrame, request.get()));
            return;
        }
    }
#endif

    WebCore::ResourceRequest request(absoluteBaseURL.get());

    auto response = WebCore::ResourceResponse::responseForMIMEType(responseURL.get(), StringImpl::create(MIMEType).get(), [data length], StringImpl::create(encodingName).get());
    WebCore::SubstituteData substituteData(WebCore::SharedBuffer::create(data), [unreachableURL absoluteURL], WTF::move(response), WebCore::SubstituteData::SessionHistoryVisibility::Hidden);

    RefPtr coreFrame = _private->coreFrame.get();
    protect(coreFrame->loader())->load(WebCore::FrameLoadRequest(*coreFrame, WTF::move(request), WTF::move(substituteData)));
}

- (void)loadData:(NSData *)data MIMEType:(NSString *)MIMEType textEncodingName:(NSString *)encodingName baseURL:(NSURL *)baseURL
{
    WebCoreThreadViolationCheckRoundTwo();
    
    if (!MIMEType)
        MIMEType = @"text/html";
    [self _loadData:data MIMEType:MIMEType textEncodingName:encodingName baseURL:[baseURL _webkit_URLFromURLOrSchemelessFileURL] unreachableURL:nil];
}

- (void)_loadHTMLString:(NSString *)string baseURL:(NSURL *)baseURL unreachableURL:(NSURL *)unreachableURL
{
    NSData *data = [string dataUsingEncoding:NSUTF8StringEncoding];
    [self _loadData:data MIMEType:@"text/html" textEncodingName:@"UTF-8" baseURL:baseURL unreachableURL:unreachableURL];
}

- (void)loadHTMLString:(NSString *)string baseURL:(NSURL *)baseURL
{
    WebCoreThreadViolationCheckRoundTwo();

    [self _loadHTMLString:string baseURL:[baseURL _webkit_URLFromURLOrSchemelessFileURL] unreachableURL:nil];
}

- (void)loadAlternateHTMLString:(NSString *)string baseURL:(NSURL *)baseURL forUnreachableURL:(NSURL *)unreachableURL
{
    WebCoreThreadViolationCheckRoundTwo();

    [self _loadHTMLString:string baseURL:[baseURL _webkit_URLFromURLOrSchemelessFileURL] unreachableURL:[unreachableURL _webkit_URLFromURLOrSchemelessFileURL]];
}

- (void)loadArchive:(WebArchive *)archive
{
    if (RefPtr coreArchive = [archive _coreLegacyWebArchive])
        protect(_private->coreFrame->loader())->loadArchive(*coreArchive);
}

- (void)stopLoading
{
    if (!_private->coreFrame)
        return;
    protect(_private->coreFrame->loader())->stopForUserCancel();
}

- (void)reload
{
    protect(_private->coreFrame->loader())->reload({ });
}

- (void)reloadFromOrigin
{
    protect(_private->coreFrame->loader())->reload(WebCore::ReloadOption::FromOrigin);
}

- (WebFrame *)findFrameNamed:(NSString *)name
{
    RefPtr coreFrame = _private->coreFrame.get();
    if (!coreFrame)
        return nil;
    return kit(dynamicDowncast<WebCore::LocalFrame>(coreFrame->tree().findByUniqueName(AtomStringImpl::add((__bridge CFStringRef)name).get(), *coreFrame).get()));
}

- (WebFrame *)parentFrame
{
    RefPtr coreFrame = _private->coreFrame.get();
    if (!coreFrame)
        return nil;
    return retainPtr(kit(protect(dynamicDowncast<WebCore::LocalFrame>(coreFrame->tree().parent())))).autorelease();
}

- (NSArray *)childFrames
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return @[];
    NSMutableArray *children = [NSMutableArray arrayWithCapacity:coreFrame->tree().childCount()];
    for (RefPtr child = coreFrame->tree().firstChild(); child; child = child->tree().nextSibling())
        [children addObject:protect(kit(dynamicDowncast<WebCore::LocalFrame>(child.get())))];
    return children;
}

- (WebScriptObject *)windowObject
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return 0;
    return protect(coreFrame->script())->windowScriptObject();
}

- (JSGlobalContextRef)globalContext
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return 0;
    return toGlobalRef(protect(coreFrame->script())->globalObject(WebCore::mainThreadNormalWorldSingleton()));
}

#if JSC_OBJC_API_ENABLED
- (JSContext *)javaScriptContext
{
    auto coreFrame = _private->coreFrame;
    if (!coreFrame)
        return 0;
    return protect(coreFrame->script())->javaScriptContext();
}
#endif

@end
