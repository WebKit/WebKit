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
#import "TabCapturePickerBanner.h"

#if HAVE(WINDOW_CAPTURE)

#import "CapturePromptUtilities.h"
#import "Logging.h"
#import <WebCore/LocalizedStrings.h>
#import <pal/spi/mac/HIServicesSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>

constexpr CGFloat bannerHeight = 52;
constexpr CGFloat bannerPadding = 20;
constexpr CGFloat bannerIconSize = 30;
constexpr CGFloat bannerIconTitleSpacing = 10;
constexpr CGFloat bannerTitleFontSize = 17;
constexpr CGFloat bannerCancelButtonMinimumWidth = 120;
constexpr CGFloat bannerShowAllWindowsButtonSize = 36;
constexpr CGFloat bannerShowAllWindowsSymbolPointSize = 20;

@interface WKTabCapturePickerBannerButton : NSButton
@end

@implementation WKTabCapturePickerBannerButton

// The banner never becomes key, so its buttons should act on the first click.
- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    return YES;
}

@end

// The banner is dark whatever the system appearance, like the system picker banner.
static NSAppearance *bannerAppearance()
{
    return [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
}

// Light appearance gives the white button of the system picker banner.
static NSAppearance *cancelButtonAppearance()
{
    return [NSAppearance appearanceNamed:NSAppearanceNameAqua];
}

// Full-width bar covering the menu bar, mirroring ScreenCaptureKit's picker banner.
static NSRect bannerFrame(NSScreen *screen)
{
    NSRect screenFrame = [screen frame];
    return NSMakeRect(NSMinX(screenFrame), NSMaxY(screenFrame) - bannerHeight, NSWidth(screenFrame), bannerHeight);
}

static RetainPtr<NSImageView> createIcon()
{
    RetainPtr icon = [NSImageView imageViewWithImage:[NSApp applicationIconImage]];
    [icon setImageScaling:NSImageScaleProportionallyUpOrDown];
    [icon setTranslatesAutoresizingMaskIntoConstraints:NO];
    [NSLayoutConstraint activateConstraints:@[
        [[icon widthAnchor] constraintEqualToConstant:bannerIconSize],
        [[icon heightAnchor] constraintEqualToConstant:bannerIconSize],
    ]];
    return icon;
}

static RetainPtr<NSTextField> createTitle()
{
    RetainPtr title = [NSTextField labelWithString:WEB_UI_NSSTRING(@"Choose a Tab to Share", "Title of the banner shown while the tab capture picker is shown")];
    [title setFont:[NSFont systemFontOfSize:bannerTitleFontSize weight:NSFontWeightSemibold]];
    [title setLineBreakMode:NSLineBreakByTruncatingTail];
    // Truncate the title rather than squeezing the buttons when the screen is narrow.
    [title setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [title setTranslatesAutoresizingMaskIntoConstraints:NO];
    return title;
}

static RetainPtr<NSButton> createCancelButton(id target, SEL action)
{
    RetainPtr button = [WKTabCapturePickerBannerButton buttonWithTitle:WEB_UI_NSSTRING(@"Cancel", "Cancel") target:target action:action];
    [button setAppearance:cancelButtonAppearance()];
    [button setControlSize:NSControlSizeLarge];
    [button setTranslatesAutoresizingMaskIntoConstraints:NO];
    [[[button widthAnchor] constraintGreaterThanOrEqualToConstant:bannerCancelButtonMinimumWidth] setActive:YES];
    return button;
}

static RetainPtr<NSButton> createShowAllWindowsButton(id target, SEL action)
{
    RetainPtr title = WEB_UI_NSSTRING(@"Show All Windows", "Tooltip of the button of the tab capture picker banner that shows all the application windows");
    RetainPtr button = [WKTabCapturePickerBannerButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"rectangle.3.group" accessibilityDescription:title] target:target action:action];
    [button setSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:bannerShowAllWindowsSymbolPointSize weight:NSFontWeightRegular]];
    [button setBordered:NO];
    [button setContentTintColor:[NSColor labelColor]];
    [button setToolTip:title];
    [button setTranslatesAutoresizingMaskIntoConstraints:NO];
    [NSLayoutConstraint activateConstraints:@[
        [[button widthAnchor] constraintEqualToConstant:bannerShowAllWindowsButtonSize],
        [[button heightAnchor] constraintEqualToConstant:bannerShowAllWindowsButtonSize],
    ]];
    return button;
}

