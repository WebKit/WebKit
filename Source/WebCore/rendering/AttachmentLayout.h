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

#pragma once

#if ENABLE(ATTACHMENT_ELEMENT) && PLATFORM(COCOA)

#include "FloatRect.h"
#include "NativeImage.h"
#include "RenderAttachment.h"
#include <wtf/RetainPtr.h>

OBJC_CLASS NSDictionary;

typedef const struct __CTFont* CTFontRef;
typedef const struct __CTLine * CTLineRef;

namespace WebCore {


#if PLATFORM(MAC)

constexpr CGFloat attachmentIconSize = 48;
constexpr CGFloat attachmentIconBackgroundPadding = 6;
constexpr CGFloat attachmentIconBackgroundSize = attachmentIconSize + attachmentIconBackgroundPadding;
constexpr CGFloat attachmentIconBackgroundRadius = 3;
constexpr CGFloat attachmentIconToTitleMargin = 2;

constexpr auto attachmentIconBackgroundColor = Color::black.colorWithAlphaByte(30);
constexpr auto attachmentIconBorderColor = Color::white.colorWithAlphaByte(125);

constexpr CGFloat attachmentTitleFontSize = 12;
constexpr CGFloat attachmentTitleBackgroundRadius = 3;
constexpr CGFloat attachmentTitleBackgroundPadding = 3;
constexpr CGFloat attachmentTitleMaximumWidth = 100 - (attachmentTitleBackgroundPadding * 2);
constexpr CFIndex attachmentTitleMaximumLineCount = 2;

constexpr CGFloat attachmentSubtitleFontSize = 10;
constexpr int attachmentSubtitleWidthIncrement = 10;
constexpr auto attachmentSubtitleTextColor = SRGBA<uint8_t> { 82, 145, 214 };

constexpr CGFloat attachmentProgressBarWidth = 30;
constexpr CGFloat attachmentProgressBarHeight = 5;
constexpr CGFloat attachmentProgressBarOffset = -9;
constexpr CGFloat attachmentProgressBarBorderWidth = 1;
constexpr auto attachmentProgressBarBackgroundColor = Color::black.colorWithAlphaByte(89);
constexpr auto attachmentProgressBarFillColor = Color::white;
constexpr auto attachmentProgressBarBorderColor = Color::black.colorWithAlphaByte(128);

constexpr CGFloat attachmentPlaceholderBorderRadius = 5;
constexpr auto attachmentPlaceholderBorderColor = Color::black.colorWithAlphaByte(56);
constexpr CGFloat attachmentPlaceholderBorderWidth = 2;
constexpr CGFloat attachmentPlaceholderBorderDashLength = 6;
constexpr CGFloat attachmentMargin = 3;

#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)

constexpr CGSize attachmentSize = { 160, 119 };

constexpr CGFloat attachmentBorderRadius = 16;
constexpr auto attachmentBorderColor = SRGBA<uint8_t> { 204, 204, 204 };
constexpr CGFloat attachmentBorderThickness = 1;

constexpr auto attachmentProgressColor = SRGBA<uint8_t> { 222, 222, 222 };
constexpr CGFloat attachmentProgressBorderThickness = 3;

CGFloat attachmentDynamicTypeScaleFactor();

#endif // PLATFORM(IOS_FAMILY)

enum class AttachmentLayoutStyle : uint8_t { NonSelected, Selected };
struct AttachmentLayout {
    explicit AttachmentLayout(const RenderAttachment&, AttachmentLayoutStyle style = AttachmentLayoutStyle::NonSelected);
    
    float widthPadding { 0 };
    CGFloat wrappingWidth { 0 };
    FloatRect iconRect;
    FloatRect iconBackgroundRect;
    FloatRect attachmentRect;
    FloatRect progressRect;
    AttachmentLayoutStyle style { AttachmentLayoutStyle::NonSelected };
    float progress { 0 };
    bool excludeTypographicLeading { false };
    RefPtr<NativeImage> icon;
    Vector<CGPoint> origins;
    int baseline { 0 };
    bool hasProgress { false };
    
    struct LabelLine {
        FloatRect rect;
        FloatRect backgroundRect;
        RetainPtr<CTLineRef> line;
        RetainPtr<CTFontRef> font;
    };
    
    FloatRect subtitleTextRect;
    Vector<LabelLine> lines;
    
    CGFloat contentYOrigin { 0 };
    void layOutSubtitle(const RenderAttachment&);
    void layOutTitle(const RenderAttachment&);
    void buildWrappedLines(String&, CTFontRef, NSDictionary*, unsigned);
    void buildSingleLine(const String&, CTFontRef, NSDictionary*);
    void addLine(CTFontRef, CTLineRef, bool);
};

} // namespace WebCore

#endif // ENABLE(ATTACHMENT_ELEMENT) && PLATFORM(COCOA)
