/*
* Copyright (C) 2020 Apple Inc. All rights reserved.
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
#include "ShareDataReader.h"

#include "BitmapImage.h"
#include "BlobLoader.h"
#include "Document.h"
#include "ExceptionOr.h"
#include "GraphicsContext.h"
#include "ImageDrawDescriptor.h"
#include "MIMETypeRegistry.h"
#include "ShareableBitmap.h"
#include "SharedBuffer.h"
#include <wtf/Borrow.h>

namespace WebCore {

#if HAVE(SHARE_SHEET_UI) && PLATFORM(IOS_FAMILY)
static RefPtr<ShareableBitmap> createThumbnailForImageFile(const String& fileName, SharedBuffer& fileData)
{
    // The UI process derives the type of a shared file from its name, so the type of the blob is not used here.
    if (!MIMETypeRegistry::isSupportedImageMIMEType(MIMETypeRegistry::mimeTypeForPath(fileName)))
        return nullptr;

    Ref image = BitmapImage::create();
    if (image->setData(Ref<FragmentedSharedBuffer> { fileData }, true) == EncodedDataStatus::Error)
        return nullptr;

    auto imageSize = image->size();
    if (imageSize.isEmpty())
        return nullptr;

    auto scale = std::min(1.0f, maximumShareThumbnailDimension / std::max(imageSize.width(), imageSize.height()));
    auto thumbnailSize = roundedIntSize(imageSize.scaled(scale)).expandedTo({ 1, 1 }).shrunkTo({ maximumShareThumbnailDimension, maximumShareThumbnailDimension });

    RefPtr thumbnail = ShareableBitmap::create({ thumbnailSize });
    if (!thumbnail)
        return nullptr;

    auto context = thumbnail->createGraphicsContext();
    if (!context)
        return nullptr;

    // Subsampling keeps a large photo from being decoded at its full size.
    ImageDrawDescriptor descriptor { ConcreteObjectSize::fixed(imageSize), ImageRenditionOptions::withoutURL("A thumbnail of a shared file never uses a URL"_s), InterpolationQuality::High, AllowImageSubsampling::Yes };
    if (image->draw(*context, descriptor, FloatRect { { }, thumbnailSize }, FloatRect { { }, imageSize }) != ImageDrawResult::DidDraw)
        return nullptr;

    return thumbnail;
}
#endif

ShareDataReader::ShareDataReader(CompletionHandler<void(ExceptionOr<ShareDataWithParsedURL&>)>&& completionHandler)
    : m_completionHandler(WTF::move(completionHandler))
{

}

ShareDataReader::~ShareDataReader()
{
    cancel();
}

void ShareDataReader::start(Document* document, ShareDataWithParsedURL&& shareData)
{
    m_filesReadSoFar = 0;
    m_shareData = WTF::move(shareData);
    int count = 0;
    m_pendingFileLoads.reserveInitialCapacity(m_shareData.shareData.files.size());
    for (auto& blob : borrow(m_shareData.shareData.files)) {
        Ref blobLoader = BlobLoader::create([weakThis = WeakPtr { *this }, count, fileName = blob->name()](BlobLoader&) {
            if (RefPtr protectedThis = weakThis)
                protectedThis->didFinishLoading(count, fileName);
        });
        m_pendingFileLoads.append(blobLoader.copyRef());
        blobLoader->start(blob, document, FileReaderLoader::ReadAsArrayBuffer);
        if (m_pendingFileLoads.isEmpty()) {
            // The previous load failed synchronously and cancel() was called. We should not attempt to do any further loads.
            break;
        }
        ++count;
    }
}

void ShareDataReader::didFinishLoading(int loadIndex, const String& fileName)
{
    if (m_pendingFileLoads.isEmpty()) {
        // cancel() was called.
        return;
    }

    if (m_pendingFileLoads[loadIndex]->errorCode()) {
        if (auto completionHandler = std::exchange(m_completionHandler, { }))
            completionHandler(Exception { ExceptionCode::AbortError, "Abort due to error while reading files."_s });
        cancel();
        return;
    }

    auto arrayBuffer = Ref { m_pendingFileLoads[loadIndex] }->arrayBufferResult();

    RawFile file;
    file.fileName = fileName;
    Ref fileData = SharedBuffer::create(arrayBuffer->span());
#if HAVE(SHARE_SHEET_UI) && PLATFORM(IOS_FAMILY)
    if (RefPtr thumbnail = createThumbnailForImageFile(fileName, fileData)) {
        file.thumbnailSize = thumbnail->size();
        file.thumbnailPixels = SharedBuffer::create(thumbnail->span().first(thumbnail->sizeInBytes()));
    }
#endif
    file.fileData = WTF::move(fileData);
    m_shareData.files.append(WTF::move(file));
    m_filesReadSoFar++;

    if (m_filesReadSoFar == static_cast<int>(m_pendingFileLoads.size())) {
        m_pendingFileLoads.clear();
        if (auto completionHandler = std::exchange(m_completionHandler, { }))
            completionHandler(m_shareData);
    }
}

void ShareDataReader::cancel()
{
    m_pendingFileLoads.clear();
}

}
