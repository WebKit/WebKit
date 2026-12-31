/*
 * Copyright (C) 2026 Igalia S.L.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "SwitchAdwaita.h"

#if USE(THEME_ADWAITA)

#include "GraphicsContextStateSaver.h"

namespace WebCore {
using namespace WebCore::Adwaita;

SwitchAdwaita::SwitchAdwaita(ControlPart& part, ControlFactoryAdwaita& controlFactory)
    : ControlAdwaita(part, controlFactory)
{
}

static float easeInOut(float progress)
{
    return progress * progress * (3 - 2 * progress);
}

void SwitchAdwaita::draw(GraphicsContext& graphicsContext, const FloatRoundedRect& borderRect, float /*deviceScaleFactor*/, const ControlStyle& style)
{
    GraphicsContextStateSaver stateSaver(graphicsContext);

    Ref switchPart = owningSwitchPart();
    bool isEnabled = style.states.contains(ControlStyle::State::Enabled);
    bool isVertical = style.states.contains(ControlStyle::State::VerticalWritingMode);
    bool isInlineFlipped = style.states.contains(ControlStyle::State::InlineFlippedWritingMode);

    float progress = easeInOut(switchPart->progress());
    float onFraction = switchPart->isOn() ? progress : 1 - progress;

    SRGBA<uint8_t> trackColor;
    SRGBA<uint8_t> thumbColor;
    SRGBA<uint8_t> thumbBorderColor;
    if (style.states.contains(ControlStyle::State::DarkAppearance)) {
        trackColor = switchTrackColorDark;
        thumbColor = isEnabled ? sliderThumbBackgroundColorDark : sliderThumbBackgroundDisabledColorDark;
        thumbBorderColor = sliderThumbBorderColorDark;
    } else {
        trackColor = switchTrackColorLight;
        thumbColor = isEnabled ? sliderThumbBackgroundColorLight : sliderThumbBackgroundDisabledColorLight;
        thumbBorderColor = sliderThumbBorderColorLight;
    }
    Color accentColor = this->accentColor(style);

    if (!isEnabled)
        graphicsContext.beginTransparencyLayer(disabledOpacity);

    FloatRect trackRect = borderRect.rect();
    float thumbSize = std::min(trackRect.width(), trackRect.height());

    Path path;
    path.addRoundedRect(trackRect, FloatSize(thumbSize / 2, thumbSize / 2));
    graphicsContext.setFillRule(WindRule::NonZero);
    if (onFraction < 1) {
        graphicsContext.setFillColor(trackColor);
        graphicsContext.fillPath(path);
    }
    if (onFraction > 0) {
        graphicsContext.setFillColor(accentColor.colorWithAlphaMultipliedBy(onFraction));
        graphicsContext.fillPath(path);
    }
    path.clear();

    float inlinePosition = isInlineFlipped ? 1 - onFraction : onFraction;
    FloatSize freeSpace = trackRect.size() - FloatSize(thumbSize, thumbSize);
    FloatRect thumbRect(trackRect.location(), FloatSize(thumbSize, thumbSize));
    if (isVertical)
        thumbRect.move(freeSpace.width() / 2, freeSpace.height() * inlinePosition);
    else
        thumbRect.move(freeSpace.width() * inlinePosition, freeSpace.height() / 2);
    thumbRect.inflate(-thumbSize * switchThumbInsetRatio);

    path.addEllipseInRect(thumbRect);
    graphicsContext.setFillColor(thumbColor);
    graphicsContext.fillPath(path);

    thumbRect.inflate(-thumbSize * switchThumbBorderRatio);
    path.addEllipseInRect(thumbRect);
    graphicsContext.setFillRule(WindRule::EvenOdd);
    graphicsContext.setFillColor(thumbBorderColor);
    graphicsContext.fillPath(path);

    if (style.states.contains(ControlStyle::State::Focused))
        Adwaita::paintFocus(graphicsContext, borderRect.rect(), toggleFocusOffset, focusColor(accentColor), Adwaita::PaintRounded::Yes);

    if (!isEnabled)
        graphicsContext.endTransparencyLayer();
}

} // namespace WebCore

#endif // USE(THEME_ADWAITA)
