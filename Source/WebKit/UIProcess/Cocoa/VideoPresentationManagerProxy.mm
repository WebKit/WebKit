/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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
#import "VideoPresentationManagerProxy.h"

#if ENABLE(VIDEO_PRESENTATION_MODE)

#import "APIPageConfiguration.h"
#import "APIUIClient.h"
#import "DrawingAreaProxy.h"
#import "GPUProcessProxy.h"
#import "LayerHostingVisibilityPropagator.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "PageClient.h"
#import "PlaybackSessionInterfaceAVKit.h"
#import "PlaybackSessionInterfaceLMK.h"
#import "PlaybackSessionManagerProxy.h"
#import "RemoteLayerTreeDrawingAreaProxy.h"
#import "RemoteLayerTreeHost.h"
#import "VideoPresentationInterfaceAVKit.h"
#import "VideoPresentationInterfaceLMK.h"
#import "VideoPresentationManagerMessages.h"
#import "VideoPresentationManagerProxyMessages.h"
#import "WKVideoView.h"
#import "WebFullScreenManagerProxy.h"
#import "WebPageProxy.h"
#import "WebProcessPool.h"
#import "WebProcessProxy.h"
#import <QuartzCore/CoreAnimation.h>
#import <WebCore/HTMLMediaElement.h>
#import <WebCore/MediaPlayerEnums.h>
#import <WebCore/NullVideoPresentationInterface.h>
#import <WebCore/PlaybackSessionInterfaceAVKitLegacy.h>
#import <WebCore/PlaybackSessionInterfaceMac.h>
#import <WebCore/PlaybackSessionInterfaceTVOS.h>
#import <WebCore/TimeRanges.h>
#import <WebCore/VideoPresentationInterfaceAVKitLegacy.h>
#import <WebCore/VideoPresentationInterfaceMac.h>
#import <WebCore/VideoPresentationInterfaceTVOS.h>
#import <WebCore/WebAVPlayerLayer.h>
#import <WebCore/WebAVPlayerLayerView.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/LoggerHelper.h>
#import <wtf/MachSendRightAnnotated.h>
#import <wtf/MathExtras.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#import <pal/cocoa/AVFoundationSoftLink.h>

#if PLATFORM(IOS_FAMILY)
#import "UIKitSPI.h"
#import <UIKit/UIView.h>
#import <pal/spi/cocoa/AVKitSPI.h>
#endif

#if USE(EXTENSIONKIT_LAYER_HOSTING)
#import <BrowserEngineKit/BELayerHierarchyHostingTransactionCoordinator.h>
#import <BrowserEngineKit/BELayerHierarchyHostingView.h>
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, connection)

@interface WKLayerHostView : CocoaView
@property (nonatomic, assign) uint32_t contextID;
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
@property (nonatomic, strong) CocoaView *visibilityPropagationView;
#endif
@end

@implementation WKLayerHostView {
#if PLATFORM(IOS_FAMILY)
    WeakObjCPtr<UIWindow> _window;
#endif
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    RetainPtr<CocoaView> _visibilityPropagationView;
#if USE(EXTENSIONKIT_LAYER_HOSTING)
@public
    RetainPtr<BELayerHierarchyHostingView> _hostingView;
#endif
#endif
}

#if PLATFORM(IOS_FAMILY)
+ (Class)layerClass {
    return [CALayerHost class];
}
#else
- (CALayer *)makeBackingLayer
{
    return adoptNS([[CALayerHost alloc] init]).autorelease();
}
#endif

- (uint32_t)contextID {
    return [[self layerHost] contextId];
}

- (void)setContextID:(uint32_t)contextID {
    [[self layerHost] setContextId:contextID];
}

- (CALayerHost *)layerHost {
    return checked_objc_cast<CALayerHost>([self layer]);
}

- (BOOL)clipsToBounds {
    return NO;
}

#if PLATFORM(IOS_FAMILY)
- (void)willMoveToWindow:(UIWindow *)newWindow {
    _window = newWindow;
    [super willMoveToWindow:newWindow];
}

- (UIWindow *)window {
    if (!_window)
        return nil;
    return [super window];
}
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
- (CocoaView *)visibilityPropagationView
{
    return _visibilityPropagationView.get();
}

- (void)setVisibilityPropagationView:(CocoaView *)visibilityPropagationView
{
    [_visibilityPropagationView removeFromSuperview];
    _visibilityPropagationView = visibilityPropagationView;
    [self addSubview:_visibilityPropagationView.get()];
}
#endif // HAVE(VISIBILITY_PROPAGATION_VIEW)

@end

#if PLATFORM(IOS_FAMILY)
@interface WKVideoFullScreenViewController : UIViewController
- (instancetype)initWithAVPlayerViewController:(AVPlayerViewController *)viewController NS_DESIGNATED_INITIALIZER;
- (instancetype)initWithNibName:(NSString *)nibNameOrNil bundle:(NSBundle *)nibBundleOrNil NS_UNAVAILABLE;
- (instancetype)initWithCoder:(NSCoder *)aDecoder NS_UNAVAILABLE;
- (instancetype)init NS_UNAVAILABLE;
@end

@implementation WKVideoFullScreenViewController {
    WeakObjCPtr<AVPlayerViewController> _avPlayerViewController;
}

- (instancetype)initWithAVPlayerViewController:(AVPlayerViewController *)controller
{
    if (!(self = [super initWithNibName:nil bundle:nil]))
        return nil;

    _avPlayerViewController = controller;
    self.modalPresentationCapturesStatusBarAppearance = YES;
    self.modalPresentationStyle = UIModalPresentationOverFullScreen;

    return self;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    // FIXME: <rdar://131638772> UIScreen.mainScreen is deprecated.
    self.view.frame = UIScreen.mainScreen.bounds;
ALLOW_DEPRECATED_DECLARATIONS_END
    self.view.backgroundColor = [UIColor blackColor];
    [_avPlayerViewController.get() view].autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
}

#if !PLATFORM(VISION)
- (BOOL)prefersStatusBarHidden
{
    return YES;
}
#endif

@end

#endif

@interface WKProjectionWrapperLayer : CALayer
@end

@implementation WKProjectionWrapperLayer

- (void)layoutSublayers
{
    [super layoutSublayers];

    RetainPtr contentsLayer = dynamic_objc_cast<CALayer>([[self sublayers] firstObject]);
    if (!contentsLayer)
        return;

    auto bounds = [self bounds];
    if (CGRectEqualToRect([contentsLayer bounds], bounds))
        return;

    [contentsLayer setBounds:bounds];
    [contentsLayer setPosition:CGPointMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds))];
}

@end

#if PLATFORM(IOS_FAMILY)
static constexpr double projectionDragSpeedRadiansPerPoint = 0.005;
static constexpr double projectionPitchLimitRadians = piOverTwoDouble - 0.01;
static constexpr double projectionMinimumFieldOfView = 30;
static constexpr double projectionMaximumFieldOfView = 110;

static double clampProjectionPitch(double pitchInDegrees)
{
    return clampTo<double>(pitchInDegrees, -rad2deg(projectionPitchLimitRadians), rad2deg(projectionPitchLimitRadians));
}

static double clampProjectionFieldOfView(double fieldOfView)
{
    return clampTo<double>(fieldOfView, projectionMinimumFieldOfView, projectionMaximumFieldOfView);
}

@interface WKProjectionCameraGestureController : NSObject
- (instancetype)initWithProxy:(WebKit::VideoPresentationManagerProxy&)proxy contextID:(WebKit::PlaybackSessionContextIdentifier)contextID NS_DESIGNATED_INITIALIZER;
+ (instancetype)new NS_UNAVAILABLE;
- (instancetype)init NS_UNAVAILABLE;
- (void)attachToView:(UIView *)view;
- (void)detach;
- (RetainPtr<NSDictionary>)stateForTesting;
@end

@implementation WKProjectionCameraGestureController {
    WeakPtr<WebKit::VideoPresentationManagerProxy> _proxy;
    std::optional<WebKit::PlaybackSessionContextIdentifier> _contextID;
    RetainPtr<UIView> _view;
    RetainPtr<UIView> _hostView;
    RetainPtr<UIPanGestureRecognizer> _panRecognizer;
    RetainPtr<UIPinchGestureRecognizer> _pinchRecognizer;
    WebKit::VideoPresentationManagerProxy::SpatialCamera _gestureCamera;
    unsigned _activeGestures;
    double _pinchStartFieldOfView;
}

- (instancetype)initWithProxy:(WebKit::VideoPresentationManagerProxy&)proxy contextID:(WebKit::PlaybackSessionContextIdentifier)contextID
{
    if (!(self = [super init]))
        return nil;

    _proxy = proxy;
    _contextID = contextID;
    return self;
}

