/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#import "PageClientImplCocoa.h"

#import "APIFrameInfo.h"
#import "APIUIClient.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeTransaction.h"
#import "WKFrameInfoInternal.h"
#import "WKWebViewInternal.h"
#import "WebFullScreenManagerProxy.h"
#import "WebPageProxy.h"
#import "WebPreferences.h"
#import <WebCore/AlternativeTextUIController.h>
#import <WebCore/Color.h>
#import <WebCore/FixedContainerEdges.h>
#import <WebCore/FloatQuad.h>
#import <WebCore/FloatRect.h>
#import <WebCore/IntRect.h>
#import <WebCore/IntSize.h>
#import <WebCore/TextAnimationTypes.h>
#import <WebCore/WritingToolsTypes.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <pal/spi/ios/BrowserEngineKitSPI.h>
#import <wtf/Vector.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/WTFString.h>

#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
#import <WebCore/ShareableBitmap.h>
#import <pal/crypto/CryptoDigest.h>
#import <wtf/CryptographicallyRandomNumber.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RunLoop.h>
#import <wtf/WorkQueue.h>
#import <wtf/cf/VectorCF.h>
#endif

#if ENABLE(SCREEN_TIME)
#import <pal/cocoa/ScreenTimeSoftLink.h>
#endif

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(PageClientImplCocoa);

PageClientImplCocoa::PageClientImplCocoa(WKWebView *webView)
    : m_webView { webView }
    , m_alternativeTextUIController { makeUnique<WebCore::AlternativeTextUIController>() }
{
}

PageClientImplCocoa::~PageClientImplCocoa() = default;

void PageClientImplCocoa::obscuredContentInsetsDidChange()
{
    RetainPtr webView = m_webView.get();
    [webView _recalculateViewportSizesWithMinimumViewportInset:[webView minimumViewportInset] maximumViewportInset:[webView maximumViewportInset] throwOnInvalidInput:NO];
}

void PageClientImplCocoa::themeColorWillChange()
{
    [webView() willChangeValueForKey:@"themeColor"];
}

void PageClientImplCocoa::themeColorDidChange()
{
    [webView() didChangeValueForKey:@"themeColor"];
}

void PageClientImplCocoa::underPageBackgroundColorWillChange()
{
    [webView() willChangeValueForKey:@"underPageBackgroundColor"];
}

void PageClientImplCocoa::underPageBackgroundColorDidChange()
{
    RetainPtr webView = this->webView();

    [webView didChangeValueForKey:@"underPageBackgroundColor"];
#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
    [webView _updateTopScrollPocketCaptureColor];
#endif
#if ENABLE(MANAGED_REFRESHCONTROL_APPEARANCE)
    [webView _updateRefreshControlAppearance];
#endif
}

void PageClientImplCocoa::sampledPageTopColorWillChange()
{
    [webView() willChangeValueForKey:@"_sampledPageTopColor"];
}

void PageClientImplCocoa::sampledPageTopColorDidChange()
{
    [webView() didChangeValueForKey:@"_sampledPageTopColor"];
}

#if PLATFORM(IOS_FAMILY)
void PageClientImplCocoa::effectivePageAppearanceWillChange()
{
    [webView() willChangeValueForKey:@"_effectivePageAppearance"];
}

void PageClientImplCocoa::effectivePageAppearanceDidChange()
{
    [webView() didChangeValueForKey:@"_effectivePageAppearance"];
}
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
static WorkQueue& immersiveImageHashingQueue()
{
    static NeverDestroyed<Ref<WorkQueue>> queue(WorkQueue::create("com.apple.WebKit.ImmersiveImageHashing"_s, WorkQueue::QOS::UserInitiated));
    return queue.get();
}

