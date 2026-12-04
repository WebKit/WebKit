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

#pragma once

#import <wtf/Platform.h>

#if PLATFORM(VISION) && ENABLE(IMAGE_ELEMENT_IMMERSIVE) && HAVE(PANORAMA_ENVIRONMENT)

#import <UIKit/UIKit.h>
#import <WebKit/WKImmersiveEnvironment.h>

NS_HEADER_AUDIT_BEGIN(nullability, sendability)

NS_SWIFT_UI_ACTOR
@interface WKPanoramaEnvironmentView : UIView

- (instancetype)initWithEnvironment:(WKImmersiveEnvironment *)environment NS_DESIGNATED_INITIALIZER;
- (instancetype)initWithCoder:(NSCoder *)coder NS_UNAVAILABLE;

@end

@interface WKImmersiveEnvironment ()
@property (nonatomic, strong, nullable, setter=_setPanoramaState:) id _panoramaState;
@end

@interface WKImmersiveEnvironment (WKPanoramaEnvironment)

- (void)_startPanoramaPreparation;
- (void)_preparePanoramaWithCompletionHandler:(void (^)(BOOL isReady))completionHandler;
- (void)_cancelPanoramaPreparation;

@end

NS_HEADER_AUDIT_END(nullability, sendability)

#endif // PLATFORM(VISION) && ENABLE(IMAGE_ELEMENT_IMMERSIVE) && HAVE(PANORAMA_ENVIRONMENT)
