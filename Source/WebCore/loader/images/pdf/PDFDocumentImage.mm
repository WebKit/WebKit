/*
 * Copyright (C) 2004-2023 Apple Inc. All rights reserved.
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

#import "config.h"
#import "PDFDocumentImage.h"

#if USE(CG)

#import "GeometryUtilities.h"
#import "GraphicsContext.h"
#import "GraphicsContextStateSaver.h"
#import "ImageBuffer.h"
#import "ImageObserver.h"
#import "SharedBuffer.h"
#import <CoreGraphics/CGContext.h>
#import <CoreGraphics/CGPDFDocument.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <wtf/RetainPtr.h>
#import <wtf/text/TextStream.h>

#import <pal/cocoa/PDFKitSoftLink.h>

namespace WebCore {

PDFDocumentImage::PDFDocumentImage(ImageObserver* observer)
    : Image(observer)
{
}

PDFDocumentImage::~PDFDocumentImage() = default;

String PDFDocumentImage::filenameExtension() const
{
    return "pdf"_s;
}

NaturalDimensions PDFDocumentImage::unorientedNaturalDimensions(const ImageRenditionOptions&) const
{
    // FIXME: If we want size negotiation with PDF documents as-image, this is the place to implement it (https://bugs.webkit.org/show_bug.cgi?id=12095).

    auto size = this->size();
    if (size.isEmpty())
        return NaturalDimensions::none();

    // FIXME: Why does it make sense for this to return a non-existing aspect ratio? We should document why that is appropriate.
    return { .width = size.width(), .height = size.height(), .aspectRatio = std::nullopt };
}

FloatSize PDFDocumentImage::size(ImageOrientation) const
{
    FloatSize expandedCropBoxSize = FloatSize(expandedIntSize(m_cropBox.size()));

    if (m_rotationDegrees == 90 || m_rotationDegrees == 270)
        return expandedCropBoxSize.transposedSize();
    return expandedCropBoxSize;
}

EncodedDataStatus PDFDocumentImage::dataChanged(bool allDataReceived)
{
    ASSERT(!m_document);
    if (allDataReceived && !m_document) {
        createPDFDocument();

        if (pageCount()) {
            m_hasPage = true;
            computeBoundsForCurrentPage();
        }
    }
    return m_document ? EncodedDataStatus::Complete : EncodedDataStatus::Unknown;
}

void PDFDocumentImage::decodedSizeChanged(size_t newCachedBytes)
{
    if (!m_cachedBytes && !newCachedBytes)
        return;

    if (auto observer = imageObserver())
        observer->decodedSizeChanged(*this, -static_cast<long long>(m_cachedBytes) + newCachedBytes);

    m_cachedBytes = newCachedBytes;
}

bool PDFDocumentImage::shouldDrawFromCachedSubimage(GraphicsContext& context) const
{
    if (mustDrawFromCachedSubimage(context))
        return true;

    auto scaledImageSize = size() * context.scaleFactor();
    return scaledImageSize.area() > CachedSubimage::maxArea;
}

bool PDFDocumentImage::mustDrawFromCachedSubimage(GraphicsContext& context) const
{
    return !context.hasPlatformContext();
}

std::unique_ptr<CachedSubimage> PDFDocumentImage::createCachedSubimage(GraphicsContext& context, const FloatRect& destinationRect, const FloatRect& sourceRect, const ImageDrawDescriptor& descriptor)
{
    ASSERT(shouldDrawFromCachedSubimage(context));

    if (auto cachedSubimage = CachedSubimage::create(context, size(), destinationRect, sourceRect)) {
        auto result = drawPDFDocument(cachedSubimage->imageBuffer().context(), cachedSubimage->destinationRect(), cachedSubimage->sourceRect(), descriptor);
        if (result != ImageDrawResult::DidDraw)
            return nullptr;
        return cachedSubimage;
    }

    if (!mustDrawFromCachedSubimage(context))
        return nullptr;

    if (auto cachedSubimage = CachedSubimage::createPixelated(context, destinationRect, sourceRect)) {
        auto result = drawPDFDocument(cachedSubimage->imageBuffer().context(), cachedSubimage->destinationRect(), cachedSubimage->sourceRect(), descriptor);
        if (result != ImageDrawResult::DidDraw)
            return nullptr;
        return cachedSubimage;
    }

    return nullptr;
}

ImageDrawResult PDFDocumentImage::drawPDFDocument(GraphicsContext& context, const FloatRect& destinationRect, const FloatRect& sourceRect, const ImageDrawDescriptor& descriptor)
{
    ASSERT(context.hasPlatformContext());

    if (!m_document || !m_hasPage)
        return ImageDrawResult::DidNothing;

    GraphicsContextStateSaver stateSaver(context);
    context.setCompositeOperation(descriptor.compositeOperator);
    if (descriptor.rendition.interpolationQuality != InterpolationQuality::Default)
        context.setImageInterpolationQuality(descriptor.rendition.interpolationQuality);

    context.clip(destinationRect);

    // Transform context such that sourceRect is mapped to destinationRect.
    auto scaleFactor = destinationRect.size() / sourceRect.size();
    auto scaledSourceRect = sourceRect;
    scaledSourceRect.scale(scaleFactor);
    context.translate(destinationRect.location() - scaledSourceRect.location());
    context.scale(scaleFactor);

    // Flip the coords.
    context.translate(0, size().height());
    context.scale({ 1, -1 });
    drawPDFPage(context);

    if (auto observer = imageObserver())
        observer->didDraw(*this);

    return ImageDrawResult::DidDraw;
}

ImageDrawResult PDFDocumentImage::drawFromCachedSubimage(GraphicsContext& context, const FloatRect& destinationRect, const FloatRect& sourceRect, const ImageDrawDescriptor& descriptor)
{
    if (!shouldDrawFromCachedSubimage(context))
        return ImageDrawResult::DidNothing;

    auto clippedDestinationRect = intersection(context.clipBounds(), destinationRect);
    if (clippedDestinationRect.isEmpty())
        return ImageDrawResult::DidDraw;

    auto clippedSourceRect = mapRect(clippedDestinationRect, destinationRect, sourceRect);

    // Reset the currect CachedSubimage if it can't be reused for the current drawing.
    if (m_cachedSubimage && !m_cachedSubimage->canBeUsed(context, clippedDestinationRect, clippedSourceRect))
        m_cachedSubimage = nullptr;

    if (!m_cachedSubimage) {
        m_cachedSubimage = createCachedSubimage(context, clippedDestinationRect, clippedSourceRect, descriptor);
        if (m_cachedSubimage)
            ++m_cachedSubimageCreateCountForTesting;
    }

    if (!m_cachedSubimage)
        return ImageDrawResult::DidNothing;

    m_cachedSubimage->draw(context, clippedDestinationRect, clippedSourceRect);
    ++m_cachedSubimageDrawCountForTesting;
    return ImageDrawResult::DidDraw;
}

ImageDrawResult PDFDocumentImage::drawImage(GraphicsContext& context, const ImageDrawDescriptor& descriptor, const FloatRect& destination, const FloatRect& source)
{
    auto result = drawFromCachedSubimage(context, destination, source, descriptor);
    if (result != ImageDrawResult::DidNothing)
        return result;

    if (mustDrawFromCachedSubimage(context)) {
        LOG_ERROR("ERROR ImageDrawResult PDFDocumentImage::drawImage() cached subimage could not been drawn");
        return ImageDrawResult::DidNothing;
    }

    return drawPDFDocument(context, destination, source, descriptor);
}

void PDFDocumentImage::destroyDecodedData(bool)
{
    m_cachedSubimage = nullptr;
    decodedSizeChanged(0);
}

#if HAVE(PDFKIT)

void PDFDocumentImage::createPDFDocument()
{
    m_document = adoptNS([PAL::allocPDFDocumentInstance() initWithData:protect(data())->makeContiguous()->createNSData()]);
}

void PDFDocumentImage::computeBoundsForCurrentPage()
{
    RetainPtr pdfPage = [m_document pageAtIndex:0];

    m_cropBox = [pdfPage boundsForBox:kPDFDisplayBoxCropBox];
    m_rotationDegrees = [pdfPage rotation];
}

unsigned PDFDocumentImage::pageCount() const
{
    return [m_document pageCount];
}

void PDFDocumentImage::drawPDFPage(GraphicsContext& context)
{
    [[m_document pageAtIndex:0] drawWithBox:kPDFDisplayBoxCropBox toContext:protect(context.platformContext())];
}

#else

void PDFDocumentImage::createPDFDocument()
{
    RetainPtr dataProvider = adoptCF(CGDataProviderCreateWithCFData(protect(data())->makeContiguous()->createCFData()));
    m_document = adoptCF(CGPDFDocumentCreateWithProvider(dataProvider));
}

void PDFDocumentImage::computeBoundsForCurrentPage()
{
    ASSERT(pageCount() > 0);
    RetainPtr cgPage = CGPDFDocumentGetPage(m_document, 1);
    CGRect mediaBox = CGPDFPageGetBoxRect(cgPage, kCGPDFMediaBox);

    // The crop box is optional, and is clipped to the media box.
    CGRect cropBox = CGRectIntersection(CGPDFPageGetBoxRect(cgPage, kCGPDFCropBox), mediaBox);
    m_cropBox = CGRectIsEmpty(cropBox) ? mediaBox : cropBox;

    // /Rotate can be any multiple of 90, including negative values and values of 360 or more.
    m_rotationDegrees = ((CGPDFPageGetRotationAngle(cgPage) % 360) + 360) % 360;
}

unsigned PDFDocumentImage::pageCount() const
{
    return CGPDFDocumentGetNumberOfPages(m_document);
}

static void applyRotationForPainting(GraphicsContext& context, FloatSize size, int rotationDegrees)
{
    if (rotationDegrees == 90)
        context.translate(0, size.height());
    else if (rotationDegrees == 180)
        context.translate(size);
    else if (rotationDegrees == 270)
        context.translate(size.width(), 0);

    context.rotate(-deg2rad(static_cast<float>(rotationDegrees)));
}

void PDFDocumentImage::drawPDFPage(GraphicsContext& context)
{
    applyRotationForPainting(context, size(), m_rotationDegrees);

    context.translate(-m_cropBox.location());

    // CGPDF pages are indexed from 1.
    RetainPtr page = CGPDFDocumentGetPage(m_document, 1);
    CGContextDrawPDFPageWithAnnotations(protect(context.platformContext()), page, nullptr);
}

#endif // HAVE(PDFKIT)

void PDFDocumentImage::dump(TextStream& ts) const
{
    Image::dump(ts);
    ts.dumpProperty("page-count"_s, pageCount());
    ts.dumpProperty("crop-box"_s, m_cropBox);
    if (m_rotationDegrees)
        ts.dumpProperty("rotation"_s, m_rotationDegrees);
}

}

#endif // USE(CG)