- (void)attachToView:(UIView *)view
{
    if (_view == view) {
        [_hostView setFrame:[view bounds]];
        return;
    }

    [self detach];

    _view = view;
    if (!view)
        return;

    _hostView = adoptNS([[UIView alloc] initWithFrame:[view bounds]]);
    [_hostView setAutoresizingMask:UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight];
    [_hostView setUserInteractionEnabled:YES];
    [view addSubview:_hostView.get()];

    _panRecognizer = adoptNS([[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(handlePan:)]);
    [_panRecognizer setMaximumNumberOfTouches:1];
    [_hostView addGestureRecognizer:_panRecognizer.get()];

    _pinchRecognizer = adoptNS([[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(handlePinch:)]);
    [_hostView addGestureRecognizer:_pinchRecognizer.get()];
}

- (void)detach
{
    [_hostView removeFromSuperview];

    _activeGestures = 0;
    _hostView = nil;
    _panRecognizer = nil;
    _pinchRecognizer = nil;
    _view = nil;
}

- (RetainPtr<NSDictionary>)stateForTesting
{
    return @{
        @"cameraGestureHostedOnOverlay": @([_hostView superview] == _view.get()),
        @"cameraGestureHostViewWidth": @([_hostView bounds].size.width),
        @"cameraGestureHostViewHeight": @([_hostView bounds].size.height),
        @"cameraGestureHasPan": @(!![_panRecognizer view]),
        @"cameraGestureHasPinch": @(!![_pinchRecognizer view]),
    };
}

- (std::optional<WebKit::VideoPresentationManagerProxy::SpatialCamera>)reportedCamera
{
    RefPtr proxy = _proxy;
    if (!proxy || !_contextID)
        return std::nullopt;
    return proxy->projectionCamera(*_contextID);
}

- (BOOL)beginGesture
{
    if (_activeGestures++)
        return YES;

    auto camera = [self reportedCamera];
    if (!camera) {
        _activeGestures = 0;
        return NO;
    }

    _gestureCamera = *camera;
    return YES;
}

- (void)endGesture
{
    if (_activeGestures)
        --_activeGestures;
}

- (void)sendGestureCamera
{
    RefPtr proxy = _proxy;
    if (!proxy || !_contextID)
        return;
    proxy->setSpatialCamera(*_contextID, _gestureCamera);
}

- (void)handlePan:(UIPanGestureRecognizer *)recognizer
{
    switch ([recognizer state]) {
    case UIGestureRecognizerStateBegan:
        if (![self beginGesture])
            return;
        break;
    case UIGestureRecognizerStateChanged:
        break;
    default:
        [self endGesture];
        return;
    }

    if (!_activeGestures)
        return;

    CGPoint delta = [recognizer translationInView:_hostView.get()];
    [recognizer setTranslation:CGPointZero inView:_hostView.get()];

    constexpr double degreesPerPoint = rad2deg(projectionDragSpeedRadiansPerPoint);
    _gestureCamera.yaw -= delta.x * degreesPerPoint;
    _gestureCamera.pitch = clampProjectionPitch(_gestureCamera.pitch - delta.y * degreesPerPoint);

    [self sendGestureCamera];
}

- (void)handlePinch:(UIPinchGestureRecognizer *)recognizer
{
    switch ([recognizer state]) {
    case UIGestureRecognizerStateBegan:
        if ([self beginGesture])
            _pinchStartFieldOfView = _gestureCamera.fieldOfView;
        return;
    case UIGestureRecognizerStateChanged:
        break;
    default:
        [self endGesture];
        return;
    }

    auto scale = [recognizer scale];
    if (!_activeGestures || scale <= 0)
        return;

    _gestureCamera.fieldOfView = clampProjectionFieldOfView(_pinchStartFieldOfView / scale);

    [self sendGestureCamera];
}

@end

#endif

namespace WebKit {
using namespace WebCore;

template <typename Message>
void VideoPresentationManagerProxy::sendToWebProcess(PlaybackSessionContextIdentifier contextId, Message&& message)
{
    RefPtr page = m_page.get();
    if (!page)
        return;
    RefPtr process = WebProcessProxy::processForIdentifier(contextId.processIdentifier());
    if (!process)
        return;
    process->send(std::forward<Message>(message), page->webPageIDInProcess(*process));
}

#if PLATFORM(IOS_FAMILY) && !HAVE(AVKIT)

RefPtr<VideoPresentationManagerProxy> VideoPresentationManagerProxy::create(WebPageProxy&)
{
    return nullptr;
}

void VideoPresentationManagerProxy::invalidate()
{
}

bool VideoPresentationManagerProxy::hasMode(HTMLMediaElementEnums::VideoFullscreenMode) const
{
    return false;
}

bool VideoPresentationManagerProxy::mayAutomaticallyShowVideoPictureInPicture() const
{
    return false;
}

void VideoPresentationManagerProxy::requestHideAndExitFullscreen()
{
}

void VideoPresentationManagerProxy::applicationDidBecomeActive()
{
}
#else

#pragma mark - VideoPresentationModelContext

VideoPresentationModelContext::VideoPresentationModelContext(VideoPresentationManagerProxy& manager, PlaybackSessionModelContext& playbackSessionModel, PlaybackSessionContextIdentifier contextId)
    : m_manager(manager)
    , m_playbackSessionModel(playbackSessionModel)
    , m_contextId(contextId)
{
}

VideoPresentationModelContext::~VideoPresentationModelContext() = default;

void VideoPresentationModelContext::addClient(VideoPresentationModelClient& client)
{
    ASSERT(!m_clients.contains(client));
    m_clients.add(client);
}

void VideoPresentationModelContext::removeClient(VideoPresentationModelClient& client)
{
    ASSERT(m_clients.contains(client));
    m_clients.remove(client);
}

void VideoPresentationManagerProxy::setDocumentVisibility(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, bool isDocumentVisible)
{
    if (m_mockVideoPresentationModeEnabled)
        return;

    auto contextId = contextIdForConnection(connection, identifier);
    if (RefPtr interface = findInterface(contextId)) {
        interface->documentVisibilityChanged(isDocumentVisible);
        Ref model = ensureModel(contextId);
        if (model->isChildOfElementFullscreen())
            videosInElementFullscreenChanged();
    }
}

void VideoPresentationManagerProxy::setIsChildOfElementFullscreen(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, bool isChildOfElementFullscreen)
{
    Ref model = ensureModel(connection, identifier);

    if (std::exchange(model->m_isChildOfElementFullscreen, isChildOfElementFullscreen) != isChildOfElementFullscreen)
        videosInElementFullscreenChanged();
}

void VideoPresentationManagerProxy::hasBeenInteractedWith(IPC::Connection& connection, HTMLMediaElementIdentifier identifier)
{
    auto contextId = contextIdForConnection(connection, identifier);
    Ref model = ensureModel(contextId);

    if (std::exchange(m_lastInteractedWithVideo, contextId) != contextId && model->isChildOfElementFullscreen())
        videosInElementFullscreenChanged();
}

void VideoPresentationManagerProxy::videosInElementFullscreenChanged()
{
    if (RefPtr page = m_page.get())
        page->videosInElementFullscreenChanged();
}

void VideoPresentationModelContext::setVideoDimensions(const WebCore::FloatSize& videoDimensions)
{
    if (m_videoDimensions == videoDimensions)
        return;

    m_videoDimensions = videoDimensions;
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, videoDimensions, ", clients=", m_clients.computeSize());
    m_clients.forEach([&](auto& client) {
        client.videoDimensionsChanged(videoDimensions);
    });
}

void VideoPresentationModelContext::audioSessionCategoryChanged(WebCore::AudioSessionCategory category, WebCore::AudioSessionMode mode, WebCore::RouteSharingPolicy policy)
{
    m_clients.forEach([&](auto& client) {
        client.audioSessionCategoryChanged(category, mode, policy);
    });
}

void VideoPresentationModelContext::routingContextUIDChanged(const String& routingContextUID)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, routingContextUID);
    m_clients.forEach([&](auto& client) {
        client.routingContextUIDChanged(routingContextUID);
    });
}

void VideoPresentationModelContext::setHasObjectViewBox(bool hasObjectViewBox)
{
    if (m_hasObjectViewBox == hasObjectViewBox)
        return;

    m_hasObjectViewBox = hasObjectViewBox;
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, hasObjectViewBox);
    m_clients.forEach([&](auto& client) {
        client.hasObjectViewBoxChanged(hasObjectViewBox);
    });
}

void VideoPresentationModelContext::requestCloseAllMediaPresentations(bool finishedWithMedia, CompletionHandler<void()>&& completionHandler)
{
    RefPtr manager = m_manager.get();
    if (!manager) {
        completionHandler();
        return;
    }

    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    manager->requestCloseAllMediaPresentations(m_contextId, finishedWithMedia, WTF::move(completionHandler));
}

#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
void VideoPresentationModelContext::setLayerHostingVisibilityPropagator(RefPtr<LayerHostingVisibilityPropagator>&& propagator)
{
    m_layerHostingVisibilityPropagator = WTF::move(propagator);
}
#endif

void VideoPresentationModelContext::requestFullscreenMode(HTMLMediaElementEnums::VideoFullscreenMode mode, bool finishedWithMedia)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, mode, ", finishedWithMedia: ", finishedWithMedia);
    if (RefPtr manager = m_manager.get())
        manager->requestFullscreenMode(m_contextId, mode, finishedWithMedia);
}

void VideoPresentationModelContext::setVideoLayerFrame(WebCore::FloatRect frame)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, frame);
    if (RefPtr manager = m_manager.get())
        manager->setVideoLayerFrame(m_contextId, frame);
}

void VideoPresentationModelContext::setVideoLayerGravity(WebCore::MediaPlayerEnums::VideoGravity gravity)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, gravity);
    if (RefPtr manager = m_manager.get())
        manager->setVideoLayerGravity(m_contextId, gravity);
}

void VideoPresentationModelContext::setVideoFullscreenFrame(WebCore::FloatRect frame)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, frame);
    if (RefPtr manager = m_manager.get())
        manager->setVideoFullscreenFrame(m_contextId, frame);
}

void VideoPresentationModelContext::fullscreenModeChanged(WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode, ShouldNotifyMediaElement shouldNotifyMediaElement)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, mode);
    if (RefPtr manager = m_manager.get(); manager && shouldNotifyMediaElement == ShouldNotifyMediaElement::Yes)
        manager->fullscreenModeChanged(m_contextId, mode);
    m_clients.forEach([&](auto& client) {
        client.fullscreenModeChanged(mode);
    });
}

#if PLATFORM(IOS_FAMILY)
UIViewController *VideoPresentationModelContext::presentingViewController()
{
    if (!m_manager || !m_manager->m_page)
        return nullptr;

    if (RefPtr pageClient = protect(protect(m_manager)->m_page)->pageClient())
        return pageClient->presentingViewController();
    return nullptr;
}

RetainPtr<UIViewController> VideoPresentationModelContext::createVideoFullscreenViewController(AVPlayerViewController *avPlayerViewController)
{
    return adoptNS([[WKVideoFullScreenViewController alloc] initWithAVPlayerViewController:avPlayerViewController]);
}
#endif

void VideoPresentationModelContext::requestUpdateInlineRect()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->requestUpdateInlineRect(m_contextId);
}

void VideoPresentationModelContext::requestVideoContentLayer()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->requestVideoContentLayer(m_contextId);
}

void VideoPresentationModelContext::returnVideoContentLayer()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->returnVideoContentLayer(m_contextId);
}

void VideoPresentationModelContext::returnVideoView()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->returnVideoView(m_contextId);
}

void VideoPresentationModelContext::didSetupFullscreen()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->didSetupFullscreen(m_contextId);
}

void VideoPresentationModelContext::didCreateFullscreenPlayerLayer()
{
    if (RefPtr manager = m_manager)
        manager->attachProjectionLayer(m_contextId);
}

void VideoPresentationModelContext::failedToEnterFullscreen()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager)
        manager->failedToEnterFullscreen(m_contextId);
}

void VideoPresentationModelContext::didEnterFullscreen(const WebCore::FloatSize& size)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, size);
    if (RefPtr manager = m_manager.get())
        manager->didEnterFullscreen(m_contextId, size);
}

void VideoPresentationModelContext::willExitFullscreen()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->willExitFullscreen(m_contextId);
}

void VideoPresentationModelContext::didExitFullscreen()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->didExitFullscreen(m_contextId);
}

void VideoPresentationModelContext::didCleanupFullscreen()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->didCleanupFullscreen(m_contextId);
}

void VideoPresentationModelContext::fullscreenMayReturnToInline()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->fullscreenMayReturnToInline(m_contextId);
}

#if ENABLE(LINEAR_MEDIA_PLAYER)
void VideoPresentationModelContext::didEnterExternalPlayback()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (auto* manager = m_manager.get())
        manager->didEnterExternalPlayback(m_contextId);
}

void VideoPresentationModelContext::didExitExternalPlayback()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (auto* manager = m_manager.get())
        manager->didExitExternalPlayback(m_contextId);
}
#endif

void VideoPresentationModelContext::requestRouteSharingPolicyAndContextUID(CompletionHandler<void(WebCore::RouteSharingPolicy, String&&)>&& completionHandler)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->requestRouteSharingPolicyAndContextUID(m_contextId, WTF::move(completionHandler));
    else
        completionHandler(WebCore::RouteSharingPolicy::Default, String { emptyString() });
}

void VideoPresentationModelContext::didEnterPictureInPicture()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->hasVideoInPictureInPictureDidChange(true);
}

void VideoPresentationModelContext::didExitPictureInPicture()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    if (RefPtr manager = m_manager.get())
        manager->hasVideoInPictureInPictureDidChange(false);
}

void VideoPresentationModelContext::willEnterPictureInPicture()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);

    if (RefPtr manager = m_manager)
        manager->projectionWillEnterPictureInPicture(m_contextId);

    m_clients.forEach([&](auto& client) {
        client.willEnterPictureInPicture();
    });
}

void VideoPresentationModelContext::failedToEnterPictureInPicture()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    m_clients.forEach([&](auto& client) {
        client.failedToEnterPictureInPicture();
    });
}

void VideoPresentationModelContext::willExitPictureInPicture()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);
    m_clients.forEach([&](auto& client) {
        client.willExitPictureInPicture();
    });
}

void VideoPresentationModelContext::setRequiresTextTrackRepresentation(bool requiresTextTrackRepresentation)
{
    if (RefPtr manager = m_manager.get())
        manager->setRequiresTextTrackRepresentation(m_contextId, requiresTextTrackRepresentation);
}

void VideoPresentationModelContext::setTextTrackRepresentationBounds(const IntRect& bounds)
{
    if (RefPtr manager = m_manager.get())
        manager->setTextTrackRepresentationBounds(m_contextId, bounds);
}

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
void VideoPresentationModelContext::requestShowCaptionDisplaySettingsPreview(const String& profileID)
{
    if (RefPtr manager = m_manager.get())
        manager->requestShowCaptionDisplaySettingsPreview(m_contextId, profileID);
}

void VideoPresentationModelContext::requestHideCaptionDisplaySettingsPreview()
{
    if (RefPtr manager = m_manager.get())
        manager->requestHideCaptionDisplaySettingsPreview(m_contextId);
}
#endif

