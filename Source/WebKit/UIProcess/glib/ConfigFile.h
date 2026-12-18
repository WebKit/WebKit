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

#pragma once

#include "WebPreferencesStore.h"
#include <wtf/Function.h>
#include <wtf/HashMap.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GUniquePtr.h>

namespace WebKit {

// Reads webkit.conf from a versioned directory, such as wpe-webkit-2.0, in $XDG_CONFIG_HOME
// and then in each of $XDG_CONFIG_DIRS. The first file that sets a key wins. Setting
// WEBKIT_DISABLE_CONFIG_FILE=1 ignores all of them.
class ConfigFile {
    WTF_MAKE_NONCOPYABLE(ConfigFile);
public:
    static ConfigFile& singleton();

    // The value from the [Features] group, or else the default of WebKit.
    bool defaultValue(const String& key) const;

    // Adds the configured features to a store, so that they reach the web process.
    void addFeatures(WebPreferencesStore&) const;

    // Environment for auxiliary processes: the current one, plus [Environment] variables not set in it.
    // Null when there is no webkit.conf, then they inherit the current one.
    GUniquePtr<char*> environment() const;

private:
    friend NeverDestroyed<ConfigFile>;
    ConfigFile();

    void forEachKey(ASCIILiteral group, NOESCAPE const Function<void(GKeyFile*, const char* key)>&) const;

    // The most important file comes first.
    Vector<GRefPtr<GKeyFile>> m_files;
    HashMap<String, bool> m_features;
};

} // namespace WebKit
