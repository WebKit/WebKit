/*
 * Copyright (C) 2018 Igalia S.L.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "MIMETypeRegistry.h"
#include "ResourceLoader.h"

#include "HTTPParsers.h"
#include "ResourceError.h"
#include "SharedBuffer.h"
#include <gio/gio.h>
#include <optional>
#include <wtf/SortedArrayMap.h>
#include <wtf/glib/GLibExtras.h>
#include <wtf/glib/GMallocString.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/glib/RunLoopSourcePriority.h>
#include <wtf/text/ASCIILiteral.h>
#include <wtf/text/StringView.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

static std::optional<RefPtr<StringImpl>> contentTypeLookUpForKnownResource(const char* filename)
{
    StringView fileName = StringView::fromLatin1(filename);
    StringView extension;
    size_t dotIndex = fileName.reverseFind('.');

    if (dotIndex != notFound && dotIndex < (fileName.length() - 1))
        extension = fileName.substring(dotIndex);

    static constexpr SortedArrayMap mappings { WTF::toArray<std::pair<ComparableLettersLiteral, ASCIILiteral>>({
        { ".css"_s, "text/css"_s },
        { ".gif"_s, "image/gif"_s },
        { ".html"_s, "text/html"_s },
        { ".js"_s, "text/javascript"_s },
        { ".json"_s, "application/json"_s },
        { ".mjs"_s, "text/javascript"_s },
        { ".pfb"_s, "application/x-font-type1"_s },
        { ".svg"_s, "image/svg+xml"_s },
        { ".ttf"_s, "font/ttf"_s },
    }) };
    if (const auto contentType = mappings.tryGet(extension))
        return *contentType;

    return std::nullopt;
}

void ResourceLoader::loadGResource()
{
    RefPtr<ResourceLoader> protectedThis(this);
    GRefPtr<GTask> task = adoptGRef(g_task_new(nullptr, nullptr, [](GObject*, GAsyncResult* result, gpointer userData) {
        RefPtr<ResourceLoader> loader = adoptRef(static_cast<ResourceLoader*>(userData));
        if (loader->reachedTerminalState())
            return;

        auto* task = G_TASK(result);
        URL url({ }, StringImpl::fromUTF8(static_cast<const char*>(g_task_get_task_data(task))));

        GUniqueOutPtr<GError> error;
        GRefPtr<GBytes> bytes = adoptGRef(static_cast<GBytes*>(g_task_propagate_pointer(task, &error.outPtr())));
        if (!bytes) {
            loader->didFail(ResourceError(StringImpl::fromLatin1(g_quark_to_string(error->domain)), error->code, url, StringImpl::fromUTF8(error->message)));
            return;
        }

        if (loader->wasCancelled())
            return;

        gsize dataSize;
        const auto* data = static_cast<const guchar*>(g_bytes_get_data(bytes.get(), &dataSize));
        GUniquePtr<char> fileName(g_path_get_basename(makeUTF8CString(url.path()).legacyCStringPointer()));
        auto contentTypeString = contentTypeLookUpForKnownResource(fileName.get());
        if (!contentTypeString) {
            auto contentType = GMallocString::unsafeAdoptFromUTF8(g_content_type_guess(fileName.get(), data, dataSize, nullptr));
            contentTypeString = StringImpl::fromUTF8(contentType.span());
        }
        ResourceResponse response { WTF::move(url), extractMIMETypeFromMediaType(*contentTypeString), static_cast<long long>(dataSize), extractCharsetFromMediaType(*contentTypeString).toString() };
        response.setHTTPStatusCode(200);
        response.setHTTPStatusText("OK"_si);
        response.setHTTPHeaderField(HTTPHeaderName::ContentType, *contentTypeString);
        response.setSource(ResourceResponse::Source::Network);
        loader->deliverResponseAndData(WTF::move(response), SharedBuffer::create(bytes.get()));
    }, protectedThis.leakRef()));

    g_task_set_priority(task.get(), RunLoopSourcePriority::AsyncIONetwork);
    g_task_set_task_data(task.get(), gStrdup(makeUTF8CString(m_request.url().string())), g_free);
    g_task_run_in_thread(task.get(), [](GTask* task, gpointer, gpointer taskData, GCancellable*) {
        URL url({ }, StringImpl::fromUTF8(static_cast<const char*>(taskData)));
        GError* error = nullptr;
        GBytes* bytes = g_resources_lookup_data(url.protocolIs("webkit-pdfjs-viewer"_s) ? makeUTF8CString(makeString("/org/webkit/pdfjs"_s, url.path())).legacyCStringPointer() : makeUTF8CString(url.path()).legacyCStringPointer(),
            G_RESOURCE_LOOKUP_FLAGS_NONE, &error);
        if (!bytes)
            g_task_return_error(task, error);
        else
            g_task_return_pointer(task, bytes, reinterpret_cast<GDestroyNotify>(g_bytes_unref));
    });
}

} // namespace WebCore