#if !RELEASE_LOG_DISABLED
uint64_t VideoPresentationModelContext::logIdentifier() const
{
    return m_playbackSessionModel->logIdentifier();
}

uint64_t VideoPresentationModelContext::nextChildIdentifier() const
{
    return LoggerHelper::childLogIdentifier(m_playbackSessionModel->logIdentifier(), ++m_childIdentifierSeed);
}

const Logger* VideoPresentationModelContext::loggerPtr() const
{
    return m_playbackSessionModel->loggerPtr();
}

WTFLogChannel& VideoPresentationModelContext::logChannel() const
{
    return WebKit2LogFullscreen;
}
#endif

#pragma mark - VideoPresentationManagerProxy

Ref<VideoPresentationManagerProxy> VideoPresentationManagerProxy::create(WebPageProxy& page, PlaybackSessionManagerProxy& playbackSessionManagerProxy)
{
    return adoptRef(*new VideoPresentationManagerProxy(page, playbackSessionManagerProxy));
}

VideoPresentationManagerProxy::VideoPresentationManagerProxy(WebPageProxy& page, PlaybackSessionManagerProxy& playbackSessionManagerProxy)
    : m_page(page)
    , m_playbackSessionManagerProxy(playbackSessionManagerProxy)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    RefPtr protectedPage = m_page.get();
    protect(protectedPage->legacyMainFrameProcess())->addMessageReceiver(Messages::VideoPresentationManagerProxy::messageReceiverName(), protectedPage->webPageIDInMainFrameProcess(), *this);
}

VideoPresentationManagerProxy::~VideoPresentationManagerProxy()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    callCloseCompletionHandlers();

    invalidate();
}

void VideoPresentationManagerProxy::invalidate()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    if (RefPtr page = m_page.get()) {
        protect(page->legacyMainFrameProcess())->removeMessageReceiver(Messages::VideoPresentationManagerProxy::messageReceiverName(), page->webPageIDInMainFrameProcess());
        m_page = nullptr;
    }

    for (auto contextId : copyToVector(m_projectionActiveContexts))
        clearProjectionStateForContext(contextId);
    for (auto contextId : copyToVector(m_projectionLayerIDs.keys()))
        clearProjectionStateForContext(contextId);
    ASSERT(m_projectionLayerTakeovers.isEmpty());
    ASSERT(m_ownedProjectionLayers.isEmpty());

    auto contextMap = std::exchange(m_contextMap, { });
    m_clientCounts.clear();
    m_contextsHoldingFullscreenClient.clear();

    for (auto& [model, interface] : borrow(contextMap).values())
        invalidateInterface(interface);
}

void VideoPresentationManagerProxy::invalidateInterface(WebCore::PlatformVideoPresentationInterface& interface)
{
    interface.setVideoPresentationModel(nullptr);

    if (RetainPtr layerHostView = interface.layerHostView()) {
        [layerHostView removeFromSuperview];
        interface.setLayerHostView(nullptr);
    }

    if (RetainPtr playerLayer = interface.playerLayer()) {
        playerLayer.get().presentationModel = nil;
        interface.setPlayerLayer(nullptr);
    }

#if PLATFORM(IOS_FAMILY)
    if (RetainPtr playerLayerView = interface.playerLayerView()) {
        [playerLayerView removeFromSuperview];
        interface.setPlayerLayerView(nullptr);
    }

    interface.setVideoView(nullptr);
#endif
    interface.invalidate();
}

void VideoPresentationManagerProxy::requestHideAndExitFullscreen()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    for (auto& [model, interface] : borrow(m_contextMap).values())
        interface->requestHideAndExitFullscreen();
}

void VideoPresentationManagerProxy::setSupportsAutoDocking(bool supportsAutoDocking)
{
    m_supportsAutoDocking = supportsAutoDocking;
#if ENABLE(LINEAR_MEDIA_PLAYER)
    for (auto& [model, interface] : borrow(m_contextMap).values()) {
        if (RefPtr lmkInterface = dynamicDowncast<VideoPresentationInterfaceLMK>(interface))
            lmkInterface->setSupportsAutoDocking(supportsAutoDocking);
    }
#endif
}

bool VideoPresentationManagerProxy::hasMode(HTMLMediaElementEnums::VideoFullscreenMode mode) const
{
    for (auto& [model, interface] : borrow(m_contextMap).values()) {
        if (interface->hasMode(mode))
            return true;
    }
    return false;
}

bool VideoPresentationManagerProxy::mayAutomaticallyShowVideoPictureInPicture() const
{
    for (auto& [model, interface] : borrow(m_contextMap).values()) {
        if (interface->mayAutomaticallyShowVideoPictureInPicture())
            return true;
    }
    return false;
}

#if ENABLE(VIDEO_PRESENTATION_MODE)
bool VideoPresentationManagerProxy::isPlayingVideoInPictureInPicture() const
{
    for (auto& [model, interface] : borrow(m_contextMap).values()) {
        if (interface->isPlayingVideoInPictureInPicture())
            return true;
    }

    return false;
}
#endif

RefPtr<PlatformVideoPresentationInterface> VideoPresentationManagerProxy::controlsManagerInterface()
{
    if (auto contextId = m_playbackSessionManagerProxy->controlsManagerContextId())
        return ensureInterface(*contextId);
    return nullptr;
}

void VideoPresentationManagerProxy::applicationDidBecomeActive()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    for (auto& [model, interface] : borrow(m_contextMap).values())
        interface->applicationDidBecomeActive();
}

void VideoPresentationManagerProxy::requestRouteSharingPolicyAndContextUID(PlaybackSessionContextIdentifier contextId, CompletionHandler<void(WebCore::RouteSharingPolicy, String&&)>&& callback)
{
    RefPtr page = m_page.get();
    if (!page)
        return callback({ }, { });
    RefPtr process = WebProcessProxy::processForIdentifier(contextId.processIdentifier());
    if (!process)
        return callback({ }, { });
    process->sendWithAsyncReply(Messages::VideoPresentationManager::RequestRouteSharingPolicyAndContextUID(contextId.object()), WTF::move(callback), page->webPageIDInProcess(*process));
}

static Ref<PlatformVideoPresentationInterface> videoPresentationInterface(WebPageProxy& page, PlatformPlaybackSessionInterface& playbackSessionInterface)
{
#if HAVE(AVEXPERIENCECONTROLLER)
    if (page.preferences().isAVExperienceControllerFullscreenEnabled())
        return VideoPresentationInterfaceAVKit::create(playbackSessionInterface);
#endif

#if ENABLE(LINEAR_MEDIA_PLAYER)
    if (page.preferences().linearMediaPlayerEnabled())
        return VideoPresentationInterfaceLMK::create(playbackSessionInterface);
#endif

#if PLATFORM(IOS) || PLATFORM(MACCATALYST) || PLATFORM(VISION)
    return VideoPresentationInterfaceAVKitLegacy::create(playbackSessionInterface);
#elif PLATFORM(APPLETV)
    return VideoPresentationInterfaceTVOS::create(playbackSessionInterface);
#elif PLATFORM(MAC)
    return VideoPresentationInterfaceMac::create(downcast<PlaybackSessionInterfaceMac>(playbackSessionInterface));
#else
    return PlatformVideoPresentationInterface::create(playbackSessionInterface);
#endif
}

VideoPresentationManagerProxy::ModelInterfacePair VideoPresentationManagerProxy::createModelAndInterface(PlaybackSessionContextIdentifier contextId)
{
    Ref page = *m_page;
    Ref playbackSessionManagerProxy = m_playbackSessionManagerProxy;
    Ref playbackSessionModel = playbackSessionManagerProxy->ensureModel(contextId);
    Ref model = VideoPresentationModelContext::create(*this, playbackSessionModel, contextId);
    Ref playbackSessionInterface = playbackSessionManagerProxy->ensureInterface(contextId);
    Ref interface = videoPresentationInterface(page.get(), playbackSessionInterface.get());

#if ENABLE(LINEAR_MEDIA_PLAYER)
    if (RefPtr lmkInterface = dynamicDowncast<VideoPresentationInterfaceLMK>(interface))
        lmkInterface->setSupportsAutoDocking(m_supportsAutoDocking);
#endif

#if HAVE(PIP_SKIP_PREROLL)
    interface->setPlaybackStateEnabled(page->preferences().pictureInPicturePlaybackStateEnabled());
#endif

#if HAVE(SPATIAL_AUDIO_EXPERIENCE)
    interface->setPrefersSpatialAudioExperience(page->preferences().preferSpatialAudioExperience());
#endif

    playbackSessionManagerProxy->addClientForContext(contextId);

    interface->setVideoPresentationModel(model.ptr());

    return std::make_pair(WTF::move(model), WTF::move(interface));
}

const VideoPresentationManagerProxy::ModelInterfacePair& VideoPresentationManagerProxy::ensureModelAndInterface(PlaybackSessionContextIdentifier contextId) LIFETIME_BOUND
{
    return m_contextMap.ensure(contextId, [&] {
        return createModelAndInterface(contextId);
    }).iterator->value;
}

Ref<VideoPresentationModelContext> VideoPresentationManagerProxy::ensureModel(PlaybackSessionContextIdentifier contextId)
{
    return ensureModelAndInterface(contextId).first;
}

Ref<PlatformVideoPresentationInterface> VideoPresentationManagerProxy::ensureInterface(PlaybackSessionContextIdentifier contextId)
{
    return ensureModelAndInterface(contextId).second;
}

const VideoPresentationManagerProxy::ModelInterfacePair* VideoPresentationManagerProxy::findModelAndInterface(PlaybackSessionContextIdentifier contextId) const
{
    auto it = m_contextMap.find(contextId);
    if (it == m_contextMap.end())
        return nullptr;
    return &(it->value);
}

RefPtr<PlatformVideoPresentationInterface> VideoPresentationManagerProxy::findInterface(PlaybackSessionContextIdentifier contextId) const
{
    if (auto* modelAndInterface = findModelAndInterface(contextId))
        return modelAndInterface->second.ptr();
    return nullptr;
}

void VideoPresentationManagerProxy::ensureClientForContext(PlaybackSessionContextIdentifier contextId)
{
    m_clientCounts.add(contextId, 1);
}

void VideoPresentationManagerProxy::addClientForContext(PlaybackSessionContextIdentifier contextId)
{
    m_clientCounts.add(contextId, 0).iterator->value++;
}

void VideoPresentationManagerProxy::removeClientForContext(PlaybackSessionContextIdentifier contextId)
{
    if (!m_clientCounts.contains(contextId))
        return;

    int clientCount = m_clientCounts.get(contextId);
    ASSERT(clientCount > 0);
    clientCount--;
    ALWAYS_LOG(LOGIDENTIFIER, clientCount);

    if (clientCount <= 0) {
        clearProjectionStateForContext(contextId);

        invalidateInterface(ensureInterface(contextId));
        m_playbackSessionManagerProxy->removeClientForContext(contextId);
        m_clientCounts.remove(contextId);
        m_contextMap.remove(contextId);
        m_contextsHoldingFullscreenClient.remove(contextId);

        if (RefPtr page = m_page.get())
            page->didCleanupFullscreen(contextId);

        return;
    }

    m_clientCounts.set(contextId, clientCount);
}

void VideoPresentationManagerProxy::forEachSession(NOESCAPE const Function<void(VideoPresentationModelContext&, PlatformVideoPresentationInterface&)>& callback)
{
    if (m_contextMap.isEmpty())
        return;

    for (const auto& value : copyToVector(m_contextMap.values())) {
        auto [model, interface] = value;
        callback(model, interface);
    }
}

void VideoPresentationManagerProxy::addVideoInPictureInPictureDidChangeObserver(const VideoInPictureInPictureDidChangeObserver& observer)
{
    ASSERT(!m_pipChangeObservers.contains(observer));
    m_pipChangeObservers.add(observer);
}

void VideoPresentationManagerProxy::hasVideoInPictureInPictureDidChange(bool value)
{
    ALWAYS_LOG(LOGIDENTIFIER, value);
    RefPtr page = m_page.get();
    if (!page)
        return;
    page->hasVideoInPictureInPictureDidChange(value);
    m_pipChangeObservers.forEach([value] (auto& observer) { observer(value); });
}

