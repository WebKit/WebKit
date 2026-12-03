/*
 * Copyright (C) 2012-2026 Apple Inc. All rights reserved.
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

#if HAVE(PEPPER_UI_CORE)

#import <UIKit/UIKit.h>
#import <wtf/Forward.h>

@class PUICQuickboardViewController;
@class WKContentView;
@class WKFocusedFormControlView;
@class WKFormInputSession;

#if HAVE(QUICKBOARD_CONTROLLER)
@class PUICQuickboardController;
#endif

namespace WebKit {
struct FocusedElementInformation;
struct OptionItem;
}

// The content view methods that WKQuickboardPresenter uses to read and update the focused element, and to show the focused
// form control overlay over the web view.
@protocol WKQuickboardPresenterDelegate <UITextInput>
@property (nonatomic, readonly) BOOL isBlurringFocusedElement;
- (const WebKit::FocusedElementInformation&)focusedElementInformation;
- (Vector<WebKit::OptionItem>&)focusedSelectElementOptions;
- (void)updateCurrentFocusedElementInformation:(Function<void(bool didUpdate)>&&)callback;
- (void)updateFocusedElementSelectedIndex:(uint32_t)index allowsMultipleSelection:(bool)allowsMultipleSelection;
- (NSString *)inputLabelText;
- (UITextContentType)textContentTypeForQuickboard;
- (void)_updateTextInputTraits:(id<UITextInputTraits>)traits;
- (WKFormInputSession *)_formInputSession;
- (UIScrollView *)_scroller;
@end

@interface WKQuickboardPresenter : NSObject

- (instancetype)initWithContentView:(WKContentView<WKQuickboardPresenterDelegate> *)contentView NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

@property (nonatomic, readonly) WKFocusedFormControlView *focusedFormControlView;
@property (nonatomic, readonly) PUICQuickboardViewController *presentedFullScreenInputViewController;
#if HAVE(QUICKBOARD_CONTROLLER)
@property (nonatomic, readonly) PUICQuickboardController *presentedQuickboardController;
#endif

- (void)reloadContextViewForPresentedListViewController;
- (void)addFocusedFormControlOverlay;
- (void)removeFocusedFormControlOverlay;
- (void)presentViewControllerForCurrentFocusedElement;
- (void)dismissAllInputViewControllers:(BOOL)animated;
- (NSString *)inputLabelTextForViewController:(PUICQuickboardViewController *)controller;

@end

#endif // HAVE(PEPPER_UI_CORE)
