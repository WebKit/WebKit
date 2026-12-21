/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#import "WKPortalVolumetricSceneController.h"

#if PLATFORM(VISION) && ENABLE(CONNECTED_VOLUMETRIC_SCENE)

#import "Logging.h"
#import "MRUIKitSPI.h"
#import "UIKitSPI.h"
#import "WKPortalVolumetricGestureController.h"
#import <cmath>
#import <wtf/BlockPtr.h>
#import <wtf/HashMap.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/ObjectIdentifier.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
#import "WKPageHostedPortalView.h"
#import <WebCore/PortalTransform.h>
#endif

// A scene that never activates would otherwise leave the presentation completion pending forever.
static constexpr Seconds sceneActivationTimeout = 10_s;

static constexpr CGFloat defaultPointsPerMeter = 1360;

// UIKit instantiates the scene delegate itself, so a controller that already exists cannot be one, and the
// activation request hands back no reference to the scene it creates. Each request therefore carries a token in
// its user activity, and the connecting scene finds its own controller by that token.
static NSString * const volumetricSceneActivityType = @"com.apple.WebKit.ConnectedVolumetricScene";
static NSString * const volumetricSceneTokenKey = @"WKVolumetricSceneToken";

enum class VolumetricSceneTokenType { };
using VolumetricSceneToken = ObjectIdentifier<VolumetricSceneTokenType>;

// Held strongly: a request in flight keeps its own controller alive until the scene arrives, the presentation is
// dismissed, or the activation timeout fires, so there is no window where a token maps to a dead controller.
static HashMap<VolumetricSceneToken, RetainPtr<WKPortalVolumetricSceneController>>& pendingSceneControllers()
{
    static NeverDestroyed<HashMap<VolumetricSceneToken, RetainPtr<WKPortalVolumetricSceneController>>> controllers;
    return controllers;
}

static std::optional<VolumetricSceneToken> volumetricSceneTokenFromActivities(NSSet<NSUserActivity *> *activities)
{
    for (NSUserActivity *activity in activities) {
        if (![activity.activityType isEqualToString:volumetricSceneActivityType])
            continue;
        RetainPtr token = dynamic_objc_cast<NSNumber>([activity userInfo][volumetricSceneTokenKey]);
        if (token && VolumetricSceneToken::isValidIdentifier([token unsignedLongLongValue]))
            return VolumetricSceneToken { [token unsignedLongLongValue] };
    }
    return std::nullopt;
}

@interface WKPortalVolumetricSceneController (Internal)
- (void)_configureWithScene:(UIWindowScene *)scene;
- (BOOL)_handleCloseRequest;
@end

@interface WKPortalVolumetricSceneDelegate : NSObject <MRUIWindowSceneDelegate>
@end

@implementation WKPortalVolumetricSceneDelegate {
    WeakObjCPtr<WKPortalVolumetricSceneController> _sceneController;
}

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)connectionOptions
{
    RetainPtr<WKPortalVolumetricSceneController> controller;
    if (auto token = volumetricSceneTokenFromActivities([connectionOptions userActivities]))
        controller = pendingSceneControllers().take(*token);

    if (!controller) {
        // Nothing owns this scene, so destroy it rather than leave a window nobody can close.
        RELEASE_LOG_ERROR(ModelElement, "WKPortalVolumetricSceneDelegate: volumetric scene connected with no presentation waiting for it");
        [UIApplication.sharedApplication requestSceneSessionDestruction:session options:nil errorHandler:nil];
        return;
    }

    _sceneController = controller.get();
    [controller _configureWithScene:dynamic_objc_cast<UIWindowScene>(scene)];
}

// Forwarded because UIKit owns this object, not the controller.
- (BOOL)windowScene:(UIWindowScene *)windowScene shouldCloseForReason:(MRUICloseWindowSceneReason)reason
{
    RetainPtr controller = _sceneController.get();
    if (!controller)
        return YES;
    return [controller _handleCloseRequest];
}

@end

@interface WKPortalVolumetricViewController : UIViewController
@property (nonatomic, weak) WKPortalVolumetricSceneController *sceneController;
@end

@implementation WKPortalVolumetricViewController