PlatformLayerContainer VideoPresentationManagerProxy::createLayerWithID(PlaybackSessionContextIdentifier contextId, const WebCore::HostingContext& hostingContext, const WebCore::FloatSize& initialSize, const WebCore::FloatSize& nativeSize, float hostingDeviceScaleFactor)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
    addClientForContext(contextId);

    if (model->videoDimensions().isEmpty() && !nativeSize.isEmpty())
        model->setVideoDimensions(nativeSize);

    RetainPtr<WKLayerHostView> view = createLayerHostViewWithID(contextId, hostingContext, initialSize, hostingDeviceScaleFactor);

    if (!interface->playerLayer()) {
        ALWAYS_LOG(LOGIDENTIFIER, model->logIdentifier(), ", Creating AVPlayerLayer, initialSize: ", initialSize, ", nativeSize: ", nativeSize);
        auto playerLayer = adoptNS([[WebAVPlayerLayer alloc] init]);
        RetainPtr viewLayer = [view layer];

        [playerLayer setPresentationModel:model.ptr()];
        [playerLayer setVideoSublayer:viewLayer.get()];

        // The videoView may already be reparented in fullscreen, so only parent the view
        // if it has no existing parent:
        if (![viewLayer superlayer])
            [playerLayer addSublayer:viewLayer.get()];

        interface->setPlayerLayer(playerLayer.get());

        [playerLayer setFrame:CGRectMake(0, 0, initialSize.width(), initialSize.height())];
        [playerLayer setNeedsLayout];
        [playerLayer layoutIfNeeded];
    }

    sendToWebProcess(contextId, Messages::VideoPresentationManager::EnsureUpdatedVideoDimensions(contextId.object(), nativeSize));

    return interface->playerLayer();
}

RetainPtr<WKLayerHostView> VideoPresentationManagerProxy::createLayerHostViewWithID(PlaybackSessionContextIdentifier contextId, const WebCore::HostingContext& hostingContext, const WebCore::FloatSize& initialSize, float hostingDeviceScaleFactor)
{
    auto [model, interface] = ensureModelAndInterface(contextId);

    RetainPtr<WKLayerHostView> view = static_cast<WKLayerHostView*>(interface->layerHostView());
    if (!view) {
        view = adoptNS([[WKLayerHostView alloc] init]);
#if PLATFORM(IOS_FAMILY)
        [view setUserInteractionEnabled:NO];
#endif
#if PLATFORM(MAC)
        [view setWantsLayer:YES];
#endif
        interface->setLayerHostView(view);

#if USE(EXTENSIONKIT_LAYER_HOSTING)
        auto hostingView = adoptNS([[BELayerHierarchyHostingView alloc] init]);
        view->_hostingView = hostingView;
        [view addSubview:hostingView.get()];
        RetainPtr layer = [hostingView layer];
#else
        RetainPtr layer = [view layer];
#endif
        layer.get().masksToBounds = NO;
        layer.get().name = @"WKLayerHostView layer";
        layer.get().frame = CGRectMake(0, 0, initialSize.width(), initialSize.height());
    }

#if USE(EXTENSIONKIT_LAYER_HOSTING)
    RetainPtr<BELayerHierarchyHandle> layerHandle;
#if ENABLE(MACH_PORT_LAYER_HOSTING)
    layerHandle = LayerHostingContext::createHostingHandle(WTF::MachSendRightAnnotated { hostingContext.sendRightAnnotated });
#else
    RefPtr page = m_page.get();
    if (RefPtr gpuProcess = page ? page->configuration().processPool().gpuProcess() : nullptr)
        layerHandle = LayerHostingContext::createHostingHandle(gpuProcess->processID(), hostingContext.contextID);
#endif
    if (layerHandle)
        [view->_hostingView setHandle:layerHandle.get()];
    else
        RELEASE_LOG_ERROR(Media, "VideoPresentationManagerProxy::createLayerHostViewWithID: could not create layer handle");
#else
    [view setContextID:hostingContext.contextID];
#endif

    interface->setupCaptionsLayer(retainPtr([view layer]).get(), initialSize);

    return view;
}

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
void VideoPresentationManagerProxy::setVisibilityPropagationViewForLayerHostView(UIView *visibilityPropagationView, WKLayerHostView *layerHostView)
{
    if (RefPtr page = m_page.get()) {
        if (RefPtr pageClient = page->pageClient()) {
            RetainPtr oldVisibilityPropagationView = [layerHostView visibilityPropagationView];
            if (oldVisibilityPropagationView)
                pageClient->removeVisibilityPropagationView(oldVisibilityPropagationView.get());
        }
    }

    [layerHostView setVisibilityPropagationView:visibilityPropagationView];
}
#endif

#if PLATFORM(IOS_FAMILY)
RefPtr<PlatformVideoPresentationInterface> VideoPresentationManagerProxy::returningToStandbyInterface() const
{
    if (m_contextMap.isEmpty())
        return nullptr;

    for (auto& value : copyToVector(m_contextMap.values())) {
        Ref interface = WTF::move(value.second);
        if (interface->returningToStandby())
            return interface;
    }
    return nullptr;
}

RetainPtr<WKVideoView> VideoPresentationManagerProxy::createViewWithID(PlaybackSessionContextIdentifier contextId, const WebCore::HostingContext& hostingContext, const WebCore::FloatSize& initialSize, const WebCore::FloatSize& nativeSize, float hostingDeviceScaleFactor)
{
    RELEASE_LOG(Media, "VideoPresentationManagerProxy::createViewWithID: context ID %d", hostingContext.contextID);

    auto [model, interface] = ensureModelAndInterface(contextId);
    addClientForContext(contextId);

    RetainPtr<WKLayerHostView> view = createLayerHostViewWithID(contextId, hostingContext, initialSize, hostingDeviceScaleFactor);

    if (!interface->videoView()) {
        ALWAYS_LOG(LOGIDENTIFIER, model->logIdentifier(), ", Creating AVPlayerLayerView");
        auto initialFrame = CGRectMake(0, 0, initialSize.width(), initialSize.height());
        auto playerView = adoptNS([allocWebAVPlayerLayerViewInstance() initWithFrame:initialFrame]);

        model->setVideoDimensions(nativeSize);

        RetainPtr playerLayer { checked_objc_cast<WebAVPlayerLayer>([playerView layer]) };
        [playerLayer setVideoDimensions:nativeSize];
        [playerLayer setPresentationModel:model.ptr()];
        [playerLayer setVideoSublayer:[view layer]];

        [playerView addSubview:view.get()];
        [playerView setUserInteractionEnabled:NO];

        // The videoView may already be reparented in fullscreen, so only parent the view
        // if it has no existing parent:
        if (![[view layer] superlayer])
            [playerLayer addSublayer:[view layer]];

        auto videoView = adoptNS([[WKVideoView alloc] initWithFrame:initialFrame playerView:playerView.get()]);

        interface->setPlayerLayer(WTF::move(playerLayer));
        interface->setPlayerLayerView(playerView.get());
        interface->setVideoView(videoView.get());
    }

    sendToWebProcess(contextId, Messages::VideoPresentationManager::EnsureUpdatedVideoDimensions(contextId.object(), nativeSize));

    return dynamic_objc_cast<WKVideoView>(interface->videoView());
}
#endif

void VideoPresentationManagerProxy::willRemoveLayerForID(PlaybackSessionContextIdentifier contextId)
{
    removeClientForContext(contextId);
}

std::optional<SharedPreferencesForWebProcess> VideoPresentationManagerProxy::sharedPreferencesForWebProcess(IPC::Connection& connection) const
{
    return WebProcessProxy::fromConnection(connection)->sharedPreferencesForWebProcess();
}

void VideoPresentationManagerProxy::swapFullscreenModes(PlaybackSessionContextIdentifier firstContextId, PlaybackSessionContextIdentifier secondContextId)
{
    auto firstInterface = findInterface(firstContextId);
    auto secondInterface = findInterface(secondContextId);
    if (!firstInterface || !secondInterface)
        return;

    auto firstFullscreenMode = firstInterface->mode();
    auto secondFullscreenMode = secondInterface->mode();

    firstInterface->swapFullscreenModesWith(*secondInterface);

    // Do not allow our client context count to get out of sync; this will cause
    // the interfaces to be torn down prematurely.
    auto firstIsInFullscreen = firstInterface->mode() & HTMLMediaElement::VideoFullscreenModeStandard;
    auto firstWasInFullscreen = firstFullscreenMode & HTMLMediaElement::VideoFullscreenModeStandard;

    if (firstIsInFullscreen != firstWasInFullscreen) {
        if (firstIsInFullscreen)
            addClientForContext(firstContextId);
        else
            removeClientForContext(firstContextId);
    }

    auto secondIsInFullscreen = secondInterface->mode() & HTMLMediaElement::VideoFullscreenModeStandard;
    auto secondWasInFullscreen = secondFullscreenMode & HTMLMediaElement::VideoFullscreenModeStandard;

    if (secondIsInFullscreen != secondWasInFullscreen) {
        if (secondIsInFullscreen)
            addClientForContext(secondContextId);
        else
            removeClientForContext(secondContextId);
    }
}

PlaybackSessionContextIdentifier VideoPresentationManagerProxy::contextIdForConnection(IPC::Connection& connection, WebCore::HTMLMediaElementIdentifier identifier) const
{
    return { identifier, WebProcessProxy::fromConnection(connection)->coreProcessIdentifier() };
}

Ref<VideoPresentationModelContext> VideoPresentationManagerProxy::ensureModel(IPC::Connection& connection, WebCore::HTMLMediaElementIdentifier identifier)
{
    return ensureModel(contextIdForConnection(connection, identifier));
}

Ref<WebCore::PlatformVideoPresentationInterface> VideoPresentationManagerProxy::ensureInterface(IPC::Connection& connection, WebCore::HTMLMediaElementIdentifier identifier)
{
    return ensureInterface(contextIdForConnection(connection, identifier));
}

#pragma mark Messages from VideoPresentationManager

void VideoPresentationManagerProxy::setProjectionLayerID(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, std::optional<WebCore::PlatformLayerIdentifier> projectionLayerID, bool rendererStopped)
{
    auto contextId = contextIdForConnection(connection, identifier);

    MESSAGE_CHECK(!projectionLayerID || projectionLayerID->processIdentifier() == contextId.processIdentifier());

    if (projectionLayerID) {
        m_projectionLayerIDs.set(contextId, *projectionLayerID);
        attachProjectionLayer(contextId);
        return;
    }

    m_projectionLayerIDs.remove(contextId);

    if (!rendererStopped)
        return;

    detachProjectionLayer(contextId, ProjectionContextLifetime::Keep);
}

static bool projectionFramesEssentiallyEqual(CGRect a, CGRect b)
{
    static constexpr CGFloat tolerance = 0.01;
    return std::abs(a.origin.x - b.origin.x) < tolerance
        && std::abs(a.origin.y - b.origin.y) < tolerance
        && std::abs(a.size.width - b.size.width) < tolerance
        && std::abs(a.size.height - b.size.height) < tolerance;
}

static void setProjectionVideoViewHidden(PlatformVideoPresentationInterface& interface, bool hidden)
{
#if PLATFORM(IOS_FAMILY)
    RetainPtr videoView = interface.videoView();
    [videoView setHidden:hidden];
#else
    UNUSED_PARAM(interface);
    UNUSED_PARAM(hidden);
#endif
}

