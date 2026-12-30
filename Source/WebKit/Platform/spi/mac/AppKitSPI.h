/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#pragma once

#import <wtf/Compiler.h>
#import <wtf/Platform.h>

DECLARE_SYSTEM_HEADER

#if PLATFORM(MAC)

#import <AppKit/AppKit.h>

#if USE(APPLE_INTERNAL_SDK)

#define CGCOLORTAGGEDPOINTER_H_

#import <AppKit/NSApplication_Private.h>
#import <AppKit/NSInspectorBar.h>
#import <AppKit/NSMenu_Private.h>
#import <AppKit/NSPreviewRepresentingActivityItem_Private.h>
#import <AppKit/NSTextInputClient_Private.h>
#import <AppKit/NSView_Layout.h>
#import <AppKit/NSWindow_Private.h>
#import <AppKit/NSScrollViewSeparatorTrackingAdapter_Private.h>

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
#import <AppKit/NSScrollPocket_Private.h>
#endif

#import <AppKit/NSGestureRecognizer_Private.h>
#import <AppKit/NSMagnificationGestureRecognizer_Private.h>
#import <AppKit/NSPanGestureRecognizer_Private.h>
#import <AppKit/NSPressGestureRecognizer_Private.h>
#import <AppKit/NSRotationGestureRecognizer_Private.h>

#if HAVE(NSVIEW_CORNER_CONFIGURATION) && !HAVE(NSVIEW_CORNER_CONFIGURATION_API)
#import <AppKit/NSViewCornerConfiguration_Private.h>
#endif

#if HAVE(APPKIT_GESTURES_SUPPORT)
#import <AppKit/NSClickGestureRecognizer_Private.h>
#import <AppKit/NSHitTestContext_Private.h>
#import <AppKit/NSMouseEmulationGestureConfig_Private.h>
#import <AppKit/NSTextSelectionManager.h>
#import <AppKit/NSTouch_Private.h>
#import <AppKit/NSViewMenuContext_Private.h>
#endif

#if HAVE(APPKIT_DRAG_CONTEXT_MENU_PROVIDER)
#import <AppKit/NSDragContextMenuController.h>
#import <AppKit/NSDragging_Private.h>
#endif

#if HAVE(LIQUID_GLASS)
#import <AppKit/NSGlassEffectView_Private.h>
#endif

#if HAVE(APPKIT_SIRI_AFFORDANCE)
#import <AppKit/NSCampoLightweightUIController.h>
#import <AppKit/NSWritingToolsCoordinator_Private.h>
#endif

#if HAVE(NSREFRESHCONTROLLER)
#import <AppKit/NSRefreshControl_Private.h>
#import <AppKit/NSRefreshController_Private.h>
#endif

#else

@interface NSInspectorBar : NSObject
@property (getter=isVisible) BOOL visible;
@end

@interface NSKeyboardShortcut
+ (id)shortcutWithKeyEquivalent:(NSString *)keyEquivalent modifierMask:(NSUInteger)modifierMask;
#if HAVE(NSKEYBOARDSHORTCUT_MODIFIER_FLAGS)
+ (instancetype)shortcutWithKeyEquivalent:(NSString *)keyEquivalent modifierFlags:(NSEventModifierFlags)modifierFlags;
#endif
@property (readonly) NSString *localizedDisplayName;
@end

@protocol NSScrollViewSeparatorTrackingAdapter
@property (readonly) NSRect scrollViewFrame;
@property (readonly) BOOL hasScrolledContentsUnderTitlebar;
@end

@class NSTextPlaceholder;

@protocol NSTextInputClient_Async
@optional

- (void)insertTextPlaceholderWithSize:(CGSize)size completionHandler:(void (^)(NSTextPlaceholder *))completionHandler;

- (void)removeTextPlaceholder:(NSTextPlaceholder *)placeholder willInsertText:(BOOL)willInsertText completionHandler:(void (^)(void))completionHandler;
@end

typedef NS_OPTIONS(NSUInteger, NSWindowShadowOptions) {
    NSWindowShadowSecondaryWindow = 0x2,
};

static const NSWindowStyleMask NSWindowStyleMaskAlertWindow = (NSWindowStyleMask)(1ull << 33ull);

@interface NSWindow ()
- (NSInspectorBar *)inspectorBar;
- (void)setInspectorBar:(NSInspectorBar *)bar;

@property (readonly) NSWindowShadowOptions shadowOptions;
@property CGFloat titlebarAlphaValue;

- (BOOL)registerScrollViewSeparatorTrackingAdapter:(NSObject<NSScrollViewSeparatorTrackingAdapter> *)adapter;
- (void)unregisterScrollViewSeparatorTrackingAdapter:(NSObject<NSScrollViewSeparatorTrackingAdapter> *)adapter;