- (void)viewWillTransitionToSize:(CGSize)size withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator
{
    [super viewWillTransitionToSize:size withTransitionCoordinator:coordinator];

    RetainPtr<WKPortalVolumetricSceneController> sceneController = self.sceneController;
    if (!sceneController)
        return;

    [coordinator animateAlongsideTransition:^(id<UIViewControllerTransitionCoordinatorContext>) {
        [sceneController updateLayoutForVolumeSize];
    } completion:nil];
}

// No resize transition is reported as the volume settles, so this is the only signal for the initial fit.
- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];

    RetainPtr<WKPortalVolumetricSceneController> sceneController = self.sceneController;
    if (!sceneController)
        return;

    [sceneController updateLayoutForVolumeSize];
}

@end

@implementation WKPortalVolumetricSceneController {
    RetainPtr<UIWindowScene> _volumetricScene;
    RetainPtr<UIWindow> _volumetricWindow;
    RetainPtr<_UIRemoteView> _hostedContentView;
    RetainPtr<WKPortalVolumetricGestureController> _inputGestureController;
    RetainPtr<UIViewController> _inputHostingController;
    BlockPtr<void(CGPoint)> _inputSurfaceDragBegan;
    BlockPtr<void(CGPoint)> _inputSurfaceDragChanged;
    BlockPtr<void()> _inputSurfaceDragEnded;
#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    RetainPtr<WKPortalInteractionLayersView> _interactionLayersView;
#endif
    BlockPtr<void(BOOL)> _pendingCompletion;
    BlockPtr<void()> _closeHandler;
    BlockPtr<void(WebCore::FloatSize)> _volumeSizeChangedHandler;
    WebCore::FloatSize _volumeSizeInMeters;
    simd_float3 _hitSphereCenter;
    float _hitSphereRadius;
    std::optional<WebCore::FloatSize> _frontFaceContentSize;
    std::optional<VolumetricSceneToken> _sceneToken;
}

- (instancetype)initWithCloseHandler:(void (^)(void))closeHandler
{
    if (!(self = [super init]))
        return nil;

    _closeHandler = makeBlockPtr(closeHandler);

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    _interactionLayersView = adoptNS([[WKPortalInteractionLayersView alloc] init]);
#endif

    return self;
}

- (void)dealloc
{
    [self _failPresentation];
    [super dealloc];
}

- (void)setVolumeSizeChangedHandler:(void (^)(WebCore::FloatSize))handler
{
    _volumeSizeChangedHandler = makeBlockPtr(handler);
}

- (UIView *)_containerView
{
    return [_volumetricWindow rootViewController].view;
}

- (CGFloat)_pointsPerMeter
{
    RetainPtr container = [self _containerView];
    if (!container)
        return defaultPointsPerMeter;

    for (RetainPtr layer = [container layer]; layer; layer = [layer superlayer]) {
        CGFloat pointsPerMeter = [[layer valueForKeyPath:@"separatedOptions.pointsPerMeter"] floatValue];
        if (pointsPerMeter > 0)
            return pointsPerMeter;
    }

    return defaultPointsPerMeter;
}

- (WebCore::FloatSize)_currentVolumeSizeInMeters
{
    RetainPtr container = [self _containerView];
    if (!container)
        return { };

    CGFloat pointsPerMeter = [self _pointsPerMeter];
    CGSize boundsSize = [container bounds].size;
    return WebCore::FloatSize(boundsSize.width / pointsPerMeter, boundsSize.height / pointsPerMeter);
}

// The autoresizing mask cannot recover this: the view is created at zero bounds, so its flexible margins are
// zero and stay zero.
- (void)_applyContentPlacement
{
    RetainPtr container = [self _containerView];
    if (!container || !_hostedContentView)
        return;

    [_hostedContentView setCenter:CGPointMake(CGRectGetMidX([container bounds]), CGRectGetMidY([container bounds]))];

    CGFloat depth = [_volumetricScene effectiveGeometry]._size.depth;
    CGFloat scale = [self _frontFaceScale];
    [_hostedContentView setTransform3D:CATransform3DMakeScale(scale, scale, scale)];
    [_hostedContentView layer].zPosition = _frontFaceContentSize ? depth : depth / 2;

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    [self _applyInteractionLayersPlacement];
#endif

    [self _updateInputSurface];
}

