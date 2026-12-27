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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 * PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "WPEDisplayTesting.h"

#if ENABLE(WPE_PLATFORM_HEADLESS)

#include <wpe/headless/wpe-headless.h>
#include <wpe/wpe-platform.h>
#include <wtf/glib/WTFGType.h>

static constexpr int screenWidth = 1920;
static constexpr int screenHeight = 1080;
static constexpr int screenDPI = 96;

static constexpr int pixelsToMillimeters(int pixels)
{
    constexpr double millimetersPerInch = 25.4;
    return static_cast<int>(pixels * millimetersPerInch / screenDPI + 0.5);
}

#define WPE_TYPE_SCREEN_TESTING (wpe_screen_testing_get_type())
G_DECLARE_FINAL_TYPE(WPEScreenTesting, wpe_screen_testing, WPE, SCREEN_TESTING, WPEScreen)

struct _WPEScreenTestingPrivate {
};
WEBKIT_DEFINE_FINAL_TYPE(WPEScreenTesting, wpe_screen_testing, WPE_TYPE_SCREEN, WPEScreen)

static void wpe_screen_testing_class_init(WPEScreenTestingClass*)
{
}

#define WPE_TYPE_DISPLAY_TESTING (wpe_display_testing_get_type())
G_DECLARE_FINAL_TYPE(WPEDisplayTesting, wpe_display_testing, WPE, DISPLAY_TESTING, WPEDisplayHeadless)

struct _WPEDisplayTestingPrivate {
    GRefPtr<WPEScreen> screen;
};
WEBKIT_DEFINE_FINAL_TYPE(WPEDisplayTesting, wpe_display_testing, WPE_TYPE_DISPLAY_HEADLESS, WPEDisplayHeadless)

static void wpeDisplayTestingConstructed(GObject* object)
{
    G_OBJECT_CLASS(wpe_display_testing_parent_class)->constructed(object);

    WPE_DISPLAY_TESTING(object)->priv->screen = adoptGRef(WPE_SCREEN(g_object_new(WPE_TYPE_SCREEN_TESTING, "id", 1, "x", 0, "y", 0,
        "width", screenWidth, "height", screenHeight, "physical-width", pixelsToMillimeters(screenWidth), "physical-height", pixelsToMillimeters(screenHeight), nullptr)));

    wpe_display_set_available_input_devices(WPE_DISPLAY(object), static_cast<WPEAvailableInputDevices>(WPE_AVAILABLE_INPUT_DEVICE_MOUSE | WPE_AVAILABLE_INPUT_DEVICE_KEYBOARD));
}

static guint wpeDisplayTestingGetNScreens(WPEDisplay*)
{
    return 1;
}

static WPEScreen* wpeDisplayTestingGetScreen(WPEDisplay* display, guint index)
{
    return index ? nullptr : WPE_DISPLAY_TESTING(display)->priv->screen.get();
}

static void wpe_display_testing_class_init(WPEDisplayTestingClass* displayTestingClass)
{
    G_OBJECT_CLASS(displayTestingClass)->constructed = wpeDisplayTestingConstructed;

    WPEDisplayClass* displayClass = WPE_DISPLAY_CLASS(displayTestingClass);
    displayClass->get_n_screens = wpeDisplayTestingGetNScreens;
    displayClass->get_screen = wpeDisplayTestingGetScreen;
}

namespace WTR {

GRefPtr<WPEDisplay> createTestingDisplay()
{
    return adoptGRef(WPE_DISPLAY(g_object_new(WPE_TYPE_DISPLAY_TESTING, nullptr)));
}

} // namespace WTR

#endif // ENABLE(WPE_PLATFORM_HEADLESS)