void VideoPresentationManagerProxy::syncProjectionContents(const RemoteLayerTreeHost& layerTreeHost)
{
    if (m_ownedProjectionLayers.isEmpty())
        return;

    for (auto& [contextId, ownedLayer] : borrow(m_ownedProjectionLayers)) {
        pushProjectionViewportSize(contextId);

        auto layerID = m_projectionLayerIDs.getOptional(contextId);
        if (!layerID)
            continue;

        RetainPtr pageLayer = layerTreeHost.layerForID(*layerID);
        if (!pageLayer)
            continue;

        RetainPtr<CALayer> contentsLayer = dynamic_objc_cast<CALayer>([[ownedLayer sublayers] firstObject]);
        if (!contentsLayer)
            continue;

        bool sameLayerAsLastCommit = m_projectionAdoptedLayerIDs.getOptional(contextId) == *layerID;
        if (!sameLayerAsLastCommit) {
            m_projectionAdoptedLayerIDs.set(contextId, *layerID);
            if ([contentsLayer contents])
                continue;
        }

        auto pageTransform = [pageLayer transform];
        if (!CATransform3DEqualToTransform([contentsLayer transform], pageTransform))
            [contentsLayer setTransform:pageTransform];

        RetainPtr contents = [pageLayer contents];
        if (!contents)
            continue;

        if ([contentsLayer contents] != contents.get())
            [contentsLayer setContents:contents.get()];
    }
}

RetainPtr<CALayer> VideoPresentationManagerProxy::projectionLayerForContext(PlaybackSessionContextIdentifier contextId)
{
    return m_ownedProjectionLayers.ensure(contextId, [&] {
        RetainPtr<NSDictionary> noImplicitAnimations = @{
            @"bounds": [NSNull null],
            @"position": [NSNull null],
            @"contents": [NSNull null],
            @"transform": [NSNull null],
            @"sublayers": [NSNull null],
            @"hidden": [NSNull null],
        };

        RetainPtr<WKProjectionWrapperLayer> wrapper = adoptNS([[WKProjectionWrapperLayer alloc] init]);
        [wrapper setName:@"Projected video"];
        [wrapper setActions:noImplicitAnimations.get()];

        RetainPtr<CALayer> contentsLayer = adoptNS([[CALayer alloc] init]);
        [contentsLayer setName:@"Projected video contents"];
        [contentsLayer setActions:noImplicitAnimations.get()];
        [wrapper addSublayer:contentsLayer.get()];

        return RetainPtr<CALayer> { wrapper };
    }).iterator->value;
}

void VideoPresentationManagerProxy::attachProjectionLayer(PlaybackSessionContextIdentifier contextId)
{
    RefPtr page = m_page;
    if (!page)
        return;

    if (!m_projectionActiveContexts.contains(contextId))
        return;

    if (m_projectionAwaitingPictureInPictureExit.contains(contextId) && !m_projectionSettledContexts.contains(contextId))
        return;

    if (!m_projectionLayerIDs.contains(contextId))
        return;

    RefPtr interface = findInterface(contextId);
    if (!interface)
        return;

    RetainPtr playerLayer = interface->fullscreenPlayerLayer();
    if (!playerLayer)
        return;

    RetainPtr projectionLayer = projectionLayerForContext(contextId);
    if (!projectionLayer)
        return;

    auto takeoverIterator = m_projectionLayerTakeovers.find(contextId);
    bool haveTakeover = takeoverIterator != m_projectionLayerTakeovers.end();
    if (haveTakeover && takeoverIterator->value.playerLayer != playerLayer) {
        restoreVideoSublayer(contextId, takeoverIterator->value);
        m_projectionLayerTakeovers.remove(takeoverIterator);
        haveTakeover = false;
    }

    RetainPtr videoSublayer = [playerLayer videoSublayer];
    bool alreadyOurs = videoSublayer.get() == projectionLayer.get();

    RetainPtr<CALayer> parent = playerLayer;

    if (!alreadyOurs && !haveTakeover) {
        ProjectionLayerTakeover takeover;
        takeover.playerLayer = playerLayer;
        takeover.originalVideoSublayer = videoSublayer;
        takeover.originalSuperlayer = videoSublayer ? RetainPtr { [videoSublayer superlayer] } : parent;
        m_projectionLayerTakeovers.set(contextId, WTF::move(takeover));
    }

    if ([projectionLayer superlayer] != parent.get()) {
        [projectionLayer removeFromSuperlayer];
        [parent addSublayer:projectionLayer.get()];
    }

    if (!alreadyOurs) {
        [videoSublayer removeFromSuperlayer];
        [playerLayer setVideoSublayer:projectionLayer.get()];
        [playerLayer setResolvesVideoSublayerBoundsSynchronously:YES];
    }

    setProjectionVideoViewHidden(*interface, true);
    attachProjectionCameraGestures(contextId, *interface);

    reassertProjectionGravity(contextId);

    auto frame = [playerLayer bounds];
    if (!CGRectIsEmpty(frame) && !projectionFramesEssentiallyEqual([projectionLayer frame], frame))
        [projectionLayer setFrame:frame];

    [projectionLayer layoutIfNeeded];

    pushProjectionViewportSize(contextId);
}

void VideoPresentationManagerProxy::reassertProjectionGravity(PlaybackSessionContextIdentifier contextId)
{
    Borrow projectionLayerTakeovers { m_projectionLayerTakeovers };
    auto takeover = projectionLayerTakeovers->find(contextId);
    if (takeover == projectionLayerTakeovers->end())
        return;

    RetainPtr playerLayer = takeover->value.playerLayer;
    if (!playerLayer)
        return;

#if PLATFORM(IOS_FAMILY)
    RetainPtr<AVPlayerViewController> playerViewController;
    if (auto interfaceIterator = m_contextMap.find(contextId); interfaceIterator != m_contextMap.end()) {
        Ref interface = std::get<1>(interfaceIterator->value);
        playerViewController = interface->avPlayerViewController();
    }

    RetainPtr<NSString> viewControllerVideoGravity;
    if (playerViewController)
        viewControllerVideoGravity = [playerViewController videoGravity];
#endif

    if (![[playerLayer videoGravity] isEqualToString:AVLayerVideoGravityResize]) {
        if (!takeover->value.originalVideoGravity)
            takeover->value.originalVideoGravity = [playerLayer videoGravity];
        [playerLayer setVideoGravity:AVLayerVideoGravityResize];
    }

#if PLATFORM(IOS_FAMILY)
    RetainPtr superlayer = [playerLayer superlayer];
    if (superlayer && projectionFramesEssentiallyEqual([playerLayer bounds], [superlayer bounds]))
        return;

    if (!playerViewController)
        return;

    if (!takeover->value.originalViewControllerVideoGravity)
        takeover->value.originalViewControllerVideoGravity = viewControllerVideoGravity;
    [playerViewController setVideoGravity:AVLayerVideoGravityResize];
#endif
}

void VideoPresentationManagerProxy::pushProjectionViewportSize(PlaybackSessionContextIdentifier contextId)
{
    Borrow projectionLayerTakeovers { m_projectionLayerTakeovers };
    auto takeover = projectionLayerTakeovers->find(contextId);
    if (takeover == projectionLayerTakeovers->end())
        return;

    if (!m_projectionSettledContexts.contains(contextId))
        return;

    RefPtr interface = findInterface(contextId);
    if (!interface)
        return;

    auto presentedSize = interface->stablePresentationSize();
    if (presentedSize.isEmpty() || takeover->value.lastSentViewportSize == presentedSize)
        return;

    takeover->value.lastSentViewportSize = presentedSize;
    sendToWebProcess(contextId, Messages::VideoPresentationManager::SetProjectionViewportSize(contextId.object(), presentedSize));
}

std::optional<VideoPresentationManagerProxy::SpatialCamera> VideoPresentationManagerProxy::projectionCamera(PlaybackSessionContextIdentifier contextId) const
{
    auto iterator = m_projectionCameras.find(contextId);
    if (iterator == m_projectionCameras.end())
        return std::nullopt;
    return iterator->value;
}

bool VideoPresentationManagerProxy::setSpatialCamera(PlaybackSessionContextIdentifier contextId, const SpatialCamera& camera)
{
    if (!m_projectionLayerTakeovers.contains(contextId))
        return false;

    if (projectionCamera(contextId) == camera)
        return false;

    m_projectionCameras.set(contextId, camera);
    sendToWebProcess(contextId, Messages::VideoPresentationManager::SetSpatialCamera(contextId.object(), camera.yaw, camera.pitch, camera.fieldOfView));
    return true;
}

void VideoPresentationManagerProxy::spatialCameraChanged(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, double yaw, double pitch, double fieldOfView)
{
    auto contextId = contextIdForConnection(connection, identifier);
    if (!m_contextMap.contains(contextId))
        return;

    m_projectionCameras.set(contextId, SpatialCamera { yaw, pitch, fieldOfView });
}

void VideoPresentationManagerProxy::attachProjectionCameraGestures(PlaybackSessionContextIdentifier contextId, PlatformVideoPresentationInterface& interface)
{
#if PLATFORM(IOS_FAMILY)
    RetainPtr playerViewController = interface.avPlayerViewController();
    RetainPtr contentOverlayView = [playerViewController contentOverlayView];

    if (!contentOverlayView)
        return;

    auto& controller = m_projectionCameraGestures.ensure(contextId, [&] {
        return adoptNS([[WKProjectionCameraGestureController alloc] initWithProxy:*this contextID:contextId]);
    }).iterator->value;

    [controller attachToView:contentOverlayView.get()];
#else
    UNUSED_PARAM(contextId);
    UNUSED_PARAM(interface);
#endif
}

void VideoPresentationManagerProxy::restoreVideoSublayer(PlaybackSessionContextIdentifier contextId, const ProjectionLayerTakeover& takeover)
{
    RetainPtr playerLayer = takeover.playerLayer;
    if (!playerLayer)
        return;

    [playerLayer setResolvesVideoSublayerBoundsSynchronously:NO];

#if PLATFORM(IOS_FAMILY)
    if (takeover.originalViewControllerVideoGravity) {
        if (auto interfaceIterator = m_contextMap.find(contextId); interfaceIterator != m_contextMap.end()) {
            Ref interface = std::get<1>(interfaceIterator->value);
            if (RetainPtr playerViewController = interface->avPlayerViewController())
                [playerViewController setVideoGravity:takeover.originalViewControllerVideoGravity.get()];
        }
    }
#endif

    if (takeover.originalVideoGravity)
        [playerLayer setVideoGravity:takeover.originalVideoGravity.get()];

    RetainPtr current = [playerLayer videoSublayer];
    RetainPtr original = takeover.originalVideoSublayer;
    if (current.get() != original.get())
        [current removeFromSuperlayer];

    if (!original) {
        [playerLayer setVideoSublayer:nil];
        return;
    }

    [original setFrame:[playerLayer bounds]];

    RetainPtr<CALayer> superlayer = takeover.originalSuperlayer;
    bool superlayerStillAttached = superlayer && ([superlayer isEqual:playerLayer.get()] || [superlayer superlayer]);
    if (!superlayerStillAttached)
        superlayer = playerLayer.get();
    [superlayer addSublayer:original.get()];
    [playerLayer setVideoSublayer:original.get()];
}

void VideoPresentationManagerProxy::detachProjectionLayer(PlaybackSessionContextIdentifier contextId, ProjectionContextLifetime lifetime)
{
    bool wasSubstituting = m_projectionActiveContexts.contains(contextId)
        || m_projectionLayerTakeovers.contains(contextId)
        || m_ownedProjectionLayers.contains(contextId);

    if (lifetime == ProjectionContextLifetime::Remove) {
        m_projectionActiveContexts.remove(contextId);
        m_projectionSettledContexts.remove(contextId);
        m_projectionAwaitingPictureInPictureExit.remove(contextId);
    }

    if (!wasSubstituting) {
        m_projectionAdoptedLayerIDs.remove(contextId);
        return;
    }

    if (m_projectionLayerTakeovers.contains(contextId))
        sendToWebProcess(contextId, Messages::VideoPresentationManager::SetProjectionViewportSize(contextId.object(), FloatSize { }));

#if PLATFORM(IOS_FAMILY)
    if (auto controller = m_projectionCameraGestures.take(contextId))
        [controller detach];
#endif

    if (auto interfaceIterator = m_contextMap.find(contextId); interfaceIterator != m_contextMap.end())
        setProjectionVideoViewHidden(std::get<1>(interfaceIterator->value), false);

    auto takeover = m_projectionLayerTakeovers.take(contextId);
    restoreVideoSublayer(contextId, takeover);

    m_projectionAdoptedLayerIDs.remove(contextId);

    if (auto ownedLayer = m_ownedProjectionLayers.take(contextId))
        [ownedLayer removeFromSuperlayer];
}

