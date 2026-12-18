/*
 * Copyright (C) 2024 Igalia S.L.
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
#include "ScreenManager.h"

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
#include "WPEUtilities.h"
#include <WebCore/AnimationFrameRate.h>
#include <wpe/wpe-platform.h>

namespace WebKit {
using namespace WebCore;

Screen::Screen(GRefPtr<PlatformScreen>&& platformScreen)
    : m_screen(WTF::move(platformScreen))
    , m_id(wpe_screen_get_id(m_screen.get()))
{
}

Screen::~Screen() = default;

FloatRect Screen::rect() const
{
    return FloatRect(wpe_screen_get_x(m_screen.get()), wpe_screen_get_y(m_screen.get()), wpe_screen_get_width(m_screen.get()), wpe_screen_get_height(m_screen.get()));
}

FloatRect Screen::availableRect() const
{
    return rect();
}

IntSize Screen::physicalSize() const
{
    return { wpe_screen_get_physical_width(m_screen.get()), wpe_screen_get_physical_height(m_screen.get()) };
}

int Screen::depth() const
{
    return 24;
}

int Screen::depthPerComponent() const
{
    return 8;
}

unsigned Screen::refreshRate() const
{
    // wpe_screen_get_refresh_rate() returns -1 when the rate is unknown.
    if (auto rate = wpe_screen_get_refresh_rate(m_screen.get()) / 1000; rate > 0)
        return rate;
    return WebCore::FullSpeedFramesPerSecond;
}

ScreenManager::ScreenManager()
{
    ASSERT(WKWPE::isUsingWPEPlatformAPI());
    auto* display = wpe_display_get_primary();
    ASSERT(display);
    auto screensCount = wpe_display_get_n_screens(display);
    for (unsigned i = 0; i < screensCount; ++i) {
        if (auto* platformScreen = wpe_display_get_screen(display, i))
            addScreen(platformScreen);
    }

    g_signal_connect(display, "screen-added", G_CALLBACK(+[](WPEDisplay*, WPEScreen* platformScreen, ScreenManager* manager) {
        manager->addScreen(platformScreen);
        manager->propertiesDidChange();
    }), this);
    g_signal_connect(display, "screen-removed", G_CALLBACK(+[](WPEDisplay*, WPEScreen* platformScreen, ScreenManager* manager) {
        manager->removeScreen(platformScreen);
        manager->propertiesDidChange();
    }), this);

    updatePrimaryDisplayID();
}

void ScreenManager::updatePrimaryDisplayID()
{
    // Assume the first screen is the primary one.
    auto* display = wpe_display_get_primary();
    ASSERT(display);
    auto screensCount = wpe_display_get_n_screens(display);
    auto* platformScreen = screensCount ? wpe_display_get_screen(display, 0) : nullptr;
    RefPtr screen = platformScreen ? this->screen(platformScreen) : nullptr;
    m_primaryDisplayID = screen ? screen->id() : 0;
}

} // namespace WebKit

#endif // PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