- (CGFloat)_frontFaceScale
{
    RetainPtr container = [self _containerView];
    if (!_frontFaceContentSize || !container)
        return 1;

    CGSize faceSize = [container bounds].size;
    CGFloat scale = std::min(faceSize.width / _frontFaceContentSize->width(), faceSize.height / _frontFaceContentSize->height());
    return std::isfinite(scale) && scale > 0 ? scale : 1;
}

- (float)_hostedContentDepthOffsetInMeters
{
    if (!_frontFaceContentSize)
        return 0;

    return static_cast<float>([_volumetricScene effectiveGeometry]._size.depth / 2 / [self _pointsPerMeter]);
}

- (void)setFrontFaceContentSize:(const WebCore::FloatSize&)contentSize
{
    if (!std::isfinite(contentSize.width()) || !std::isfinite(contentSize.height()) || contentSize.isEmpty())
        return;

    _frontFaceContentSize = contentSize;

    [self _applyContentPlacement];
}

- (void)setHitSphereCenter:(const WebCore::FloatPoint3D&)center radius:(float)radius
{
    if (!std::isfinite(center.x()) || !std::isfinite(center.y()) || !std::isfinite(center.z()) || !std::isfinite(radius) || radius < 0)
        return;

    _hitSphereCenter = simd_make_float3(center.x(), center.y(), center.z());
    _hitSphereRadius = radius;

    [self _updateInputSurface];
}

- (void)_applyInputSurfaceHitSphere
{
    if (!_inputGestureController || _hitSphereRadius <= 0)
        return;

    float scale = static_cast<float>([self _frontFaceScale]);
    simd_float3 center = scale * _hitSphereCenter;
    center.z += [self _hostedContentDepthOffsetInMeters];
    [_inputGestureController setHitSphereCenter:center radius:scale * _hitSphereRadius];
}

- (void)updateLayoutForVolumeSize
{
    if (![self _containerView])
        return;

    auto volumeSizeInMeters = [self _currentVolumeSizeInMeters];
    if (volumeSizeInMeters.isEmpty())
        return;

    // -viewDidLayoutSubviews runs on every layout pass, so gate on a real change or this sends an IPC per pass.
    if (volumeSizeInMeters == _volumeSizeInMeters)
        return;

    _volumeSizeInMeters = volumeSizeInMeters;

    [self _applyContentPlacement];

    if (_volumeSizeChangedHandler)
        _volumeSizeChangedHandler(_volumeSizeInMeters);
}

- (WebCore::FloatSize)hostContentWithContext:(WebCore::LayerHostingContextIdentifier)contentContext pid:(int)pid
{
    RetainPtr container = [self _containerView];
    if (!container)
        return { };

    // The hosting claim lives as long as the view is in a hierarchy, not as long as the reference.
    [_hostedContentView removeFromSuperview];

    RetainPtr remoteView = adoptNS([[_UIRemoteView alloc] initWithFrame:CGRectZero pid:pid contextID:contentContext.toUInt64()]);
    [remoteView setAutoresizingMask:(UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleTopMargin | UIViewAutoresizingFlexibleRightMargin | UIViewAutoresizingFlexibleBottomMargin)];
    [container addSubview:remoteView.get()];
    _hostedContentView = remoteView;

    [self _applyContentPlacement];

    // A rebind re-adds the content above the input surface.
    if (_inputHostingController)
        [container bringSubviewToFront:[_inputHostingController view]];

    _volumeSizeInMeters = [self _currentVolumeSizeInMeters];
    return _volumeSizeInMeters;
}

- (void)installInputSurfaceWithBegan:(void (^)(CGPoint))began changed:(void (^)(CGPoint))changed ended:(void (^)(void))ended
{
    _inputSurfaceDragBegan = makeBlockPtr(began);
    _inputSurfaceDragChanged = makeBlockPtr(changed);
    _inputSurfaceDragEnded = makeBlockPtr(ended);

    [self _updateInputSurface];
}

- (void)_updateInputSurface
{
    if (!_inputSurfaceDragBegan || _hitSphereRadius <= 0) {
        [self _removeInputSurface];
        return;
    }

    [self _ensureInputSurface];
    [self _applyInputSurfaceHitSphere];
}