void VideoPresentationManagerProxy::projectionWillEnterPictureInPicture(PlaybackSessionContextIdentifier contextId)
{
    bool wasSubstituting = m_projectionActiveContexts.contains(contextId) || m_projectionLayerIDs.contains(contextId);

    clearProjectionStateForContext(contextId);

    if (wasSubstituting)
        m_projectionAwaitingPictureInPictureExit.add(contextId);
}

void VideoPresentationManagerProxy::clearProjectionStateForContext(PlaybackSessionContextIdentifier contextId)
{
    detachProjectionLayer(contextId);
    m_projectionLayerIDs.remove(contextId);
    m_projectionAdoptedLayerIDs.remove(contextId);
    m_projectionAwaitingPictureInPictureExit.remove(contextId);
    m_projectionCameras.remove(contextId);
}

template<typename T> static id objectOrNull(const RetainPtr<T>& object)
{
    if (!object)
        return [NSNull null];
    return object.get();
}

std::optional<PlaybackSessionContextIdentifier> VideoPresentationManagerProxy::projectionContextForTesting() const
{
    if (!m_projectionLayerTakeovers.isEmpty())
        return m_projectionLayerTakeovers.begin()->key;
    if (!m_projectionActiveContexts.isEmpty())
        return *m_projectionActiveContexts.begin();
    if (m_contextMap.size() == 1)
        return m_contextMap.begin()->key;
    return std::nullopt;
}

bool VideoPresentationManagerProxy::setSpatialCameraForTesting(double yaw, double pitch, double fieldOfView)
{
    auto contextId = projectionContextForTesting();
    if (!contextId)
        return false;

    return setSpatialCamera(*contextId, { yaw, pitch, fieldOfView });
}

RetainPtr<NSDictionary> VideoPresentationManagerProxy::projectionStateForTesting() const
{
    auto contextId = projectionContextForTesting();
    if (!contextId)
        return nil;

    RetainPtr<WebAVPlayerLayer> playerLayer;
    RetainPtr<CALayer> originalVideoSublayer;
    RetainPtr<NSString> capturedVideoGravity;
    RetainPtr<NSString> capturedViewControllerVideoGravity;
    FloatSize lastSentViewportSize;

    Borrow projectionLayerTakeovers { m_projectionLayerTakeovers };
    auto takeoverIterator = projectionLayerTakeovers->find(*contextId);
    bool substituting = takeoverIterator != projectionLayerTakeovers->end();
    if (substituting) {
        auto& takeover = takeoverIterator->value;
        playerLayer = takeover.playerLayer;
        originalVideoSublayer = takeover.originalVideoSublayer;
        capturedVideoGravity = takeover.originalVideoGravity;
        capturedViewControllerVideoGravity = takeover.originalViewControllerVideoGravity;
        lastSentViewportSize = takeover.lastSentViewportSize;
    }

    RetainPtr<NSString> playerViewControllerVideoGravity;
    bool videoViewHidden = false;
    if (auto* modelAndInterface = findModelAndInterface(*contextId)) {
        Ref interface = std::get<1>(*modelAndInterface);
        if (!playerLayer)
            playerLayer = interface->fullscreenPlayerLayer();
#if PLATFORM(IOS_FAMILY)
        if (RetainPtr playerViewController = interface->avPlayerViewController())
            playerViewControllerVideoGravity = [playerViewController videoGravity];
        RetainPtr videoView = interface->videoView();
        videoViewHidden = [videoView isHidden];
#endif
    }

    RetainPtr projectionLayer = m_ownedProjectionLayers.get(*contextId);

    auto camera = projectionCamera(*contextId);

    RetainPtr videoSublayer = [playerLayer videoSublayer];
    RetainPtr playerLayerVideoGravity = [playerLayer videoGravity];

    RetainPtr<NSMutableDictionary> state = adoptNS([[NSMutableDictionary alloc] init]);
#if PLATFORM(IOS_FAMILY)
    RetainPtr controller = m_projectionCameraGestures.get(*contextId);
    [state setObject:@(!!controller) forKey:@"hasCameraGestures"];
    if (controller)
        [state addEntriesFromDictionary:[controller stateForTesting].get()];
#endif

    [state addEntriesFromDictionary:@{
        @"substituting": @(substituting),
        @"hasProjectionLayerID": @(m_projectionLayerIDs.contains(*contextId)),
        @"awaitingPictureInPictureExit": @(m_projectionAwaitingPictureInPictureExit.contains(*contextId)),
        @"videoViewHidden": @(videoViewHidden),
        @"playerLayer": objectOrNull(playerLayer),
        @"videoSublayer": objectOrNull(videoSublayer),
        @"projectionLayer": objectOrNull(projectionLayer),
        @"originalVideoSublayer": objectOrNull(originalVideoSublayer),
        @"playerLayerVideoGravity": objectOrNull(playerLayerVideoGravity),
        @"capturedVideoGravity": objectOrNull(capturedVideoGravity),
        @"playerViewControllerVideoGravity": objectOrNull(playerViewControllerVideoGravity),
        @"capturedViewControllerVideoGravity": objectOrNull(capturedViewControllerVideoGravity),
        @"lastSentViewportWidth": @(lastSentViewportSize.width()),
        @"lastSentViewportHeight": @(lastSentViewportSize.height()),
        @"hasCamera": @(!!camera),
        @"cameraYaw": @(camera ? camera->yaw : 0),
        @"cameraPitch": @(camera ? camera->pitch : 0),
        @"cameraFieldOfView": @(camera ? camera->fieldOfView : 0),
    }];

    return state;
}

void VideoPresentationManagerProxy::setupFullscreenWithID(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, const WebCore::HostingContext& hostingContext, const WebCore::FloatRect& screenRect, const WebCore::FloatSize& initialSize, const WebCore::FloatSize& videoDimensions, float hostingDeviceScaleFactor, HTMLMediaElementEnums::VideoFullscreenMode videoFullscreenMode, bool allowsPictureInPicture, bool standby, bool blocksReturnToFullscreenFromPictureInPicture, bool hasObjectViewBox, std::optional<WebCore::PlatformLayerIdentifier> projectionLayerID)
{
    RefPtr page = m_page;
    if (!page)
        return;

    m_lastSetupFullscreenRectForTesting = screenRect;

    m_lastSetupFullscreenSupportsAutoDockingForTesting = m_supportsAutoDocking;

    auto contextId = contextIdForConnection(connection, identifier);

    MESSAGE_CHECK(!projectionLayerID || projectionLayerID->processIdentifier() == contextId.processIdentifier());
    auto [model, interface] = ensureModelAndInterface(contextId);

    bool shouldAddClient = interface->mode() == HTMLMediaElementEnums::VideoFullscreenModeNone || interface->mode() == HTMLMediaElementEnums::VideoFullscreenModeInWindow;

#if PLATFORM(IOS)
    // For swipe-to-PiP, the mode may already be updated by the time we reach here,
    // so we also check isPlayingVideoInPictureInPicture() to catch that case.
    shouldAddClient = shouldAddClient || interface->isPlayingVideoInPictureInPicture();
#endif

    if (shouldAddClient && m_contextsHoldingFullscreenClient.add(contextId).isNewEntry)
        addClientForContext(contextId);

    if (m_mockVideoPresentationModeEnabled) {
        if (!videoDimensions.isEmpty())
            m_mockPictureInPictureWindowSize.setHeight(DefaultMockPictureInPictureWindowWidth / videoDimensions.aspectRatio());
#if PLATFORM(IOS_FAMILY)
        requestVideoContentLayer(contextId);
#else
        didSetupFullscreen(contextId);
#endif
        return;
    }

#if PLATFORM(IOS_FAMILY)
    MESSAGE_CHECK((videoFullscreenMode | HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask) == HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask);
#else
    MESSAGE_CHECK(videoFullscreenMode == HTMLMediaElementEnums::VideoFullscreenModePictureInPicture); // setupFullscreen() ASSERTs this so catch it here while we can still fail the message
#endif

#if PLATFORM(IOS_FAMILY)
    // The video may not have been rendered yet, which would have triggered a call to createViewWithID/createLayerHostViewWithID making the AVPlayerLayer and AVPlayerLayerView not yet set. Create them as needed.
    if (!interface->videoView())
        createViewWithID(contextId, hostingContext, initialSize, videoDimensions, hostingDeviceScaleFactor);
    ASSERT(interface->videoView());
#endif

    RetainPtr view = interface->layerHostView() ? RetainPtr { static_cast<WKLayerHostView*>(interface->layerHostView()) } : createLayerHostViewWithID(contextId, hostingContext, initialSize, hostingDeviceScaleFactor);

    if (projectionLayerID)
        m_projectionLayerIDs.set(contextId, *projectionLayerID);

    bool shouldSubstituteProjection = videoFullscreenMode == HTMLMediaElementEnums::VideoFullscreenModeStandard
        && !standby
        && interface->supportsProjectionSubstitution();

    if (shouldSubstituteProjection) {
        m_projectionActiveContexts.add(contextId);

        if (projectionLayerID && !m_projectionAwaitingPictureInPictureExit.contains(contextId))
            setProjectionVideoViewHidden(interface, true);

        attachProjectionLayer(contextId);
    }
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    RefPtr pageClient = page->pageClient();
    if (RetainPtr visibilityPropagationView = pageClient ? pageClient->createVisibilityPropagationView() : nil)
        setVisibilityPropagationViewForLayerHostView(visibilityPropagationView.get(), view.get());
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    if (RefPtr layerHostingVisibilityPropagator = pageClient ? pageClient->createLayerHostingVisibilityPropagator() : nil)
        model->setLayerHostingVisibilityPropagator(WTF::move(layerHostingVisibilityPropagator));
#endif
#else
    UNUSED_VARIABLE(view);
#endif

#if PLATFORM(IOS_FAMILY)
    UNUSED_PARAM(hasObjectViewBox);
    RefPtr rootNode = downcast<RemoteLayerTreeDrawingAreaProxy>(*page->drawingArea()).remoteLayerTreeHost().rootNode();
    RetainPtr parentView = rootNode ? rootNode->uiView() : nil;
    interface->setupFullscreen(screenRect, videoDimensions, parentView.get(), videoFullscreenMode, allowsPictureInPicture, standby, blocksReturnToFullscreenFromPictureInPicture);
#else
    UNUSED_PARAM(blocksReturnToFullscreenFromPictureInPicture);
    // setVideoDimensions() here rather than relying on the separate, independently-timed
    // SetVideoDimensions message: that message can still be in flight (or, for the very first
    // fullscreen/PiP entry on a video, may not have fired yet at all) when this message is
    // processed, which would otherwise leave model->videoDimensions() stale or zero right when
    // -setUpPIPForVideoView:withFrame:inWindow: reads it to size the PiP window.
    if (!videoDimensions.isEmpty())
        model->setVideoDimensions(videoDimensions);
    IntRect initialWindowRect;
    page->rootViewToWindow(enclosingIntRect(screenRect), initialWindowRect);
    interface->setupFullscreen(initialWindowRect, protect(page->platformWindow()).get(), videoFullscreenMode, allowsPictureInPicture, hasObjectViewBox);
    interface->setupCaptionsLayer(retainPtr([view layer]).get(), initialSize);
#endif
}

void VideoPresentationManagerProxy::setPlayerIdentifier(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, std::optional<MediaPlayerIdentifier> playerIdentifier)
{
    if (m_mockVideoPresentationModeEnabled)
        return;

    if (auto interface = findInterface(contextIdForConnection(connection, identifier)))
        interface->setPlayerIdentifier(playerIdentifier);
}

void VideoPresentationManagerProxy::audioSessionCategoryChanged(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, WebCore::AudioSessionCategory category, WebCore::AudioSessionMode mode, WebCore::RouteSharingPolicy policy)
{
    ensureModel(connection, identifier)->audioSessionCategoryChanged(category, mode, policy);
}

