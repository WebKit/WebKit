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

#pragma once

#include "WebPreferencesStore.h"
#include <wtf/glib/GUniquePtr.h>

namespace WebKit {

// System defaults from PKGLIBDIR/defaults.conf or $WEBKIT_DEFAULTS_FILE. An empty value disables them.
//
// UI process:
//   WebPreferencesStore::defaults()
//     applyDefaultsFileFeatures()        [Features] change the default values
//   WebPreferences::platformInitializeStore()
//     addDefaultsFileOverrides()         copies them into the store sent over IPC
//
// Auxiliary process:
//   AuxiliaryProcessMainCommon()
//     applyDefaultsFileEnvironment()     [Environment] sets variables for this process

// The real path of the file, for sandboxes. Null unless it is a regular file.
GUniquePtr<char> defaultsFileRealPath();

// Sets each [Environment] variable, unless the environment already has it. Auxiliary processes only, before threads start.
void applyDefaultsFileEnvironment();

// Applies [Features] to the defaults, except preferences the port always sets. UI process only.
void applyDefaultsFileFeatures(WebPreferencesStore::ValueMap& defaults);

// Passes the applied [Features] to the auxiliary processes, which do not read them.
void addDefaultsFileOverrides(WebPreferencesStore&);

} // namespace WebKit
