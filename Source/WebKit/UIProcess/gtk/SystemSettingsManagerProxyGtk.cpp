/*
 * Copyright (C) 2021 Purism SPC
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
#include "SystemSettingsManagerProxy.h"

#include <WebCore/PlatformScreen.h>
#include <WebCore/SystemSettings.h>
#include <WebCore/Theme.h>
#include <gtk/gtk.h>
#include <wtf/glib/GUniquePtr.h>

namespace WebKit {

RefPtr<StringImpl> SystemSettingsManagerProxy::themeName() const
{
    if (auto* themeNameEnv = g_getenv("GTK_THEME")) {
        RefPtr<StringImpl> name = StringImpl::fromUTF8(themeNameEnv);
        if (endsWithIgnoringASCIICase(name, "-dark"_s) || endsWith(name, ":dark"_s))
            return left(name, length(name) - 5);
        return name;
    }

    GUniqueOutPtr<char> themeNameSetting;
    g_object_get(m_settings, "gtk-theme-name", &themeNameSetting.outPtr(), nullptr);
    RefPtr<StringImpl> name = StringImpl::fromUTF8(themeNameSetting.get());
    if (endsWithIgnoringASCIICase(name, "-dark"_s))
        return left(name, length(name) - 5);
    return name;
}

bool SystemSettingsManagerProxy::darkMode() const
{
#if GTK_CHECK_VERSION(4, 20, 0)
    GtkInterfaceColorScheme gtkInterfaceColorScheme;
    g_object_get(m_settings, "gtk-interface-color-scheme", &gtkInterfaceColorScheme, nullptr);
    switch (gtkInterfaceColorScheme) {
    case GTK_INTERFACE_COLOR_SCHEME_UNSUPPORTED:
        return false;
    case GTK_INTERFACE_COLOR_SCHEME_DEFAULT:
        return false;
    case GTK_INTERFACE_COLOR_SCHEME_DARK:
        return true;
    case GTK_INTERFACE_COLOR_SCHEME_LIGHT:
        return false;
    }
    return false;
#else
    gboolean preferDarkTheme;
    g_object_get(m_settings, "gtk-application-prefer-dark-theme", &preferDarkTheme, nullptr);
    if (preferDarkTheme)
        return true;

    if (const char* themeNameEnv = g_getenv("GTK_THEME")) {
        RefPtr<StringImpl> themeNameEnvString = StringImpl::fromUTF8(themeNameEnv);
        return endsWith(themeNameEnvString, "-dark"_s) || endsWith(themeNameEnvString, "-Dark"_s) || endsWith(themeNameEnvString, ":dark"_s);
    }

    GUniqueOutPtr<char> themeName;
    g_object_get(m_settings, "gtk-theme-name", &themeName.outPtr(), nullptr);
    if (themeName) {
        RefPtr<StringImpl> themeNameString = StringImpl::fromUTF8(themeName.get());
        if (endsWith(themeNameString, "-dark"_s) || endsWith(themeNameString, "-Dark"_s))
            return true;
    }

    return false;
#endif
}

RefPtr<StringImpl> SystemSettingsManagerProxy::fontName() const
{
    GUniqueOutPtr<char> fontNameSetting;
    g_object_get(m_settings, "gtk-font-name", &fontNameSetting.outPtr(), nullptr);
    return StringImpl::fromUTF8(fontNameSetting.get());
}

int SystemSettingsManagerProxy::xftAntialias() const
{
    int antialiasSetting;
    g_object_get(m_settings, "gtk-xft-antialias", &antialiasSetting, nullptr);
    return antialiasSetting;
}

int SystemSettingsManagerProxy::xftHinting() const
{
    int hintingSetting;
    g_object_get(m_settings, "gtk-xft-hinting", &hintingSetting, nullptr);
    return hintingSetting;
}

RefPtr<StringImpl> SystemSettingsManagerProxy::xftHintStyle() const
{
    GUniqueOutPtr<char> hintStyleSetting;
    g_object_get(m_settings, "gtk-xft-hintstyle", &hintStyleSetting.outPtr(), nullptr);
    return StringImpl::fromUTF8(hintStyleSetting.get());
}

RefPtr<StringImpl> SystemSettingsManagerProxy::xftRGBA() const
{
    GUniqueOutPtr<char> rgbaSetting;
    g_object_get(m_settings, "gtk-xft-rgba", &rgbaSetting.outPtr(), nullptr);
    return StringImpl::fromUTF8(rgbaSetting.get());
}

int SystemSettingsManagerProxy::xftDPI() const
{
#if !USE(GTK4)
    // The code in this conditionally-compiled block is needed in order to
    // respect the GDK_DPI_SCALE setting that was present in GTK3 as an
    // additional font scaling factor.
    if (auto* display = gdk_display_get_default()) {
        if (auto* screen = gdk_display_get_default_screen(display))
            return gdk_screen_get_resolution(screen) * 1024;
    }
#endif
    int dpiSetting;
    g_object_get(m_settings, "gtk-xft-dpi", &dpiSetting, nullptr);
    return dpiSetting;
}

bool SystemSettingsManagerProxy::followFontSystemSettings() const
{
#if USE(GTK4)
#if GTK_CHECK_VERSION(4, 16, 0)
    GtkFontRendering fontRendering;
    g_object_get(m_settings, "gtk-font-rendering", &fontRendering, nullptr);
    return fontRendering == GTK_FONT_RENDERING_MANUAL;
#else
    return false;
#endif
#endif

    return true;
}

bool SystemSettingsManagerProxy::cursorBlink() const
{
    gboolean cursorBlinkSetting;
    g_object_get(m_settings, "gtk-cursor-blink", &cursorBlinkSetting, nullptr);
    return !!cursorBlinkSetting;
}

int SystemSettingsManagerProxy::cursorBlinkTime() const
{
    int cursorBlinkTimeSetting;
    g_object_get(m_settings, "gtk-cursor-blink-time", &cursorBlinkTimeSetting, nullptr);
    return cursorBlinkTimeSetting;
}

bool SystemSettingsManagerProxy::primaryButtonWarpsSlider() const
{
    gboolean buttonSetting;
    g_object_get(m_settings, "gtk-primary-button-warps-slider", &buttonSetting, nullptr);
    return !!buttonSetting;
}

bool SystemSettingsManagerProxy::overlayScrolling() const
{
    gboolean overlayScrollingSetting;
    g_object_get(m_settings, "gtk-overlay-scrolling", &overlayScrollingSetting, nullptr);
    return !!overlayScrollingSetting;
}

bool SystemSettingsManagerProxy::reducedMotion() const
{
#if GTK_CHECK_VERSION(4, 22, 0)
    GtkReducedMotion prefersReducedMotion;
    g_object_get(m_settings, "gtk-interface-reduced-motion", &prefersReducedMotion, nullptr);
    return prefersReducedMotion == GTK_REDUCED_MOTION_REDUCE;
#else
    gboolean enableAnimations;
    g_object_get(m_settings, "gtk-enable-animations", &enableAnimations, nullptr);
    return !enableAnimations;
#endif
}

WebCore::InterfaceContrastPreference SystemSettingsManagerProxy::interfaceContrast() const
{
#if GTK_CHECK_VERSION(4, 20, 0)
    GtkInterfaceContrast gtkInterfaceContrast;
    g_object_get(m_settings, "gtk-interface-contrast", &gtkInterfaceContrast, nullptr);
    switch (gtkInterfaceContrast) {
    case GTK_INTERFACE_CONTRAST_UNSUPPORTED:
    case GTK_INTERFACE_CONTRAST_NO_PREFERENCE:
        return WebCore::InterfaceContrastPreference::NoPreference;
    case GTK_INTERFACE_CONTRAST_MORE:
        return WebCore::InterfaceContrastPreference::MoreContrast;
    case GTK_INTERFACE_CONTRAST_LESS:
        return WebCore::InterfaceContrastPreference::LessContrast;
    }
    return WebCore::InterfaceContrastPreference::NoPreference;
#else
    auto name = themeName();
    if (equal(name, "HighContrast"_s) || equal(name, "HighContrastInverse"_s))
        return WebCore::InterfaceContrastPreference::MoreContrast;
    return WebCore::InterfaceContrastPreference::NoPreference;
#endif
}

void SystemSettingsManagerProxy::updateFontProperties(StringImpl* fontName, WebCore::SystemSettingsState& changedState)
{
    changedState.fontName = fontName;
    changedState.fontFamily = std::nullopt;
    changedState.fontSize = std::nullopt;
    changedState.fontWeight = std::nullopt;
    if (isEmpty(fontName))
        return;

    PangoFontDescription* pangoDescription = pango_font_description_from_string(makeUTF8CString(fontName).legacyCStringPointer());
    if (!pangoDescription)
        return;

    int size = pango_font_description_get_size(pangoDescription) / PANGO_SCALE;
    // If the size of the font is in points, we need to convert it to pixels.
    if (!pango_font_description_get_size_is_absolute(pangoDescription))
        size = size * (WebCore::fontDPI() / 72.0);
    changedState.fontFamily = StringImpl::create(byteCast<char8_t>(unsafeSpan(pango_font_description_get_family(pangoDescription))));
    changedState.fontSize = static_cast<float>(size);
    changedState.fontWeight = pango_font_description_get_weight(pangoDescription);
    pango_font_description_free(pangoDescription);
}

SystemSettingsManagerProxy::SystemSettingsManagerProxy()
    : m_settings(gtk_settings_get_default())
{
    auto settingsChangedCallback = +[](SystemSettingsManagerProxy* settingsManager) {
        settingsManager->settingsDidChange();
    };

    g_signal_connect_swapped(m_settings, "notify::gtk-theme-name", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-font-name", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-xft-antialias", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-xft-dpi", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-xft-hinting", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-xft-hintstyle", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-xft-rgba", G_CALLBACK(settingsChangedCallback), this);
#if GTK_CHECK_VERSION(4, 16, 0)
    g_signal_connect_swapped(m_settings, "notify::gtk-font-rendering", G_CALLBACK(settingsChangedCallback), this);
#endif
    g_signal_connect_swapped(m_settings, "notify::gtk-cursor-blink", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-cursor-blink-time", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-primary-button-warps-slider", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-overlay-scrolling", G_CALLBACK(settingsChangedCallback), this);
#if GTK_CHECK_VERSION(4, 20, 0)
    g_signal_connect_swapped(m_settings, "notify::gtk-interface-contrast", G_CALLBACK(settingsChangedCallback), this);
    g_signal_connect_swapped(m_settings, "notify::gtk-interface-color-scheme", G_CALLBACK(settingsChangedCallback), this);
#else
    g_signal_connect_swapped(m_settings, "notify::gtk-application-prefer-dark-theme", G_CALLBACK(settingsChangedCallback), this);
#endif
#if GTK_CHECK_VERSION(4, 22, 0)
    g_signal_connect_swapped(m_settings, "notify::gtk-interface-reduced-motion", G_CALLBACK(settingsChangedCallback), this);
#else
    g_signal_connect_swapped(m_settings, "notify::gtk-enable-animations", G_CALLBACK(settingsChangedCallback), this);
#endif

    settingsDidChange();
}

} // namespace WebKit