- (void)_ensureInputSurface
{
    RetainPtr container = [self _containerView];
    if (!container || _inputGestureController)
        return;

    _inputGestureController = adoptNS([[WKPortalVolumetricGestureController alloc] init]);
    [_inputGestureController setOnDragBegan:_inputSurfaceDragBegan.get()];
    [_inputGestureController setOnDragChanged:_inputSurfaceDragChanged.get()];
    [_inputGestureController setOnDragEnded:_inputSurfaceDragEnded.get()];

    _inputHostingController = [_inputGestureController makeHostingController];

    RetainPtr rootViewController = [_volumetricWindow rootViewController];
    [rootViewController addChildViewController:_inputHostingController.get()];
    [[_inputHostingController view] setFrame:[container bounds]];
    [[_inputHostingController view] setAutoresizingMask:(UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight)];
    [container addSubview:[_inputHostingController view]];
    [_inputHostingController didMoveToParentViewController:rootViewController.get()];
}

- (void)_removeInputSurface
{
    if (_inputHostingController) {
        [_inputHostingController willMoveToParentViewController:nil];
        [[_inputHostingController view] removeFromSuperview];
        [_inputHostingController removeFromParentViewController];
        _inputHostingController = nil;
    }

    _inputGestureController = nil;
}

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)

- (void)setInteractionLayers:(const Vector<WebCore::PortalInteractionLayer>&)interactionLayers
{
    if (!interactionLayers.isEmpty())
        [self _attachInteractionLayersView];

    [_interactionLayersView setInteractionLayers:interactionLayers];

    if (![_interactionLayersView hasInteractionLayers])
        [_interactionLayersView removeFromSuperview];
}

- (void)setInteractionRegionContextsDidChangeHandler:(void (^)(const Vector<std::pair<WebCore::NodeIdentifier, WebKit::LayerHostingContextID>>&))handler
{
    [_interactionLayersView setInteractionRegionContextsDidChangeHandler:handler];
}

- (void)_applyInteractionLayersPlacement
{
    if ([_interactionLayersView hasInteractionLayers])
        [self _attachInteractionLayersView];
}

- (void)_attachInteractionLayersView
{
    RetainPtr container = [self _containerView];
    if (!container || !_hostedContentView || !_frontFaceContentSize) {
        [_interactionLayersView removeFromSuperview];
        return;
    }

    if ([_hostedContentView superview] != container.get()) {
        [_interactionLayersView removeFromSuperview];
        return;
    }

    RetainPtr subviews = [container subviews];
    if ([subviews indexOfObject:_interactionLayersView.get()] != [subviews indexOfObject:_hostedContentView.get()] + 1)
        [container insertSubview:_interactionLayersView.get() aboveSubview:_hostedContentView.get()];

    [_interactionLayersView setBounds:CGRectMake(0, 0, _frontFaceContentSize->width(), _frontFaceContentSize->height())];
    [_interactionLayersView setCenter:[_hostedContentView center]];
    [_interactionLayersView setTransform3D:[_hostedContentView transform3D]];
    [_interactionLayersView layer].zPosition = [_hostedContentView layer].zPosition;
}

#endif

// Supplying a configuration binds our delegate class to the new scene, which is both how the scene reaches
// -scene:willConnectToSession:options: and how we get to answer -windowScene:shouldCloseForReason:.
- (void)presentWithCompletion:(void (^)(BOOL success))completion
{
    _pendingCompletion = makeBlockPtr(completion);
    _sceneToken = VolumetricSceneToken::generate();
    pendingSceneControllers().set(*_sceneToken, self);

    RetainPtr configuration = [UISceneConfiguration _internalConfigurationWithRole:UIWindowSceneSessionRoleVolumetricApplication sceneClass:nil delegateClass:WKPortalVolumetricSceneDelegate.class storyboard:nil];
    RetainPtr request = [UISceneSessionActivationRequest _requestWithConfiguration:configuration.get()];

    // Carries this request's identity through to -scene:willConnectToSession:options:.
    RetainPtr activity = adoptNS([[NSUserActivity alloc] initWithActivityType:volumetricSceneActivityType]);
    [activity setUserInfo:@{ volumetricSceneTokenKey: @(_sceneToken->toUInt64()) }];
    [request setUserActivity:activity.get()];

    RetainPtr options = adoptNS([[_UIVolumetricWindowSceneActivationRequestOptions alloc] init]);
    [options _setInternal:YES];
    [request setOptions:options.get()];

    [UIApplication.sharedApplication activateSceneSessionForRequest:request.get() errorHandler:makeBlockPtr([weakSelf = WeakObjCPtr<WKPortalVolumetricSceneController> { self }](NSError *error) {
        RELEASE_LOG_ERROR(ModelElement, "WKPortalVolumetricSceneController: failed to activate volumetric scene: %@", error);
        [weakSelf.get() _failPresentation];
    }).get()];

    RunLoop::mainSingleton().dispatchAfter(sceneActivationTimeout, [weakSelf = WeakObjCPtr<WKPortalVolumetricSceneController> { self }] {
        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf || !strongSelf->_pendingCompletion)
            return;
        RELEASE_LOG_ERROR(ModelElement, "WKPortalVolumetricSceneController: volumetric scene did not activate in time");
        [strongSelf _failPresentation];
    });
}

