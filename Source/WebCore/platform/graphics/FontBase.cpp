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

#include "config.h"
#include "FontBase.h"

#include "FontCache.h"
#include <atomic>
#include <wtf/MainThread.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(MATHML)
#include "OpenTypeMathData.h"
#endif

#if ENABLE(OPENTYPE_VERTICAL)
#include "OpenTypeVerticalData.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(FontMetrics);

FontBase::FontBase(const FontPlatformData& platformData, Origin origin, IsInterstitial interstitial, Visibility visibility, IsOrientationFallback orientationFallback, IsSmallCapsFace smallCapsFace, std::optional<RenderingResourceIdentifier> renderingResourceIdentifier)
    : m_platformData(platformData)
    , m_attributes({ renderingResourceIdentifier, origin, interstitial, visibility, orientationFallback, smallCapsFace })
{
}

FontBase::FontBase() = default;

FontBase::~FontBase()
{
    // For performance, m_fontMetrics is stored inline rather than heap-allocated, since fontMetrics() is hot. As a result, it is
    // not destroyed through WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR's operator delete, so check for dangling CheckedPtrs here instead.
    RELEASE_ASSERT(!m_fontMetrics.checkedPtrCount());
    m_fontMetrics.setDidBeginCheckedPtrDeletion();
}

void FontBase::platformVerticalDataInit()
{
#if ENABLE(OPENTYPE_VERTICAL)
    if (m_platformData.orientation() == FontOrientation::Vertical && !isTextOrientationFallback()) {
        m_verticalData = FontCache::forCurrentThread().verticalData(m_platformData);
        m_hasVerticalGlyphs = m_verticalData.get() && m_verticalData->hasVerticalMetrics();
    }
#endif
}

void FontBase::applyFontMetricsOverrides()
{
    if (m_platformData.metricsOverrides().ascentOverride.isNormal()
        && m_platformData.metricsOverrides().descentOverride.isNormal()
        && m_platformData.metricsOverrides().lineGapOverride.isNormal())
        return;

    if (!m_platformData.metricsOverrides().ascentOverride.isNormal())
        m_fontMetrics.setAscent(*m_platformData.metricsOverrides().ascentOverride.value * platformData().size());

    if (!m_platformData.metricsOverrides().descentOverride.isNormal())
        m_fontMetrics.setDescent(*m_platformData.metricsOverrides().descentOverride.value * platformData().size());

    if (!m_platformData.metricsOverrides().lineGapOverride.isNormal())
        m_fontMetrics.setLineGap(*m_platformData.metricsOverrides().lineGapOverride.value * platformData().size());

    m_fontMetrics.setLineSpacing(lroundf(m_fontMetrics.ascent()) + lroundf(m_fontMetrics.descent()) + lroundf(m_fontMetrics.lineGap()));
}

static std::atomic<bool> disableFontSubpixelAntialiasingForTesting = false;

void FontBase::setDisableFontSubpixelAntialiasingForTesting(bool disable)
{
    ASSERT(isMainThread());
    disableFontSubpixelAntialiasingForTesting = disable;
}

bool FontBase::shouldDisableFontSubpixelAntialiasingForTesting()
{
    return disableFontSubpixelAntialiasingForTesting;
}

#if ENABLE(MATHML)
const OpenTypeMathData* FontBase::mathData() const
{
    if (isInterstitial())
        return nullptr;
    if (!m_mathData) {
        Ref mathData = OpenTypeMathData::create(m_platformData);
        if (mathData->hasMathData())
            lazyInitialize(m_mathData, WTF::move(mathData));
    }
    return m_mathData.get();
}
#endif

RenderingResourceIdentifier FontInternalAttributes::ensureRenderingResourceIdentifier() const
{
    if (!renderingResourceIdentifier)
        renderingResourceIdentifier = RenderingResourceIdentifier::generate();
    return *renderingResourceIdentifier;
}

RenderingResourceIdentifier FontBase::renderingResourceIdentifier() const
{
    return m_attributes.ensureRenderingResourceIdentifier();
}

} // namespace WebCore