- (void)_setSharesParentFirstResponder:(BOOL)sharesParentFirstResponder;

@end

@class LPLinkMetadata;

@interface NSPreviewRepresentingActivityItem ()
- (instancetype)initWithItem:(id)item linkMetadata:(LPLinkMetadata *)linkMetadata;
@end

typedef NS_ENUM(NSInteger, NSScrollPocketStyle) {
    NSScrollPocketStyleAutomatic,
    NSScrollPocketStyleSoft,
    NSScrollPocketStyleHard,
};

typedef NS_ENUM(NSInteger, NSScrollPocketEdge) {
    NSScrollPocketEdgeTop    = 0,
    NSScrollPocketEdgeBottom = 1,
    NSScrollPocketEdgeLeft   = 2,
    NSScrollPocketEdgeRight  = 3,
};

@interface NSScrollPocket : NSView
- (void)addElementContainer:(NSView *)elementContainer;
- (void)removeElementContainer:(NSView *)elementContainer;
@property (nonatomic) BOOL prefersSolidColorHardPocket;
@property NSScrollPocketEdge edge;
@property NSScrollPocketStyle style;
@property (copy, nullable) NSColor *captureColor;
@property (readonly, strong) NSView *captureView;
#if HAVE(LIQUID_GLASS_ADJUSTMENTS)
@property (nonatomic) BOOL allowsSeparator;
#endif
@end

@interface NSView (NSConstraintBasedLayout)
- (void)_setHostsAutolayoutEngine:(BOOL)flag;
@end

@interface NSPanGestureRecognizer (SPI)
@property (readonly) NSTimeInterval timestamp;
@end

#if HAVE(NSVIEW_CORNER_CONFIGURATION) && !HAVE(NSVIEW_CORNER_CONFIGURATION_API)

@interface _NSCornerRadius : NSObject
@property (class, copy, readonly) _NSCornerRadius *containerConcentricRadius;
+ (_NSCornerRadius *)fixedRadius:(CGFloat)radius;
@end

// FIXME: Drop these and clean up the call sites once the supported configurations allow it.
#if !defined(__has_include) || !__has_include(<AppKit/NSViewCornerRadii.h>)
@interface NSViewCornerRadii : NSObject
@property CGFloat topLeft;
@property CGFloat topRight;
@property CGFloat bottomLeft;
@property CGFloat bottomRight;
@property (copy) CALayerCornerCurve cornerCurve;
@end
#endif

#if !defined(__has_include) || !__has_include(<AppKit/NSViewCornerConfiguration.h>)
@interface NSViewCornerConfiguration : NSObject
+ (NSViewCornerConfiguration *)configurationWithRadius:(_NSCornerRadius *)radius;
+ (instancetype)configurationWithTopLeftRadius:(nullable _NSCornerRadius *)topLeftRadius topRightRadius:(nullable _NSCornerRadius *)topRightRadius bottomLeftRadius:(nullable _NSCornerRadius *)bottomLeftRadius bottomRightRadius:(nullable _NSCornerRadius *)bottomRightRadius;
@end
#endif

@interface NSView (NSViewCornerConfiguration)
@property (nullable, readonly) NSViewCornerRadii *_effectiveCornerRadii;
@property (readonly, nullable, copy) NSViewCornerConfiguration *_cornerConfiguration;
- (void)_viewDidChangeEffectiveCornerRadii;
- (void)_invalidateCornerConfiguration;
@end

#endif

@interface NSGestureRecognizer (SPI)
@property (readwrite) BOOL shouldBeArchived;
#if !HAVE(NSGESTURERECOGNIZER_MODIFIER_FLAGS)
- (NSEventModifierFlags)modifierFlags;
#endif
@end

@protocol NSGestureRecognizerDelegatePrivate <NSGestureRecognizerDelegate>

@optional

- (BOOL)_gestureRecognizer:(NSGestureRecognizer *)preventingGestureRecognizer canPreventGestureRecognizer:(NSGestureRecognizer *)preventedGestureRecognizer;

@end

#if HAVE(LIQUID_GLASS)

typedef NS_ENUM(NSInteger, _NSGlassEffectViewAdaptiveAppearance) {
    _NSGlassEffectViewAdaptiveAppearanceAutomatic,
    _NSGlassEffectViewAdaptiveAppearanceOff,
    _NSGlassEffectViewAdaptiveAppearanceOn,
} NS_REFINED_FOR_SWIFT;

@interface NSGlassEffectView (SPI)
@property _NSGlassEffectViewAdaptiveAppearance _adaptiveAppearance;
@end

