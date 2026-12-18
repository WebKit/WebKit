/*
 * Copyright (C) 2014-2018 Apple Inc. All rights reserved.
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
#import "IOSurface.h"

#import "CVUtilities.h"
#import "ColorSpace.h"
#import "ColorSpaceCG.h"
#import "HostWindow.h"
#import "IOSurfacePool.h"
#import "ImageBufferBackend.h"
#import "Logging.h"
#import "NativeImage.h"
#import "PlatformScreen.h"
#import "ProcessCapabilities.h"
#import "ProcessIdentity.h"
#import "SharedMemory.h"
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/cf/CoreVideoSPI.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Assertions.h>
#import <wtf/CheckedArithmetic.h>
#import <wtf/EnumTraits.h>
#import <wtf/MachSendRight.h>
#import <wtf/MathExtras.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/cf/TypeCastsCF.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/TextStream.h>

#import "CoreVideoSoftLink.h"
#import <pal/cg/CoreGraphicsSoftLink.h>
#import <pal/cocoa/QuartzCoreSoftLink.h>

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/IOSurfaceAdditionsBefore.mm>)
#import <WebKitAdditions/IOSurfaceAdditionsBefore.mm>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(IOSurface);

static RetainPtr<NSString> surfaceNameToNSString(IOSurface::Name name)
{
    switch (name) {
    case IOSurface::Name::Default:
        return @"WebKit";
    case IOSurface::Name::DOM:
        return @"WebKit DOM";
    case IOSurface::Name::Canvas:
        return @"WebKit Canvas";
    case IOSurface::Name::GraphicsContextGL:
        return @"WebKit GraphicsContextGL";
    case IOSurface::Name::ImageBuffer:
        return @"WebKit ImageBuffer";
    case IOSurface::Name::ImageBufferShareableMapped:
        return @"WebKit ImageBufferShareableMapped";
    case IOSurface::Name::LayerBacking:
        return @"WebKit LayerBacking";
    case IOSurface::Name::MediaPainting:
        return @"WebKit MediaPainting";
    case IOSurface::Name::Snapshot:
        return @"WKWebView Snapshot";
    case IOSurface::Name::ShareableSnapshot:
        return @"WKWebView Snapshot (shareable)";
    case IOSurface::Name::ShareableLocalSnapshot:
        return @"WKWebView Snapshot (shareable local)";
    case IOSurface::Name::WebGPU:
        return @"WebKit WebGPU";
    }
}

std::unique_ptr<IOSurface> IOSurface::create(IOSurfacePool* pool, IntSize size, const ColorSpace& colorSpace, IOSurface::Name name, Format pixelFormat, UseLosslessCompression useLosslessCompression,
IOSurfaceOptions options)
{
    ASSERT(ProcessCapabilities::canUseAcceleratedBuffers());

    if (pool) {
        if (auto cachedSurface = pool->takeSurface(size, colorSpace, pixelFormat, useLosslessCompression)) {
            LOG_WITH_STREAM(IOSurface, stream << "IOSurface::create took from pool: " << *cachedSurface);
            if (cachedSurface->name() != name) {
                IOSurfaceSetValue(protect(cachedSurface->surface()).get(), kIOSurfaceName, surfaceNameToNSString(name).get());
                cachedSurface->setName(name);
            }
#if HAVE(IOSURFACE_ALPHA_CHANNEL_MODE)
            cachedSurface->setContentsAlphaPremultiplication(options.alphaPremultiplication);
#endif
            return cachedSurface;
        }
    }

    bool success = false;
    auto surface = std::unique_ptr<IOSurface>(new IOSurface(size, colorSpace, name, pixelFormat, useLosslessCompression, options, success));
    if (!success) {
        LOG(IOSurface, "IOSurface::create failed to create %dx%d surface", size.width(), size.height());
        return nullptr;
    }

    LOG_WITH_STREAM(IOSurface, stream << "IOSurface::create created " << *surface);
    return surface;
}

std::unique_ptr<IOSurface> IOSurface::createFromSendRight(const MachSendRight&& sendRight)
{
    ASSERT(ProcessCapabilities::canUseAcceleratedBuffers());

    auto surface = adoptCF(IOSurfaceLookupFromMachPort(sendRight.sendRight()));
    return IOSurface::createFromSurface(surface.get(), { });
}

template <unsigned bytesPerElement>
static std::unique_ptr<IOSurface> validateAndCreateFromUntrustedSurface(IOSurfaceRef surface)
{
    static_assert(bytesPerElement > 0);
    auto width = IOSurfaceGetWidth(surface);
    auto height = IOSurfaceGetHeight(surface);
    auto bytesPerRow = IOSurfaceGetBytesPerRow(surface);
    if (!width || !height || !bytesPerRow)
        return nullptr;
    auto maxSize = IOSurface::maximumSize();
    if (width > size_t(maxSize.width()) || height > size_t(maxSize.height()))
        return nullptr;
    auto rowBytes = CheckedSize { width } * bytesPerElement;
    if (rowBytes.hasOverflowed() || rowBytes.value() > bytesPerRow)
        return nullptr;
    auto totalBytes = CheckedSize { bytesPerRow } * height;
    auto allocSize = IOSurfaceGetAllocSize(surface);
    if (totalBytes.hasOverflowed() || totalBytes.value() > allocSize)
        return nullptr;

    return IOSurface::createFromSurface(surface, { });
}

std::unique_ptr<IOSurface> IOSurface::createFromUntrustedUncompressedWebKitSendRight(const MachSendRight&& sendRight)
{
    ASSERT(ProcessCapabilities::canUseAcceleratedBuffers());

    auto surface = adoptCF(IOSurfaceLookupFromMachPort(sendRight.sendRight()));
    if (!surface)
        return nullptr;

    unsigned pixelFormat = IOSurfaceGetPixelFormat(surface.get());
    switch (pixelFormat) {
    case kCVPixelFormatType_32BGRA:
    case kCVPixelFormatType_32RGBA:
#if ENABLE(PIXEL_FORMAT_RGB10)
    case kCVPixelFormatType_30RGBLEPackedWideGamut:
#endif
        return validateAndCreateFromUntrustedSurface<4>(surface.get());

#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case kCVPixelFormatType_64RGBAHalf:
        return validateAndCreateFromUntrustedSurface<8>(surface.get());
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case kCVPixelFormatType_64RGBALE:
        return validateAndCreateFromUntrustedSurface<8>(surface.get());
#endif

    default:
        break;
    }

    return { };
}

std::unique_ptr<IOSurface> IOSurface::createFromSurface(IOSurfaceRef surface, std::optional<ColorSpace>&& colorSpace)
{
    if (!surface)
        return nullptr;

    return std::unique_ptr<IOSurface>(new IOSurface(surface, WTF::move(colorSpace)));
}

std::unique_ptr<IOSurface> IOSurface::createFromImage(IOSurfacePool* pool, CGImageRef image)
{
    if (!image)
        return nullptr;

    size_t width = CGImageGetWidth(image);
    size_t height = CGImageGetHeight(image);

    auto surface = IOSurface::create(pool, IntSize(width, height), ColorSpace { CGImageGetColorSpace(image) }, Name::ImageBuffer);
    if (!surface)
        return nullptr;
    auto context = surface->createPlatformContext();
    CGContextDrawImage(context.get(), CGRectMake(0, 0, width, height), image);
    return surface;
}

void IOSurface::moveToPool(std::unique_ptr<IOSurface>&& surface, IOSurfacePool* pool)
{
    if (pool)
        pool->addSurface(WTF::move(surface));
}

// MARK: -

NODELETE static OSType coreVideoFormatFromIOSurfaceFormat(IOSurface::Format format, UseLosslessCompression useLosslessCompression)
{
    switch (format) {
    case IOSurface::Format::BGRX:
    case IOSurface::Format::BGRA:
        return useLosslessCompression == UseLosslessCompression::Yes ? static_cast<OSType>(kCVPixelFormatType_Lossless_32BGRA) : static_cast<OSType>(kCVPixelFormatType_32BGRA);
    case IOSurface::Format::YUV422:
        return static_cast<OSType>(kCVPixelFormatType_422YpCbCr8BiPlanarFullRange);
    case IOSurface::Format::RGBA:
    case IOSurface::Format::RGBX:
        // CoreVideo does not support allocation of RGBA surfaces: rdar://156609776.
        ASSERT_NOT_REACHED();
        return kCVPixelFormatType_32RGBA;
#if ENABLE(PIXEL_FORMAT_RGB10)
    case IOSurface::Format::RGB10:
        return useLosslessCompression == UseLosslessCompression::Yes ? static_cast<OSType>(kCVPixelFormatType_AGX_30RGBLEPackedWideGamut) : static_cast<OSType>(kCVPixelFormatType_30RGBLEPackedWideGamut);
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    case IOSurface::Format::RGB10A8:
        return useLosslessCompression == UseLosslessCompression::Yes ? static_cast<OSType>(kCVPixelFormatType_AGX_30RGBLE_8A_BiPlanar) : static_cast<OSType>(kCVPixelFormatType_30RGBLE_8A_BiPlanar);
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case IOSurface::Format::RGBA16F:
        return useLosslessCompression == UseLosslessCompression::Yes ? static_cast<OSType>(kCVPixelFormatType_Lossless_64RGBAHalf) : static_cast<OSType>(kCVPixelFormatType_64RGBAHalf);
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case IOSurface::Format::RGBA16:
        // CoreVideo has no lossless counterpart to kCVPixelFormatType_64RGBALE.
        return static_cast<OSType>(kCVPixelFormatType_64RGBALE);
#endif
    }

    ASSERT_NOT_REACHED();
    return 0;
}

#if HAVE(IOSURFACE_ALPHA_CHANNEL_MODE)
NODELETE static CFStringRef alphaChannelModeValue(AlphaPremultiplication alphaPremultiplication)
{
    return alphaPremultiplication == AlphaPremultiplication::Premultiplied ? kIOSurfaceAlphaChannelMode_PremultipliedAlpha : kIOSurfaceAlphaChannelMode_StraightAlpha;
}
#endif

static RetainPtr<IOSurfaceRef> createSurfaceViaCoreVideo(IntSize size, IOSurface::Name name, IOSurface::Format format, UseLosslessCompression useLosslessCompression)
{
    ASSERT(useLosslessCompression == UseLosslessCompression::Yes);

    // FIXME: WebKit shouldn't have to know about size limits: rdar://156866095.
    if (size.width() < 32 || size.height() < 32)
        return nullptr;

    auto coreVideoFormat = coreVideoFormatFromIOSurfaceFormat(format, useLosslessCompression);
    if (!CVIsCompressedPixelFormatAvailable(coreVideoFormat))
        return nullptr;

    RetainPtr<NSDictionary> additionalProperties = @{
        (id)kCVPixelBufferIOSurfacePropertiesKey: @{
#if PLATFORM(IOS_FAMILY)
            // FIXME: Determine what hardware/platforms this should be used on.
            (id)kIOSurfaceCacheMode: @(kIOMapWriteCombineCache),
#endif
            (id)kIOSurfaceName: surfaceNameToNSString(name).get()
        },
        @"IOSurfacePurgeable" : @YES, // FIXME: Use kCVPixelBufferIOSurfacePurgeableKey: rdar://156450702.
    };

    CVPixelBufferRef rawPixelBuffer = nullptr;
    CVReturn status = CVPixelBufferCreate(kCFAllocatorDefault, size.width(), size.height(), coreVideoFormat, (CFDictionaryRef)additionalProperties.get(), &rawPixelBuffer);
    if (status != kCVReturnSuccess) {
        RELEASE_LOG_ERROR(Layers, "IOSurface creation via CVPixelBufferCreate failed for size: (%d %d) and format: (%d) - error %d", size.width(), size.height(), std::to_underlying(format), status);
        return nullptr;
    }

    RetainPtr cvBuffer = adoptCF(rawPixelBuffer);
    return CVPixelBufferGetIOSurface(cvBuffer.get());
}

static NSDictionary *optionsForBiplanarSurface(IntSize size, unsigned pixelFormat, size_t firstPlaneBytesPerPixel, size_t secondPlaneBytesPerPixel, IOSurface::Name name)
{
    int width = size.width();
    int height = size.height();

    size_t firstPlaneBytesPerRow = IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, width * firstPlaneBytesPerPixel);
    size_t firstPlaneTotalBytes = IOSurfaceAlignProperty(kIOSurfaceAllocSize, height * firstPlaneBytesPerRow);

    size_t secondPlaneBytesPerRow = IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, width * secondPlaneBytesPerPixel);
    size_t secondPlaneTotalBytes = IOSurfaceAlignProperty(kIOSurfaceAllocSize, height * secondPlaneBytesPerRow);
    
    size_t totalBytes = firstPlaneTotalBytes + secondPlaneTotalBytes;
    ASSERT(totalBytes);

    NSArray *planeInfo = @[
        @{
            (id)kIOSurfacePlaneWidth: @(width),
            (id)kIOSurfacePlaneHeight: @(height),
            (id)kIOSurfacePlaneBytesPerRow: @(firstPlaneBytesPerRow),
            (id)kIOSurfacePlaneOffset: @(0),
            (id)kIOSurfacePlaneSize: @(firstPlaneTotalBytes)
        },
        @{
            (id)kIOSurfacePlaneWidth: @(width),
            (id)kIOSurfacePlaneHeight: @(height),
            (id)kIOSurfacePlaneBytesPerRow: @(secondPlaneBytesPerRow),
            (id)kIOSurfacePlaneOffset: @(firstPlaneTotalBytes),
            (id)kIOSurfacePlaneSize: @(secondPlaneTotalBytes)
        }
    ];

    return @{
        (id)kIOSurfaceWidth: @(width),
        (id)kIOSurfaceHeight: @(height),
        (id)kIOSurfacePixelFormat: @(pixelFormat),
        (id)kIOSurfaceAllocSize: @(totalBytes),
#if PLATFORM(IOS_FAMILY)
        (id)kIOSurfaceCacheMode: @(kIOMapWriteCombineCache),
#endif
        (id)kIOSurfacePlaneInfo: planeInfo,
        (id)kIOSurfaceName: surfaceNameToNSString(name).get()
    };
}

static NSDictionary *optionsForSurface(IntSize size, unsigned bitsPerPixel, unsigned pixelFormat, IOSurface::Name name)
{
    int width = size.width();
    int height = size.height();

    unsigned bytesPerElement = 4 * (bitsPerPixel / 32);
    unsigned bytesPerPixel = bytesPerElement;

    size_t bytesPerRow = IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, width * bytesPerPixel);
    ASSERT(bytesPerRow);

    size_t totalBytes = IOSurfaceAlignProperty(kIOSurfaceAllocSize, height * bytesPerRow);
    ASSERT(totalBytes);

    return @{
        (id)kIOSurfaceWidth: @(width),
        (id)kIOSurfaceHeight: @(height),
        (id)kIOSurfacePixelFormat: @(pixelFormat),
        (id)kIOSurfaceBytesPerElement: @(bytesPerElement),
        (id)kIOSurfaceBytesPerRow: @(bytesPerRow),
        (id)kIOSurfaceAllocSize: @(totalBytes),
#if PLATFORM(IOS_FAMILY)
        (id)kIOSurfaceCacheMode: @(kIOMapWriteCombineCache),
#endif
        (id)kIOSurfaceElementHeight: @(1),
        (id)kIOSurfaceName: surfaceNameToNSString(name).get()
    };
}

static NSDictionary *optionsFor32BitSurface(IntSize size, unsigned pixelFormat, IOSurface::Name name)
{
    return optionsForSurface(size, 32, pixelFormat, name);
}

#if ENABLE(PIXEL_FORMAT_RGBA16F) || ENABLE(PIXEL_FORMAT_RGBA16)
static NSDictionary *optionsFor64BitSurface(IntSize size, unsigned pixelFormat, IOSurface::Name name)
{
    return optionsForSurface(size, 64, pixelFormat, name);
}
#endif

static RetainPtr<IOSurfaceRef> createSurface(IntSize size, IOSurface::Name name, IOSurface::Format format)
{
    RetainPtr<NSDictionary> options;

    switch (format) {
    case IOSurface::Format::BGRX:
    case IOSurface::Format::BGRA:
        options = optionsFor32BitSurface(size, kCVPixelFormatType_32BGRA, name);
        break;
    case IOSurface::Format::YUV422:
        options = optionsForBiplanarSurface(size, kCVPixelFormatType_422YpCbCr8BiPlanarFullRange, 1, 1, name);
        break;
    case IOSurface::Format::RGBX:
    case IOSurface::Format::RGBA:
        options = optionsFor32BitSurface(size, kCVPixelFormatType_32RGBA, name);
        break;
#if ENABLE(PIXEL_FORMAT_RGB10)
    case IOSurface::Format::RGB10:
        options = optionsFor32BitSurface(size, kCVPixelFormatType_30RGBLEPackedWideGamut, name);
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    case IOSurface::Format::RGB10A8:
        options = optionsForBiplanarSurface(size, kCVPixelFormatType_30RGBLE_8A_BiPlanar, 4, 1, name);
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case IOSurface::Format::RGBA16F:
        options = optionsFor64BitSurface(size, kCVPixelFormatType_64RGBAHalf, name);
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case IOSurface::Format::RGBA16:
        options = optionsFor64BitSurface(size, kCVPixelFormatType_64RGBALE, name);
        break;
#endif
    }

    return adoptCF(IOSurfaceCreate((CFDictionaryRef)options.get()));
}

// MARK: -

IOSurface::IOSurface(IntSize size, const ColorSpace& colorSpace, IOSurface::Name name, Format format, UseLosslessCompression useLosslessCompression, IOSurfaceOptions options, bool& success)
    : m_format({ format, useLosslessCompression })
    , m_colorSpace(colorSpace)
    , m_knownIsVolatile(false)
    , m_size(size)
    , m_name(name)
{
    ASSERT(!success);
    ASSERT(!size.isEmpty());
#if !HAVE(IOSURFACE_ALPHA_CHANNEL_MODE)
    UNUSED_PARAM(options);
#endif

#if !HAVE(COREVIDEO_COMPRESSED_PIXEL_FORMAT_TYPES)
    useLosslessCompression = UseLosslessCompression::No;
#endif

#if ENABLE(PIXEL_FORMAT_RGBA16F)
    // FIXME: Remove when rdar://156761787 is resolved.
    if (format == IOSurface::Format::RGBA16F)
        useLosslessCompression = UseLosslessCompression::No;
#endif

#if ENABLE(PIXEL_FORMAT_RGBA16)
    // CoreVideo has no lossless counterpart to kCVPixelFormatType_64RGBALE.
    if (format == IOSurface::Format::RGBA16)
        useLosslessCompression = UseLosslessCompression::No;
#endif

    if (useLosslessCompression == UseLosslessCompression::Yes) {
        // We could allocate more formats via CoreVideo in future.
        m_surface = createSurfaceViaCoreVideo(size, name, format, useLosslessCompression);
        if (!m_surface)
            m_format = { format, UseLosslessCompression::No };
    }

    if (!m_surface)
        m_surface = createSurface(size, name, format);

    success = !!m_surface;
    if (success) {
        setColorSpaceProperty();
#if HAVE(IOSURFACE_ALPHA_CHANNEL_MODE)
        setContentsAlphaPremultiplication(options.alphaPremultiplication);
#endif
        m_totalBytes = IOSurfaceGetAllocSize(m_surface.get());
    } else
        RELEASE_LOG_ERROR(Layers, "IOSurface creation failed for size: (%d %d) and format: (%d)", size.width(), size.height(), std::to_underlying(format));
}

static std::optional<IOSurface::UsedFormat> formatFromSurface(IOSurfaceRef surface)
{
    unsigned pixelFormat = IOSurfaceGetPixelFormat(surface);
    if (pixelFormat == kCVPixelFormatType_32BGRA)
        return IOSurface::UsedFormat { IOSurface::Format::BGRA, UseLosslessCompression::No };

    if (pixelFormat == kCVPixelFormatType_Lossless_32BGRA)
        return IOSurface::UsedFormat { IOSurface::Format::BGRA, UseLosslessCompression::Yes };

    if (pixelFormat == kCVPixelFormatType_422YpCbCr8BiPlanarFullRange)
        return IOSurface::UsedFormat { IOSurface::Format::YUV422, UseLosslessCompression::No };

    if (pixelFormat == kCVPixelFormatType_32RGBA)
        return IOSurface::UsedFormat { IOSurface::Format::RGBA, UseLosslessCompression::No };

#if ENABLE(PIXEL_FORMAT_RGB10)
    if (pixelFormat == kCVPixelFormatType_30RGBLEPackedWideGamut)
        return IOSurface::UsedFormat { IOSurface::Format::RGB10, UseLosslessCompression::No };

    if (pixelFormat == kCVPixelFormatType_AGX_30RGBLEPackedWideGamut)
        return IOSurface::UsedFormat { IOSurface::Format::RGB10, UseLosslessCompression::Yes };
#endif

#if ENABLE(PIXEL_FORMAT_RGB10A8)
    if (pixelFormat == kCVPixelFormatType_30RGBLE_8A_BiPlanar)
        return IOSurface::UsedFormat { IOSurface::Format::RGB10A8, UseLosslessCompression::No };

    if (pixelFormat == kCVPixelFormatType_AGX_30RGBLE_8A_BiPlanar)
        return IOSurface::UsedFormat { IOSurface::Format::RGB10A8, UseLosslessCompression::Yes };
#endif

#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (pixelFormat == kCVPixelFormatType_64RGBAHalf)
        return IOSurface::UsedFormat { IOSurface::Format::RGBA16F, UseLosslessCompression::No };

    if (pixelFormat == kCVPixelFormatType_Lossless_64RGBAHalf)
        return IOSurface::UsedFormat { IOSurface::Format::RGBA16F, UseLosslessCompression::Yes };
#endif

#if ENABLE(PIXEL_FORMAT_RGBA16)
    if (pixelFormat == kCVPixelFormatType_64RGBALE)
        return IOSurface::UsedFormat { IOSurface::Format::RGBA16, UseLosslessCompression::No };
#endif

    return { };
}

IOSurface::IOSurface(IOSurfaceRef surface, std::optional<ColorSpace>&& colorSpace)
    : m_format(formatFromSurface(surface))
    , m_colorSpace(WTF::move(colorSpace))
    , m_surface(surface)
{
    m_size = IntSize(IOSurfaceGetWidth(surface), IOSurfaceGetHeight(surface));
    m_totalBytes = IOSurfaceGetAllocSize(surface);

    if (m_colorSpace)
        setColorSpaceProperty();
}

IOSurface::~IOSurface() = default;

NODELETE static constexpr IntSize fallbackMaxSurfaceDimension()
{
    // Match limits imposed by Core Animation. FIXME: should have API for this <rdar://problem/25454148>
#if PLATFORM(WATCHOS)
    constexpr int maxSurfaceDimension = 4 * 1024;
#elif PLATFORM(MAC)
    constexpr int maxSurfaceDimension = 32 * 1024;
#else
    constexpr int maxSurfaceDimension = 8 * 1024;
#endif
    return { maxSurfaceDimension, maxSurfaceDimension };
}

static IntSize computeMaximumSurfaceSize()
{
    auto maxSize = IntSize { clampTo<int>(IOSurfaceGetPropertyMaximum(kIOSurfaceWidth)), clampTo<int>(IOSurfaceGetPropertyMaximum(kIOSurfaceHeight)) };

    // On iOS, there's an additional 8K clamp in CA (rdar://101936907).
    // On some macOS VMs, IOSurfaceGetPropertyMaximum() returns INT_MAX (rdar://113661708).
    maxSize.clampToMaximumSize(fallbackMaxSurfaceDimension());

    if (maxSize.isZero())
        maxSize = fallbackMaxSurfaceDimension();

    return maxSize;
}

NODELETE static WTF::Atomic<IntSize>& surfaceMaximumSize()
{
    static WTF::Atomic<IntSize> maximumSize;
    return maximumSize;
}

void IOSurface::setMaximumSize(IntSize size)
{
    ASSERT(!size.isEmpty());
    surfaceMaximumSize().store(size);
}

IntSize IOSurface::maximumSize()
{
    auto size = surfaceMaximumSize().load();
    if (size.isEmpty()) {
        auto computedSize = computeMaximumSurfaceSize();
        surfaceMaximumSize().store(computedSize);
        return computedSize;
    }
    return size;
}

NODELETE static WTF::Atomic<size_t>& surfaceBytesPerRowAlignment()
{
    static WTF::Atomic<size_t> alignment = 0;
    return alignment;
}

size_t IOSurface::bytesPerRowAlignment()
{
    auto alignment = surfaceBytesPerRowAlignment().load();
    if (!alignment) {
        alignment = IOSurfaceGetPropertyAlignment(kIOSurfaceBytesPerRow);

        // A return value for IOSurfaceGetPropertyAlignment(kIOSurfaceBytesPerRow) of 1 is invalid.
        // See https://developer.apple.com/documentation/iosurface/1419453-iosurfacegetpropertyalignment?language=objc
        // This likely means that the sandbox is blocking access to the IOSurface IOKit class,
        // and that IOSurface::bytesPerRowAlignment() has been called before IOSurface::setBytesPerRowAlignment.
        if (alignment <= 1) {
            RELEASE_LOG_ERROR(Layers, "Sandbox does not allow IOSurface IOKit access.");
            // 64 bytes is currently the alignment on all platforms.
            alignment = 64;
        }

        surfaceBytesPerRowAlignment().store(alignment);
    }
    return alignment;
}

void IOSurface::setBytesPerRowAlignment(size_t bytesPerRowAlignment)
{
    surfaceBytesPerRowAlignment().store(bytesPerRowAlignment);
}

MachSendRight IOSurface::createSendRight() const
{
    return MachSendRight::adopt(IOSurfaceCreateMachPort(m_surface.get()));
}

RetainPtr<id> IOSurface::asCAIOSurfaceLayerContents() const
{
    // CAIOSurface keeps most of the server-side rendering ojects alive,
    // but doesn't mark the IOSurface as in-use. We can retain it for efficiency
    // without breaking use-counting.
    if (PAL::canLoad_QuartzCore_CAIOSurfaceCreate()) {
        auto result = adoptCF(CAIOSurfaceCreate(m_surface.get()));
#if HAVE(SUPPORT_HDR_DISPLAY)
        // Force CA to reload the headroom, since this doesn't happen automatically.
        if (m_contentEDRHeadroom && *m_contentEDRHeadroom != 1 && PAL::canLoad_QuartzCore_CAIOSurfaceReloadColorAttributes())
            CAIOSurfaceReloadColorAttributes(result.get());
#endif
        return bridge_id_cast(WTF::move(result));
    }
    return asLayerContents();
}

RetainPtr<CGImageRef> IOSurface::createImage(CGContextRef context)
{
    ASSERT(CGIOSurfaceContextGetSurface(context) == m_surface);
    return adoptCF(CGIOSurfaceContextCreateImage(context));
}

NODELETE static std::optional<CGImageAlphaInfo> alphaInfoForNativeImage(const IOSurface& surface, IOSurface::ShouldForceOpaque shouldForceOpaque)
{
#if ENABLE(PIXEL_FORMAT_RGBA16F) || ENABLE(PIXEL_FORMAT_RGBA16)
    // A 64-bit surface always uses IOSurface::Format::RGBA16F or RGBA16 regardless of whether
    // its contents are opaque, so bitmapConfiguration() assumes premultiplied alpha.
    // Callers presenting opaque contents must force the alpha channel to be ignored;
    // otherwise (e.g. a premultiplied WebGPU canvas) the alpha must be preserved so
    // the contents composite transparently.
    bool formatCannotEncodeOpacity = false;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    formatCannotEncodeOpacity = formatCannotEncodeOpacity || surface.pixelFormat() == IOSurface::Format::RGBA16F;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    formatCannotEncodeOpacity = formatCannotEncodeOpacity || surface.pixelFormat() == IOSurface::Format::RGBA16;
#endif
    if (shouldForceOpaque == IOSurface::ShouldForceOpaque::Yes && formatCannotEncodeOpacity)
        return kCGImageAlphaNoneSkipLast;
#else
    UNUSED_PARAM(surface);
    UNUSED_PARAM(shouldForceOpaque);
#endif
    return std::nullopt;
}

RefPtr<NativeImage> IOSurface::createNativeImage(ShouldForceOpaque shouldForceOpaque)
{
    RetainPtr<CGContextRef> cgContext { createPlatformContext(0, alphaInfoForNativeImage(*this, shouldForceOpaque)) };
    if (!cgContext)
        return nullptr;

    return NativeImage::create(createImage(cgContext.get()));
}

void IOSurface::withNativeImage(ShouldForceOpaque shouldForceOpaque, NOESCAPE const Function<void(NativeImage*)>& function)
{
    RetainPtr<CGContextRef> cgContext { createPlatformContext(0, alphaInfoForNativeImage(*this, shouldForceOpaque)) };
    if (!cgContext)
        return function(nullptr);

    RefPtr image = NativeImage::create(createImage(cgContext.get()));
    function(image.get());
    image = nullptr;
}

NODELETE static bool canCreateCGImageFromCVPixelBuffer(IOSurfaceRef surface)
{
    // The formats createCGImageFromCVPixelBuffer() reads.
    switch (IOSurfaceGetPixelFormat(surface)) {
    case kCVPixelFormatType_32BGRA:
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case kCVPixelFormatType_64RGBAHalf:
#endif
        return true;
    default:
        return false;
    }
}

static RetainPtr<CGImageRef> createImageReferenceWithAlphaInfo(IOSurface& surface, CGContextRef context, CGImageAlphaInfo alphaInfo)
{
    ASSERT(canCreateCGImageFromCVPixelBuffer(surface.surface()));
    // Like CGIOSurfaceContextCreateImageReference(), completes the drawing of the context, so the
    // image reads the drawn contents.
    CGContextFlush(context);

    auto pixelBuffer = createCVPixelBuffer(surface.surface());
    if (!pixelBuffer)
        return nullptr;
    auto contentHeadroom = Headroom::None;
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (auto surfaceHeadroom = surface.contentEDRHeadroom())
        contentHeadroom = Headroom { *surfaceHeadroom };
#endif
    return createCGImageFromCVPixelBuffer(WTF::move(*pixelBuffer), alphaInfo, protect(surface.colorSpace().platformColorSpace()), contentHeadroom);
}

RetainPtr<CGImageRef> IOSurface::sinkIntoImage(std::unique_ptr<IOSurface> surface, RetainPtr<CGContextRef> context)
{
    if (!context)
        context = surface->createPlatformContext();
    if (!context)
        return nullptr;
    ASSERT(CGIOSurfaceContextGetSurface(context.get()) == surface->m_surface);
    // CGIOSurfaceContextCreateImageReference() creates the image with premultiplied alpha whenever the
    // context has an alpha info other than none, so the image of an opaque surface would have alpha.
    // The image created here retains the IOSurfaceRef. The IOSurface is destroyed when this returns
    // instead of being returned to a pool, so nothing reuses the surface or makes it volatile while
    // the image lives.
    if (canCreateCGImageFromCVPixelBuffer(surface->surface())) {
        auto alphaInfo = static_cast<CGImageAlphaInfo>(surface->bitmapConfiguration().bitmapInfo & kCGBitmapAlphaInfoMask);
        if (RetainPtr image = createImageReferenceWithAlphaInfo(*surface, context.get(), alphaInfo))
            return image;
    }
    return adoptCF(CGIOSurfaceContextCreateImageReference(context.get()));
}

IOSurface::BitmapConfiguration IOSurface::bitmapConfiguration() const
{
    auto bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedFirst) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Host);

    size_t bitsPerComponent = 8;

    ASSERT(m_format);

    switch (m_format ? m_format->format : Format::BGRA) {
    case Format::BGRX:
        bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Host);
        break;
    case Format::BGRA:
        break;
    case Format::YUV422:
        ASSERT_NOT_REACHED();
        break;
    case Format::RGBX:
        bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Host);
        break;
    case Format::RGBA:
        break;
#if ENABLE(PIXEL_FORMAT_RGB10)
    case Format::RGB10:
        // A half-float format will be used if CG needs to read back the IOSurface contents,
        // but for an IOSurface-to-IOSurface copy, there should be no conversion.
        bitsPerComponent = 16;
        bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder16Host) | static_cast<CGBitmapInfo>(kCGBitmapFloatComponents);
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    case Format::RGB10A8:
        // A half-float format will be used if CG needs to read back the IOSurface contents,
        // but for an IOSurface-to-IOSurface copy, there should be no conversion.
        bitsPerComponent = 16;
        bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder16Host) | static_cast<CGBitmapInfo>(kCGBitmapFloatComponents);
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case Format::RGBA16:
        bitsPerComponent = 16;
        bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder16Little);
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case Format::RGBA16F:
        bitsPerComponent = 16;
        bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder16Host) | static_cast<CGBitmapInfo>(kCGBitmapFloatComponents);
        break;
#endif
    }

    return { bitmapInfo, bitsPerComponent };
}

RetainPtr<CGContextRef> IOSurface::createCompatibleBitmap(unsigned width, unsigned height)
{
    auto configuration = bitmapConfiguration();
    auto bitsPerPixel = configuration.bitsPerComponent * 4;
    auto bytesPerRow = roundUpToMultipleOfNonPowerOfTwo(bytesPerRowAlignment(), width * (bitsPerPixel / 8));

    ensureColorSpace();
    return adoptCF(CGBitmapContextCreate(NULL, width, height, configuration.bitsPerComponent, bytesPerRow, protect(m_colorSpace->platformColorSpace()).get(), configuration.bitmapInfo));
}

RetainPtr<CGContextRef> IOSurface::createPlatformContext(PlatformDisplayID displayID, std::optional<CGImageAlphaInfo> overrideAlphaInfo, bool useWebKitBehavior)
{
    auto configuration = bitmapConfiguration();
    if (overrideAlphaInfo)
        configuration.bitmapInfo = (configuration.bitmapInfo & ~kCGBitmapAlphaInfoMask) | *overrideAlphaInfo;
    auto bitsPerPixel = configuration.bitsPerComponent * 4;

    RetainPtr<CFDictionaryRef> options;
    if (useWebKitBehavior) {
        const void* keys[] = { CFSTR("useWebKitBehavior") };
        const void* values[] = { kCFBooleanTrue };
        options = adoptCF(CFDictionaryCreate(kCFAllocatorDefault, keys, values, std::size(keys), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    }

    ensureColorSpace();
    RetainPtr cgContext = adoptCF(CGIOSurfaceContextCreateWithOptions(m_surface.get(), m_size.width(), m_size.height(), configuration.bitsPerComponent, bitsPerPixel, protect(m_colorSpace->platformColorSpace()).get(), configuration.bitmapInfo, options.get()));

#if PLATFORM(MAC)
    if (auto displayMask = primaryOpenGLDisplayMask()) {
        if (displayID)
            displayMask = displayMaskForDisplay(displayID);
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        CGIOSurfaceContextSetDisplayMask(cgContext.get(), displayMask); // NOLINT
ALLOW_DEPRECATED_DECLARATIONS_END
    }
#else
    UNUSED_PARAM(displayID);
#endif
#if HAVE(CG_CONTEXT_SET_OWNER_IDENTITY)
    if (m_resourceOwner && CGContextSetOwnerIdentity)
        CGContextSetOwnerIdentity(cgContext.get(), m_resourceOwner.taskIdToken());
#endif
    return cgContext;
}

void IOSurface::releaseCGIOSurfaceContextResources()
{
    CABackingStoreCollectBlocking();
}

std::optional<IOSurface::LockAndContext> IOSurface::createBitmapPlatformContext()
{
    auto locker = lock<AccessMode::ReadWrite>();
    if (!locker)
        return std::nullopt;
    auto configuration = bitmapConfiguration();
    auto size = this->size();

    auto context = adoptCF(CGBitmapContextCreate(locker->surfaceBaseAddress(), size.width(), size.height(), configuration.bitsPerComponent, bytesPerRow(), protect(colorSpace().platformColorSpace()).get(), configuration.bitmapInfo));
    if (!context) {
        RELEASE_LOG_ERROR(IOSurface, "IOSurface::createBitmapPlatformContext: Failed to create bitmap context for IOSurface %x (size %d x %d), bitsPerComponent %lu, bytesPerRow %lu", surfaceID(), size.width(), size.height(), configuration.bitsPerComponent, bytesPerRow());
        return std::nullopt;
    }
    return LockAndContext { WTF::move(*locker), WTF::move(context) };
}

SetNonVolatileResult IOSurface::state() const
{
    if (m_knownIsVolatile.has_value() && !*m_knownIsVolatile)
        return SetNonVolatileResult::Valid;
    uint32_t currentState = 0;
    IOReturn ret = IOSurfaceSetPurgeable(m_surface.get(), kIOSurfacePurgeableKeepCurrent, &currentState);
    if (ret != kIOReturnSuccess) {
        ASSERT_NOT_REACHED();
        m_knownIsVolatile = std::nullopt;
        return SetNonVolatileResult::Valid;
    }
    m_knownIsVolatile = currentState != kIOSurfacePurgeableNonVolatile;
    return currentState == kIOSurfacePurgeableEmpty ? SetNonVolatileResult::Empty : SetNonVolatileResult::Valid;
}

IOSurfaceSeed IOSurface::seed() const
{
    return IOSurfaceGetSeed(m_surface.get());
}

bool IOSurface::isVolatile() const
{
    if (!m_knownIsVolatile)
        (void) state();
    return m_knownIsVolatile.value_or(false);
}

SetNonVolatileResult IOSurface::setVolatile(bool isVolatile)
{
    if (!isVolatile && m_knownIsVolatile.has_value() && !*m_knownIsVolatile)
        return SetNonVolatileResult::Valid;
    uint32_t previousState = 0;
    IOReturn ret = IOSurfaceSetPurgeable(m_surface.get(), isVolatile ? kIOSurfacePurgeableVolatile : kIOSurfacePurgeableNonVolatile, &previousState);
    if (ret != kIOReturnSuccess) {
        ASSERT_NOT_REACHED();
        m_knownIsVolatile = std::nullopt;
        return SetNonVolatileResult::Valid;
    }
    m_knownIsVolatile = isVolatile;
    return previousState == kIOSurfacePurgeableEmpty ? SetNonVolatileResult::Empty : SetNonVolatileResult::Valid;
}

ColorSpace IOSurface::colorSpace()
{
    ensureColorSpace();
    return *m_colorSpace;
}

IOSurfaceID IOSurface::surfaceID() const
{
    return IOSurfaceGetID(m_surface.get());
}

size_t IOSurface::bytesPerRow() const
{
    return IOSurfaceGetBytesPerRow(m_surface.get());
}

bool IOSurface::isInUse() const
{
    return IOSurfaceIsInUse(m_surface.get());
}

#if HAVE(IOSURFACE_ACCELERATOR)

bool IOSurface::allowConversionFromFormatToFormat(Format sourceFormat, Format destFormat)
{
#if ENABLE(PIXEL_FORMAT_RGB10)
    if (sourceFormat == Format::RGB10 && destFormat == Format::YUV422)
        return false;
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    if (sourceFormat == Format::RGB10A8 && destFormat == Format::YUV422)
        return false;
#endif

    return true;
}

void IOSurface::convertToFormat(IOSurfacePool* pool, std::unique_ptr<IOSurface>&& inSurface, Name name, Format format, WTF::Function<void(std::unique_ptr<IOSurface>)>&& callback)
{
    static IOSurfaceAcceleratorRef accelerator;
    if (!accelerator) {
        IOSurfaceAcceleratorRef newAccelerator = nullptr;
        IOSurfaceAcceleratorCreate(nullptr, nullptr, &newAccelerator);

        if (!newAccelerator) {
            callback(nullptr);
            return;
        }

        // Without a run loop source, the accelerator can never deliver a completion, so
        // don't cache it; every subsequent transform would silently never complete.
        auto runLoopSource = IOSurfaceAcceleratorGetRunLoopSource(newAccelerator);
        if (!runLoopSource) {
            RELEASE_LOG_ERROR(IOSurface, "IOSurface::convertToFormat: failed to get a run loop source for the accelerator");
            CFRelease(newAccelerator);
            callback(nullptr);
            return;
        }

        CFRunLoopAddSource(CFRunLoopGetMain(), runLoopSource, kCFRunLoopDefaultMode);
        accelerator = newAccelerator;
    }

    if (inSurface->pixelFormat() == format) {
        callback(WTF::move(inSurface));
        return;
    }

    auto destinationSurface = IOSurface::create(pool, inSurface->size(), inSurface->colorSpace(), name, format);
    if (!destinationSurface) {
        callback(nullptr);
        return;
    }

    IOSurfaceRef destinationIOSurfaceRef = destinationSurface->surface();
    IOSurfaceAcceleratorCompletion completion;
    completion.completionRefCon = new WTF::Function<void(std::unique_ptr<IOSurface>)> (WTF::move(callback));
    completion.completionRefCon2 = destinationSurface.release();
    completion.completionCallback = [](void *completionRefCon, IOReturn result, void * completionRefCon2) {
        auto* callback = static_cast<WTF::Function<void(std::unique_ptr<IOSurface>)>*>(completionRefCon);
        auto destinationSurface = std::unique_ptr<IOSurface>(static_cast<IOSurface*>(completionRefCon2));

        (*callback)(result == kIOReturnSuccess ? WTF::move(destinationSurface) : nullptr);
        delete callback;
    };

    NSDictionary *options = @{ (id)PAL::kIOSurfaceAcceleratorUnwireSurfaceKey : @YES };

    IOReturn ret = IOSurfaceAcceleratorTransformSurface(accelerator, inSurface->surface(), destinationIOSurfaceRef, (CFDictionaryRef)options, nullptr, &completion, nullptr, nullptr);
    if (ret != kIOReturnSuccess) {
        RELEASE_LOG_ERROR(IOSurface, "IOSurface::convertToFormat: IOSurfaceAcceleratorTransformSurface failed for size (%d, %d), error %d", inSurface->size().width(), inSurface->size().height(), ret);
        completion.completionCallback(completion.completionRefCon, ret, completion.completionRefCon2);
        return;
    }
}

#endif // HAVE(IOSURFACE_ACCELERATOR)

#if HAVE(IOSURFACE_ALPHA_CHANNEL_MODE)
void IOSurface::setContentsAlphaPremultiplication(std::optional<AlphaPremultiplication> alphaPremultiplication)
{
    if (m_contentsAlphaPremultiplication == alphaPremultiplication)
        return;
    m_contentsAlphaPremultiplication = alphaPremultiplication;
    if (!alphaPremultiplication) {
        IOSurfaceRemoveValue(m_surface.get(), kIOSurfaceAlphaChannelMode);
        return;
    }
    IOSurfaceSetValue(m_surface.get(), kIOSurfaceAlphaChannelMode, alphaChannelModeValue(*alphaPremultiplication));
}
#endif

void IOSurface::setOwnershipIdentity(const ProcessIdentity& resourceOwner)
{
    ASSERT(resourceOwner);
    m_resourceOwner = resourceOwner;
    setOwnershipIdentity(m_surface.get(), resourceOwner);
}

void IOSurface::setOwnershipIdentity(IOSurfaceRef surface, const ProcessIdentity& resourceOwner)
{
#if HAVE(IOSURFACE_SET_OWNERSHIP_IDENTITY) && HAVE(TASK_IDENTITY_TOKEN)
#if ASSERT_ENABLED
    ASSERT(surface);
    if (!isMemoryAttributionDisabled())
        ASSERT(resourceOwner);
#endif

    if (!resourceOwner)
        return;
    task_id_token_t ownerTaskIdToken = resourceOwner.taskIdToken();
    auto result = IOSurfaceSetOwnershipIdentity(surface, ownerTaskIdToken, kIOSurfaceMemoryLedgerTagGraphics, 0);
    if (result != kIOReturnSuccess)
        RELEASE_LOG_ERROR(IOSurface, "IOSurface::setOwnershipIdentity: Failed to claim ownership of IOSurface %x, task id token: %d, error: %d", IOSurfaceGetID(surface), (int)ownerTaskIdToken, result);
#else
    UNUSED_PARAM(surface);
    UNUSED_PARAM(resourceOwner);
#endif
}

void IOSurface::setColorSpaceProperty()
{
    ASSERT(m_colorSpace);
    auto colorSpaceProperties = adoptCF(CGColorSpaceCopyPropertyList(protect(m_colorSpace->platformColorSpace()).get()));
    IOSurfaceSetValue(m_surface.get(), kIOSurfaceColorSpace, colorSpaceProperties.get());
}

void IOSurface::ensureColorSpace()
{
    if (m_colorSpace)
        return;

    m_colorSpace = surfaceColorSpace().value_or(ColorSpace::SRGB());
}

#if HAVE(SUPPORT_HDR_DISPLAY)
void IOSurface::setContentEDRHeadroom(float headroom)
{
    if (m_contentEDRHeadroom && headroom == m_contentEDRHeadroom)
        return;

    LOG_WITH_STREAM(HDR, stream << "IOSurface::setContentEDRHeadroom " << this << " " << headroom);
    m_contentEDRHeadroom = headroom;
    IOSurfaceSetValue(m_surface.get(), kIOSurfaceContentHeadroom, @(headroom));
}

std::optional<float> IOSurface::contentEDRHeadroom() const
{
    return m_contentEDRHeadroom;
}

void IOSurface::loadContentEDRHeadroom()
{
    m_contentEDRHeadroom = 1;
    if (auto valueNumber = dynamic_cf_cast<CFNumberRef>(adoptCF(IOSurfaceCopyValue(m_surface.get(), kIOSurfaceContentHeadroom))))
        CFNumberGetValue(valueNumber.get(), kCFNumberFloat32Type, &m_contentEDRHeadroom.value());
}
#endif

std::optional<ColorSpace> IOSurface::surfaceColorSpace() const
{
    auto propertyList = adoptCF(IOSurfaceCopyValue(m_surface.get(), kIOSurfaceColorSpace));
    if (!propertyList)
        return { };
    
    auto colorSpaceCF = adoptCF(CGColorSpaceCreateWithPropertyList(propertyList.get()));
    if (!colorSpaceCF)
        return { };
    
    return ColorSpace { colorSpaceCF };
}

IOSurface::Name IOSurface::nameForRenderingPurpose(RenderingPurpose purpose)
{
    switch (purpose) {
    case RenderingPurpose::Unspecified:
        return Name::ImageBufferShareableMapped;

    case RenderingPurpose::Canvas:
        return Name::Canvas;

    case RenderingPurpose::DOM:
        return Name::DOM;

    case RenderingPurpose::LayerBacking:
        return Name::LayerBacking;

    case RenderingPurpose::Snapshot:
        return Name::Snapshot;

    case RenderingPurpose::ShareableSnapshot:
        return Name::ShareableSnapshot;

    case RenderingPurpose::ShareableLocalSnapshot:
        return Name::ShareableLocalSnapshot;

    case RenderingPurpose::MediaPainting:
        return Name::MediaPainting;
    }

    return Name::Default;
}

TextStream& operator<<(TextStream& ts, IOSurface::Format format)
{
    switch (format) {
    case IOSurface::Format::BGRX:
        ts << "BGRX"_s;
        break;
    case IOSurface::Format::BGRA:
        ts << "BGRA"_s;
        break;
    case IOSurface::Format::YUV422:
        ts << "YUV422"_s;
        break;
    case IOSurface::Format::RGBX:
        ts << "RGBX"_s;
        break;
    case IOSurface::Format::RGBA:
        ts << "RGBA"_s;
        break;
#if ENABLE(PIXEL_FORMAT_RGB10)
    case IOSurface::Format::RGB10:
        ts << "RGB10"_s;
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    case IOSurface::Format::RGB10A8:
        ts << "RGB10A8"_s;
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case IOSurface::Format::RGBA16F:
        ts << "RGBA16F"_s;
        break;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case IOSurface::Format::RGBA16:
        ts << "RGBA16"_s;
        break;
#endif
    }
    return ts;
}

TextStream& operator<<(TextStream& ts, const IOSurface& surface)
{
    return ts << "IOSurface "_s << surface.surfaceID() << " name "_s << [surfaceNameToNSString(surface.name()) UTF8String] << " size "_s << surface.size() << " format "_s << (surface.m_format ? surface.m_format->format : IOSurface::Format::BGRX)
        << " compressed " << (surface.m_format ? (surface.m_format->useLosslessCompression == UseLosslessCompression::Yes) : false) << " state "_s << surface.state();
}

} // namespace WebCore

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/IOSurfaceAdditionsAfter.mm>)
#import <WebKitAdditions/IOSurfaceAdditionsAfter.mm>
#endif
