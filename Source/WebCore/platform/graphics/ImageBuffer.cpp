/*
 * Copyright (C) 2009 Dirk Schulze <krit@webkit.org>
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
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
#include "ImageBuffer.h"

#include "Filter.h"
#include "FilterImage.h"
#include "FilterResults.h"
#include "GraphicsClient.h"
#include "GraphicsContext.h"
#include "HostWindow.h"
#include "ImageBufferPlatformBackend.h"
#include "ImageUtilities.h"
#include "MIMETypeRegistry.h"
#include "NativeImage.h"
#include "NullImageBufferBackend.h"
#include "ProcessCapabilities.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/Base64.h>
#include <wtf/text/MakeString.h>

#if USE(SKIA)
#include "GLContext.h"
#include "ImageBufferSkiaAcceleratedBackend.h"
#include "PlatformDisplay.h"
#include "SkiaSerializedImageBuffer.h"

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/gpu/ganesh/GrBackendSurface.h>
#include <skia/gpu/ganesh/SkSurfaceGanesh.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#endif

#if HAVE(IOSURFACE)
#include "ImageBufferIOSurfaceBackend.h"
#endif

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
#include "DynamicContentScalingDisplayList.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ImageBuffer);
WTF_MAKE_TZONE_ALLOCATED_IMPL(SerializedImageBuffer);

static const float MaxClampedLength = 4096;
static const float MaxClampedArea = MaxClampedLength * MaxClampedLength;

// A side longer than a GPU texture can be only tiles or falls back to an unaccelerated
// buffer, and no destination shows that many pixels of one. A long, thin strip, such as a
// generated image tiled along a very wide box, stays under the area limit without this.
static const float MaxClampedDimension = 16384;

RefPtr<ImageBuffer> ImageBuffer::create(const FloatSize& size, RenderingMode renderingMode, RenderingPurpose purpose, float resolutionScale, const ColorSpace& colorSpace, ImageBufferFormat pixelFormat, GraphicsClient* graphicsClient)
{
    RefPtr<ImageBuffer> imageBuffer;

    if (graphicsClient) {
        if (auto imageBuffer = graphicsClient->createImageBuffer(size, renderingMode, purpose, resolutionScale, colorSpace, pixelFormat))
            return imageBuffer;
    }

    switch (renderingMode) {
    case RenderingMode::Accelerated:
#if HAVE(IOSURFACE)
        if (ProcessCapabilities::canUseAcceleratedBuffers()) {
            ImageBufferCreationContext creationContext;
            if (graphicsClient) {
                creationContext.displayID = graphicsClient->displayID();
                creationContext.useIOSurfaceWebKitBehavior = graphicsClient->useIOSurfaceWebKitBehavior();
            }
            if (auto imageBuffer = ImageBuffer::create<ImageBufferIOSurfaceBackend>(size, resolutionScale, colorSpace, pixelFormat, purpose, creationContext))
                return imageBuffer;
        }
#elif USE(SKIA)
        if (auto imageBuffer = ImageBuffer::create<ImageBufferSkiaAcceleratedBackend>(size, resolutionScale, colorSpace, pixelFormat, purpose, { }))
            return imageBuffer;
#endif
        [[fallthrough]];

    case RenderingMode::Unaccelerated:
        return create<ImageBufferPlatformBitmapBackend>(size, resolutionScale, colorSpace, pixelFormat, purpose, { });

    case RenderingMode::PDFDocument:
    case RenderingMode::DisplayList:
        // FIXME: PDFDocument and DisplayList are only meaningful for a GraphicsContext. Add a type-specific rendering mode, such as ImageBufferRenderingMode, so that they cannot be passed here.
        RELEASE_ASSERT_NOT_REACHED();
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

ImageBuffer::ImageBuffer(Parameters parameters, const WebCore::ImageBufferCreationContext&, std::unique_ptr<ImageBufferBackend>&& backend, RenderingResourceIdentifier renderingResourceIdentifier)
    : m_parameters(WTF::move(parameters))
    , m_backend(WTF::move(backend))
    , m_renderingResourceIdentifier(renderingResourceIdentifier)
{
    ASSERT(m_backend);
}

ImageBuffer::~ImageBuffer() = default;

IntSize calculateImageBufferBackendSize(FloatSize logicalSize, float resolutionScale)
{
    FloatSize scaledSize { ceilf(resolutionScale * logicalSize.width()), ceilf(resolutionScale * logicalSize.height()) };
    if (scaledSize.isEmpty() || !scaledSize.isExpressibleAsIntSize())
        return { };
    return IntSize { scaledSize };
}

IntSize ImageBuffer::calculateBackendSize(FloatSize logicalSize, float resolutionScale)
{
    return calculateImageBufferBackendSize(logicalSize, resolutionScale);
}

bool ImageBuffer::sizeNeedsClamping(const FloatSize& size)
{
    if (size.isEmpty())
        return false;

    return floorf(size.height()) * floorf(size.width()) > MaxClampedArea
        || floorf(std::max(size.width(), size.height())) > MaxClampedDimension;
}

RefPtr<ImageBuffer> SerializedImageBuffer::sinkIntoImageBuffer(std::unique_ptr<SerializedImageBuffer> buffer, GraphicsClient* graphicsClient)
{
    if (graphicsClient)
        return graphicsClient->sinkIntoImageBuffer(WTF::move(buffer));
    return buffer->sinkIntoImageBuffer();
}

#if !USE(SKIA)
// The default serialization of an ImageBuffer just assumes that we can
// pass it as-is, as long as this is the only reference.
class DefaultSerializedImageBuffer : public SerializedImageBuffer {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(DefaultSerializedImageBuffer);
public:
    DefaultSerializedImageBuffer(ImageBuffer* image)
        : m_buffer(image)
    {
    }

    RefPtr<ImageBuffer> sinkIntoImageBuffer() final
    {
        return m_buffer;
    }

    size_t memoryCost() const final
    {
        return m_buffer->memoryCost();
    }

    std::unique_ptr<SerializedImageBuffer> clone() const final
    {
        return makeUnique<DefaultSerializedImageBuffer>(m_buffer.get());
    }

private:
    const RefPtr<ImageBuffer> m_buffer;
};
#endif

std::unique_ptr<SerializedImageBuffer> ImageBuffer::sinkIntoSerializedImageBuffer()
{
    RELEASE_ASSERT(hasOneRef());
    ASSERT(!controlBlock().weakRefCount());
#if USE(SKIA)
    return makeUnique<SkiaSerializedImageBuffer>(*this);
#else
    return makeUnique<DefaultSerializedImageBuffer>(this);
#endif
}

std::unique_ptr<SerializedImageBuffer> ImageBuffer::sinkIntoSerializedImageBuffer(RefPtr<ImageBuffer>&& imageMoveIn)
{
    RefPtr image = WTF::move(imageMoveIn);
    RELEASE_ASSERT(image->hasOneRef());
    RefPtr<ImageBuffer> move = WTF::move(image);
    return move->sinkIntoSerializedImageBuffer();
}

bool ImageBuffer::sizeNeedsClamping(const FloatSize& size, FloatSize& scale)
{
    FloatSize scaledSize(size);
    scaledSize.scale(scale.width(), scale.height());

    if (!sizeNeedsClamping(scaledSize))
        return false;

    // The scaled size's area or longest side is over its limit: scale uniformly to fit both,
    // except that a side is never shrunk below a pixel, which would lose a thin strip entirely.
    float areaScale = sqrtf(MaxClampedArea / (scaledSize.width() * scaledSize.height()));
    float dimensionScale = MaxClampedDimension / std::max(scaledSize.width(), scaledSize.height());
    float uniformScale = std::min({ areaScale, dimensionScale, 1.f });
    scale.scale(std::max(uniformScale, std::min(1 / scaledSize.width(), 1.f)), std::max(uniformScale, std::min(1 / scaledSize.height(), 1.f)));
    ASSERT(!sizeNeedsClamping(size, scale));
    return true;
}

FloatSize ImageBuffer::clampedSize(const FloatSize& size)
{
    return size.shrunkTo(FloatSize(MaxClampedLength, MaxClampedLength));
}

FloatSize ImageBuffer::clampedSize(const FloatSize& size, FloatSize& scale)
{
    if (size.isEmpty())
        return size;

    FloatSize clampedSize = ImageBuffer::clampedSize(size);
    scale = clampedSize / size;
    ASSERT(!sizeNeedsClamping(clampedSize));
    ASSERT(!sizeNeedsClamping(size, scale));
    return clampedSize;
}

FloatRect ImageBuffer::clampedRect(const FloatRect& rect)
{
    return FloatRect(rect.location(), clampedSize(rect.size()));
}

static RefPtr<ImageBuffer> copyImageBuffer(Ref<ImageBuffer> source, PreserveResolution preserveResolution, std::optional<RenderingMode> renderingMode = std::nullopt, std::optional<PixelFormat> pixelFormat = std::nullopt)
{
    auto copyPixelFormat = pixelFormat.value_or(source->pixelFormat());
    if (copyPixelFormat == source->pixelFormat() && (source->resolutionScale() == 1 || preserveResolution == PreserveResolution::Yes)) {
        if (source->hasOneRef()
#if USE(SKIA)
            && (!renderingMode || *renderingMode == source->renderingMode())
#endif
        )
            return source;
    }
    auto copySize = source->logicalSize();
    auto copyScale = preserveResolution == PreserveResolution::Yes ? source->resolutionScale() : 1.f;
    auto copyBuffer = source->context().createImageBuffer(copySize, copyScale, source->colorSpace(), renderingMode, std::nullopt, { copyPixelFormat });
    if (!copyBuffer)
        return nullptr;
    if (source->hasOneRef())
        copyBuffer->context().drawConsumingImageBuffer(WTF::move(source), FloatRect { { }, copySize }, FloatRect { 0, 0, -1, -1 }, { CompositeOperator::Copy });
    else
        copyBuffer->context().drawImageBuffer(source, FloatPoint { }, { CompositeOperator::Copy });
    return copyBuffer;
}

RefPtr<ImageBuffer> ImageBuffer::clone() const
{
    return copyImageBuffer(const_cast<ImageBuffer&>(*this), PreserveResolution::Yes);
}

RefPtr<ImageBuffer> ImageBuffer::cloneForLayerContents() const
{
    auto layerPixelFormat = contentsFormatForPixelFormat(pixelFormat()) ? pixelFormat() : PixelFormat::BGRA8;
    return copyImageBuffer(const_cast<ImageBuffer&>(*this), PreserveResolution::Yes, std::nullopt, layerPixelFormat);
}

GraphicsContext& ImageBuffer::context() const
{
    ASSERT(m_backend);
    ASSERT(volatilityState() == VolatilityState::NonVolatile);
    return m_backend->context();
}

void ImageBuffer::flushDrawingContext()
{
    // FIXME: this will be removed and flushDrawingContext will be renamed as flushContext().
    // The direct backend context flush is not part of ImageBuffer abstraction semantics,
    // rather implementation detail of the ImageBufferBackends that need separate management
    // of their context lifetime for purposes of drawing from the image buffer.
    if (auto* backend = m_backend.get())
        backend->flushContext();
}

bool ImageBuffer::flushDrawingContextAsync()
{
    // This function is only really useful for the Remote subclass.
    flushDrawingContext();
    return true;
}

void ImageBuffer::submitDrawingCommands()
{
    if (auto* backend = m_backend.get())
        backend->submitDrawingCommands();
}

void ImageBuffer::prepareForDisplay()
{
    if (auto* backend = m_backend.get())
        backend->prepareForDisplay();
}

#if USE(SKIA)
void ImageBuffer::useSpareSurfacesForDisplay()
{
    if (auto* backend = m_backend.get())
        backend->useSpareSurfacesForDisplay();
}
#endif

void ImageBuffer::setBackend(std::unique_ptr<ImageBufferBackend>&& backend)
{
    if (m_backend.get() == backend.get())
        return;

    m_backend = WTF::move(backend);
}

IntSize ImageBuffer::backendSize() const
{
    return m_parameters.backendSize();
}

std::optional<RenderingMode> ImageBuffer::getEffectiveRenderingModeForTesting() const
{
    if (!m_backend || is<NullImageBufferBackend>(*m_backend))
        return std::nullopt;
    return renderingMode();
}

RefPtr<NativeImage> ImageBuffer::copyNativeImage() const
{
    if (auto* backend = m_backend.get())
        return backend->copyNativeImage();
    return nullptr;
}

RefPtr<NativeImage> ImageBuffer::createNativeImageReference() const
{
    if (auto* backend = m_backend.get())
        return backend->createNativeImageReference();
    return nullptr;
}

bool ImageBuffer::isRemoteImageBufferProxy() const
{
    return false;
}

RefPtr<NativeImage> ImageBuffer::sinkIntoNativeImage()
{
    if (auto* backend = m_backend.get())
        return backend->sinkIntoNativeImage();
    return nullptr;
}

RefPtr<ImageBuffer> ImageBuffer::sinkIntoBufferForDifferentThread(RefPtr<ImageBuffer> buffer)
{
    if (!buffer)
        return nullptr;
    RELEASE_ASSERT(buffer->hasOneRef());
    return buffer->sinkIntoBufferForDifferentThread();
}

RefPtr<ImageBuffer> ImageBuffer::sinkIntoBufferForDifferentThread()
{
    RELEASE_ASSERT(hasOneRef());
    return this;
}

#if HAVE(IOSURFACE)
IOSurface* ImageBuffer::surface()
{
    return m_backend ? m_backend->surface() : nullptr;
}
#endif

#if USE(SKIA)
SkSurface* ImageBuffer::surface() const
{
    return m_backend ? m_backend->surface() : nullptr;
}
#endif

#if USE(CAIRO)
RefPtr<cairo_surface_t> ImageBuffer::createCairoSurface()
{
    auto* backend = m_backend.get();
    if (!backend)
        return nullptr;

    auto surface = backend->createCairoSurface();

    ref(); // Balanced by deref below.

    static cairo_user_data_key_t dataKey;
    cairo_surface_set_user_data(surface.get(), &dataKey, this, [](void *buffer) {
        static_cast<ImageBuffer*>(buffer)->deref();
    });

    return surface;
}
#endif

RefPtr<GraphicsLayerContentsDisplayDelegate> ImageBuffer::layerContentsDisplayDelegate()
{
    if (auto* backend = m_backend.get())
        return backend->layerContentsDisplayDelegate();
    return nullptr;
}

void ImageBuffer::releaseLayerContentsDisplayDelegate()
{
    if (auto* backend = m_backend.get())
        backend->releaseLayerContentsDisplayDelegate();
}

RefPtr<NativeImage> ImageBuffer::sinkIntoNativeImage(RefPtr<ImageBuffer> source)
{
    if (!source)
        return nullptr;
    return source->sinkIntoNativeImage();
}

void ImageBuffer::convertToLuminanceMask()
{
    if (auto* backend = m_backend.get())
        backend->convertToLuminanceMask();
}

void ImageBuffer::transformToColorSpace(const ColorSpace& newColorSpace)
{
    if (auto* backend = m_backend.get()) {
        backend->transformToColorSpace(newColorSpace);
        m_parameters.colorSpace = newColorSpace;
    }
}

bool ImageBuffer::supportedPixelBufferFormats(PixelFormat pixelFormat)
{
    switch (pixelFormat) {
    case PixelFormat::RGBA8:
    case PixelFormat::BGRA8:
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case PixelFormat::RGBA16F:
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case PixelFormat::RGBA16:
#endif
        return true;
    default:
        break;
    }
    return false;
}

RefPtr<PixelBuffer> ImageBuffer::getPixelBuffer(const PixelBufferFormat& destinationFormat, const IntRect& sourceRect, const ImageBufferAllocator& allocator) const
{
    ASSERT(supportedPixelBufferFormats(destinationFormat.pixelFormat));
    auto sourceRectScaled = sourceRect;
    sourceRectScaled.scale(resolutionScale());
    auto destination = allocator.createPixelBuffer(destinationFormat, sourceRectScaled.size());
    if (!destination)
        return nullptr;
    if (auto* backend = m_backend.get())
        backend->getPixelBuffer(sourceRectScaled, *destination);
    else
        destination->zeroFill();
    return destination;
}

void ImageBuffer::putPixelBuffer(const PixelBufferSourceView& pixelBuffer, const IntRect& sourceRect, const IntPoint& destinationPoint, AlphaPremultiplication destinationFormat)
{
    ASSERT(resolutionScale() == 1);
    auto* backend = m_backend.get();
    if (!backend)
        return;
    auto sourceRectScaled = sourceRect;
    sourceRectScaled.scale(resolutionScale());
    auto destinationPointScaled = destinationPoint;
    destinationPointScaled.scale(resolutionScale());
    backend->putPixelBuffer(pixelBuffer, sourceRectScaled, destinationPointScaled, destinationFormat);
}

bool ImageBuffer::isInUse() const
{
    if (auto* backend = m_backend.get())
        return backend->isInUse();
    return false;
}

void ImageBuffer::releaseGraphicsContext()
{
    if (auto* backend = m_backend.get())
        return backend->releaseGraphicsContext();
}

bool ImageBuffer::hasGraphicsContext() const
{
    if (auto* backend = m_backend.get())
        return backend->hasGraphicsContext();
    return false;
}

bool ImageBuffer::setVolatile()
{
    if (auto* backend = m_backend.get())
        return backend->setVolatile();

    return true; // Just claim we succeedded.
}

SetNonVolatileResult ImageBuffer::setNonVolatile()
{
    auto result = SetNonVolatileResult::Valid;
    if (auto* backend = m_backend.get())
        result = backend->setNonVolatile();

    if (m_hasForcedPurgeForTesting) {
        result = SetNonVolatileResult::Empty;
        m_hasForcedPurgeForTesting = false;
    }

    return result;
}

VolatilityState ImageBuffer::volatilityState() const
{
    if (auto* backend = m_backend.get())
        return backend->volatilityState();
    return VolatilityState::NonVolatile;
}

void ImageBuffer::setVolatilityState(VolatilityState volatilityState)
{
    if (auto* backend = m_backend.get())
        backend->setVolatilityState(volatilityState);
}

void ImageBuffer::setVolatileAndPurgeForTesting()
{
    releaseGraphicsContext();
    context().clearRect(FloatRect(FloatPoint::zero(), logicalSize()));
    releaseGraphicsContext();
    setVolatile();
    m_hasForcedPurgeForTesting = true;
}

std::unique_ptr<ThreadSafeImageBufferFlusher> ImageBuffer::createFlusher()
{
    if (auto* backend = m_backend.get())
        return backend->createFlusher();
    return nullptr;
}

std::optional<ImageBufferTransferHandle> SerializedImageBuffer::sinkIntoTransferHandle(std::unique_ptr<SerializedImageBuffer> buffer)
{
    if (!buffer)
        return std::nullopt;
    return buffer->sinkIntoTransferHandle();
}

RefPtr<ImageBuffer> ImageBuffer::createFromTransferHandle(const ImageBufferTransferHandle& handle, GraphicsClient* graphicsClient)
{
    if (!graphicsClient)
        return nullptr;
    return graphicsClient->createImageBufferFromTransferHandle(handle);
}

ImageBufferBackendSharing* ImageBuffer::toBackendSharing()
{
    if (auto* backend = m_backend.get())
        return backend->toBackendSharing();
    return nullptr;
}

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
std::optional<DynamicContentScalingDisplayList> ImageBuffer::dynamicContentScalingDisplayList()
{
    return std::nullopt;
}
#endif

void ImageBuffer::transferToNewContext(const ImageBufferCreationContext& context)
{
    if (auto* backend = m_backend.get())
        backend->transferToNewContext(context);
}

String ImageBuffer::debugDescription() const
{
    TextStream stream;
    stream << "ImageBuffer " << this << " " << renderingResourceIdentifier() << " " << logicalSize() << " " << resolutionScale() << "x " << renderingMode() << " backend " << ValueOrNull(m_backend.get());
    return stream.release();
}

TextStream& operator<<(TextStream& ts, const ImageBuffer& imageBuffer)
{
    ts << imageBuffer.debugDescription();
    return ts;
}

} // namespace WebCore
