/*
 * Copyright (C) 2023, 2026 Igalia S.L.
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

#if PLATFORM(GTK) || (PLATFORM(WPE) && ENABLE(WPE_PLATFORM))
#include "WebProcessMessages.h"
#include "WebProcessPool.h"
#include <WebCore/PlatformScreen.h>
#include <cmath>

namespace WebKit {
using namespace WebCore;

ScreenManager& ScreenManager::singleton()
{
    static NeverDestroyed<ScreenManager> manager;
    return manager;
}

RefPtr<Screen> ScreenManager::screen(PlatformScreen* platformScreen) const
{
    if (!platformScreen)
        return nullptr;

    auto index = m_screens.findIf([platformScreen](const auto& item) {
        return item->platformScreen() == platformScreen;
    });
    return index != notFound ? m_screens[index].ptr() : nullptr;
}

RefPtr<Screen> ScreenManager::screen(PlatformDisplayID displayID) const
{
    auto index = m_screens.findIf([displayID](const auto& item) {
        return item->id() == displayID;
    });
    return index != notFound ? m_screens[index].ptr() : nullptr;
}

void ScreenManager::addScreen(PlatformScreen* platformScreen)
{
    ASSERT(platformScreen);
    m_screens.append(Screen::create(GRefPtr<PlatformScreen> { platformScreen }));
}

void ScreenManager::removeScreen(PlatformScreen* platformScreen)
{
    ASSERT(platformScreen);
    m_screens.removeFirstMatching([platformScreen](const auto& item) {
        return item->platformScreen() == platformScreen;
    });
}

ScreenProperties ScreenManager::collectScreenProperties() const
{
    ScreenProperties properties;
    properties.primaryDisplayID = m_primaryDisplayID;

#if ENABLE(TOUCH_EVENTS) && PLATFORM(GTK)
    properties.screenHasTouchDevice = hasTouchDevice();
#endif

    for (const auto& screen : m_screens) {
        ScreenData data;
        data.screenRect = screen->rect();
        data.screenAvailableRect = screen->availableRect();
        data.screenSize = screen->physicalSize();
        data.screenDepth = screen->depth();
        data.screenDepthPerComponent = screen->depthPerComponent();
        static constexpr double millimetresPerInch = 25.4;
        double diagonalInPixels = std::hypot(data.screenRect.width(), data.screenRect.height());
        double diagonalInInches = std::hypot(data.screenSize.width(), data.screenSize.height()) / millimetresPerInch;
        data.dpi = diagonalInPixels / diagonalInInches;
        properties.screenDataMap.add(screen->id(), WTF::move(data));
    }

    // FIXME: don't use PlatformScreen from the UI process, better use ScreenManager directly.
    WebCore::PlatformScreen::updateSingletonProperties(ScreenProperties { properties });

    return properties;
}

void ScreenManager::propertiesDidChange()
{
    updatePrimaryDisplayID();

    auto properties = collectScreenProperties();
    for (auto& pool : WebProcessPool::allProcessPools())
        pool->sendToAllProcesses(Messages::WebProcess::SetScreenProperties(properties));
}

} // namespace WebKit

#endif // PLATFORM(GTK) || (PLATFORM(WPE) && ENABLE(WPE_PLATFORM))