static RetainPtr<NSString> immersiveImageIdentifier(CGImageRef image)
{
    ASSERT(!RunLoop::isMain());

    static const std::array<uint8_t, 32> salt = [] {
        std::array<uint8_t, 32> bytes;
        cryptographicallyRandomValues(bytes);
        return bytes;
    }();

    RetainPtr imageData = adoptCF(CGDataProviderCopyData(CGImageGetDataProvider(image)));
    if (!imageData)
        return nil;

    auto digest = PAL::Crypto::CryptoDigest::create(PAL::Crypto::CryptoDigest::Algorithm::SHA_256);
    digest->addBytes(salt);
    for (size_t value : { CGImageGetWidth(image), CGImageGetHeight(image), CGImageGetBitsPerComponent(image), CGImageGetBitsPerPixel(image), CGImageGetBytesPerRow(image), static_cast<size_t>(CGImageGetBitmapInfo(image)) })
        digest->addBytes(asByteSpan(value));
    digest->addBytes(span(imageData.get()));
    return digest->toHexString().createNSString();
}
#endif

void PageClientImplCocoa::allowImmersiveElement(Ref<API::FrameInfo>&& frameInfo, CompletionHandler<void(bool)>&& completion) const
{
    [webView() _allowImmersiveElement:wrapper(WTF::move(frameInfo)).get() completion:WTF::move(completion)];
}

void PageClientImplCocoa::presentImmersiveElement(ImmersiveElementDetails&& details, Ref<API::FrameInfo>&& frameInfo, CompletionHandler<void(bool)>&& completion) const
{
    WTF::switchOn(WTF::move(details), [&](WebCore::LayerHostingContextIdentifier contextID) {
        [webView() _presentImmersiveElement:contextID frameInfo:wrapper(WTF::move(frameInfo)).get() completion:WTF::move(completion)];
#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    }, [&](ImmersiveImageDetails&& imageDetails) {
        RefPtr bitmap = WebCore::ShareableBitmap::create(WTF::move(imageDetails.handle), WebCore::SharedMemory::Protection::ReadOnly);
        if (!bitmap)
            return completion(false);

        RetainPtr image = bitmap->createPlatformImage(WebCore::CopyBackingStore);
        if (!image)
            return completion(false);

        RetainPtr<NSNumber> focalLength = imageDetails.focalLengthIn35mm ? adoptNS([[NSNumber alloc] initWithFloat:*imageDetails.focalLengthIn35mm]) : nullptr;
        immersiveImageHashingQueue().dispatch([weakWebView = WeakObjCPtr<WKWebView> { webView().get() }, image = WTF::move(image), focalLength = WTF::move(focalLength), frameInfo = WTF::move(frameInfo), completion = WTF::move(completion)] mutable {
            RetainPtr imageIdentifier = immersiveImageIdentifier(image.get());
            RunLoop::mainSingleton().dispatch([weakWebView = WTF::move(weakWebView), image = WTF::move(image), focalLength = WTF::move(focalLength), imageIdentifier = WTF::move(imageIdentifier), frameInfo = WTF::move(frameInfo), completion = WTF::move(completion)] mutable {
                RetainPtr webView = weakWebView.get();
                if (!webView || !imageIdentifier)
                    return completion(false);

                [webView _presentImmersiveImageElement:image.get() focalLengthIn35mm:focalLength.get() imageIdentifier:imageIdentifier.get() frameInfo:wrapper(WTF::move(frameInfo)).get() completion:WTF::move(completion)];
            });
        });
#endif
    });
}

void PageClientImplCocoa::dismissImmersiveElement(CompletionHandler<void()>&& completion) const
{
    [webView() _dismissImmersiveElement:WTF::move(completion)];
}
#endif

void PageClientImplCocoa::isPlayingAudioWillChange()
{
    [webView() willChangeValueForKey:RetainPtr { NSStringFromSelector(@selector(_isPlayingAudio)) }.get()];
}

void PageClientImplCocoa::isPlayingAudioDidChange()
{
    [webView() didChangeValueForKey:RetainPtr { NSStringFromSelector(@selector(_isPlayingAudio)) }.get()];
}

bool PageClientImplCocoa::scrollingUpdatesDisabledForTesting()
{
    return [webView() _scrollingUpdatesDisabledForTesting];
}

#if ENABLE(ATTACHMENT_ELEMENT)

