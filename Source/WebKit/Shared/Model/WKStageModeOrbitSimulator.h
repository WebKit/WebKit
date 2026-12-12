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

#import <Foundation/Foundation.h>

NS_HEADER_AUDIT_BEGIN(nullability, sendability)

@interface WKStageModeOrbitSimulator : NSObject

@property (nonatomic, readonly) float currentYaw;
@property (nonatomic, readonly) float currentPitch;
@property (nonatomic, readonly) BOOL isActive;
@property (nonatomic) BOOL settlesPitch;

- (void)gestureDidBegin;
- (void)gestureDidBeginWithTimestamp:(NSTimeInterval)timestamp;
- (void)gestureDidUpdateWithDeltaX:(float)dx deltaY:(float)dy;
- (void)gestureDidUpdateWithDeltaX:(float)dx deltaY:(float)dy timestamp:(NSTimeInterval)timestamp;
- (void)gestureDidEnd;
- (void)gestureDidEndWithTimestamp:(NSTimeInterval)timestamp;
- (BOOL)stepWithElapsedTime:(float)dt;
- (void)setCurrentYaw:(float)yaw pitch:(float)pitch;
- (void)reset;

@end

NS_HEADER_AUDIT_END(nullability, sendability)