void VideoPresentationManagerProxy::routingContextUIDChanged(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, const String& routingContextUID)
{
    ensureModel(connection, identifier)->routingContextUIDChanged(routingContextUID);
}

void VideoPresentationManagerProxy::setHasVideo(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, bool hasVideo)
{
    if (m_mockVideoPresentationModeEnabled)
        return;

    if (auto* modelAndInterface = findModelAndInterface(contextIdForConnection(connection, identifier))) {
        modelAndInterface->first->m_hasVideo = hasVideo;
        protect(modelAndInterface->second)->hasVideoChanged(hasVideo);
    }
}

void VideoPresentationManagerProxy::setVideoDimensions(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, const FloatSize& videoDimensions)
{
    auto [model, interface] = ensureModelAndInterface(contextIdForConnection(connection, identifier));
    bool videosInElementFullscrenChanged = model->videoDimensions() != videoDimensions && model->isChildOfElementFullscreen();
    model->setVideoDimensions(videoDimensions);

    if (m_mockVideoPresentationModeEnabled) {
        if (videoDimensions.isEmpty())
            return;

        m_mockPictureInPictureWindowSize.setHeight(DefaultMockPictureInPictureWindowWidth / videoDimensions.aspectRatio());
        return;
    }
    if (videosInElementFullscrenChanged)
        this->videosInElementFullscreenChanged();
}

#if !PLATFORM(IOS_FAMILY)
void VideoPresentationManagerProxy::enterFullscreen(IPC::Connection& connection, HTMLMediaElementIdentifier identifier)
{
    auto contextId = contextIdForConnection(connection, identifier);
    enterFullscreenForContext(contextId);
}
#endif

void VideoPresentationManagerProxy::setHasObjectViewBox(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, bool hasObjectViewBox)
{
    ensureModel(connection, identifier)->setHasObjectViewBox(hasObjectViewBox);
}

void VideoPresentationManagerProxy::enterFullscreenForContext(PlaybackSessionContextIdentifier contextId)
{
    if (m_mockVideoPresentationModeEnabled) {
        didEnterFullscreen(contextId, m_mockPictureInPictureWindowSize);
        return;
    }

    Ref interface = ensureInterface(contextId);
    interface->enterFullscreen();

    // Only one context can be in a given full screen mode at a time:
    for (auto& contextPair : borrow(m_contextMap)) {
        auto& otherContextId = contextPair.key;
        if (contextId == otherContextId)
            continue;

        Ref otherInterface = contextPair.value.second;
        if (otherInterface->hasMode(interface->mode()))
            otherInterface->requestHideAndExitFullscreen();
    }
}

void VideoPresentationManagerProxy::exitFullscreen(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, WebCore::FloatRect finalRect, CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr page = m_page.get();
    if (!page) {
        completionHandler(false);
        return;
    }

    auto contextId = contextIdForConnection(connection, identifier);
    ASSERT(m_contextMap.contains(contextId));
    if (!m_contextMap.contains(contextId)) {
        completionHandler(false);
        return;
    }

#if !PLATFORM(IOS_FAMILY)
    IntRect finalWindowRect;
    page->rootViewToWindow(enclosingIntRect(finalRect), finalWindowRect);
#else
    if (hasMode(WebCore::HTMLMediaElementEnums::VideoFullscreenModeStandard))
        page->fullscreenMayReturnToInline();
#endif

    if (m_mockVideoPresentationModeEnabled) {
#if PLATFORM(IOS_FAMILY)
        returnVideoContentLayer(contextId);
#else
        didExitFullscreen(contextId);
#endif
        completionHandler(true);
        return;
    }

#if PLATFORM(IOS_FAMILY)
    completionHandler(ensureInterface(contextId)->exitFullscreen(finalRect));
#else
    completionHandler(ensureInterface(contextId)->exitFullscreen(finalWindowRect, protect(page->platformWindow()).get()));
#endif
}

void VideoPresentationManagerProxy::exitFullscreenWithoutAnimationToMode(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode targetMode)
{
    auto contextId = contextIdForConnection(connection, identifier);
    MESSAGE_CHECK((targetMode | HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask) == HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask);

    detachProjectionLayer(contextId);

    if (m_mockVideoPresentationModeEnabled) {
        fullscreenModeChanged(contextId, targetMode);
        return;
    }

    ensureInterface(contextId)->exitFullscreenWithoutAnimationToMode(targetMode);

    hasVideoInPictureInPictureDidChange(targetMode & MediaPlayerEnums::VideoFullscreenModePictureInPicture);
}

void VideoPresentationManagerProxy::setVideoFullscreenMode(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode)
{
    MESSAGE_CHECK((mode | HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask) == HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask);

    ensureInterface(connection, identifier)->setMode(mode, VideoPresentationModel::ShouldNotifyMediaElement::No);
}

void VideoPresentationManagerProxy::clearVideoFullscreenMode(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode)
{
    MESSAGE_CHECK((mode | HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask) == HTMLMediaElementEnums::VideoFullscreenModeAllValidBitsMask);

#if PLATFORM(MAC)
    ensureInterface(connection, identifier)->clearMode(mode, VideoPresentationModel::ShouldNotifyMediaElement::Yes);
#endif
}

#if PLATFORM(IOS_FAMILY)

void VideoPresentationManagerProxy::setInlineRect(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, const WebCore::FloatRect& inlineRect, bool visible)
{
    if (m_mockVideoPresentationModeEnabled)
        return;

    ensureInterface(connection, identifier)->setInlineRect(inlineRect, visible);
}

void VideoPresentationManagerProxy::setHasVideoContentLayer(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, bool value)
{
    auto contextId = contextIdForConnection(connection, identifier);
    if (m_mockVideoPresentationModeEnabled) {
        if (value)
            didSetupFullscreen(contextId);
        else
            didExitFullscreen(contextId);

        return;
    }

    ensureInterface(contextId)->setHasVideoContentLayer(value);
}

#else

NO_RETURN_DUE_TO_ASSERT void VideoPresentationManagerProxy::setInlineRect(IPC::Connection&, HTMLMediaElementIdentifier, const WebCore::FloatRect&, bool)
{
    ASSERT_NOT_REACHED();
}

NO_RETURN_DUE_TO_ASSERT void VideoPresentationManagerProxy::setHasVideoContentLayer(IPC::Connection&, HTMLMediaElementIdentifier, bool)
{
    ASSERT_NOT_REACHED();
}

#endif

void VideoPresentationManagerProxy::cleanupFullscreen(IPC::Connection& connection, HTMLMediaElementIdentifier identifier)
{
    auto contextId = contextIdForConnection(connection, identifier);
    if (m_mockVideoPresentationModeEnabled) {
        didCleanupFullscreen(contextId);
        return;
    }

    detachProjectionLayer(contextId);
    ensureInterface(contextId)->cleanupFullscreen();
}

void VideoPresentationManagerProxy::preparedToReturnToInline(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, bool visible, WebCore::FloatRect inlineRect)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    page->fullscreenMayReturnToInline();

#if !PLATFORM(IOS_FAMILY)
    IntRect inlineWindowRect;
    page->rootViewToWindow(enclosingIntRect(inlineRect), inlineWindowRect);
#endif

    if (m_mockVideoPresentationModeEnabled)
        return;

#if PLATFORM(IOS_FAMILY)
    ensureInterface(connection, identifier)->preparedToReturnToInline(visible, inlineRect);
#else
    ensureInterface(connection, identifier)->preparedToReturnToInline(visible, inlineWindowRect, protect(page->platformWindow()).get());
#endif
}

void VideoPresentationManagerProxy::preparedToExitFullscreen(IPC::Connection& connection, HTMLMediaElementIdentifier identifier)
{
    if (m_mockVideoPresentationModeEnabled)
        return;

    ensureInterface(connection, identifier)->preparedToExitFullscreen();
}

void VideoPresentationManagerProxy::setRequiresTextTrackRepresentation(PlaybackSessionContextIdentifier contextId , bool requiresTextTrackRepresentation)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::SetRequiresTextTrackRepresentation(contextId.object(), requiresTextTrackRepresentation));
}

void VideoPresentationManagerProxy::setTextTrackRepresentationBounds(PlaybackSessionContextIdentifier contextId , const IntRect& bounds)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::SetTextTrackRepresentationBounds(contextId.object(), bounds));
}

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)

void VideoPresentationManagerProxy::requestShowCaptionDisplaySettingsPreview(PlaybackSessionContextIdentifier contextId, const String& profileID)
{
    RefPtr page = m_page.get();
    RefPtr process = WebProcessProxy::processForIdentifier(contextId.processIdentifier());
    if (!page || !process)
        return;

    page->setCaptionDisplaySettingsPreviewProfileID(*process, profileID);
    page->showCaptionDisplaySettingsPreview(*process, contextId.object());
}

void VideoPresentationManagerProxy::requestHideCaptionDisplaySettingsPreview(PlaybackSessionContextIdentifier contextId)
{
    RefPtr page = m_page;
    RefPtr process = WebProcessProxy::processForIdentifier(contextId.processIdentifier());
    if (!page || !process)
        return;

    page->setCaptionDisplaySettingsPreviewProfileID(*process, emptyString());
    page->hideCaptionDisplaySettingsPreview(*process, contextId.object());
}
#endif

void VideoPresentationManagerProxy::textTrackRepresentationUpdate(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, ShareableBitmap::Handle&& textTrack)
{
    auto bitmap = ShareableBitmap::create(WTF::move(textTrack));
    if (!bitmap)
        return;

    auto platformImage = bitmap->createPlatformImage();
    ensureInterface(connection, identifier)->setTrackRepresentationImage(platformImage);
}

void VideoPresentationManagerProxy::textTrackRepresentationSetContentsScale(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, float scale)
{
    ensureInterface(connection, identifier)->setTrackRepresentationContentsScale(scale);
}

void VideoPresentationManagerProxy::textTrackRepresentationSetHidden(IPC::Connection& connection, HTMLMediaElementIdentifier identifier, bool hidden)
{
    ensureInterface(connection, identifier)->setTrackRepresentationHidden(hidden);
}

#pragma mark Messages to VideoPresentationManager

void VideoPresentationManagerProxy::callCloseCompletionHandlers()
{
    auto closeMediaCallbacks = WTF::move(m_closeCompletionHandlers);
    for (auto& callback : borrow(closeMediaCallbacks))
        callback();
}

void VideoPresentationManagerProxy::requestCloseAllMediaPresentations(PlaybackSessionContextIdentifier contextId, bool finishedWithMedia, CompletionHandler<void()>&& completionHandler)
{
    if (!hasMode(WebCore::HTMLMediaElementEnums::VideoFullscreenModePictureInPicture)
        && !hasMode(WebCore::HTMLMediaElementEnums::VideoFullscreenModeStandard)) {
        completionHandler();
        return;
    }

    m_closeCompletionHandlers.append(WTF::move(completionHandler));
    requestFullscreenMode(contextId, WebCore::HTMLMediaElementEnums::VideoFullscreenModeNone, finishedWithMedia);
}

void VideoPresentationManagerProxy::requestFullscreenMode(PlaybackSessionContextIdentifier contextId, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode, bool finishedWithMedia)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::RequestFullscreenMode(contextId.object(), mode, finishedWithMedia));
}

void VideoPresentationManagerProxy::requestUpdateInlineRect(PlaybackSessionContextIdentifier contextId)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::RequestUpdateInlineRect(contextId.object()));
}

void VideoPresentationManagerProxy::requestVideoContentLayer(PlaybackSessionContextIdentifier contextId)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::RequestVideoContentLayer(contextId.object()));
}

void VideoPresentationManagerProxy::returnVideoContentLayer(PlaybackSessionContextIdentifier contextId)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::ReturnVideoContentLayer(contextId.object()));
}