void PageClientImplCocoa::didInsertAttachment(API::Attachment& attachment, const String& source)
{
    [webView() _didInsertAttachment:attachment withSource:source.createNSString().get()];
}

void PageClientImplCocoa::didRemoveAttachment(API::Attachment& attachment)
{
    [webView() _didRemoveAttachment:attachment];
}

void PageClientImplCocoa::didInvalidateDataForAttachment(API::Attachment& attachment)
{
    [webView() _didInvalidateDataForAttachment:attachment];
}

NSFileWrapper *PageClientImplCocoa::allocFileWrapperInstance() const
{
    RetainPtr cls = [webView() configuration]._attachmentFileWrapperClass ?: [NSFileWrapper class];
    SUPPRESS_RETAINPTR_CTOR_ADOPT return [cls.get() alloc];
}

NSSet *PageClientImplCocoa::serializableFileWrapperClasses() const
{
    RetainPtr<Class> defaultFileWrapperClass = NSFileWrapper.class;
    RetainPtr<Class> configuredFileWrapperClass = [webView() configuration]._attachmentFileWrapperClass;
    if (configuredFileWrapperClass && configuredFileWrapperClass.get() != defaultFileWrapperClass.get())
        return [NSSet setWithObjects:configuredFileWrapperClass.get(), defaultFileWrapperClass.get(), nil];
    return [NSSet setWithObjects:defaultFileWrapperClass.get(), nil];
}

#endif

#if ENABLE(APP_HIGHLIGHTS)
void PageClientImplCocoa::storeAppHighlight(const WebCore::AppHighlight &highlight)
{
    [webView() _storeAppHighlight:highlight];
}
#endif // ENABLE(APP_HIGHLIGHTS)

void PageClientImplCocoa::pageClosed()
{
    m_alternativeTextUIController->clear();
}

#if ENABLE(GPU_PROCESS)
void PageClientImplCocoa::gpuProcessDidFinishLaunching()
{
    RetainPtr webView = m_webView.get();
    [webView willChangeValueForKey:@"_gpuProcessIdentifier"];
    [webView didChangeValueForKey:@"_gpuProcessIdentifier"];
}

void PageClientImplCocoa::gpuProcessDidExit()
{
    RetainPtr webView = m_webView.get();
    [webView willChangeValueForKey:@"_gpuProcessIdentifier"];
    [webView didChangeValueForKey:@"_gpuProcessIdentifier"];
}
#endif

#if ENABLE(MODEL_PROCESS)
void PageClientImplCocoa::modelProcessDidFinishLaunching()
{
    RetainPtr webView = m_webView.get();
    [webView willChangeValueForKey:@"_modelProcessIdentifier"];
    [webView didChangeValueForKey:@"_modelProcessIdentifier"];
}

void PageClientImplCocoa::modelProcessDidExit()
{
    RetainPtr webView = m_webView.get();
    [webView willChangeValueForKey:@"_modelProcessIdentifier"];
    [webView didChangeValueForKey:@"_modelProcessIdentifier"];
}
#endif

std::optional<WebCore::DictationContext> PageClientImplCocoa::addDictationAlternatives(PlatformTextAlternatives *alternatives)
{
    return m_alternativeTextUIController->addAlternatives(alternatives);
}

void PageClientImplCocoa::replaceDictationAlternatives(PlatformTextAlternatives *alternatives, WebCore::DictationContext context)
{
    m_alternativeTextUIController->replaceAlternatives(alternatives, context);
}

void PageClientImplCocoa::removeDictationAlternatives(WebCore::DictationContext dictationContext)
{
    m_alternativeTextUIController->removeAlternatives(dictationContext);
}

Vector<String> PageClientImplCocoa::dictationAlternatives(WebCore::DictationContext dictationContext)
{
    return makeVector<String>(retainPtr(RetainPtr { platformDictationAlternatives(dictationContext) }.get().alternativeStrings).get());
}

PlatformTextAlternatives *PageClientImplCocoa::platformDictationAlternatives(WebCore::DictationContext dictationContext)
{
    return m_alternativeTextUIController->alternativesForContext(dictationContext);
}

