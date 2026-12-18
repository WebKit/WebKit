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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ConfigFile.h"

#include <wtf/glib/GSpanExtras.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/UTF8CStringView.h>

namespace WebKit {

ConfigFile& ConfigFile::singleton()
{
    static NeverDestroyed<ConfigFile> configFile;
    return configFile;
}

ConfigFile::ConfigFile()
{
    auto disableConfigFile = UTF8CStringView::unsafeFromUTF8(g_getenv("WEBKIT_DISABLE_CONFIG_FILE"));
    if (disableConfigFile == "1"_s)
        return;

    Vector<const char*> directories { g_get_user_config_dir() };
    directories.append(span(g_get_system_config_dirs()));
    for (const char* directory : directories) {
        GUniquePtr<char> path(g_build_filename(directory, CONFIG_SUBDIR, "webkit.conf", nullptr));
        GRefPtr<GKeyFile> keyFile = adoptGRef(g_key_file_new());
        GUniqueOutPtr<GError> error;
        if (!g_key_file_load_from_file(keyFile.get(), path.get(), G_KEY_FILE_NONE, &error.outPtr())) {
            if (!g_error_matches(error.get(), G_FILE_ERROR, G_FILE_ERROR_NOENT) && !g_error_matches(error.get(), G_FILE_ERROR, G_FILE_ERROR_NOTDIR))
                g_warning("Cannot read %s: %s", path.get(), error->message);
            continue;
        }
        m_files.append(WTF::move(keyFile));
    }

    auto& defaults = WebPreferencesStore::defaults();
    forEachKey("Features"_s, [&](GKeyFile* keyFile, const char* identifier) {
        // WebKitFeature identifiers omit the Enabled suffix.
        auto feature = defaults.find(String::fromLatin1(identifier));
        if (feature == defaults.end())
            feature = defaults.find(makeString(String::fromLatin1(identifier), "Enabled"_s));

        if (feature == defaults.end() || !std::holds_alternative<bool>(feature->value)) {
            g_warning("Ignoring %s in webkit.conf: unknown feature", identifier);
            return;
        }

        GUniqueOutPtr<GError> error;
        bool value = g_key_file_get_boolean(keyFile, "Features", identifier, &error.outPtr());
        if (error) {
            g_warning("Ignoring %s in webkit.conf: %s", identifier, error->message);
            return;
        }

        m_features.add(feature->key, value);
    });
}

void ConfigFile::forEachKey(ASCIILiteral group, NOESCAPE const Function<void(GKeyFile*, const char* key)>& function) const
{
    for (auto& file : m_files) {
        // Both groups are optional.
        auto keys = gKeyFileGetKeys(file.get(), group);
        if (!keys)
            continue;

        for (const char* key : keys->span())
            function(file.get(), key);
    }
}

bool ConfigFile::defaultValue(const String& key) const
{
    auto feature = m_features.find(key);
    if (feature != m_features.end())
        return feature->value;
    return std::get<bool>(WebPreferencesStore::defaults().get(key));
}

void ConfigFile::addFeatures(WebPreferencesStore& store) const
{
    for (auto& [key, value] : m_features)
        store.setOverrideDefaultsBoolValueForKey(key, value);
}

GUniquePtr<char*> ConfigFile::environment() const
{
    if (m_files.isEmpty())
        return nullptr;

    char** environment = g_get_environ();
    forEachKey("Environment"_s, [&](GKeyFile* keyFile, const char* name) {
        GUniquePtr<char> value(g_key_file_get_value(keyFile, "Environment", name, nullptr));
        environment = g_environ_setenv(environment, name, value.get(), FALSE);
    });
    return GUniquePtr<char*>(environment);
}

} // namespace WebKit
