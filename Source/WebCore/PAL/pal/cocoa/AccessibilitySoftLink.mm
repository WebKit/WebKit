/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#if HAVE(ACCESSIBILITY_FRAMEWORK)

#import <Accessibility/Accessibility.h>
#import <dispatch/dispatch.h>
#import <wtf/SoftLinking.h>

SOFT_LINK_FRAMEWORK_FOR_SOURCE_WITH_EXPORT(PAL, Accessibility, PAL_EXPORT);

SOFT_LINK_CLASS_FOR_SOURCE_WITH_EXPORT(PAL, Accessibility, AXCustomContent, PAL_EXPORT);

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
SOFT_LINK_FUNCTION_FOR_SOURCE_WITH_EXPORT(PAL, Accessibility, AXAnimatedImagesEnabled, BOOL, (), (), PAL_EXPORT);
SOFT_LINK_CONSTANT_FOR_SOURCE_WITH_EXPORT(PAL, Accessibility, AXAnimatedImagesEnabledDidChangeNotification, CFStringRef, PAL_EXPORT);
#endif

#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
SOFT_LINK_FUNCTION_FOR_SOURCE_WITH_EXPORT(PAL, Accessibility, AXPrefersNonBlinkingTextInsertionIndicator, BOOL, (), (), PAL_EXPORT);
SOFT_LINK_CONSTANT_FOR_SOURCE_WITH_EXPORT(PAL, Accessibility, AXPrefersNonBlinkingTextInsertionIndicatorDidChangeNotification, CFStringRef, PAL_EXPORT);
#endif

#endif