@implementation WKTabCapturePickerBanner {
    BlockPtr<void()> _cancelBlock;
}

- (instancetype)initWithScreen:(NSScreen *)screen cancelBlock:(void(^)(void))cancelBlock
{
    if (!(self = [super initWithContentRect:bannerFrame(screen) styleMask:(NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel) backing:NSBackingStoreBuffered defer:NO]))
        return nil;

    _cancelBlock = makeBlockPtr(cancelBlock);

    [self setLevel:NSStatusWindowLevel + 1];
    [self setHasShadow:NO];
    [self setAppearance:bannerAppearance()];
    [self setCollectionBehavior:(NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorTransient)];

    RetainPtr content = adoptNS([[NSVisualEffectView alloc] init]);
    [content setMaterial:NSVisualEffectMaterialHUDWindow];
    [content setBlendingMode:NSVisualEffectBlendingModeBehindWindow];
    [content setState:NSVisualEffectStateActive];
    [self setContentView:content];

    RetainPtr icon = createIcon();
    RetainPtr showAllWindowsButton = createShowAllWindowsButton(self, @selector(_showAllWindowsClicked:));

    RetainPtr stack = adoptNS([[NSStackView alloc] init]);
    [stack setOrientation:NSUserInterfaceLayoutOrientationHorizontal];
    [stack setAlignment:NSLayoutAttributeCenterY];
    [stack addView:icon inGravity:NSStackViewGravityLeading];
    [stack addView:createTitle() inGravity:NSStackViewGravityLeading];
    [stack addView:showAllWindowsButton inGravity:NSStackViewGravityTrailing];
    [stack addView:createCancelButton(self, @selector(_cancelClicked:)) inGravity:NSStackViewGravityTrailing];
    [stack setCustomSpacing:bannerIconTitleSpacing afterView:icon];
    [stack setCustomSpacing:WebKit::capturePromptSpacing afterView:showAllWindowsButton];
    [stack setTranslatesAutoresizingMaskIntoConstraints:NO];
    [content addSubview:stack];

    [NSLayoutConstraint activateConstraints:@[
        [[stack leadingAnchor] constraintEqualToAnchor:[content leadingAnchor] constant:bannerPadding],
        [[stack trailingAnchor] constraintEqualToAnchor:[content trailingAnchor] constant:-bannerPadding],
        [[stack centerYAnchor] constraintEqualToAnchor:[content centerYAnchor]],
    ]];

    return self;
}

// Browser windows stay key, so that their overlay prompt keeps handling Return and Escape.
- (BOOL)canBecomeKeyWindow
{
    return NO;
}

- (void)updateFrameForScreen:(NSScreen *)screen
{
    [self setFrame:bannerFrame(screen) display:YES];
}

- (void)invalidate
{
    _cancelBlock = nullptr;
    [self orderOut:nil];
}

- (void)_cancelClicked:(id)sender
{
    if (auto block = std::exchange(_cancelBlock, nullptr))
        block();
}

- (void)_showAllWindowsClicked:(id)sender
{
    // Ask the Dock for App Exposé, which only shows the frontmost application's windows.
    if (OSStatus status = CoreDockSendNotification(CFSTR("com.apple.expose.front.awake"), 0))
        RELEASE_LOG_ERROR(WebRTC, "Failed to show all windows for tab picker: %d", static_cast<int>(status));
}

@end

#endif // HAVE(WINDOW_CAPTURE)
