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
#include "DefaultsFile.h"

#include <glib.h>
#include <stdlib.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GSpanExtras.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/text/MakeString.h>

namespace WebKit {

static const char* defaultsFilePath()
{
    const char* path = g_getenv("WEBKIT_DEFAULTS_FILE");
    if (!path)
        return PKGLIBDIR "/defaults.conf";
    // Auxiliary processes may run elsewhere or sandboxed.
    return g_path_is_absolute(path) ? path : nullptr;
}

GUniquePtr<char> defaultsFileRealPath()
{
    const char* path = defaultsFilePath();
    if (!path || !g_file_test(path, G_FILE_TEST_IS_REGULAR))
        return nullptr;
    return GUniquePtr<char>(realpath(path, nullptr));
}

static GRefPtr<GKeyFile> loadDefaultsFile(bool reportErrors)
{
    // Only the UI process reports errors.
    const char* environmentPath = g_getenv("WEBKIT_DEFAULTS_FILE");
    const char* path = defaultsFilePath();
    if (!path) {
        // Disabled by an empty value, or relative.
        if (reportErrors && *environmentPath)
            g_warning("WEBKIT_DEFAULTS_FILE must be an absolute path, ignored");
        return nullptr;
    }

    GRefPtr<GKeyFile> keyFile = adoptGRef(g_key_file_new());
    GUniqueOutPtr<GError> error;
    if (!g_key_file_load_from_file(keyFile.get(), path, G_KEY_FILE_NONE, &error.outPtr())) {
        if (reportErrors && (environmentPath || !g_error_matches(error.get(), G_FILE_ERROR, G_FILE_ERROR_NOENT)))
            g_warning("Cannot read the WebKit defaults file %s: %s", path, error->message);
        return nullptr;
    }
    return keyFile;
}

static bool isLocalizedKey(const char* name)
{
    return g_strrstr(name, "[");
}

void applyDefaultsFileEnvironment()
{
    auto keyFile = loadDefaultsFile(false);
    if (!keyFile)
        return;
    auto names = gKeyFileGetKeys(keyFile.get(), "Environment"_s);
    if (!names)
        return;
    for (const char* name : names->span()) {
        if (isLocalizedKey(name))
            continue;
        // Raw values, without escape sequences.
        if (GUniquePtr<char> value { g_key_file_get_value(keyFile.get(), "Environment", name, nullptr) })
            g_setenv(name, value.get(), FALSE);
    }
}

static WebPreferencesStore::ValueMap::iterator findBoolPreference(WebPreferencesStore::ValueMap& defaults, const String& key)
{
    auto it = defaults.find(key);
    return it != defaults.end() && std::holds_alternative<bool>(it->value) ? it : defaults.end();
}

static bool isSetByPort(const String& key)
{
    // Set to explicit values, which override any default, by the WebPreferences constructor,
    // platformInitializeStore() and webkitWebViewCreatePageConfiguration().
    static constexpr ASCIILiteral keys[] = {
        "AcceleratedCompositingEnabled"_s,
        "AllowTestOnlyIPC"_s,
        "ForceCompositingMode"_s,
#if PLATFORM(GTK)
        "HardwareAccelerationEnabled"_s,
#endif
        "SiteIsolationEnabled"_s,
        "ThreadedScrollingEnabled"_s,
        "UsesSingleWebProcess"_s,
    };
    return std::ranges::any_of(keys, [&](auto port) {
        return key == port;
    });
}

static WebPreferencesStore::ValueMap& appliedFeatures()
{
    static NeverDestroyed<WebPreferencesStore::ValueMap> features;
    return features;
}

void applyDefaultsFileFeatures(WebPreferencesStore::ValueMap& defaults)
{
    // Auxiliary processes get the values from the UI process.
    if (isInAuxiliaryProcess())
        return;

    auto keyFile = loadDefaultsFile(true);
    if (!keyFile)
        return;

    auto groups = gKeyFileGetGroups(keyFile.get());
    for (const char* group : groups.span()) {
        if (g_strcmp0(group, "Environment") && g_strcmp0(group, "Features"))
            g_message("WebKit defaults file: unknown group %s, ignored", group);
    }

    auto names = gKeyFileGetKeys(keyFile.get(), "Features"_s);
    if (!names)
        return;

    for (const char* name : names->span()) {
        auto key = String::fromUTF8(name);
        if (key.isNull()) {
            g_message("WebKit defaults file: key is not valid UTF-8, ignored");
            continue;
        }
        // Accept both Foo and FooEnabled.
        auto it = findBoolPreference(defaults, key);
        if (it == defaults.end())
            it = findBoolPreference(defaults, makeString(key, "Enabled"_s));
        if (it == defaults.end()) {
            g_message("WebKit defaults file: %s is not a boolean preference, ignored", name);
            continue;
        }
        if (isSetByPort(it->key)) {
            g_message("WebKit defaults file: %s is set by the port, ignored", name);
            continue;
        }
        GUniqueOutPtr<GError> error;
        bool value = g_key_file_get_boolean(keyFile.get(), "Features", name, &error.outPtr());
        if (error) {
            g_message("WebKit defaults file: invalid value for %s, ignored", name);
            continue;
        }
        it->value = value;
        appliedFeatures().set(it->key, value);
    }
}

void addDefaultsFileOverrides(WebPreferencesStore& store)
{
    WebPreferencesStore::defaults(); // Fills appliedFeatures().
    for (auto& [key, value] : appliedFeatures())
        store.setOverrideDefaultsBoolValueForKey(key, std::get<bool>(value));
}

} // namespace WebKit