#endif

#if HAVE(APPKIT_SIRI_AFFORDANCE)

@interface NSCampoLightweightUIController : NSObject
+ (instancetype)sharedInstance;
- (void)dismiss;
@property (nonatomic, readonly) BOOL isVisible;
@end

@interface NSWritingToolsCoordinator ()
@property (class, readonly) BOOL isEnhancedSiriAvailable;
@end

#endif

#if HAVE(APPKIT_GESTURES_SUPPORT)

@interface NSPressGestureRecognizer (SPI)
@property BOOL cancelPastAllowableMovement;
@end

@interface NSGestureRecognizer ()
- (void)addTarget:(id)target action:(SEL)action;
- (void)removeTarget:(id)target action:(SEL)action;
- (BOOL)acceptsFirstTouch:(NSTouch *)touch event:(NSEvent *)event NS_SWIFT_NAME(acceptsFirst(touch:event:));
- (NSPoint)_startLocationInView:(NSView *)view;
@end

@interface NSClickGestureRecognizer ()
@property (readonly) NSTimeInterval _timestamp;
@end

typedef NS_ENUM(NSInteger, NSPanShouldRecognizeResponse) {
    NSPanShouldRecognizeResponseFail,
    NSPanShouldRecognizeResponseRecognize,
};

@interface NSPanGestureRecognizer ()
@property (readonly, retain) NSArray<NSTouch *> *touches;
@property (readwrite, setter=_setCanPanHorizontally:, getter=_canPanHorizontally) BOOL canPanHorizontally;
@property (readwrite, setter=_setCanPanVertically:, getter=_canPanVertically) BOOL canPanVertically;
- (NSPanShouldRecognizeResponse)_shouldRecognizeForDelta:(NSPoint)delta;
@end

@interface NSMagnificationGestureRecognizer ()
@property (readonly, retain) NSArray<NSTouch *> *touches;
@end

@interface NSRotationGestureRecognizer ()
@property (readonly, retain) NSArray<NSTouch *> *touches;
@end

@interface NSTouch ()
@property (readonly) NSInteger _uid;
@end

typedef enum _NSMouseEmulationGestureConfig : NSUInteger _NSMouseEmulationGestureConfig;

@interface NSResponder (GestureRecognizers_For_Emulation_Private)
- (_NSMouseEmulationGestureConfig)_gestureRecognizersViewConfigForMouseEmulation;
@end

typedef enum NSWindowFrameResizePosition : NSInteger NSWindowFrameResizePosition;

typedef NS_ENUM(NSInteger, NSHitTestContextSource) {
    NSHitTestContextSourceTouch = 2,
};

@interface NSHitTestContext : NSObject
@property (readonly) CGPoint point;
@property (readonly) CGFloat radius;
@property (readonly) NSHitTestContextSource source;
@end

typedef NS_ENUM(NSInteger, _NSViewMenuRequestSource) {
    _NSViewMenuRequestSourceTouch = 2,
};

@interface _NSViewMenuContext : NSObject
@property (readonly) NSPoint location;
@property (readonly) _NSViewMenuRequestSource source;
+ (instancetype)menuContextWithLocation:(NSPoint)location source:(_NSViewMenuRequestSource)source;
@end

#endif // HAVE(APPKIT_GESTURES_SUPPORT)

#if HAVE(APPKIT_DRAG_CONTEXT_MENU_PROVIDER)

NS_HEADER_AUDIT_BEGIN(nullability, sendability)

@interface NSDragContextMenuController : NSObject
- (instancetype)initWithView:(NSView *)view;
@end

@interface NSDraggingSession ()
@property (readonly) BOOL isTouchDragging;
@property (strong, nullable) NSDragContextMenuController *contextMenuController;
@end

NS_HEADER_AUDIT_END(nullability, sendability)

#endif // HAVE(APPKIT_DRAG_CONTEXT_MENU_PROVIDER)

#endif

@interface NSPopover (IPI)
@property (readonly) NSView *positioningView;
@end

@interface NSWorkspace (NSWorkspaceAccessibilityDisplayInternal_IPI)
+ (void)_invalidateAccessibilityDisplayValues;
@end

@interface NSInspectorBar (IPI)
- (void)_update;
@end

// FIXME: Move this above once <rdar://problem/70224980> is in an SDK.
@interface NSCursor ()
+ (void)hideUntilChanged;
@end

