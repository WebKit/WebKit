/*
 * Copyright (C) 2017 Igalia S.L.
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
#include "MIMETypeRegistry.h"

#include <wtf/text/MakeString.h>

#define XDG_PREFIX _wk_xdg
#include "xdgmime.h"

#define MAX_EXTENSION_COUNT 10
namespace WebCore {

RefPtr<StringImpl> MIMETypeRegistry::mimeTypeForExtension(StringView string)
{
    if (string.isEmpty())
        return nullptr;

    // Build any filename with the given extension.
    auto filename = makeString("a."_s, string);
    if (const char* mimeType = xdg_mime_get_mime_type_from_file_name(makeUTF8CString(filename).legacyCStringPointer())) {
        if (mimeType != XDG_MIME_TYPE_UNKNOWN)
            return StringImpl::fromUTF8(mimeType);
    }

    return nullptr;
}

bool MIMETypeRegistry::isApplicationPluginMIMEType(StringImpl*)
{
    return false;
}

RefPtr<StringImpl> MIMETypeRegistry::preferredExtensionForMIMEType(StringImpl* mimeType)
{
    if (isEmpty(mimeType))
        return nullptr;

    if (startsWith(mimeType, "text/plain"_s))
        return nullptr;

    RefPtr<StringImpl> returnValue;
    char* extension;
    if (xdg_mime_get_simple_globs(makeUTF8CString(mimeType).legacyCStringPointer(), &extension, 1)) {
        auto view = std::string_view(extension);
        if (view[0] == '.' && view.size() > 1)
            returnValue = StringImpl::fromUTF8(view.substr(1).data());
        free(extension);
    }
    return returnValue;
}

Vector<RefPtr<StringImpl>> MIMETypeRegistry::extensionsForMIMEType(StringImpl* mimeType)
{
    if (isEmpty(mimeType))
        return { };

    Vector<RefPtr<StringImpl>> returnValue;
    std::array<char*, MAX_EXTENSION_COUNT> extensions;
    int n = xdg_mime_get_simple_globs(makeUTF8CString(mimeType).legacyCStringPointer(), extensions.data(), MAX_EXTENSION_COUNT);
    for (int i = 0; i < n; ++i) {
        returnValue.append(StringImpl::fromUTF8(extensions[i]));
        free(extensions[i]);
    }
    return returnValue;
}

}