void PageClientImplCocoa::microphoneCaptureWillChange()
{
    [webView() willChangeValueForKey:@"microphoneCaptureState"];
}

void PageClientImplCocoa::cameraCaptureWillChange()
{
    [webView() willChangeValueForKey:@"cameraCaptureState"];
}

void PageClientImplCocoa::displayCaptureWillChange()
{
    [webView() willChangeValueForKey:@"_displayCaptureState"];
}

void PageClientImplCocoa::displayCaptureSurfacesWillChange()
{
    [webView() willChangeValueForKey:@"_displayCaptureSurfaces"];
}

void PageClientImplCocoa::systemAudioCaptureWillChange()
{
    [webView() willChangeValueForKey:@"_systemAudioCaptureState"];
}

void PageClientImplCocoa::geolocationUsageStateWillChange()
{
    [webView() willChangeValueForKey:@"geolocationUsageState"];
}

void PageClientImplCocoa::geolocationUsageStateDidChange()
{
    [webView() didChangeValueForKey:@"geolocationUsageState"];
}

void PageClientImplCocoa::microphoneCaptureChanged()
{
    [webView() didChangeValueForKey:@"microphoneCaptureState"];
}

void PageClientImplCocoa::cameraCaptureChanged()
{
    [webView() didChangeValueForKey:@"cameraCaptureState"];
}

void PageClientImplCocoa::displayCaptureChanged()
{
    [webView() didChangeValueForKey:@"_displayCaptureState"];
}

void PageClientImplCocoa::displayCaptureSurfacesChanged()
{
    [webView() didChangeValueForKey:@"_displayCaptureSurfaces"];
}

void PageClientImplCocoa::systemAudioCaptureChanged()
{
    [webView() didChangeValueForKey:@"_systemAudioCaptureState"];
}

WindowKind PageClientImplCocoa::windowKind()
{
    RetainPtr window = [webView() window];
    if (!window)
        return WindowKind::Unparented;
    if ([window isKindOfClass:NSClassFromString(@"_SCNSnapshotWindow")])
        return WindowKind::InProcessSnapshotting;
    return WindowKind::Normal;
}

#if ENABLE(WRITING_TOOLS)
void PageClientImplCocoa::proofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(const WebCore::WritingTools::TextSuggestion::ID& replacementID, WebCore::IntRect selectionBoundsInRootView)
{
    [webView() _proofreadingSessionShowDetailsForSuggestionWithUUID:replacementID.createNSUUID().get() relativeToRect:selectionBoundsInRootView];
}

void PageClientImplCocoa::proofreadingSessionUpdateStateForSuggestionWithID(WebCore::WritingTools::TextSuggestion::State state, const WebCore::WritingTools::TextSuggestion::ID& replacementID)
{
    [webView() _proofreadingSessionUpdateState:state forSuggestionWithUUID:replacementID.createNSUUID().get()];
}

static NSString *writingToolsActiveKeySingleton()
{
    static NeverDestroyed<RetainPtr<NSString>> writingToolsActiveKey = retainPtr(@"writingToolsActive");
    return writingToolsActiveKey.get().get();
}

void PageClientImplCocoa::writingToolsActiveWillChange()
{
    [webView() willChangeValueForKey:writingToolsActiveKeySingleton()];
}

void PageClientImplCocoa::writingToolsActiveDidChange()
{
    [webView() didChangeValueForKey:writingToolsActiveKeySingleton()];
}

void PageClientImplCocoa::didEndPartialIntelligenceTextAnimation()
{
    [webView() _didEndPartialIntelligenceTextAnimation];
}

bool PageClientImplCocoa::writingToolsTextReplacementsFinished()
{
    return [webView() _writingToolsTextReplacementsFinished];
}

void PageClientImplCocoa::addTextAnimationForAnimationID(const WTF::UUID& uuid, const WebCore::TextAnimationData& data)
{
    [webView() _addTextAnimationForAnimationID:uuid.createNSUUID().get() withData:data];
}