#if HAVE(NSWINDOW_SNAPSHOT_READINESS_HANDLER)
// FIXME: Move this above once <rdar://problem/112554759> is in an SDK.
@interface NSWindow (Staging_112554759)
typedef void (^NSWindowSnapshotReadinessHandler) (void);
- (NSWindowSnapshotReadinessHandler)_holdResizeSnapshotWithReason:(NSString *)reason;
@end
#endif

#if HAVE(APPKIT_GESTURES_SUPPORT)

NS_HEADER_AUDIT_BEGIN(nullability, sendability)

@interface NSTextSelectionManager (WebKit_SPI)
@property (weak) id /* <NSTextSelectionManagerDelegate> */ _webkitDelegate;
#if HAVE(APPKIT_TOUCH_TEXT_SELECTION_UI)
- (void)_selectionDidChange;
- (void)_selectionGeometryDidChange;
- (BOOL)_selectionHandlesContainPoint:(NSPoint)point;
#endif
@end

#if HAVE(APPKIT_DRAG_LIFT_PLATTER)
// Declared here rather than imported, since NSTextSelectionManager_Private.h redeclares the category above.
@interface NSTextSelectionManager (DragLift_SPI)
+ (NSBezierPath *)_liftBackgroundPathForRects:(NSArray<NSValue *> *)rects inView:(NSView *)view;
@end
#endif

#if HAVE(APPKIT_TOUCH_TEXT_SELECTION_UI)
@interface NSEvent (WebKit_TouchTextSelection_SPI)
@property (class, readonly) BOOL _lastInteractionWasDirectTouch;
@end
#endif

// FIXME: Move this above once <rdar://problem/188247170> is in an SDK.
@interface NSPanGestureRecognizer (Staging_188247170)
- (NSPoint)_startLocationInView:(NSView *)view;
@end

#if HAVE(APPKIT_DRAG_CONTEXT_MENU_PROVIDER)
// FIXME: Move this above once <rdar://problem/188886125> is in an SDK.
@interface NSDragContextMenuController (Staging_188886125)
@property (nullable, copy) void (^contextMenuProvider)(void (^completionHandler)(NSMenu * _Nullable menu));
@end
#endif

@interface NSGestureRecognizer (IPI)
@property (setter=_setIsScrollGestureRecognizer:) BOOL _isScrollGestureRecognizer;
- (BOOL)_acceptsBeingFailureRequirementForGestureRecognizer:(NSGestureRecognizer *)otherGestureRecognizer;
@end

NS_HEADER_AUDIT_END(nullability, sendability)

@interface NSGestureRecognizer (GestureDeferral)
- (NSEventMask)_acceptedEventMask;
@end

@interface NSView (WindowResizing)
- (NSView *)_hitTestToBlockWindowResizingForResizeDirection:(NSWindowFrameResizePosition)direction context:(NSHitTestContext *)context;
@end

@interface NSScrollView (TouchInterrupt)
- (BOOL)_touchCaughtDeceleration;
@end

#endif // HAVE(APPKIT_GESTURES_SUPPORT)

#if HAVE(NSREFRESHCONTROLLER)

#if !defined(__has_include) || (!__has_include(<AppKit/NSRefreshControl_Private.h>) && !__has_include(<AppKit/NSRefreshControl.h>))
@interface NSRefreshControl : NSView
@end
#endif

#if !defined(__has_include) || (!__has_include(<AppKit/NSRefreshController_Private.h>) && !__has_include(<AppKit/NSRefreshController.h>))
@interface NSRefreshController : NSObject
@end
#endif

@interface NSRefreshController (Staging_171939017)
@property (strong, nonatomic, readonly) NSRefreshControl *refreshControl;
@end

@interface NSRefreshControl (Staging_170009747)
- (void)update;
@end

// FIXME: <rdar://172142161> This should be SPI.
@interface NSRefreshControl (IPI)
@property (nonatomic, readonly) CGFloat refreshControlDynamicDampeningThreshold;
@end

// WebKit-Swift-Generated.h references this protocol, and AppKit declares it only in Swift, so
// Objective-C needs it spelled out here. The Swift conformance uses AppKit_SPI, which cannot
// replace this declaration.
@protocol NSRefreshControlHosting <NSObject>
@required
@property (nonatomic, readonly) CGFloat refreshControlVisibleHeight;
@property (nonatomic, readonly) NSRect refreshControlHostBounds;

- (void)applyWithVerticalInset:(CGFloat)verticalInset animated:(BOOL)animated completion:(void (^ _Nullable)(void))completion;
- (void)removeWithVerticalInset:(CGFloat)verticalInset animated:(BOOL)animated completion:(void (^ _Nullable)(void))completion;

@optional
@property (nonatomic, readonly) BOOL refreshControlHostIsTracking;
@end

#endif

#endif // PLATFORM(MAC)
