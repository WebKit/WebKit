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

static RetainPtr<NSImageView> createIcon(CGFloat minX)
{
    RetainPtr icon = adoptNS([[NSImageView alloc] initWithFrame:NSMakeRect(minX, (bannerHeight - bannerIconSize) / 2, bannerIconSize, bannerIconSize)]);
    [icon setImage:[NSApp applicationIconImage]];
    [icon setImageScaling:NSImageScaleProportionallyUpOrDown];
    return icon;
}

static RetainPtr<NSTextField> createTitle(CGFloat minX)
{
    RetainPtr title = [NSTextField labelWithString:WEB_UI_NSSTRING(@"Choose a Tab to Share", "Title of the banner shown while the tab capture picker is shown")];
    [title setFont:[NSFont systemFontOfSize:bannerTitleFontSize weight:NSFontWeightSemibold]];
    [title sizeToFit];
    [title setFrame:NSMakeRect(minX, (bannerHeight - NSHeight([title frame])) / 2, NSWidth([title frame]), NSHeight([title frame]))];
    return title;
}

static RetainPtr<NSButton> createCancelButton(id target, SEL action, CGFloat bannerWidth)
{
    RetainPtr button = [NSButton buttonWithTitle:WEB_UI_NSSTRING(@"Cancel", "Cancel") target:target action:action];
    // Light appearance gives the white button of the system banner.
    [button setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameAqua]];
    [button setControlSize:NSControlSizeLarge];
    [button setKeyEquivalent:@"\E"];
    [button sizeToFit];
    NSSize size = NSMakeSize(std::max<CGFloat>(NSWidth([button frame]), bannerCancelButtonMinimumWidth), NSHeight([button frame]));
    [button setFrame:NSMakeRect(bannerWidth - size.width - bannerPadding, (bannerHeight - size.height) / 2, size.width, size.height)];
    return button;
}

static RetainPtr<NSButton> createShowAllWindowsButton(id target, SEL action, CGFloat maxX)
{
    RetainPtr title = WEB_UI_NSSTRING(@"Show All Windows", "Tooltip of the button of the tab capture picker banner that shows all the application windows");
    RetainPtr button = [NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"rectangle.3.group" accessibilityDescription:title] target:target action:action];
    [button setSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:bannerShowAllWindowsSymbolPointSize weight:NSFontWeightRegular]];
    [button setBordered:NO];
    [button setContentTintColor:[NSColor labelColor]];
    [button setToolTip:title];
    [button setFrame:NSMakeRect(maxX - bannerShowAllWindowsButtonSize, (bannerHeight - bannerShowAllWindowsButtonSize) / 2, bannerShowAllWindowsButtonSize, bannerShowAllWindowsButtonSize)];
    return button;
}

@implementation WKTabCapturePickerBanner {
    BlockPtr<void()> _cancelBlock;
}

- (instancetype)initWithScreen:(NSScreen *)screen cancelBlock:(void(^)(void))cancelBlock
{
    // Full-width translucent bar covering the menu bar, mirroring ScreenCaptureKit's picker banner.
    NSRect screenFrame = [screen frame];
    CGFloat bannerWidth = NSWidth(screenFrame);
    NSRect bannerFrame = NSMakeRect(NSMinX(screenFrame), NSMaxY(screenFrame) - bannerHeight, bannerWidth, bannerHeight);
    if (!(self = [super initWithContentRect:bannerFrame styleMask:(NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel) backing:NSBackingStoreBuffered defer:NO]))
        return nil;

    _cancelBlock = makeBlockPtr(cancelBlock);

    [self setLevel:NSStatusWindowLevel + 1];
    [self setHasShadow:NO];
    [self setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]];
    [self setCollectionBehavior:(NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorTransient)];

    RetainPtr content = adoptNS([[NSVisualEffectView alloc] init]);
    [content setMaterial:NSVisualEffectMaterialHUDWindow];
    [content setBlendingMode:NSVisualEffectBlendingModeBehindWindow];
    [content setState:NSVisualEffectStateActive];
    [self setContentView:content];

    RetainPtr icon = createIcon(bannerPadding);
    [content addSubview:icon];

    RetainPtr title = createTitle(NSMaxX([icon frame]) + bannerIconTitleSpacing);
    [content addSubview:title];

    RetainPtr cancelButton = createCancelButton(self, @selector(_cancelClicked:), bannerWidth);
    [content addSubview:cancelButton];

    RetainPtr showAllWindowsButton = createShowAllWindowsButton(self, @selector(_showAllWindowsClicked:), NSMinX([cancelButton frame]) - WebKit::capturePromptSpacing);
    [content addSubview:showAllWindowsButton];

    return self;
}

- (BOOL)canBecomeKeyWindow
{
    return YES;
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