void PageClientImplCocoa::removeTextAnimationForAnimationID(const WTF::UUID& uuid)
{
    [webView() _removeTextAnimationForAnimationID:uuid.createNSUUID().get()];
}

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
void PageClientImplCocoa::addTextEffectForID(const WTF::UUID& uuid, WebCore::TextEffectData&& data)
{
    [webView() _addTextEffectForID:uuid.createNSUUID().get() withData:data];
}

void PageClientImplCocoa::removeTextEffectForID(const WTF::UUID& uuid)
{
    [webView() _removeTextEffectForID:uuid.createNSUUID().get()];
}
#endif // ENABLE(WRITING_TOOLS_TEXT_EFFECTS)

#endif

#if ENABLE(SCREEN_TIME)
void PageClientImplCocoa::didChangeScreenTimeWebpageControllerURL()
{
    updateScreenTimeWebpageControllerURL(webView().get());
}

void PageClientImplCocoa::updateScreenTimeWebpageControllerURL(WKWebView *webView)
{
    if (!PAL::isScreenTimeFrameworkAvailable())
        return;

    RefPtr pageProxy = [webView _page].get();
    if (pageProxy && !protect(pageProxy->preferences())->screenTimeEnabled()) {
        [webView _uninstallScreenTimeWebpageController];
        return;
    }

    if ([webView window])
        [webView _installScreenTimeWebpageControllerIfNeeded];

    RetainPtr screenTimeWebpageController = [webView _screenTimeWebpageController];
    [screenTimeWebpageController setURL:[webView _mainFrameURL]];
}

void PageClientImplCocoa::setURLIsPictureInPictureForScreenTime(bool value)
{
    RetainPtr screenTimeWebpageController = [webView() _screenTimeWebpageController];
    if (!screenTimeWebpageController)
        return;

    [screenTimeWebpageController setURLIsPictureInPicture:value];
}

void PageClientImplCocoa::setURLIsPlayingVideoForScreenTime(bool value)
{
    RetainPtr screenTimeWebpageController = [webView() _screenTimeWebpageController];
    if (!screenTimeWebpageController)
        return;

    [screenTimeWebpageController setURLIsPlayingVideo:value];
}

#endif

void PageClientImplCocoa::viewIsBecomingVisible()
{
#if ENABLE(SCREEN_TIME)
    [webView() _updateScreenTimeBasedOnWindowVisibility];
#endif
}

void PageClientImplCocoa::viewIsBecomingInvisible()
{
#if ENABLE(SCREEN_TIME)
    [webView() _updateScreenTimeBasedOnWindowVisibility];
#endif
}

#if ENABLE(GAMEPAD)
void PageClientImplCocoa::setGamepadsRecentlyAccessed(GamepadsRecentlyAccessed gamepadsRecentlyAccessed)
{
    [webView() _setGamepadsRecentlyAccessed:(gamepadsRecentlyAccessed == GamepadsRecentlyAccessed::No) ? NO : YES];
}

#if PLATFORM(VISION)
void PageClientImplCocoa::gamepadsConnectedStateChanged()
{
    [m_webView _gamepadsConnectedStateChanged];
}
#endif
#endif

void PageClientImplCocoa::hasActiveNowPlayingSessionChanged(bool hasActiveNowPlayingSession)
{
    RetainPtr webView = m_webView.get();
    if ([webView _hasActiveNowPlayingSession] == hasActiveNowPlayingSession)
        return;

    RELEASE_LOG(ViewState, "%p PageClientImplCocoa::hasActiveNowPlayingSessionChanged %d", webView.get(), hasActiveNowPlayingSession);

    [webView willChangeValueForKey:@"_hasActiveNowPlayingSession"];
    [webView _setHasActiveNowPlayingSession:hasActiveNowPlayingSession];
    [webView didChangeValueForKey:@"_hasActiveNowPlayingSession"];
}

void PageClientImplCocoa::videoControlsManagerDidChange()
{
    RetainPtr webView = m_webView.get();
    RELEASE_LOG(ViewState, "%p PageClientImplCocoa::videoControlsManagerDidChange %d", webView.get(), [webView _canEnterFullscreen]);
    [webView willChangeValueForKey:@"_canEnterFullscreen"];
    [webView didChangeValueForKey:@"_canEnterFullscreen"];
}