- (void)_failPresentation
{
    [self _stopWaitingForScene];

    if (!_pendingCompletion)
        return;

    auto completion = std::exchange(_pendingCompletion, nullptr);
    completion(NO);
}

- (void)_configureWithScene:(UIWindowScene *)scene
{
    if (!scene)
        return;

    [self _stopWaitingForScene];
    _volumetricScene = scene;

    _volumetricWindow = adoptNS([[UIWindow alloc] initWithWindowScene:scene]);
    [_volumetricWindow setBackgroundColor:[UIColor clearColor]];

    RetainPtr rootViewController = adoptNS([[WKPortalVolumetricViewController alloc] init]);
    [rootViewController setSceneController:self];

    RetainPtr rootView = adoptNS([[UIView alloc] initWithFrame:[_volumetricWindow bounds]]);
    [rootView setBackgroundColor:[UIColor clearColor]];
    [rootView setAutoresizingMask:(UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight)];
    [rootViewController setView:rootView.get()];

    [_volumetricWindow setRootViewController:rootViewController.get()];
    [_volumetricWindow makeKeyAndVisible];

    [rootView _setClipsToREBounds:YES];

    if (!_pendingCompletion)
        return;

    auto completion = std::exchange(_pendingCompletion, nullptr);
    completion(YES);
}

- (void)_stopWaitingForScene
{
    if (!_sceneToken)
        return;

    // Cleared first: the map may hold the last reference, so the remove below can reach -dealloc and re-enter.
    auto token = *std::exchange(_sceneToken, std::nullopt);

    // Exact matching means a scene that arrives after this point finds no controller and destroys itself,
    // rather than being handed to whichever request happened to be waiting next.
    pendingSceneControllers().remove(token);
}

- (void)dismissWithCompletion:(void (^)(void))completion
{
    [self _failPresentation];

    _volumeSizeChangedHandler = nil;

    _inputSurfaceDragBegan = nil;
    _inputSurfaceDragChanged = nil;
    _inputSurfaceDragEnded = nil;
    [self _removeInputSurface];

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    [_interactionLayersView removeFromSuperview];
    _interactionLayersView = nil;
#endif

    [_hostedContentView removeFromSuperview];
    _hostedContentView = nil;

    if (!_volumetricScene) {
        if (completion)
            completion();
        return;
    }

    RetainPtr session = [_volumetricScene session];
    _volumetricScene = nil;
    _volumetricWindow = nil;

    [UIApplication.sharedApplication requestSceneSessionDestruction:session.get() options:nil errorHandler:^(NSError *error) {
        RELEASE_LOG_ERROR(ModelElement, "WKPortalVolumetricSceneController: failed to destroy volumetric scene: %@", error);
    }];

    if (completion)
        completion();
}

- (BOOL)_handleCloseRequest
{
    // Let UIKit close it if nobody is left to sequence the teardown, rather than refusing a close forever.
    if (!_closeHandler)
        return YES;

    // Refused so the teardown runs in WebKit's order: the page has to be told before the scene disappears.
    _closeHandler();
    return NO;
}

@end

#endif // PLATFORM(VISION) && ENABLE(CONNECTED_VOLUMETRIC_SCENE)
