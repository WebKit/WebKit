/*
 * Copyright (C) 2011-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "WebDragClient.h"

#if ENABLE(DRAG_SUPPORT)

#import "MessageSenderInlines.h"
#import "PasteboardTypes.h"
#import "WebPage.h"
#import "WebPageProxyMessages.h"
#import <CoreGraphics/CGContext.h>
#import <WebCore/CachedImage.h>
#import <WebCore/ContainerNodeInlines.h>
#import <WebCore/DocumentPage.h>
#import <WebCore/DragController.h>
#import <WebCore/DrawableImage.h>
#import <WebCore/Editor.h>
#import <WebCore/ElementInlines.h>
#import <WebCore/FrameDestructionObserverInlines.h>
#import <WebCore/FrameIdentifier.h>
#import <WebCore/FrameView.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/ImageAdapter.h>
#import <WebCore/LegacyWebArchive.h>
#import <WebCore/LocalCurrentGraphicsContext.h>
#import <WebCore/LocalFrame.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/Page.h>
#import <WebCore/PagePasteboardContext.h>
#import <WebCore/Pasteboard.h>
#import <WebCore/RenderImage.h>
#import <WebCore/ShareableBitmap.h>
#import <WebCore/StringTruncator.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cocoa/NSURLExtras.h>

#if PLATFORM(IOS_FAMILY)
#import "UIKitSPI.h"
#endif

namespace WebKit {
using namespace WebCore;

#if USE(APPKIT)
using DragImage = NSImage *;
#else
using DragImage = CGImageRef;
#endif

static RefPtr<ShareableBitmap> convertDragImageToBitmap(DragImage image, const IntSize& size, Frame& frame)
{
    auto bitmap = ShareableBitmap::create({ size, screenColorSpace(protect(protect(frame.mainFrame())->virtualView()).get()) });
    if (!bitmap)
        return nullptr;

    auto graphicsContext = bitmap->createGraphicsContext();
    if (!graphicsContext)
        return nullptr;

    LocalCurrentGraphicsContext savedContext(*graphicsContext);
#if USE(APPKIT)
    [image drawInRect:NSMakeRect(0, 0, bitmap->size().width(), bitmap->size().height()) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
#else
    CGContextDrawImage(protect(graphicsContext->platformContext()).get(), CGRectMake(0, 0, size.width(), size.height()), image);
#endif

    return bitmap;
}

void WebDragClient::startDrag(DragItem dragItem, DataTransfer&, Frame& frame, const std::optional<NodeIdentifier>& nodeID)
{
    auto& image = dragItem.image;

#if USE(APPKIT)
    IntSize bitmapSize([image.platformImage() size]);
#else
    IntSize bitmapSize(CGImageGetWidth(image.platformImage().get()), CGImageGetHeight(image.platformImage().get()));
#endif
    auto bitmap = convertDragImageToBitmap(image.platformImage().get(), bitmapSize, frame);
    if (!bitmap)
        return;
    auto handle = bitmap->createHandle();
    if (!handle)
        return;

    m_page->willStartDrag();
    m_page->send(Messages::WebPageProxy::StartDrag(dragItem, protect(m_page->corePage())->dragController().sourceDragOperationMask(), WTF::move(*handle), nodeID, frame.frameID()));
}

void WebDragClient::didConcludeEditDrag()
{
#if PLATFORM(IOS_FAMILY)
    protect(m_page)->didConcludeEditDrag();
#endif
}

#if USE(APPKIT)

static RefPtr<WebCore::CachedImage> cachedImage(Element& element)
{
    CheckedPtr renderImage = dynamicDowncast<WebCore::RenderImage>(element.renderer());
    if (!renderImage)
        return nullptr;
    RefPtr image = renderImage->cachedImage();
    if (!image || image->errorOccurred())
        return nullptr;
    return image;
}

void WebDragClient::declareAndWriteDragImage(StringImpl* pasteboardName, Element& element, const URL& url, StringImpl* label, LocalFrame*)
{
    ASSERT(equal(pasteboardName, StringImpl::create(NSPasteboardNameDrag).get()));

    RefPtr image = cachedImage(element);

    RefPtr<StringImpl> extension;
    if (image) {
        extension = protect(image->image())->filenameExtension();
        if (isEmpty(extension))
            return;
    }

    RefPtr<StringImpl> title = label;
    if (isEmpty(title)) {
        title = url.lastPathComponent().toString();
        if (isEmpty(title))
            title = StringImpl::create(protect(WTF::userVisibleString(url.createNSURL().get())).get());
    }

    auto archive = LegacyWebArchive::create(element);

    RetainPtr response = image->response().nsURLResponse();

    Ref platformImage = *image->image();
    RefPtr imageData = platformImage->data();
    if (!imageData)
        return;

    auto imageUTI = platformImage->uti();
    RefPtr<SharedBuffer> tiffData;
    if (CheckedPtr renderImage = dynamicDowncast<WebCore::RenderImage>(element.renderer())) {
        if (auto drawableImage = renderImage->drawableImageForPasteboard()) {
            if (RetainPtr tiff = protect(drawableImage->image)->adapter().tiffRepresentation(drawableImage->descriptor))
                tiffData = SharedBuffer::create(tiff.get());
        }
    }

    RefPtr<SharedBuffer> archiveData;
    if (RetainPtr data = archive ? archive->rawDataRepresentation() : nullptr)
        archiveData = SharedBuffer::create((__bridge NSData *)data.get());

    RefPtr<StringImpl> filename = StringImpl::create([response suggestedFilename]);
    if (m_page->isInspectorPage()) {
        RefPtr<StringImpl> downloadFilename = ResourceResponseBase::sanitizeSuggestedFilename(element.attributeWithoutSynchronization(HTMLNames::filenameAttr));
        if (!isEmpty(downloadFilename))
            filename = downloadFilename;
    }

    m_page->send(Messages::WebPageProxy::SetPromisedDataForImage(pasteboardName, imageData->makeContiguous(), imageUTI, WTF::move(tiffData), filename, extension, title, StringImpl::create([[response URL] absoluteString]).get(), StringImpl::create(protect(WTF::userVisibleString(url.createNSURL().get())).get()).get(), WTF::move(archiveData), protect(element.document())->originIdentifierForPasteboard()));
}

#else

void WebDragClient::declareAndWriteDragImage(StringImpl* pasteboardName, Element& element, const URL& url, StringImpl* label, LocalFrame*)
{
    if (RefPtr frame = element.document().frame())
        protect(frame->editor())->writeImageToPasteboard(*Pasteboard::createForDragAndDrop(PagePasteboardContext::create(frame->pageID())), element, url, label);
}

#endif // USE(APPKIT)

} // namespace WebKit

#endif // ENABLE(DRAG_SUPPORT)
