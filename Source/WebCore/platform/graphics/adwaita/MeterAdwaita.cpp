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
#include "MeterAdwaita.h"

#if USE(THEME_ADWAITA)

#include "GraphicsContextStateSaver.h"

namespace WebCore {
using namespace WebCore::Adwaita;

MeterAdwaita::MeterAdwaita(ControlPart& part, ControlFactoryAdwaita& controlFactory)
    : ControlAdwaita(part, controlFactory)
{
}

static SRGBA<uint8_t> meterValueColor(MeterPart::GaugeRegion gaugeRegion, bool useDarkAppearance)
{
    switch (gaugeRegion) {
    case MeterPart::GaugeRegion::Optimum:
        return useDarkAppearance ? meterOptimumColorDark : meterOptimumColorLight;
    case MeterPart::GaugeRegion::Suboptimal:
        return useDarkAppearance ? meterSuboptimalColorDark : meterSuboptimalColorLight;
    case MeterPart::GaugeRegion::EvenLessGood:
        return useDarkAppearance ? meterEvenLessGoodColorDark : meterEvenLessGoodColorLight;
    }
    ASSERT_NOT_REACHED();
    return meterOptimumColorLight;
}

static float meterValueRatio(const MeterPart& meterPart)
{
    if (meterPart.maximum() <= meterPart.minimum())
        return 0;
    return (meterPart.value() - meterPart.minimum()) / (meterPart.maximum() - meterPart.minimum());
}

void MeterAdwaita::draw(GraphicsContext& graphicsContext, const FloatRoundedRect& borderRect, float /*deviceScaleFactor*/, const ControlStyle& style)
{
    GraphicsContextStateSaver stateSaver(graphicsContext);

    Ref meterPart = owningMeterPart();
    bool useDarkAppearance = style.states.contains(ControlStyle::State::DarkAppearance);

    FloatRect fieldRect = borderRect.rect();
    FloatSize corner(meterCornerRadius, meterCornerRadius);
    Path path;

    path.addRoundedRect(fieldRect, corner);
    graphicsContext.setFillRule(WindRule::NonZero);
    graphicsContext.setFillColor(useDarkAppearance ? meterBackgroundColorDark : meterBackgroundColorLight);
    graphicsContext.fillPath(path);

    float ratio = meterValueRatio(meterPart);
    if (!ratio)
        return;

    bool isInlineFlipped = style.states.contains(ControlStyle::State::InlineFlippedWritingMode);
    if (style.states.contains(ControlStyle::State::VerticalWritingMode)) {
        float valueSize = fieldRect.height() * ratio;
        if (isInlineFlipped)
            fieldRect.move(0, fieldRect.height() - valueSize);
        fieldRect.setHeight(valueSize);
    } else {
        float valueSize = fieldRect.width() * ratio;
        if (isInlineFlipped)
            fieldRect.move(fieldRect.width() - valueSize, 0);
        fieldRect.setWidth(valueSize);
    }

    path.clear();
    path.addRoundedRect(fieldRect, corner);
    graphicsContext.setFillColor(meterValueColor(meterPart->gaugeRegion(), useDarkAppearance));
    graphicsContext.fillPath(path);
}

} // namespace WebCore

#endif // USE(THEME_ADWAITA)