CocoaWindow *PageClientImplCocoa::platformWindow() const
{
    return [webView() window];
}

void PageClientImplCocoa::processDidUpdateThrottleState()
{
    RetainPtr webView = m_webView.get();
    [webView willChangeValueForKey:@"_webProcessState"];
    [webView didChangeValueForKey:@"_webProcessState"];
}

#if ENABLE(FULLSCREEN_API)
void PageClientImplCocoa::setFullScreenClientForTesting(std::unique_ptr<WebFullScreenManagerProxyClient>&& client)
{
    m_fullscreenClientForTesting = WTF::move(client);
}
#endif

void PageClientImplCocoa::didCommitLayerTree(const RemoteLayerTreeTransaction& transaction, const std::optional<MainFrameData>&, const PageData&, const TransactionID&)
{
    [webView() _updateScrollGeometryWithContentOffset:transaction.scrollPosition() contentSize:transaction.scrollGeometryContentSize()];
}

void PageClientImplCocoa::didUpdateFixedContainerEdges(const WebCore::FixedContainerEdges& edges)
{
    [webView() _updateFixedContainerEdges:edges];
}

#if ENABLE(TWO_PHASE_CLICKS)

void PageClientImplCocoa::didNotHandleTapAsClick(const WebCore::IntPoint& point)
{
    [webView() _didNotHandleTapAsClick:point];
}

void PageClientImplCocoa::didHandleTapAsHover()
{
    [webView() _didHandleTapAsHover];
}

void PageClientImplCocoa::didCompleteSyntheticClick()
{
    [webView() _didCompleteSyntheticClick];
}

void PageClientImplCocoa::commitPotentialTapFailed()
{
    [webView() _commitPotentialTapFailed];
}

void PageClientImplCocoa::didGetTapHighlightGeometries(WebKit::TapIdentifier requestID, const WebCore::Color& color, const Vector<WebCore::FloatQuad>& highlightedQuads, WebCore::CornerRadii&& cornerRadii, bool nodeHasBuiltInClickHandling)
{
    [webView() _didGetTapHighlightGeometries:requestID color:color quads:highlightedQuads cornerRadii:WTF::move(cornerRadii) nodeHasBuiltInClickHandling:nodeHasBuiltInClickHandling];
}

bool PageClientImplCocoa::isPotentialTapInProgress() const
{
    return [webView() _isPotentialTapInProgress];
}

void PageClientImplCocoa::disableDoubleTapGesturesDuringTapIfNecessary(WebKit::TapIdentifier requestID)
{
    [webView() _disableDoubleTapGesturesDuringTapIfNecessary:requestID];
}

void PageClientImplCocoa::handleSmartMagnificationInformationForPotentialTap(WebKit::TapIdentifier requestID, const WebCore::FloatRect& renderRect, bool fitEntireRect, double viewportMinimumScale, double viewportMaximumScale, bool nodeIsRootLevel, bool nodeIsPluginElement)
{
    [webView() _handleSmartMagnificationInformationForPotentialTap:requestID renderRect:renderRect fitEntireRect:fitEntireRect viewportMinimumScale:viewportMinimumScale viewportMaximumScale:viewportMaximumScale nodeIsRootLevel:nodeIsRootLevel nodeIsPluginElement:nodeIsPluginElement];
}

#endif // ENABLE(TWO_PHASE_CLICKS)

void PageClientImplCocoa::translateAccessibilityAnnouncementStrings(Vector<String>&& strings, String&& targetLocaleIdentifier, CompletionHandler<void(Vector<String>&&)>&& completion)
{
    RetainPtr webView = this->webView();
    if (!webView)
        return completion({ });

    [webView _translateAccessibilityAnnouncementStrings:createNSArray(strings).get() targetLocaleIdentifier:targetLocaleIdentifier.createNSString().get() completionHandler:WTF::move(completion)];
}

} // namespace WebKit
