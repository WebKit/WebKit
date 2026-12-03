/*
 * Copyright (C) 2023, 2024, 2026 Igalia S.L.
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

#if PLATFORM(GTK) || (PLATFORM(WPE) && ENABLE(WPE_PLATFORM))
#include <WebCore/FloatRect.h>
#include <WebCore/IntSize.h>
#include <WebCore/ScreenProperties.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/text/UTF8CStringView.h>

#if PLATFORM(GTK)
typedef struct _GdkMonitor GdkMonitor;
#elif PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
typedef struct _WPEScreen WPEScreen;
#endif

namespace WebKit {

#if PLATFORM(GTK)
using PlatformScreen = GdkMonitor;
#elif PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
using PlatformScreen = WPEScreen;
#endif

using PlatformDisplayID = uint32_t;

class Screen final : public RefCounted<Screen> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(Screen);
public:
    static Ref<Screen> create(GRefPtr<PlatformScreen>&& screen)
    {
        return adoptRef(*new Screen(WTF::move(screen)));
    }
    ~Screen();

    PlatformScreen* platformScreen() const { return m_screen.get(); }

    PlatformDisplayID id() const { return m_id; }
    WebCore::FloatRect rect() const;
    WebCore::FloatRect availableRect() const;
    WebCore::IntSize physicalSize() const;
    int depth() const;
    int depthPerComponent() const;
    unsigned refreshRate() const;

#if PLATFORM(GTK)
    UTF8CStringView connector() const;
#endif

private:
    explicit Screen(GRefPtr<PlatformScreen>&&);

    GRefPtr<PlatformScreen> m_screen;
    PlatformDisplayID m_id;
#if PLATFORM(GTK) && !USE(GTK4)
    mutable GUniquePtr<char> m_connector;
#endif
};

class ScreenManager {
    WTF_MAKE_NONCOPYABLE(ScreenManager);
    friend NeverDestroyed<ScreenManager>;
public:
    static ScreenManager& singleton();

    RefPtr<Screen> screen(PlatformScreen*) const;
    RefPtr<Screen> screen(PlatformDisplayID) const;
    PlatformDisplayID primaryDisplayID() const { return m_primaryDisplayID; }

    WebCore::ScreenProperties collectScreenProperties() const;

private:
    ScreenManager();

    void addScreen(PlatformScreen*);
    void removeScreen(PlatformScreen*);
    void updatePrimaryDisplayID();
    void propertiesDidChange();

#if ENABLE(TOUCH_EVENTS) && PLATFORM(GTK)
    static bool hasTouchDevice();
#endif

    Vector<Ref<Screen>, 1> m_screens;
    PlatformDisplayID m_primaryDisplayID { 0 };
};

} // namespace WebKit

#endif // PLATFORM(GTK) || (PLATFORM(WPE) && ENABLE(WPE_PLATFORM))
