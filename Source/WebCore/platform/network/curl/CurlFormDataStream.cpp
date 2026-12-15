/*
 * Copyright (C) 2008 Apple Inc. All rights reserved.
 * Copyright (C) 2006 Michael Emmel mike.emmel@gmail.com
 * Copyright (C) 2007 Alp Toker <alp.toker@collabora.co.uk>
 * Copyright (C) 2007 Holger Hans Peter Freyther
 * Copyright (C) 2008 Collabora Ltd.
 * Copyright (C) 2018 Sony Interactive Entertainment Inc.
 * All rights reserved.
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
#include "CurlFormDataStream.h"

#include <wtf/text/TextStream.h>

#if USE(CURL)

#include "BlobRegistry.h"
#include "Logging.h"
#include <wtf/MainThread.h>

namespace WebCore {

CurlFormDataStream::CurlFormDataStream(const RefPtr<FormData>& formData)
{
    ASSERT(isMainThread());

    if (!formData || formData->isEmpty())
        return;

    // Resolve the blob elements so the formData can correctly report it's size.
    lazyInitialize(m_formData, formData->isolatedCopy()->resolveBlobReferences(blobRegistry()->blobRegistryImpl()));
}

CurlFormDataStream::~CurlFormDataStream() = default;

void CurlFormDataStream::clean()
{
    if (m_postData)
        m_postData = nullptr;

    m_fileHandle = { };
}

const Vector<uint8_t>* CurlFormDataStream::getPostData()
{
    if (!m_formData)
        return nullptr;

    if (!m_postData)
        m_postData = makeUnique<Vector<uint8_t>>(m_formData->flatten());

    return m_postData.get();
}

unsigned long long CurlFormDataStream::totalSize()
{
    if (!m_formData)
        return 0;

    if (m_isContentLengthUpdated)
        return m_totalSize;

    m_isContentLengthUpdated = true;

    for (const auto& element : m_formData->elements())
        m_totalSize += element.lengthInBytes();

    return m_totalSize;
}

std::optional<size_t> CurlFormDataStream::read(char* buffer, size_t size)
{
    if (!m_formData)
        return std::nullopt;

    const auto totalElementSize = m_formData->elements().size();
    if (m_elementPosition >= totalElementSize)
        return 0;

    size_t totalReadBytes = 0;

    while ((m_elementPosition < totalElementSize) && (totalReadBytes < size)) {
        const auto& element = m_formData->elements().at(m_elementPosition);

        size_t bufferSize = size - totalReadBytes;
        char* bufferPosition = buffer + totalReadBytes;

        std::optional<size_t> readBytes = switchOn(element.data,
            [&] (const Vector<uint8_t>& bytes) {
                return readFromData(bytes, bufferPosition, bufferSize);
            }, [&] (const FormDataElement::EncodedFileData& fileData) {
                return readFromFile(fileData, bufferPosition, bufferSize);
            }, [] (const FormDataElement::EncodedBlobData&) -> std::optional<size_t> {
                ASSERT_NOT_REACHED();
                return std::nullopt;
            }, [] (const FormDataElement::PendingStreamData&) -> std::optional<size_t> {
                ASSERT_NOT_REACHED();
                return std::nullopt;
            }
        );

        if (!readBytes)
            return std::nullopt;

        totalReadBytes += *readBytes;
    }

    m_totalReadSize += totalReadBytes;

    return totalReadBytes;
}

std::optional<size_t> CurlFormDataStream::readFromFile(const FormDataElement::EncodedFileData& fileData, char* buffer, size_t size)
{
    if (!m_fileHandle)
        m_fileHandle = FileSystem::openFile(fileData.filename.impl(), FileSystem::FileOpenMode::Read);

    if (!m_fileHandle) {
        LOG_WITH_STREAM(Network, stream << "Curl - Failed while trying to open "_s << fileData.filename << " for upload"_s);
        return std::nullopt;
    }

    auto readBytes = m_fileHandle.read({ byteCast<uint8_t>(buffer), size });
    if (!readBytes) {
        LOG_WITH_STREAM(Network, stream << "Curl - Failed while trying to read "_s << fileData.filename << " for upload"_s);
        m_fileHandle = { };
        return std::nullopt;
    }

    if (!*readBytes) {
        m_fileHandle = { };
        ++m_elementPosition;
    }

    return *readBytes;
}

std::optional<size_t> CurlFormDataStream::readFromData(const Vector<uint8_t>& data, char* buffer, size_t size)
{
    size_t elementSize = data.size() - m_dataOffset;
    const uint8_t* elementBuffer = data.subspan(m_dataOffset).data();

    size_t readBytes = elementSize > size ? size : elementSize;
    memcpy(buffer, elementBuffer, readBytes);

    if (elementSize > readBytes)
        m_dataOffset += readBytes;
    else {
        m_dataOffset = 0;
        m_elementPosition++;
    }

    return readBytes;
}

} // namespace WebCore

#endif