void VideoPresentationManagerProxy::returnVideoView(PlaybackSessionContextIdentifier contextId)
{
#if PLATFORM(IOS_FAMILY)
    Ref interface = ensureInterface(contextId);
    RetainPtr playerView = interface->playerLayerView();
    RetainPtr videoView = interface->layerHostView();
    if (playerView && videoView) {
        [playerView addSubview:videoView.get()];
        [playerView setNeedsLayout];
        [playerView layoutIfNeeded];
    }
#else
    UNUSED_PARAM(contextId);
#endif
}

void VideoPresentationManagerProxy::didSetupFullscreen(PlaybackSessionContextIdentifier contextId)
{
#if PLATFORM(IOS_FAMILY)
    RefPtr page = m_page.get();
    if (page)
        page->willEnterFullscreen(contextId);

    enterFullscreenForContext(contextId);
#else
    sendToWebProcess(contextId, Messages::VideoPresentationManager::DidSetupFullscreen(contextId.object()));
#endif
}

void VideoPresentationManagerProxy::willExitFullscreen(PlaybackSessionContextIdentifier contextId)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::WillExitFullscreen(contextId.object()));
}

void VideoPresentationManagerProxy::didExitFullscreen(PlaybackSessionContextIdentifier contextId)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    sendToWebProcess(contextId, Messages::VideoPresentationManager::DidExitFullscreen(contextId.object()));

#if PLATFORM(IOS_FAMILY)
    if (ensureInterface(contextId)->changingStandbyOnly())
        page->didExitStandby(contextId);
    else
#endif
#if ENABLE(VIDEO_PRESENTATION_MODE)
    page->didExitFullscreen(contextId);
#endif

    callCloseCompletionHandlers();
}

void VideoPresentationManagerProxy::didEnterFullscreen(PlaybackSessionContextIdentifier contextId, const WebCore::FloatSize& size)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    std::optional<FloatSize> optionalSize;
    if (!size.isEmpty())
        optionalSize = size;

    sendToWebProcess(contextId, Messages::VideoPresentationManager::DidEnterFullscreen(contextId.object(), optionalSize));

    bool landedInPictureInPicture = ensureInterface(contextId)->hasMode(HTMLMediaElementEnums::VideoFullscreenModePictureInPicture);

    if (!landedInPictureInPicture && m_projectionActiveContexts.contains(contextId))
        m_projectionSettledContexts.add(contextId);
    if (!landedInPictureInPicture)
        m_projectionAwaitingPictureInPictureExit.remove(contextId);

    attachProjectionLayer(contextId);

#if PLATFORM(IOS_FAMILY)
    if (ensureInterface(contextId)->changingStandbyOnly())
        page->didEnterStandby(contextId);
    else
#endif
#if ENABLE(VIDEO_PRESENTATION_MODE)
    page->didEnterFullscreen(contextId);
#endif
}

void VideoPresentationManagerProxy::failedToEnterFullscreen(PlaybackSessionContextIdentifier contextId)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::FailedToEnterFullscreen(contextId.object()));
}

void VideoPresentationManagerProxy::didCleanupFullscreen(PlaybackSessionContextIdentifier contextId)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    auto [model, interface] = ensureModelAndInterface(contextId);

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    if (RetainPtr layerHostView = dynamic_objc_cast<WKLayerHostView>(interface->layerHostView()))
        setVisibilityPropagationViewForLayerHostView(nil, layerHostView.get());
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    model->setLayerHostingVisibilityPropagator(nullptr);
#endif
#endif

    [protect(interface->layerHostView()) removeFromSuperview];
    interface->removeCaptionsLayer();
    if (RetainPtr playerLayer = interface->playerLayer()) {
        // Return the video layer to the player layer
        RetainPtr videoView = interface->layerHostView();
        [playerLayer addSublayer:retainPtr([videoView layer]).get()];
        [playerLayer layoutSublayers];
    } else {
        [CATransaction flush];
        [protect(interface->layerHostView()) removeFromSuperview];
        interface->setLayerHostView(nullptr);
    }

    sendToWebProcess(contextId, Messages::VideoPresentationManager::DidCleanupFullscreen(contextId.object()));

    if (!hasMode(HTMLMediaElementEnums::VideoFullscreenModeInWindow)) {
        interface->setMode(HTMLMediaElementEnums::VideoFullscreenModeNone, VideoPresentationModel::ShouldNotifyMediaElement::No);
        if (m_contextsHoldingFullscreenClient.remove(contextId))
            removeClientForContext(contextId);
    }

    page->didCleanupFullscreen(contextId);
}

void VideoPresentationManagerProxy::setVideoLayerFrame(PlaybackSessionContextIdentifier contextId, WebCore::FloatRect frame)
{
    RefPtr page = m_page;
    if (!page)
        return;

    auto [model, interface] = ensureModelAndInterface(contextId);
    interface->setCaptionsFrame(CGRectMake(0, 0, frame.width(), frame.height()));
    WTF::MachSendRightAnnotated sendRightAnnotated;
#if PLATFORM(IOS_FAMILY)
#if USE(EXTENSIONKIT_LAYER_HOSTING)
    RetainPtr view = dynamic_objc_cast<WKLayerHostView>(interface->layerHostView());
    if (view && view.get()->_hostingView) {
        RetainPtr hostingUpdateCoordinator = [BELayerHierarchyHostingTransactionCoordinator coordinatorWithError:nil];
        [hostingUpdateCoordinator addLayerHierarchyHostingView:view.get()->_hostingView.get()];
#if ENABLE(MACH_PORT_LAYER_HOSTING)
        sendRightAnnotated = LayerHostingContext::fence(hostingUpdateCoordinator.get());
#else
        OSObjectPtr<xpc_object_t> xpcRepresentationHostingCoordinator = [hostingUpdateCoordinator createXPCRepresentation];
        sendRightAnnotated.sendRight = MachSendRight::adopt(xpc_dictionary_copy_mach_send(xpcRepresentationHostingCoordinator.get(), machPortKey));
#endif
        RELEASE_LOG(Media, "VideoPresentationManagerProxy::setVideoLayerFrame: x=%f y=%f w=%f h=%f send right %d, fence data size %lu", frame.x(), frame.y(), frame.width(), frame.height(), sendRightAnnotated.sendRight.sendRight(), sendRightAnnotated.data.size());
        sendToWebProcess(contextId, Messages::VideoPresentationManager::SetVideoLayerFrameFenced(contextId.object(), frame, interface->captionsLayerIsLaidOutExternally(), WTF::move(sendRightAnnotated)));
        [hostingUpdateCoordinator commit];
        return;
    }
#else
    sendRightAnnotated.sendRight = MachSendRight::adopt([UIWindow _synchronizeDrawingAcrossProcesses]);
#endif // USE(EXTENSIONKIT_LAYER_HOSTING)
#else
    if (RefPtr drawingArea = page->drawingArea())
        sendRightAnnotated.sendRight = drawingArea->createFence();
#endif

    sendToWebProcess(contextId, Messages::VideoPresentationManager::SetVideoLayerFrameFenced(contextId.object(), frame, interface->captionsLayerIsLaidOutExternally(), WTF::move(sendRightAnnotated)));
}

void VideoPresentationManagerProxy::setVideoLayerGravity(PlaybackSessionContextIdentifier contextId, WebCore::MediaPlayerEnums::VideoGravity gravity)
{
    // FIXME: gravity should be sent as an enum instead of an unsigned.
    sendToWebProcess(contextId, Messages::VideoPresentationManager::SetVideoLayerGravityEnum(contextId.object(), (unsigned)gravity));
}

void VideoPresentationManagerProxy::setVideoFullscreenFrame(PlaybackSessionContextIdentifier contextId, WebCore::FloatRect frame)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::SetVideoFullscreenFrame(contextId.object(), frame));
}

void VideoPresentationManagerProxy::fullscreenModeChanged(PlaybackSessionContextIdentifier contextId, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::FullscreenModeChanged(contextId.object(), mode));
}

void VideoPresentationManagerProxy::fullscreenMayReturnToInline(PlaybackSessionContextIdentifier contextId)
{
    RefPtr page = m_page.get();
    if (!page)
        return;
    sendToWebProcess(contextId, Messages::VideoPresentationManager::FullscreenMayReturnToInline(contextId.object(), page->isViewVisible()));
}

#if ENABLE(LINEAR_MEDIA_PLAYER)
void VideoPresentationManagerProxy::didEnterExternalPlayback(PlaybackSessionContextIdentifier contextId)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::DidEnterExternalPlayback(contextId.object()));
}

void VideoPresentationManagerProxy::didExitExternalPlayback(PlaybackSessionContextIdentifier contextId)
{
    sendToWebProcess(contextId, Messages::VideoPresentationManager::DidExitExternalPlayback(contextId.object()));
}
#endif

#endif

#if PLATFORM(IOS_FAMILY)

AVPlayerViewController *VideoPresentationManagerProxy::playerViewController(PlaybackSessionContextIdentifier identifier) const
{
    if (RefPtr interface = findInterface(identifier))
        return interface->avPlayerViewController();
    return nil;
}

#endif // PLATFORM(IOS_FAMILY)

#if ENABLE(LINEAR_MEDIA_PLAYER)
WKSPlayableViewControllerHost *VideoPresentationManagerProxy::playableViewController(PlaybackSessionContextIdentifier identifier) const
{
    if (RefPtr interface = findInterface(identifier))
        return interface->playableViewController();
    return nil;
}
#endif

#if !RELEASE_LOG_DISABLED
const Logger& VideoPresentationManagerProxy::logger() const
{
    return m_playbackSessionManagerProxy->logger();
}

uint64_t VideoPresentationManagerProxy::logIdentifier() const
{
    return m_playbackSessionManagerProxy->logIdentifier();
}

ASCIILiteral VideoPresentationManagerProxy::logClassName() const
{
    return m_playbackSessionManagerProxy->logClassName();
}

WTFLogChannel& VideoPresentationManagerProxy::logChannel() const
{
    return WebKit2LogFullscreen;
}
#endif

RefPtr<PlatformVideoPresentationInterface> VideoPresentationManagerProxy::bestVideoForElementFullscreen()
{
    if (m_lastInteractedWithVideo) {
        if (auto* modelAndInterface = findModelAndInterface(*m_lastInteractedWithVideo); modelAndInterface && protect(modelAndInterface->first)->isChildOfElementFullscreen())
            return protect(modelAndInterface->second);
    }
#if PLATFORM(IOS_FAMILY)
    if (!m_page)
        return nullptr;

    RefPtr pageClient = protect(m_page)->pageClient();
    if (!pageClient)
        return nullptr;

    RetainPtr window = pageClient->platformWindow();
    if (!window)
        return nullptr;

    CGRect windowBounds = [window bounds];
    Vector<Ref<PlatformVideoPresentationInterface>> candidates;
    for (auto& modelInterface : m_contextMap.values()) {
        auto [model, interface] = modelInterface;
        if (!model->isChildOfElementFullscreen())
            continue;

        candidates.append(interface);
    }

    float largestArea = 0;
    auto unobscuredArea = FloatRect { windowBounds }.area();

    RefPtr<WebCore::PlatformVideoPresentationInterface> largestVisibleVideo;
    constexpr auto minimumViewportRatioForLargestMediaElement = 0.25;
    float minimumAreaForLargestElement = minimumViewportRatioForLargestMediaElement * unobscuredArea;
    for (auto& candidate : borrow(candidates)) {
        RetainPtr candidateLayer = candidate->playerLayer();
        if (!candidateLayer)
            continue;
        auto candidateRect = [candidateLayer convertRect:[candidateLayer bounds] toLayer:nil];
        auto intersectionRect = intersection(windowBounds, candidateRect);
        if (intersectionRect.isEmpty())
            continue;

        auto area = intersectionRect.area();
        if (area <= largestArea)
            continue;

        if (area < minimumAreaForLargestElement)
            continue;

        largestArea = area;
        largestVisibleVideo = candidate.ptr();
    }

    return largestVisibleVideo;
#else
    return nullptr;
#endif
}

} // namespace WebKit

#undef MESSAGE_CHECK

#endif // ENABLE(VIDEO_PRESENTATION_MODE)
