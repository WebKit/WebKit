/*
 * Copyright (C) 2018-2021 Apple Inc. All rights reserved.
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

#pragma once

#include "Color.h"
#include "ExceptionOr.h"
#include "FloatRect.h"
#include "SVGAngleValue.h"
#include "SVGAnimationAdditiveValueFunction.h"
#include "SVGElement.h"
#include "SVGLengthContext.h"
#include "SVGLengthValue.h"
#include "SVGPathByteStream.h"
#include "SVGPropertyTraits.h"

namespace WebCore {

class SVGAnimationAngleFunction : public SVGAnimationAdditiveValueFunction<SVGAngleValue> {
public:
    using Base = SVGAnimationAdditiveValueFunction<SVGAngleValue>;
    using Base::Base;

    bool setFromAndToValues(SVGElement&, const String&, const String&) override
    {
        // Values will be set by SVGAnimatedAngleOrientAnimator.
        ASSERT_NOT_REACHED();
        return false;
    }

    void animate(SVGElement&, float progress, unsigned repeatCount, SVGAngleValue& animated)
    {
        float number = animated.value();
        number = Base::animate(progress, repeatCount, m_from.value(), m_to.value(), toAtEndOfDuration().value(), number);
        animated.setValue(number);
    }

private:
    friend class SVGAnimatedAngleOrientAnimator;

    void addFromAndToValues(SVGElement&) override
    {
        m_to.setValue(m_to.value() + m_from.value());
    }
};

class SVGAnimationColorFunction : public SVGAnimationAdditiveValueFunction<Color> {
public:
    using Base = SVGAnimationAdditiveValueFunction<Color>;
    using Base::Base;

    bool setFromAndToValues(SVGElement& targetElement, const String& from, const String& to) override
    {
        m_from = SVGPropertyTraits<Color>::fromString(targetElement, from);
        m_to = SVGPropertyTraits<Color>::fromString(targetElement, to);
        // Allow empty 'from' for to-animation mode.
        return (from.isEmpty() || m_from.isValid()) && m_to.isValid();
    }

    bool setToAtEndOfDurationValue(SVGElement& targetElement, const String& toAtEndOfDuration) override
    {
        m_toAtEndOfDuration = SVGPropertyTraits<Color>::fromString(targetElement, toAtEndOfDuration);
        return m_toAtEndOfDuration->isValid();
    }

    void animate(SVGElement&, float progress, unsigned repeatCount, Color& animated)
    {
        auto simpleAnimated = animated.toColorTypeLossy<SRGBA<float>>().resolved();
        auto simpleFrom = m_animationMode == AnimationMode::To ? simpleAnimated : m_from.toColorTypeLossy<SRGBA<float>>().resolved();
        auto simpleTo = m_to.toColorTypeLossy<SRGBA<float>>().resolved();
        auto simpleToAtEndOfDuration = toAtEndOfDuration().toColorTypeLossy<SRGBA<float>>().resolved();

        float red = Base::animate(progress, repeatCount, simpleFrom.red, simpleTo.red, simpleToAtEndOfDuration.red, simpleAnimated.red);
        float green = Base::animate(progress, repeatCount, simpleFrom.green, simpleTo.green, simpleToAtEndOfDuration.green, simpleAnimated.green);
        float blue = Base::animate(progress, repeatCount, simpleFrom.blue, simpleTo.blue, simpleToAtEndOfDuration.blue, simpleAnimated.blue);
        float alpha = Base::animate(progress, repeatCount, simpleFrom.alpha, simpleTo.alpha, simpleToAtEndOfDuration.alpha, simpleAnimated.alpha);

        animated = makeFromComponentsClamping<SRGBA<float>>(red, green, blue, alpha);
    }

    std::optional<float> calculateDistance(SVGElement&, const String& from, const String& to) const override;

private:
    void addFromAndToValues(SVGElement&) override
    {
        auto simpleFrom = m_from.toColorTypeLossy<SRGBA<uint8_t>>().resolved();
        auto simpleTo = m_to.toColorTypeLossy<SRGBA<uint8_t>>().resolved();

        // Ignores any alpha and sets alpha on result to 100% opaque.
        m_to = makeFromComponentsClamping<SRGBA<uint8_t>>(simpleTo.red + simpleFrom.red, simpleTo.green + simpleFrom.green, simpleTo.blue + simpleFrom.blue);
    }
};

class SVGAnimationIntegerFunction final : public SVGAnimationAdditiveValueFunction<int> {
    friend class SVGAnimatedIntegerPairAnimator;

public:
    using Base = SVGAnimationAdditiveValueFunction<int>;
    using Base::Base;

    bool setFromAndToValues(SVGElement& targetElement, const String& from, const String& to) override
    {
        m_from = SVGPropertyTraits<int>::fromString(targetElement, from);
        m_to = SVGPropertyTraits<int>::fromString(targetElement, to);
        return true;
    }

    bool setToAtEndOfDurationValue(SVGElement& targetElement, const String& toAtEndOfDuration) final
    {
        m_toAtEndOfDuration = SVGPropertyTraits<int>::fromString(targetElement, toAtEndOfDuration);
        return true;
    }

    void animate(SVGElement&, float progress, unsigned repeatCount, int& animated)
    {
        animated = static_cast<int>(roundf(Base::animate(progress, repeatCount, m_from, m_to, toAtEndOfDuration(), animated)));
    }

    std::optional<float> calculateDistance(SVGElement&, const String&, const String&) const final;

private:
    void addFromAndToValues(SVGElement&) final
    {
        m_to += m_from;
    }
};

class SVGAnimationLengthFunction : public SVGAnimationAdditiveValueFunction<SVGLengthValue> {
    using Base = SVGAnimationAdditiveValueFunction<SVGLengthValue>;

public:
    SVGAnimationLengthFunction(AnimationMode animationMode, CalcMode calcMode, bool isAccumulated, bool isAdditive, SVGLengthMode lengthMode)
        : Base(animationMode, calcMode, isAccumulated, isAdditive)
        , m_lengthMode(lengthMode)
    {
    }

    bool setFromAndToValues(SVGElement&, const String& from, const String& to) override
    {
        // Allow empty 'from' for to-animation mode, where the start value is derived at runtime.
        if (!from.isEmpty() && m_from.setValueAsString(from, m_lengthMode).hasException())
            return false;
        return !m_to.setValueAsString(to, m_lengthMode).hasException();
    }

    bool setToAtEndOfDurationValue(SVGElement&, const String& toAtEndOfDuration) override
    {
        SVGLengthValue value(m_lengthMode);
        if (value.setValueAsString(toAtEndOfDuration).hasException())
            return false;
        m_toAtEndOfDuration = WTF::move(value);
        return true;
    }

    void animate(SVGElement& targetElement, float progress, unsigned repeatCount, SVGLengthValue& animated)
    {
        SVGLengthContext lengthContext(&targetElement);
        SVGLengthType lengthType = progress < 0.5 ? m_from.lengthType() : m_to.lengthType();

        float from = (m_animationMode == AnimationMode::To ? animated : m_from).value(lengthContext);
        float to = m_to.value(lengthContext);
        float toAtEndOfDuration = this->toAtEndOfDuration().value(lengthContext);
        float value = animated.value(lengthContext);

        value = Base::animate(progress, repeatCount, from, to, toAtEndOfDuration, value);
        animated = { lengthContext, value, lengthType, m_lengthMode };
    }

    std::optional<float> calculateDistance(SVGElement& targetElement, const String& from, const String& to) const override
    {
        SVGLengthContext lengthContext(&targetElement);
        auto fromLength = SVGLengthValue(m_lengthMode, from);
        auto toLength = SVGLengthValue(m_lengthMode, to);
        return std::abs(toLength.value(lengthContext) - fromLength.value(lengthContext));
    }

private:
    void addFromAndToValues(SVGElement& targetElement) override
    {
        SVGLengthContext lengthContext(&targetElement);
        m_to.setValue(lengthContext, m_to.value(lengthContext) + m_from.value(lengthContext));
    }

    SVGLengthMode m_lengthMode;
};

class SVGAnimationNumberFunction : public SVGAnimationAdditiveValueFunction<float> {
    friend class SVGAnimatedNumberPairAnimator;

public:
    using Base = SVGAnimationAdditiveValueFunction<float>;
    using Base::Base;

    bool setFromAndToValues(SVGElement&, const String& from, const String& to) override
    {
        // In to-animation mode 'from' is empty; the start value is resolved at runtime.
        auto fromNumber = !from.isEmpty() ? SVGPropertyTraits<float>::parse(from) : std::optional<float>(0);
        auto toNumber = SVGPropertyTraits<float>::parse(to);
        if (!fromNumber || !toNumber)
            return false;
        m_from = *fromNumber;
        m_to = *toNumber;
        return true;
    }

    bool setToAtEndOfDurationValue(SVGElement&, const String& toAtEndOfDuration) override
    {
        auto toAtEndOfDurationNumber = SVGPropertyTraits<float>::parse(toAtEndOfDuration);
        if (!toAtEndOfDurationNumber)
            return false;
        m_toAtEndOfDuration = *toAtEndOfDurationNumber;
        return true;
    }

    void animate(SVGElement&, float progress, unsigned repeatCount, float& animated)
    {
        float from = m_animationMode == AnimationMode::To ? animated : m_from;
        animated = Base::animate(progress, repeatCount, from, m_to, toAtEndOfDuration(), animated);
    }

    std::optional<float> calculateDistance(SVGElement&, const String& from, const String& to) const override
    {
        return std::abs(parseNumber(to).value_or(0) - parseNumber(from).value_or(0));
    }

private:
    void addFromAndToValues(SVGElement&) override
    {
        m_to += m_from;
    }
};

class SVGAnimationPathFunction : public SVGAnimationAdditiveValueFunction<SVGPathByteStream> {
public:
    using Base = SVGAnimationAdditiveValueFunction<SVGPathByteStream>;
    using Base::Base;

    bool setFromAndToValues(SVGElement&, const String& from, const String& to) override
    {
        // An empty string is a legal (empty) path, so it is accepted; only a malformed
        // path yields std::nullopt and rejects the animation.
        auto fromStream = SVGPathByteStream::create(from);
        auto toStream = SVGPathByteStream::create(to);
        if (!fromStream || !toStream)
            return false;
        m_from = WTF::move(*fromStream);
        m_to = WTF::move(*toStream);
        if (m_isAdditive && m_animationMode != AnimationMode::By && m_animationMode != AnimationMode::To
            && (m_from.isEmpty() != m_to.isEmpty() || !canBlendSVGPathByteStreams(m_from, m_to)))
            return false;
        return true;
    }

    bool setFromAndByValues(SVGElement& targetElement, const String& from, const String& by) override
    {
        if (!setFromAndToValues(targetElement, from, by))
            return false;

        if (m_animationMode == AnimationMode::By)
            return true;
        if (m_from.isEmpty() || m_to.isEmpty())
            return false;
        return addToSVGPathByteStream(m_to, m_from);
    }

    bool setToAtEndOfDurationValue(SVGElement&, const String& toAtEndOfDuration) override
    {
        auto toAtEndOfDurationStream = SVGPathByteStream::create(toAtEndOfDuration);
        if (!toAtEndOfDurationStream)
            return false;
        m_toAtEndOfDuration = WTF::move(*toAtEndOfDurationStream);
        return true;
    }

    void animate(SVGElement&, float progress, unsigned repeatCount, SVGPathByteStream& animated)
    {
        const SVGPathByteStream& from = m_animationMode == AnimationMode::To ? animated : m_from;
        SVGPathByteStream result;
        if ((m_animationMode != AnimationMode::By && from.isEmpty() != m_to.isEmpty())
            || !buildAnimatedSVGPathByteStream(from, m_to, result, progress))
            result = progress < 0.5 ? from : m_to;

        // Handle additive='sum'.
        if (m_isAdditive && m_animationMode != AnimationMode::To) {
            if (result.isEmpty() != animated.isEmpty() || !addToSVGPathByteStream(result, animated))
                return;
        }

        // Handle accumulate='sum'.
        if (m_isAccumulated && repeatCount) {
            auto toAtEnd = toAtEndOfDuration();
            if (result.isEmpty() != toAtEnd.isEmpty() || !addToSVGPathByteStream(result, toAtEnd, repeatCount))
                return;
        }
        animated = WTF::move(result);
    }
};

class SVGAnimationRectFunction : public SVGAnimationAdditiveValueFunction<FloatRect> {
public:
    using Base = SVGAnimationAdditiveValueFunction<FloatRect>;
    using Base::Base;

    bool setFromAndToValues(SVGElement&, const String& from, const String& to) override
    {
        // In to-animation mode 'from' is empty; the start value is resolved at runtime.
        auto fromRect = !from.isEmpty() ? parseRect(from) : std::optional<FloatRect>(FloatRect { });
        auto toRect = parseRect(to);
        if (!fromRect || !toRect)
            return false;
        m_from = *fromRect;
        m_to = *toRect;
        return true;
    }

    bool setToAtEndOfDurationValue(SVGElement&, const String& toAtEndOfDuration) override
    {
        auto toAtEndOfDurationRect = parseRect(toAtEndOfDuration);
        if (!toAtEndOfDurationRect)
            return false;
        m_toAtEndOfDuration = *toAtEndOfDurationRect;
        return true;
    }

    void animate(SVGElement&, float progress, unsigned repeatCount, FloatRect& animated)
    {
        FloatRect from = m_animationMode == AnimationMode::To ? animated : m_from;
        
        float x = Base::animate(progress, repeatCount, from.x(), m_to.x(), toAtEndOfDuration().x(), animated.x());
        float y = Base::animate(progress, repeatCount, from.y(), m_to.y(), toAtEndOfDuration().y(), animated.y());
        float width = Base::animate(progress, repeatCount, from.width(), m_to.width(), toAtEndOfDuration().width(), animated.width());
        float height = Base::animate(progress, repeatCount, from.height(), m_to.height(), toAtEndOfDuration().height(), animated.height());
        
        animated = { x, y, width, height };
    }

private:
    void addFromAndToValues(SVGElement&) override
    {
        m_to += m_from;
    }
};

} // namespace WebCore
