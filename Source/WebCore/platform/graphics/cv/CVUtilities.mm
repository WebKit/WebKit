/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#import "CVUtilities.h"

#import "CMUtilities.h"
#import "ColorSpace.h"
#import "ColorSpaceCG.h"
#import "FourCC.h"
#import "IOSurface.h"
#import "ImageTypes.h"
#import "ImageUtilities.h"
#import "Logging.h"
#import "PixelBufferConverterCV.h"
#import "PlanarImageConverterCV.h"
#import "RealtimeVideoUtilities.h"
#import "VideoFrame.h"
#import <Accelerate/Accelerate.h>
#import <array>
#import <pal/spi/cf/CoreVideoSPI.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <wtf/CheckedArithmetic.h>
#import <wtf/Scope.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cf/TypeCastsCF.h>

#import "CoreVideoSoftLink.h"

namespace WebCore {

static std::expected<RetainPtr<CVPixelBufferPoolRef>, CVReturn> createBufferPool(unsigned minimumBufferCount, NSDictionary *pixelAttributes)
{
    NSDictionary *poolOptions = nullptr;
    if (minimumBufferCount) {
        poolOptions = @{
            (__bridge NSString *)kCVPixelBufferPoolMinimumBufferCountKey : @(minimumBufferCount)
        };
    }
    CVPixelBufferPoolRef pool = nullptr;
    auto status = CVPixelBufferPoolCreate(kCFAllocatorDefault, (__bridge CFDictionaryRef)poolOptions, (__bridge CFDictionaryRef)pixelAttributes, &pool);
    if (status != kCVReturnSuccess || !pool)
        return makeUnexpected(status);
    return adoptCF(pool);
}

std::expected<RetainPtr<CVPixelBufferPoolRef>, CVReturn> createIOSurfaceCVPixelBufferPool(size_t width, size_t height, OSType format, unsigned minimumBufferCount, bool isCGImageCompatible)
{
    return createBufferPool(minimumBufferCount, @{
        (__bridge NSString *)kCVPixelBufferWidthKey : @(width),
        (__bridge NSString *)kCVPixelBufferHeightKey : @(height),
        (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey : @(format),
        (__bridge NSString *)kCVPixelBufferCGImageCompatibilityKey : isCGImageCompatible ? @YES : @NO,
#if PLATFORM(MAC)
        (__bridge NSString *)kCVPixelBufferOpenGLCompatibilityKey : @YES,
#endif
        (__bridge NSString *)kCVPixelBufferIOSurfacePropertiesKey : @{ }
    });
}

std::expected<RetainPtr<CVPixelBufferPoolRef>, CVReturn> createInMemoryCVPixelBufferPool(size_t width, size_t height, OSType format, unsigned minimumBufferCount, bool isCGImageCompatible)
{
    return createBufferPool(minimumBufferCount, @{
        (__bridge NSString *)kCVPixelBufferWidthKey : @(width),
        (__bridge NSString *)kCVPixelBufferHeightKey : @(height),
        (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey : @(format),
        (__bridge NSString *)kCVPixelBufferCGImageCompatibilityKey : isCGImageCompatible ? @YES : @NO,
#if PLATFORM(MAC)
        (__bridge NSString *)kCVPixelBufferOpenGLCompatibilityKey : @YES,
#endif
    });
}

std::expected<RetainPtr<CVPixelBufferPoolRef>, CVReturn> createCVPixelBufferPool(size_t width, size_t height, OSType format, unsigned minimumBufferCount, bool isCGImageCompatible, bool shouldUseIOSurfacePool)
{
    return shouldUseIOSurfacePool ? createIOSurfaceCVPixelBufferPool(width, height, format, minimumBufferCount, isCGImageCompatible) : createInMemoryCVPixelBufferPool(width, height, format, minimumBufferCount, isCGImageCompatible);
}

std::expected<RetainPtr<CVPixelBufferRef>, CVReturn> createCVPixelBufferFromPool(CVPixelBufferPoolRef pixelBufferPool, unsigned maxBufferSize)
{
    CVPixelBufferRef pixelBuffer = nullptr;
    CVReturn status;
    if (!maxBufferSize)
        status = CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pixelBufferPool, &pixelBuffer);
    else {
        auto *auxiliaryAttributes = @{ (__bridge NSString *)kCVPixelBufferPoolAllocationThresholdKey : @(maxBufferSize) };
        status = CVPixelBufferPoolCreatePixelBufferWithAuxAttributes(kCFAllocatorDefault, pixelBufferPool, (__bridge CFDictionaryRef)auxiliaryAttributes, &pixelBuffer);
    }
    if (status != kCVReturnSuccess || !pixelBuffer)
        return makeUnexpected(status);
    return adoptCF(pixelBuffer);
}

static CFDictionaryRef pixelBufferCreationOptions(IOSurfaceRef surface)
{
#if PLATFORM(MAC)
    auto format = IOSurfaceGetPixelFormat(surface);
    if (format == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange || format == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) {
        // YUV formats might contain extra pixels due to block size. Define the picture position
        // in the buffer as the default top-left position. The caller might use the pixel buffer
        // with APIs that expect the properties.
        constexpr size_t macroblockSize = 16;
        auto width = IOSurfaceGetWidth(surface);
        auto height = IOSurfaceGetHeight(surface);
        auto extendedRight = roundUpToMultipleOf(macroblockSize, width) - width;
        auto extendedBottom = roundUpToMultipleOf(macroblockSize, height) - height;
        if ((IOSurfaceGetBytesPerRowOfPlane(surface, 0) >= width + extendedRight)
            && (IOSurfaceGetBytesPerRowOfPlane(surface, 1) >= width + extendedRight)
            && (IOSurfaceGetAllocSize(surface) >= (height + extendedBottom) * IOSurfaceGetBytesPerRowOfPlane(surface, 0) * 3 / 2)) {
            return (__bridge CFDictionaryRef) @{
                (__bridge NSString *)kCVPixelBufferOpenGLCompatibilityKey : @YES,
                (__bridge NSString *)kCVPixelBufferExtendedPixelsRightKey : @(extendedRight),
                (__bridge NSString *)kCVPixelBufferExtendedPixelsBottomKey : @(extendedBottom)
            };
        }
    }
#else
    UNUSED_PARAM(surface);
#endif
    return (__bridge CFDictionaryRef) @{
#if PLATFORM(MAC)
        (__bridge NSString *)kCVPixelBufferOpenGLCompatibilityKey : @YES
#endif
    };
}

std::expected<RetainPtr<CVPixelBufferRef>, CVReturn> createCVPixelBuffer(IOSurfaceRef surface)
{
    CVPixelBufferRef pixelBuffer = nullptr;
    auto status = CVPixelBufferCreateWithIOSurface(kCFAllocatorDefault, surface, RetainPtr { pixelBufferCreationOptions(surface) }.get(), &pixelBuffer);
    if (status != kCVReturnSuccess || !pixelBuffer) {
        RELEASE_LOG_ERROR(WebRTC, "createCVPixelBuffer failed with IOSurface status=%d, pixelBuffer=%p", (int)status, pixelBuffer);
        return makeUnexpected(status);
    }
    return adoptCF(pixelBuffer);
}

RetainPtr<CGColorSpaceRef> createCGColorSpaceForCVPixelBuffer(CVPixelBufferRef buffer)
{
    if (RetainPtr colorSpace = dynamic_cf_cast<CGColorSpaceRef>(CVBufferGetAttachment(buffer, kCVImageBufferCGColorSpaceKey, nullptr)))
        return colorSpace;

    RetainPtr<CFDictionaryRef> attachments;
#if HAVE(CVBUFFERCOPYATTACHMENTS)
    attachments = adoptCF(CVBufferCopyAttachments(buffer, kCVAttachmentMode_ShouldPropagate));
#else
    attachments = CVBufferGetAttachments(buffer, kCVAttachmentMode_ShouldPropagate);
#endif
    if (auto colorSpace = adoptCF(CVImageBufferCreateColorSpaceFromAttachments(attachments.get())))
        return colorSpace;

    // We should only get here with content that has a broken embedded ICC
    // profile; in all other cases VideoToolbox should have put either known
    // accurate or guessed color space attachments on the pixel buffer. Content
    // that requires an embedded ICC profile is unlikely to be presented
    // correctly with any particular fallback color space we choose, so we
    // choose sRGB for ease.
    return sRGBColorSpaceSingleton();
}

void setOwnershipIdentityForCVPixelBuffer(CVPixelBufferRef pixelBuffer, const ProcessIdentity& owner)
{
    RetainPtr surface = CVPixelBufferGetIOSurface(pixelBuffer);
    ASSERT(surface);
    IOSurface::setOwnershipIdentity(surface.get(), owner);
}

CGImageAlphaInfo alphaInfoForCVPixelBuffer(CVPixelBufferRef buffer)
{
    RetainPtr alphaMode = dynamic_cf_cast<CFStringRef>(CVBufferGetAttachment(buffer, kCVImageBufferAlphaChannelModeKey, nullptr));
    if (alphaMode && CFEqual(alphaMode, kCVImageBufferAlphaChannelMode_PremultipliedAlpha))
        return kCGImageAlphaPremultipliedFirst;
    return kCGImageAlphaFirst;
}

std::optional<PlatformVideoColorSpace> videoColorSpaceForRGBContents(const ColorSpace& colorSpace)
{
    auto rgbColorSpace = [](PlatformVideoColorPrimaries primaries, PlatformVideoTransferCharacteristics transfer) {
        return PlatformVideoColorSpace { .primaries = primaries, .transfer = transfer, .matrix = PlatformVideoMatrixCoefficients::Rgb, .fullRange = true };
    };
    if (colorSpace == ColorSpace::SRGB())
        return rgbColorSpace(PlatformVideoColorPrimaries::Bt709, PlatformVideoTransferCharacteristics::Iec6196621);
    if (colorSpace == ColorSpace::LinearSRGB())
        return rgbColorSpace(PlatformVideoColorPrimaries::Bt709, PlatformVideoTransferCharacteristics::Linear);
    // The extended range does not fit in 8 bits, so the contents are clamped to the standard range.
#if ENABLE(DESTINATION_COLOR_SPACE_EXTENDED_SRGB)
    if (colorSpace == ColorSpace::ExtendedSRGB())
        return rgbColorSpace(PlatformVideoColorPrimaries::Bt709, PlatformVideoTransferCharacteristics::Iec6196621);
#endif
#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
    if (colorSpace == ColorSpace::DisplayP3() || colorSpace == ColorSpace::ExtendedDisplayP3())
        return rgbColorSpace(PlatformVideoColorPrimaries::SmpteEg432, PlatformVideoTransferCharacteristics::Iec6196621);
    if (colorSpace == ColorSpace::LinearDisplayP3())
        return rgbColorSpace(PlatformVideoColorPrimaries::SmpteEg432, PlatformVideoTransferCharacteristics::Linear);
#endif
#if ENABLE(PREDEFINED_COLOR_SPACE_REC2100)
    if (colorSpace == ColorSpace::Rec2100PQ())
        return rgbColorSpace(PlatformVideoColorPrimaries::Bt2020, PlatformVideoTransferCharacteristics::SmpteSt2084);
    if (colorSpace == ColorSpace::Rec2100HLG())
        return rgbColorSpace(PlatformVideoColorPrimaries::Bt2020, PlatformVideoTransferCharacteristics::AribStdB67Hlg);
    if (colorSpace == ColorSpace::LinearRec2020())
        return rgbColorSpace(PlatformVideoColorPrimaries::Bt2020, PlatformVideoTransferCharacteristics::Linear);
#endif
    // Extended linear contents would band in 8 bits, and the other color spaces have no video frame
    // equivalent.
    return std::nullopt;
}

void setAlphaInfoForCVPixelBuffer(CVPixelBufferRef pixelBuffer, CGImageAlphaInfo alphaInfo)
{
    CFStringRef alphaMode = nullptr;
    bool isOpaque = false;
    switch (alphaInfo) {
    case kCGImageAlphaFirst:
    case kCGImageAlphaLast:
        alphaMode = kCVImageBufferAlphaChannelMode_StraightAlpha;
        break;
    case kCGImageAlphaPremultipliedFirst:
    case kCGImageAlphaPremultipliedLast:
        alphaMode = kCVImageBufferAlphaChannelMode_PremultipliedAlpha;
        break;
    case kCGImageAlphaNone:
    case kCGImageAlphaNoneSkipFirst:
    case kCGImageAlphaNoneSkipLast:
        isOpaque = true;
        break;
    case kCGImageAlphaOnly:
        break;
    }

    if (alphaMode)
        CVBufferSetAttachment(pixelBuffer, kCVImageBufferAlphaChannelModeKey, alphaMode, kCVAttachmentMode_ShouldPropagate);
    else
        CVBufferRemoveAttachment(pixelBuffer, kCVImageBufferAlphaChannelModeKey);

    if (isOpaque)
        CVBufferSetAttachment(pixelBuffer, kCVImageBufferAlphaChannelIsOpaque, kCFBooleanTrue, kCVAttachmentMode_ShouldPropagate);
    else
        CVBufferRemoveAttachment(pixelBuffer, kCVImageBufferAlphaChannelIsOpaque);
}

static void releaseImageBlock(void* info, CGImageBlockRef)
{
    SUPPRESS_RETAINPTR_CTOR_ADOPT RetainPtr pixelBuffer = adoptCF(static_cast<CVPixelBufferRef>(info));
    CVPixelBufferUnlockBaseAddress(pixelBuffer.get(), kCVPixelBufferLock_ReadOnly);
}

static const CGImageBlockCallbacks blockCallbacks = { 0, releaseImageBlock };

static bool canSatisfyBlockSetOptions(CFDictionaryRef options)
{
    CFIndex satisfiedRequests = 0;
    if (CFDictionaryContainsKey(options, kCGImageBlockSingletonRequest))
        ++satisfiedRequests;
    if (CFDictionaryContainsKey(options, kCGImageBlockMarkAsReadOnlyRequest))
        ++satisfiedRequests;
    return CFDictionaryGetCount(options) == satisfiedRequests;
}

static CGImageBlockSetRef copyImageBlockSet(void* info, CGImageProviderRef provider, CGRect, CGSize, CFDictionaryRef options)
{
    if (options && !canSatisfyBlockSetOptions(options))
        return nullptr;

    RetainPtr pixelBuffer = static_cast<CVPixelBufferRef>(info);
    if (CVPixelBufferLockBaseAddress(pixelBuffer.get(), kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
        return nullptr;
    auto lockCleanup = makeScopeExit([&] {
        CVPixelBufferUnlockBaseAddress(pixelBuffer.get(), kCVPixelBufferLock_ReadOnly);
    });

    auto size = CGImageProviderGetSize(provider);
    auto rect = CGRectMake(0, 0, size.width, size.height);
    auto* data = CVPixelBufferGetBaseAddress(pixelBuffer.get());
    auto bytesPerRow = CVPixelBufferGetBytesPerRow(pixelBuffer.get());
    // Image blocks and image block sets are not CF types, so they cannot be held in a RetainPtr:
    // they are released with CGImageBlockRelease() and CGImageBlockSetRelease(), not CFRelease().
    SUPPRESS_UNRETAINED_LOCAL CGImageBlockRef block = CGImageBlockCreate(data, rect, bytesPerRow, pixelBuffer.get(), &blockCallbacks);
    if (!block)
        return nullptr;
    // The block owns a reference to the buffer and its read lock, released via releaseImageBlock.
    lockCleanup.release();
    SUPPRESS_RETAINPTR_CTOR_ADOPT (void) pixelBuffer.leakRef(); // NOLINT
    SUPPRESS_UNRETAINED_LOCAL CGImageBlockSetRef blockSet = CGImageBlockSetCreate(provider, rect.size, rect, 1, &block, nullptr, nullptr);
    if (!blockSet) {
        // CGImageBlockSetCreate() takes ownership of the block only on success.
        CGImageBlockRelease(block);
        return nullptr;
    }
    // The blockSet took ownership of the block; the caller takes ownership of the blockSet.
    return blockSet;
}

static IOSurfaceRef copyIOSurface(void* info, CGImageProviderRef, CFDictionaryRef)
{
    RetainPtr result = CVPixelBufferGetIOSurface(static_cast<CVPixelBufferRef>(info));
    // FIXME(rdar://162218496): SaferCPP should notice that our API is a create.
    SUPPRESS_RETAINPTR_CTOR_ADOPT return result.leakRef();
}

static void releaseProviderInfo(void* info)
{
    CFRelease(info);
}

static const CGImageProviderCallbacksVersion1 blockSetOnlyCallbacks = { 1, copyImageBlockSet, releaseProviderInfo };
static const CGImageProviderCallbacksVersion2 surfaceCallbacks = { 2, copyImageBlockSet, copyIOSurface, releaseProviderInfo };

RetainPtr<CGImageRef> createCGImageFromCVPixelBuffer(RetainPtr<CVPixelBufferRef>&& pixelBuffer, CGImageAlphaInfo alphaInfo, RetainPtr<CGColorSpaceRef>&& colorSpace, Headroom contentHeadroom)
{
    if (!pixelBuffer)
        return nullptr;
    CGImageComponentType componentType;
    CGBitmapInfo byteOrder;
    switch (CVPixelBufferGetPixelFormatType(pixelBuffer.get())) {
    case kCVPixelFormatType_32BGRA:
        componentType = kCGImageComponent8BitInteger;
        byteOrder = kCGBitmapByteOrder32Little;
        break;
    case kCVPixelFormatType_64RGBAHalf:
        componentType = kCGImageComponent16BitFloat;
        byteOrder = static_cast<CGBitmapInfo>(kCGBitmapByteOrder16Little) | static_cast<CGBitmapInfo>(kCGBitmapFloatComponents);
        break;
    default:
        return nullptr;
    }
    IntSize size { static_cast<int>(CVPixelBufferGetWidth(pixelBuffer.get())), static_cast<int>(CVPixelBufferGetHeight(pixelBuffer.get())) };
    if (size.isEmpty() || !colorSpace)
        return nullptr;

    RetainPtr surface = CVPixelBufferGetIOSurface(pixelBuffer.get());
    if (surface)
        setAlphaInfoForCVPixelBuffer(pixelBuffer.get(), alphaInfo);
    const void* callbacks = surface ? static_cast<const void*>(&surfaceCallbacks) : static_cast<const void*>(&blockSetOnlyCallbacks);

    auto bitmapInfo = static_cast<int32_t>(static_cast<CGBitmapInfo>(alphaInfo) | byteOrder);
    RetainPtr bitmapInfoNumber = adoptCF(CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &bitmapInfo));
    CFTypeRef keys[] = { kCGImageProviderBitmapInfo };
    CFTypeRef values[] = { bitmapInfoNumber.get() };
    RetainPtr auxiliaryInfo = adoptCF(CFDictionaryCreate(kCFAllocatorDefault, keys, values, std::size(keys), &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));

    RetainPtr provider = adoptCF(CGImageProviderCreate(CGSizeMake(size.width(), size.height()), componentType, colorSpace.get(), pixelBuffer.get(), callbacks, auxiliaryInfo.get()));
    if (!provider)
        return nullptr;
    // On success, the provider owns the pixel buffer, and releases it via releaseProviderInfo.
    SUPPRESS_RETAINPTR_CTOR_ADOPT (void) pixelBuffer.leakRef(); // NOLINT

    RetainPtr<CGImageRef> image = adoptCF(CGImageCreateWithImageProvider(provider.get(), nullptr, false, kCGRenderingIntentDefault));
    if (!image)
        return nullptr;
#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
    if (Headroom::None < contentHeadroom) {
        image = adoptCF(CGImageCreateCopyWithContentHeadroom(contentHeadroom, image.get()));
        if (!image)
            return nullptr;
    }
#else
    UNUSED_PARAM(contentHeadroom);
#endif
    // The properties are set last, as the copy with the content headroom does not keep them.
    // CoreAnimation draws the surface directly when the image describes it, instead of
    // reading the contents back and uploading them to a texture of its own.
    if (surface)
        CGImageSetProperty(image.get(), kCGImagePropertyIOSurface, surface.get());
    // For historical reasons, CoreAnimation will adjust certain video color spaces when
    // displaying the video. If the image is drawn to an accelerated image buffer, e.g. for a
    // canvas, CA may not do this same adjustment, resulting in the canvas pixels not matching
    // the source video. Setting this property, even for an image that is not IOSurface
    // backed, avoids this non-adjustment of the image color space. rdar://88804270
    CGImageSetProperty(image.get(), CFSTR("CA_IOSURFACE_IMAGE"), kCFBooleanTrue);
    return image;
}

// The formats with alpha that decoders are asked to output.
static constexpr std::array<OSType, 2> alphaPlanePixelFormats {
    kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar,
    kCVPixelFormatType_422YpCbCr8VideoRange_8A_TriPlanar,
};

// VideoToolbox tags the frames it decodes into these formats as opaque.
static void setStraightAlpha(CVPixelBufferRef pixelBuffer)
{
    CVBufferSetAttachment(pixelBuffer, kCVImageBufferAlphaChannelModeKey, kCVImageBufferAlphaChannelMode_StraightAlpha, kCVAttachmentMode_ShouldPropagate);
    CVBufferRemoveAttachment(pixelBuffer, kCVImageBufferAlphaChannelIsOpaque);
}

RetainPtr<CVPixelBufferRef> createUnpremultipliedPixelBuffer(CVPixelBufferRef source)
{
    auto pixelFormat = CVPixelBufferGetPixelFormatType(source);
    if (pixelFormat != kCVPixelFormatType_32BGRA && pixelFormat != kCVPixelFormatType_32ARGB)
        return nullptr;

    size_t width = CVPixelBufferGetWidth(source);
    size_t height = CVPixelBufferGetHeight(source);
    CVPixelBufferRef rawOutput = nullptr;
    if (CVPixelBufferCreate(kCFAllocatorDefault, width, height, pixelFormat, nullptr, &rawOutput) != kCVReturnSuccess || !rawOutput)
        return nullptr;
    RetainPtr output = adoptCF(rawOutput);

    if (CVPixelBufferLockBaseAddress(source, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
        return nullptr;
    auto unlockSource = makeScopeExit([&] {
        CVPixelBufferUnlockBaseAddress(source, kCVPixelBufferLock_ReadOnly);
    });
    if (CVPixelBufferLockBaseAddress(output.get(), 0) != kCVReturnSuccess)
        return nullptr;
    auto unlockOutput = makeScopeExit([&] {
        CVPixelBufferUnlockBaseAddress(output.get(), 0);
    });

    vImage_Buffer sourceBuffer { CVPixelBufferGetBaseAddress(source), height, width, CVPixelBufferGetBytesPerRow(source) };
    vImage_Buffer outputBuffer { CVPixelBufferGetBaseAddress(output.get()), height, width, CVPixelBufferGetBytesPerRow(output.get()) };
    auto error = pixelFormat == kCVPixelFormatType_32BGRA ? vImageUnpremultiplyData_BGRA8888(&sourceBuffer, &outputBuffer, kvImageNoFlags) : vImageUnpremultiplyData_ARGB8888(&sourceBuffer, &outputBuffer, kvImageNoFlags);
    if (error != kvImageNoError) {
        RELEASE_LOG_ERROR(Media, "createUnpremultipliedPixelBuffer: vImageUnpremultiplyData failed with error %zd", error);
        return nullptr;
    }

    CVBufferPropagateAttachments(source, output.get());
    setAlphaInfoForCVPixelBuffer(output.get(), kCGImageAlphaFirst);
    return output;
}

std::span<const OSType> pixelFormatsWithAlphaPlane()
{
    return alphaPlanePixelFormats;
}

bool isPixelFormatWithAlphaPlane(OSType format)
{
    auto description = PlanarImageConverter::pixelFormatDescription(format);
    return description && description->alpha;
}

std::optional<int> bitDepthOfPixelFormatWithAlphaPlane(OSType format)
{
    auto description = PlanarImageConverter::pixelFormatDescription(format);
    if (!description || !description->alpha)
        return { };
    return description->color.bitDepth;
}

std::expected<RetainPtr<CVPixelBufferRef>, CVReturn> createPixelBufferWithAlpha(CVPixelBufferRef colorBuffer, CVPixelBufferRef alphaBuffer, CVPixelBufferPoolRef pool)
{
    if (!colorBuffer || !alphaBuffer || !pool)
        return RetainPtr<CVPixelBufferRef> { };

    auto colorFormat = CVPixelBufferGetPixelFormatType(colorBuffer);
    if (!PixelBufferConverter::pixelFormatWithAlpha(colorFormat)) {
        RELEASE_LOG_ERROR(Media, "createPixelBufferWithAlpha: unsupported colour format %" PUBLIC_LOG_STRING, FourCC(colorFormat).string().data());
        return RetainPtr<CVPixelBufferRef> { };
    }

    auto outputBuffer = createCVPixelBufferFromPool(pool);
    if (!outputBuffer) {
        RELEASE_LOG_ERROR(Media, "createPixelBufferWithAlpha: CVPixelBufferPool allocation failed (status=%d)", int(outputBuffer.error()));
        return makeUnexpected(outputBuffer.error());
    }
    RetainPtr output = WTF::move(*outputBuffer);

    if (!PlanarImageConverter::copyColorPlanes(colorBuffer, output)) {
        RELEASE_LOG_ERROR(Media, "createPixelBufferWithAlpha: plane copy failed for colour format %" PUBLIC_LOG_STRING, FourCC(colorFormat).string().data());
        return RetainPtr<CVPixelBufferRef> { };
    }

    CVBufferPropagateAttachments(colorBuffer, output);
    if (!copyAlphaIntoAlphaPlane(output, alphaBuffer))
        return RetainPtr<CVPixelBufferRef> { };
    return output;
}

bool copyPlanarYUVToPixelBuffer(std::span<const uint8_t> source, VideoPixelFormat sourceFormat, bool isFullRange, CVPixelBufferRef destination)
{
    bool hasAlpha = pixelFormatHasAlpha(sourceFormat);
    auto layout = planarYUVFormatLayout(pixelFormatWithoutAlpha(sourceFormat));
    IntSize size { static_cast<int>(CVPixelBufferGetWidth(destination)), static_cast<int>(CVPixelBufferGetHeight(destination)) };
    auto byteSize = VideoFrame::planarBufferSize(size, sourceFormat);
    if (!layout || !byteSize || source.size() != *byteSize)
        return false;

    auto planeLayouts = VideoFrame::planarBufferLayout(size, sourceFormat);
    Borrow borrowedPlaneLayouts = planeLayouts;
    auto plane = [&](const ComputedPlaneLayout& planeLayout) {
        return PlanarImageConverter::makePlane(source, planeLayout.destinationOffset, planeLayout.destinationStride, planeLayout.sourceWidthBytes / layout->format.sampleSize(), planeLayout.sourceHeight, layout->format);
    };
    auto y = plane(borrowedPlaneLayouts[0]);
    auto u = plane(borrowedPlaneLayouts[1]);
    auto v = plane(borrowedPlaneLayouts[2]);
    std::optional<PlanarImageConverter::SourcePlane> alpha;
    if (hasAlpha)
        alpha = plane(borrowedPlaneLayouts[3]);
    if (!y || !u || !v || (hasAlpha && !alpha))
        return false;

    if (!PlanarImageConverter::copyFrame({ layout->subsampling, isFullRange, *y, *u, *v, alpha }, destination))
        return false;

    if (hasAlpha)
        setStraightAlpha(destination);
    return true;
}

bool copyAlphaIntoAlphaPlane(CVPixelBufferRef destination, CVPixelBufferRef alphaBuffer)
{
    if (!destination || !alphaBuffer || !isPixelFormatWithAlphaPlane(CVPixelBufferGetPixelFormatType(destination)))
        return false;

    size_t width = CVPixelBufferGetWidth(destination);
    size_t height = CVPixelBufferGetHeight(destination);
    if (width != CVPixelBufferGetWidth(alphaBuffer) || height != CVPixelBufferGetHeight(alphaBuffer)) {
        RELEASE_LOG_ERROR(Media, "copyAlphaIntoAlphaPlane: colour (%zux%zu) and alpha (%zux%zu) dimensions differ", width, height, CVPixelBufferGetWidth(alphaBuffer), CVPixelBufferGetHeight(alphaBuffer));
        return false;
    }

    if (!PlanarImageConverter::copyLumaToAlphaPlane(alphaBuffer, destination)) {
        RELEASE_LOG_ERROR(Media, "copyAlphaIntoAlphaPlane: unsupported alpha format %" PUBLIC_LOG_STRING, FourCC(CVPixelBufferGetPixelFormatType(alphaBuffer)).string().data());
        return false;
    }

    setStraightAlpha(destination);
    return true;
}

bool copyAlphaFromLumaPlane(CVPixelBufferRef alphaBuffer, std::span<uint8_t> destination, PlanarImageConverter::SampleFormat format)
{
    if (!alphaBuffer)
        return false;

    size_t width = CVPixelBufferGetWidth(alphaBuffer);
    auto alphaPlane = PlanarImageConverter::makePlane(destination, 0, width * format.sampleSize(), width, CVPixelBufferGetHeight(alphaBuffer), format);
    if (!alphaPlane)
        return false;

    if (!PlanarImageConverter::copyLumaToAlpha(alphaBuffer, *alphaPlane)) {
        RELEASE_LOG_ERROR(Media, "copyAlphaFromLumaPlane: unsupported alpha format %" PUBLIC_LOG_STRING, FourCC(CVPixelBufferGetPixelFormatType(alphaBuffer)).string().data());
        return false;
    }
    return true;
}

RetainPtr<CVPixelBufferRef> createPixelBufferWithoutAlphaPlane(CVPixelBufferRef source)
{
    auto description = PlanarImageConverter::pixelFormatDescription(CVPixelBufferGetPixelFormatType(source));
    ASSERT(description && description->alpha);
    if (!description || !description->alpha)
        return nullptr;
    auto colorFormat = PlanarImageConverter::pixelFormat(description->subsampling, description->color, description->isFullRange);
    if (!colorFormat)
        return nullptr;

    size_t width = CVPixelBufferGetWidth(source);
    size_t height = CVPixelBufferGetHeight(source);
    NSDictionary *attributes = CVPixelBufferGetIOSurface(source) ? @{ (__bridge NSString *)kCVPixelBufferIOSurfacePropertiesKey : @{ } } : nil;
    CVPixelBufferRef rawOutput = nullptr;
    if (CVPixelBufferCreate(kCFAllocatorDefault, width, height, *colorFormat, (__bridge CFDictionaryRef)attributes, &rawOutput) != kCVReturnSuccess || !rawOutput)
        return nullptr;
    RetainPtr output = adoptCF(rawOutput);

    if (!PlanarImageConverter::copyColorPlanes(source, output))
        return nullptr;

    CVBufferPropagateAttachments(source, output);
    CVBufferRemoveAttachment(output, kCVImageBufferAlphaChannelModeKey);
    return output;
}

// FIXME: Resizing and rotating MediaStream video frames should keep their alpha plane.
RetainPtr<CVPixelBufferRef> pixelBufferForVideoToolbox(CVPixelBufferRef pixelBuffer)
{
    if (!pixelBuffer || !PlanarImageConverter::isRegisteredPixelFormat(CVPixelBufferGetPixelFormatType(pixelBuffer)))
        return pixelBuffer;
    return createPixelBufferWithoutAlphaPlane(pixelBuffer);
}

bool copyAlphaPlaneToAlphaChannel(CVPixelBufferRef source, CVPixelBufferRef destination)
{
    if (!PlanarImageConverter::copyAlphaPlaneToAlphaChannel(source, destination))
        return false;
    setStraightAlpha(destination);
    return true;
}

RetainPtr<CVPixelBufferRef> createBlackPixelBuffer(size_t width, size_t height, bool shouldUseIOSurface)
{
    OSType format = preferedPixelBufferFormat();
    ASSERT(format == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange || format == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange);

    NSDictionary *pixelAttributes = @{ (__bridge NSString *)kCVPixelBufferIOSurfacePropertiesKey : @{ } };

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=300264 - Creating very large CVPixelBuffers should terminate the IPC connection
    size_t widthTimesHeight;
    constexpr size_t maxIOSurfaceWidth = 1 << 15;
    if (!WTF::safeMultiply(width, height, widthTimesHeight) || widthTimesHeight > maxIOSurfaceWidth * maxIOSurfaceWidth)
        return nullptr;

    CVPixelBufferRef pixelBuffer = nullptr;
    auto status = CVPixelBufferCreate(kCFAllocatorDefault, width, height, format, shouldUseIOSurface ? (__bridge CFDictionaryRef)pixelAttributes : nullptr, &pixelBuffer);
    if (status != noErr || !pixelBuffer)
        return nullptr;

    status = CVPixelBufferLockBaseAddress(pixelBuffer, 0);
    ASSERT(status == noErr);

    // Full-range black is Y=0; video-range black is the luma floor Y=16.
    uint8_t blackLuma = format == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ? 16 : 0;
    auto yPlane = CVPixelBufferGetSpanOfPlane(pixelBuffer, 0);
    size_t yStride = CVPixelBufferGetBytesPerRowOfPlane(pixelBuffer, 0);
    for (unsigned i = 0; i < height; ++i)
        memsetSpan(yPlane.subspan(i * yStride, width), blackLuma);

    auto uvPlane = CVPixelBufferGetSpanOfPlane(pixelBuffer, 1);
    size_t uvStride = CVPixelBufferGetBytesPerRowOfPlane(pixelBuffer, 1);
    for (unsigned i = 0; i < height / 2; ++i)
        memsetSpan(uvPlane.subspan(i * uvStride, width), 128);

    status = CVPixelBufferUnlockBaseAddress(pixelBuffer, 0);
    ASSERT(!status);
    return adoptCF(pixelBuffer);
}

}
