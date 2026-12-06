/*
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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
#include "ImageDecoderCG.h"

#if USE(CG)

#include "ColorSpaceCG.h"
#include "FourCC.h"
#include "ImageFrame.h"
#include "Logging.h"
#include "MIMETypeRegistry.h"
#include "ProcessCapabilities.h"
#include "SharedBuffer.h"
#include "UTIRegistry.h"
#include <pal/cocoa/SPIConstants.h>
#include <pal/spi/cg/ImageIOSPI.h>
#include <ImageIO/ImageIO.h>
#include <pal/spi/cg/CoreGraphicsSPI.h>
#include <wtf/FlipBytes.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/cf/TypeCastsCF.h>

#include "CoreVideoSoftLink.h"
#include "MediaAccessibilitySoftLink.h"

#if ENABLE(SPATIAL_IMAGE_DETECTION)
#include "PhotosFormatSoftLink.h"
#endif

WTF_DECLARE_CF_TYPE_TRAIT(CGImageMetadata)

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ImageDecoderCG);

const CFStringRef WebCoreCGImagePropertyAVISDictionary = CFSTR("{AVIS}");
const CFStringRef WebCoreCGImagePropertyHEICSDictionary = CFSTR("{HEICS}");
const CFStringRef WebCoreCGImagePropertyFrameInfoArray = CFSTR("FrameInfo");

const CFStringRef WebCoreCGImagePropertyUnclampedDelayTime = CFSTR("UnclampedDelayTime");
const CFStringRef WebCoreCGImagePropertyDelayTime = CFSTR("DelayTime");
const CFStringRef WebCoreCGImagePropertyLoopCount = CFSTR("LoopCount");

#if HAVE(IMAGE_RESTRICTED_DECODING) && USE(APPLE_INTERNAL_SDK)
const CFStringRef kCGImageSourceEnableRestrictedDecoding = CFSTR("kCGImageSourceEnableRestrictedDecoding");
#endif

#if HAVE(IMAGEIO_CREATE_UNPREMULTIPLIED_PNG)
const CFStringRef kCGImageSourceCreateUnpremultipliedPNG = CFSTR("kCGImageSourceCreateUnpremultipliedPNG");
#endif

#if ENABLE(QUICKLOOK_FULLSCREEN)
constexpr float panoramicImageAspectRatioThreshold = 2.0;
#endif

static RetainPtr<CFMutableDictionaryRef> createImageSourceOptions()
{
    RetainPtr<CFMutableDictionaryRef> options = adoptCF(CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    CFDictionarySetValue(options.get(), kCGImageSourceShouldCache, kCFBooleanTrue);
    CFDictionarySetValue(options.get(), PAL::kCGImageSourceShouldPreferRGB32, kCFBooleanTrue);
    CFDictionarySetValue(options.get(), PAL::kCGImageSourceSkipMetadata, kCFBooleanTrue);

    if (ProcessCapabilities::isHardwareAcceleratedDecodingDisabled())
        CFDictionarySetValue(options.get(), PAL::kCGImageSourceUseHardwareAcceleration, kCFBooleanFalse);

#if HAVE(IMAGE_RESTRICTED_DECODING) && USE(APPLE_INTERNAL_SDK)
    if (ProcessCapabilities::isHEICDecodingEnabled() || ProcessCapabilities::isAVIFDecodingEnabled())
        CFDictionarySetValue(options.get(), kCGImageSourceEnableRestrictedDecoding, kCFBooleanTrue);
#endif

#if HAVE(IMAGEIO_CREATE_UNPREMULTIPLIED_PNG)
    CFDictionarySetValue(options.get(), kCGImageSourceCreateUnpremultipliedPNG, kCFBooleanTrue);
#endif

    return options;
}

static RetainPtr<CFMutableDictionaryRef> createImageSourceThumbnailOptions()
{
    RetainPtr<CFMutableDictionaryRef> options = createImageSourceOptions();
    CFDictionarySetValue(options.get(), kCGImageSourceShouldCacheImmediately, kCFBooleanTrue);
    CFDictionarySetValue(options.get(), kCGImageSourceCreateThumbnailFromImageAlways, kCFBooleanTrue);
    return options;
}

static void appendImageSourceOption(CFMutableDictionaryRef options, SubsamplingLevel subsamplingLevel)
{
    if (subsamplingLevel == SubsamplingLevel::Default)
        return;

    subsamplingLevel = std::min(SubsamplingLevel::Last, std::max(SubsamplingLevel::First, subsamplingLevel));
    int subsampleInt = 1 << static_cast<int>(subsamplingLevel); // [0..3] => [1, 2, 4, 8]
    RetainPtr subsampleNumber = adoptCF(CFNumberCreate(nullptr,  kCFNumberIntType,  &subsampleInt));
    CFDictionarySetValue(options, kCGImageSourceSubsampleFactor, subsampleNumber.get());
}

static void appendImageSourceOption(CFMutableDictionaryRef options, const IntSize& sizeForDrawing)
{
    unsigned maxDimension = sizeForDrawing.maxDimension();
    RetainPtr<CFNumberRef> maxDimensionNumber = adoptCF(CFNumberCreate(nullptr, kCFNumberIntType, &maxDimension));
    CFDictionarySetValue(options, kCGImageSourceThumbnailMaxPixelSize, maxDimensionNumber.get());
}

static void appendImageSourceOption(CFMutableDictionaryRef options, DecodingDestination decodingDestination)
{
#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
    if (decodingDestination == DecodingDestination::ShouldDecodeToHDR)
        CFDictionarySetValue(options, kCGImageSourceDecodeRequest, kCGImageSourceDecodeToHDR);
#else
    UNUSED_PARAM(options);
    UNUSED_PARAM(decodingDestination);
#endif
}

static RetainPtr<CFMutableDictionaryRef> imageSourceMetadataOptions()
{
    static NeverDestroyed<RetainPtr<CFMutableDictionaryRef>> options = [] {
        RetainPtr options = createImageSourceOptions();
        CFDictionarySetValue(options.get(), PAL::kCGImageSourceSkipMetadata, kCFBooleanFalse);
        return options;
    }();
    return options.get();
}

static RetainPtr<CFDictionaryRef> imageSourceOptions(SubsamplingLevel subsamplingLevel = SubsamplingLevel::Default, DecodingDestination decodingDestination = DecodingDestination::Base)
{
    static NeverDestroyed<RetainPtr<CFMutableDictionaryRef>> options = createImageSourceOptions();
    if (subsamplingLevel == SubsamplingLevel::Default && decodingDestination == DecodingDestination::Base)
        return options.get();

    RetainPtr extendedOptions = adoptCF(CFDictionaryCreateMutableCopy(nullptr, 0, options.get()));
    appendImageSourceOption(extendedOptions.get(), subsamplingLevel);
    appendImageSourceOption(extendedOptions.get(), decodingDestination);
    return extendedOptions;
}

static RetainPtr<CFDictionaryRef> imageSourceThumbnailOptions(SubsamplingLevel subsamplingLevel, const IntSize& sizeForDrawing, DecodingDestination decodingDestination = DecodingDestination::Base)
{
    static NeverDestroyed<RetainPtr<CFMutableDictionaryRef>> options = createImageSourceThumbnailOptions();

    RetainPtr extendedOptions = adoptCF(CFDictionaryCreateMutableCopy(nullptr, 0, options.get()));
    appendImageSourceOption(extendedOptions.get(), subsamplingLevel);
    appendImageSourceOption(extendedOptions.get(), sizeForDrawing);
    appendImageSourceOption(extendedOptions.get(), decodingDestination);
    return extendedOptions;
}

static IntSize frameSizeFromProperties(CFDictionaryRef properties)
{
    if (!properties)
        return { };

    auto dimension = [&](const void *key) -> int {
        int value = 0;
        if (RetainPtr num = (CFNumberRef)CFDictionaryGetValue(properties, key))
            CFNumberGetValue(num, kCFNumberIntType, &value);
        return value;
    };

    return { dimension(kCGImagePropertyPixelWidth), dimension(kCGImagePropertyPixelHeight) };
}

static CFDictionaryRef animationPropertiesFromProperties(CFDictionaryRef properties)
{
    if (!properties)
        return nullptr;

    if (auto animationProperties = (CFDictionaryRef)CFDictionaryGetValue(properties, kCGImagePropertyGIFDictionary))
        return animationProperties;
    if (auto animationProperties = (CFDictionaryRef)CFDictionaryGetValue(properties, kCGImagePropertyWebPDictionary))
        return animationProperties;
    if (auto animationProperties = (CFDictionaryRef)CFDictionaryGetValue(properties, kCGImagePropertyPNGDictionary))
        return animationProperties;

    if (auto animationProperties = (CFDictionaryRef)CFDictionaryGetValue(properties, WebCoreCGImagePropertyAVISDictionary))
        return animationProperties;

    return (CFDictionaryRef)CFDictionaryGetValue(properties, WebCoreCGImagePropertyHEICSDictionary);
}

static CFDictionaryRef animationPropertiesFromProperties(CFDictionaryRef properties, const CFStringRef animationDictionaryName, size_t index)
{
    if (!properties)
        return nullptr;

    // For HEIF container images, ImageIO does not create a properties dictionary for each frame.
    // Instead it maintains all frames' information in the image properties dictionary. Here is how
    // ImageIO structures the properties dictionary for HEICS image:
    //  "{HEICS}" =  {
    //      FrameInfo = ( { DelayTime = "0.1"; }, { DelayTime = "0.1"; }, ... );
    //      LoopCount = 0;
    //      ...
    //  };
    RetainPtr animationProperties = (CFDictionaryRef)CFDictionaryGetValue(properties, animationDictionaryName);
    if (!animationProperties)
        return nullptr;

    RetainPtr frameInfoArray = (CFArrayRef)CFDictionaryGetValue(animationProperties, WebCoreCGImagePropertyFrameInfoArray);
    if (!frameInfoArray)
        return nullptr;

    return (CFDictionaryRef)CFArrayGetValueAtIndex(frameInfoArray, index);
}

static ImageOrientation orientationFromProperties(CFDictionaryRef imageProperties)
{
    ASSERT(imageProperties);
    RetainPtr orientationProperty = (CFNumberRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyOrientation);
    if (!orientationProperty)
        return ImageOrientation::Orientation::None;
    
    int exifValue;
    CFNumberGetValue(orientationProperty, kCFNumberIntType, &exifValue);
    return ImageOrientation::fromEXIFValue(exifValue);
}

static FloatSize frameDensityFromProperties(CFDictionaryRef imageProperties)
{
    ASSERT(imageProperties);
    RetainPtr resolutionXProperty = (CFNumberRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyDPIWidth);
    RetainPtr resolutionYProperty = (CFNumberRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyDPIHeight);
    if (!resolutionXProperty || !resolutionYProperty)
        return { ImageResolution::DefaultResolution, ImageResolution::DefaultResolution };

    float resolutionX = 0;
    float resolutionY = 0;
    CFNumberGetValue(resolutionXProperty, kCFNumberFloat32Type, &resolutionX);
    CFNumberGetValue(resolutionYProperty, kCFNumberFloat32Type, &resolutionY);

    return { resolutionX, resolutionY };
}

static bool mayHaveDensityCorrectedSize(CFDictionaryRef imageProperties)
{
    auto density = frameDensityFromProperties(imageProperties);
    return density.width() != ImageResolution::DefaultResolution || density.height() != ImageResolution::DefaultResolution;
}

static std::optional<IntSize> densityCorrectedSizeFromProperties(CFDictionaryRef imageProperties)
{
    ASSERT(imageProperties);
    RetainPtr exifDictionary = (CFDictionaryRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyExifDictionary);
    RetainPtr tiffDictionary = (CFDictionaryRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyTIFFDictionary);

    if (!exifDictionary || !tiffDictionary)
        return std::nullopt;

    RetainPtr widthProperty = (CFNumberRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyPixelWidth);
    RetainPtr heightProperty = (CFNumberRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyPixelHeight);
    RetainPtr preferredWidthProperty = (CFNumberRef)CFDictionaryGetValue(exifDictionary, kCGImagePropertyExifPixelXDimension);
    RetainPtr preferredHeightProperty = (CFNumberRef)CFDictionaryGetValue(exifDictionary, kCGImagePropertyExifPixelYDimension);
    RetainPtr resolutionXProperty = (CFNumberRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyDPIWidth);
    RetainPtr resolutionYProperty = (CFNumberRef)CFDictionaryGetValue(imageProperties, kCGImagePropertyDPIHeight);
    RetainPtr resolutionUnitProperty = (CFNumberRef)CFDictionaryGetValue(tiffDictionary, kCGImagePropertyTIFFResolutionUnit);

    if (!preferredWidthProperty || !preferredHeightProperty || !resolutionXProperty || !resolutionYProperty || !resolutionUnitProperty)
        return std::nullopt;

    int resolutionUnit;
    float sourceWidth, sourceHeight, preferredWidth, preferredHeight, resolutionWidth, resolutionHeight;
    if (!CFNumberGetValue(widthProperty, kCFNumberFloat32Type, &sourceWidth)
        || !CFNumberGetValue(heightProperty, kCFNumberFloat32Type, &sourceHeight)
        || !CFNumberGetValue(preferredWidthProperty, kCFNumberFloat32Type, &preferredWidth)
        || !CFNumberGetValue(preferredHeightProperty, kCFNumberFloat32Type, &preferredHeight)
        || !CFNumberGetValue(resolutionXProperty, kCFNumberFloat32Type, &resolutionWidth)
        || !CFNumberGetValue(resolutionYProperty, kCFNumberFloat32Type, &resolutionHeight)
        || !CFNumberGetValue(resolutionUnitProperty, kCFNumberIntType, &resolutionUnit)) {
        return std::nullopt;
    }

    return ImageResolution::densityCorrectedSize(FloatSize(sourceWidth, sourceHeight), {
        { preferredWidth, preferredHeight },
        { resolutionWidth, resolutionHeight },
        static_cast<ImageResolution::ResolutionUnit>(resolutionUnit)
    });
}

ImageDecoderCG::ImageDecoderCG(FragmentedSharedBuffer& data, AlphaOption, GammaAndColorProfileOption)
{
    RetainPtr<CFStringRef> utiHint;
    if (data.size() >= 32)
        utiHint = CGImageSourceGetTypeWithData(data.makeContiguous()->createCFData().get(), nullptr, nullptr);

    if (utiHint) {
        const void* key = kCGImageSourceTypeIdentifierHint;
        const void* value = utiHint.get();
        RetainPtr options = adoptCF(CFDictionaryCreate(kCFAllocatorDefault, &key, &value, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
        lazyInitialize(m_nativeDecoder, adoptCF(CGImageSourceCreateIncremental(options.get())));
    } else
        lazyInitialize(m_nativeDecoder, adoptCF(CGImageSourceCreateIncremental(nullptr)));
}

size_t ImageDecoderCG::bytesDecodedToDetermineProperties() const
{
    // Measured by tracing malloc/calloc calls on Mac OS 10.6.6, x86_64.
    // A non-zero value ensures cached images with no decoded frames still enter
    // the live decoded resources list when the CGImageSource decodes image
    // properties, allowing the cache to prune the partially decoded image.
    // This value is likely to be inaccurate on other platforms, but the overall
    // behavior is unchanged.
    return 13088;
}

RefPtr<StringImpl> ImageDecoderCG::filenameExtension() const
{
    return WebCore::preferredExtensionForImageType(uti());
}

RefPtr<StringImpl> ImageDecoderCG::accessibilityDescription() const
{
    if (!MediaAccessibilityLibrary() || !canLoad_MediaAccessibility_MAImageCaptioningCopyCaptionWithSource())
        return { };
    
    RetainPtr description = adoptCF(MAImageCaptioningCopyCaptionWithSource(m_nativeDecoder.get(), nullptr));
    if (!description)
        return { };
    return StringImpl::create(description.get());
}

EncodedDataStatus ImageDecoderCG::encodedDataStatus() const
{
    if (m_encodedDataStatus == EncodedDataStatus::Error || m_encodedDataStatus == EncodedDataStatus::Complete)
        return m_encodedDataStatus;

    // The image source UTI can be changed while receiving more encoded data.
    RefPtr<StringImpl> uti = this->uti();
    if (isEmpty(uti))
        return EncodedDataStatus::Unknown;

    if (!isSupportedImageType(uti)) {
        m_encodedDataStatus = EncodedDataStatus::Error;
        return m_encodedDataStatus;
    }

    switch (CGImageSourceGetStatus(m_nativeDecoder.get())) {
    case kCGImageStatusUnknownType:
        m_encodedDataStatus = EncodedDataStatus::Error;
        break;

    case kCGImageStatusUnexpectedEOF:
    case kCGImageStatusInvalidData:
    case kCGImageStatusReadingHeader:
        // Ragnaros yells: TOO SOON! You have awakened me TOO SOON, Executus!
        if (!m_isAllDataReceived)
            m_encodedDataStatus = EncodedDataStatus::Unknown;
        else
            m_encodedDataStatus = EncodedDataStatus::Error;
        break;

    case kCGImageStatusIncomplete: {
        if (m_encodedDataStatus == EncodedDataStatus::SizeAvailable)
            break;

        auto image0Properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), 0, imageSourceOptions().get()));
        if (!image0Properties || !CFDictionaryContainsKey(image0Properties.get(), kCGImagePropertyPixelWidth) || !CFDictionaryContainsKey(image0Properties.get(), kCGImagePropertyPixelHeight)) {
            m_encodedDataStatus = EncodedDataStatus::TypeAvailable;
            break;
        }

        m_encodedDataStatus = EncodedDataStatus::SizeAvailable;
        break;
    }

    case kCGImageStatusComplete:
        m_encodedDataStatus = EncodedDataStatus::Complete;
        break;
    }

    return m_encodedDataStatus;
}

bool ImageDecoderCG::hasHDRGainMap() const
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    RetainPtr properties = adoptCF(CGImageSourceCopyProperties(m_nativeDecoder.get(), imageSourceMetadataOptions().get()));
    if (!properties)
        return false;

    // Look for FileContentsDictionary like this one:
    //
    // "{FileContents}" = {
    //      ImageCount = 1;
    //      Images = ( {
    //              AuxiliaryData = ( {
    //                      AuxiliaryDataType = kCGImageAuxiliaryDataTypeISOGainMap;
    //                      Height = 667;
    //                      Orientation = 1;
    //                      PixelFormat = 875836518;
    //                      Width = 1000;
    //              } );
    RetainPtr fileContentsProperties = dynamic_cf_cast<CFDictionaryRef>(CFDictionaryGetValue(properties.get(), kCGImagePropertyFileContentsDictionary));
    if (!fileContentsProperties)
        return false;

    RetainPtr imagesInfoArray = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(fileContentsProperties, kCGImagePropertyImages));
    if (!imagesInfoArray || !CFArrayGetCount(imagesInfoArray))
        return false;

    RetainPtr imageInfo = dynamic_cf_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(imagesInfoArray, 0));
    if (!imageInfo)
        return false;

    RetainPtr auxiliaryDataArray = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(imageInfo, kCGImagePropertyAuxiliaryData));
    if (!auxiliaryDataArray)
        return false;

    CFIndex count = CFArrayGetCount(auxiliaryDataArray);
    for (CFIndex index = 0; index < count; ++index) {
        RetainPtr auxiliaryData = dynamic_cf_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(auxiliaryDataArray, index));
        if (!auxiliaryData)
            continue;

        RetainPtr type = dynamic_cf_cast<CFStringRef>(CFDictionaryGetValue(auxiliaryData, kCGImagePropertyAuxiliaryDataType));
        if (!type)
            continue;

        if (CFStringCompare(type, kCGImageAuxiliaryDataTypeHDRGainMap, 0) == kCFCompareEqualTo || CFStringCompare(type, kCGImageAuxiliaryDataTypeISOGainMap, 0) == kCFCompareEqualTo)
            return true;
    }
#endif
    return false;
}

size_t ImageDecoderCG::frameCount() const
{
    return CGImageSourceGetCount(m_nativeDecoder.get());
}

size_t ImageDecoderCG::primaryFrameIndex() const
{
    return CGImageSourceGetPrimaryImageIndex(m_nativeDecoder.get());
}

RepetitionCount ImageDecoderCG::repetitionCount() const
{
    RetainPtr<CFDictionaryRef> properties = adoptCF(CGImageSourceCopyProperties(m_nativeDecoder.get(), imageSourceOptions().get()));
    RetainPtr animationProperties = animationPropertiesFromProperties(properties.get());

    // Turns out we're not an animated image after all, so we don't animate.
    if (!animationProperties)
        return RepetitionCountNone;

    RetainPtr num = (CFNumberRef)CFDictionaryGetValue(animationProperties, WebCoreCGImagePropertyLoopCount);

    // No property means loop once.
    if (!num)
        return RepetitionCountOnce;

    RepetitionCount loopCount;
    CFNumberGetValue(num, kCFNumberIntType, &loopCount);

    // A property with value 0 means loop forever.
    if (!loopCount)
        return RepetitionCountInfinite;

    return loopCount;
}

std::optional<IntPoint> ImageDecoderCG::hotSpot() const
{
    RetainPtr properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), 0, imageSourceOptions().get()));
    if (!properties)
        return std::nullopt;
    
    int x = -1, y = -1;
    RetainPtr num = (CFNumberRef)CFDictionaryGetValue(properties.get(), CFSTR("hotspotX"));
    if (!num || !CFNumberGetValue(num, kCFNumberIntType, &x))
        return std::nullopt;
    
    num = (CFNumberRef)CFDictionaryGetValue(properties.get(), CFSTR("hotspotY"));
    if (!num || !CFNumberGetValue(num, kCFNumberIntType, &y))
        return std::nullopt;
    
    if (x < 0 || y < 0)
        return std::nullopt;
    
    return IntPoint(x, y);
}

bool ImageDecoderCG::hasAlpha() const
{
    RefPtr<StringImpl> uti = this->uti();
    
    // Return false if there is no image type or the image type is JPEG, because
    // JPEG does not support alpha transparency.
    if (isEmpty(uti) || equal(uti, "public.jpeg"_s))
        return false;
    
    // FIXME: Could return false for other non-transparent image formats.
    // FIXME: Could maybe return false for a GIF Frame if we have enough info in the GIF properties dictionary
    // to determine whether or not a transparent color was defined.
    return true;
}

IntSize ImageDecoderCG::frameSizeAtIndex(size_t index, SubsamplingLevel subsamplingLevel) const
{
    RetainPtr properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceOptions(subsamplingLevel).get()));
    return frameSizeFromProperties(properties.get());
}

FloatSize ImageDecoderCG::frameDensityAtIndex(size_t index) const
{
    RetainPtr properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceOptions().get()));
    return frameDensityFromProperties(properties.get());
}

bool ImageDecoderCG::frameIsCompleteAtIndex(size_t index) const
{
    ASSERT(frameCount());
    // CGImageSourceGetStatusAtIndex() changes the return status value from kCGImageStatusIncomplete
    // to kCGImageStatusComplete only if (index > 1 && index < frameCount() - 1). To get an accurate
    // result for the last frame (or the single frame of the static image) use CGImageSourceGetStatus()
    // instead for this frame.
    if (index == frameCount() - 1)
        return CGImageSourceGetStatus(m_nativeDecoder.get()) == kCGImageStatusComplete;
    return CGImageSourceGetStatusAtIndex(m_nativeDecoder.get(), index) == kCGImageStatusComplete;
}

ImageOrientation ImageDecoderCG::frameOrientationAtIndex(size_t index) const
{
    RetainPtr properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceOptions().get()));
    if (!properties)
        return ImageOrientation::Orientation::None;

    return orientationFromProperties(properties.get());
}

std::optional<IntSize> ImageDecoderCG::frameDensityCorrectedSizeAtIndex(size_t index) const
{
    RetainPtr properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceOptions().get()));
    if (!properties)
        return std::nullopt;

    if (!mayHaveDensityCorrectedSize(properties.get()))
        return std::nullopt;

    RetainPtr propertiesWithMetadata = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceMetadataOptions().get()));
    if (!propertiesWithMetadata)
        return std::nullopt;
    
    return densityCorrectedSizeFromProperties(propertiesWithMetadata.get());
}

Seconds ImageDecoderCG::frameDurationAtIndex(size_t index) const
{
    RetainPtr<CFDictionaryRef> properties = nullptr;
    RetainPtr<CFDictionaryRef> frameProperties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceOptions().get()));
    RetainPtr animationProperties = animationPropertiesFromProperties(frameProperties.get());

    if (frameProperties && !animationProperties) {
        properties = adoptCF(CGImageSourceCopyProperties(m_nativeDecoder.get(), imageSourceOptions().get()));
        animationProperties = animationPropertiesFromProperties(properties.get(), WebCoreCGImagePropertyAVISDictionary, index);
        if (!animationProperties)
            animationProperties = animationPropertiesFromProperties(properties.get(), WebCoreCGImagePropertyHEICSDictionary, index);
    }

    // Use the unclamped frame delay if it exists. Otherwise use the clamped frame delay.
    float value = 0;
    if (animationProperties) {
        if (RetainPtr num = (CFNumberRef)CFDictionaryGetValue(animationProperties, WebCoreCGImagePropertyUnclampedDelayTime))
            CFNumberGetValue(num, kCFNumberFloatType, &value);
        else if (RetainPtr num = (CFNumberRef)CFDictionaryGetValue(animationProperties, WebCoreCGImagePropertyDelayTime))
            CFNumberGetValue(num, kCFNumberFloatType, &value);
    }

    Seconds duration(value);

    // Many annoying ads specify a 0 duration to make an image flash as quickly as possible.
    // We follow Firefox's behavior and use a duration of 100 ms for any frames that specify
    // a duration of <= 10 ms. See <rdar://problem/7689300> and <http://webkit.org/b/36082>
    // for more information.
    if (duration < 11_ms)
        return 100_ms;
    return duration;
}

bool ImageDecoderCG::frameHasAlphaAtIndex(size_t index) const
{
    return !frameIsCompleteAtIndex(index) || hasAlpha();
}

bool ImageDecoderCG::fetchFrameMetaDataAtIndex(size_t index, SubsamplingLevel subsamplingLevel, const DecodingOptions& options, ImageFrame& frame) const
{
    RetainPtr properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceOptions(subsamplingLevel).get()));
    if (!properties)
        return false;

    frame.m_naturalSize = frameSizeFromProperties(properties.get());
    if (options.hasSizeForDrawing()) {
        ASSERT(frame.hasNativeImage(options.decodingDestination()));
        frame.m_size = frame.nativeImage(options.decodingDestination())->size();
    } else
        frame.m_size = frame.m_naturalSize;

    frame.m_density = frameDensityFromProperties(properties.get());

    if (!mayHaveDensityCorrectedSize(properties.get()))
        frame.m_densityCorrectedSize = std::nullopt;
    else if (RetainPtr propertiesWithMetadata = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), index, imageSourceMetadataOptions().get())))
        frame.m_densityCorrectedSize = densityCorrectedSizeFromProperties(propertiesWithMetadata.get());
    else
        frame.m_densityCorrectedSize = std::nullopt;

    bool frameIsComplete = frameIsCompleteAtIndex(index);

    frame.m_subsamplingLevel = subsamplingLevel;
    frame.m_hasAlpha = !frameIsComplete || hasAlpha();
    frame.m_orientation = orientationFromProperties(properties.get());
    frame.m_decodingStatus = frameIsComplete ? DecodingStatus::Complete : DecodingStatus::Partial;
    return true;
}

std::optional<GainMap> ImageDecoderCG::frameGainMapAtIndex(size_t index, const DecodingOptions& decodingOptions)
{
#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
    if (decodingOptions.decodingDestination() != DecodingDestination::BaseAndGainMap)
        return std::nullopt;

    RetainPtr auxiliaryOptions = adoptCF(CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    CFDictionarySetValue(auxiliaryOptions.get(), kCGImageAuxiliaryDataRepresentation, kCGImageAuxiliaryDataRepresentationPixelBuffer);

    RetainPtr auxiliaryInfo = adoptCF(CGImageSourceCopyAuxiliaryDataInfoAtIndexWithOptions(m_nativeDecoder.get(), index, kCGImageAuxiliaryDataTypeISOGainMap, auxiliaryOptions.get()));
    if (!auxiliaryInfo)
        auxiliaryInfo = adoptCF(CGImageSourceCopyAuxiliaryDataInfoAtIndexWithOptions(m_nativeDecoder.get(), index, kCGImageAuxiliaryDataTypeHDRGainMap, auxiliaryOptions.get()));

    if (!auxiliaryInfo)
        return std::nullopt;

    RetainPtr metadata = dynamic_cf_cast<CGImageMetadataRef>(CFDictionaryGetValue(auxiliaryInfo.get(), kCGImageAuxiliaryDataInfoMetadata));
    RetainPtr gainMapPixelBuffer = dynamic_cf_cast<CVPixelBufferRef>(CFDictionaryGetValue(auxiliaryInfo.get(), kCGImageAuxiliaryDataInfoPixelBuffer));
    RetainPtr colorSpace = dynamic_cf_cast<CGColorSpaceRef>(CFDictionaryGetValue(auxiliaryInfo.get(), kCGImageAuxiliaryDataInfoColorSpace));

    if (!metadata || !gainMapPixelBuffer)
        return std::nullopt;

    return GainMap {
        WTF::move(metadata),
        WTF::move(gainMapPixelBuffer),
        colorSpace ? std::optional<ColorSpace> { ColorSpace(WTF::move(colorSpace)) } : std::nullopt
    };
#else
    UNUSED_PARAM(index);
    UNUSED_PARAM(decodingOptions);
    return std::nullopt;
#endif
}

PlatformImagePtr ImageDecoderCG::createFrameImageAtIndex(size_t index, SubsamplingLevel subsamplingLevel, const DecodingOptions& decodingOptions)
{
    LOG(Images, "ImageDecoder %p createFrameImageAtIndex %lu", this, index);
    RetainPtr<CFDictionaryRef> options;
    RetainPtr<CGImageRef> image;

    ASSERT(decodingOptions.decodingMode() != DecodingMode::Auto);

    if (decodingOptions.decodingMode() == DecodingMode::Synchronous) {
        // Decode an image synchronously for its native size.
        options = imageSourceOptions(subsamplingLevel, decodingOptions.decodingDestination());
        image = adoptCF(CGImageSourceCreateImageAtIndex(m_nativeDecoder.get(), index, options.get()));
    } else {
        auto size = frameSizeAtIndex(index, SubsamplingLevel::Default);

        // Don't consider the subsamplingLevel when comparing the image native size with sizeForDrawing.
        if (auto sizeForDrawing = decodingOptions.sizeForDrawing()) {
            // See which size is smaller: the image native size or the decodingSize.
            if (sizeForDrawing->unclampedArea() < size.unclampedArea())
                size = *sizeForDrawing;
        }

        options = imageSourceThumbnailOptions(subsamplingLevel, size, decodingOptions.decodingDestination());
        image = adoptCF(CGImageSourceCreateThumbnailAtIndex(m_nativeDecoder.get(), index, options.get()));
    }
    
#if PLATFORM(IOS_FAMILY)
    // <rdar://problem/7371198> - CoreGraphics changed the default caching behaviour in iOS 4.0 to kCGImageCachingTransient
    // which caused a performance regression for us since the images had to be resampled/recreated every time we called
    // CGContextDrawImage. We now tell CG to cache the drawn images. See also <rdar://problem/14366755> -
    // CoreGraphics needs to un-deprecate kCGImageCachingTemporary since it's still not the default.
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    CGImageSetCachingFlags(image.get(), kCGImageCachingTemporary);
ALLOW_DEPRECATED_DECLARATIONS_END
#endif // PLATFORM(IOS_FAMILY)

    if (!m_isXBitmapImage)
        return image;
    
    // If it is an xbm image, mask out all the white areas to render them transparent.
    const CGFloat maskingColors[6] = {255, 255,  255, 255, 255, 255};
    RetainPtr<CGImageRef> maskedImage = adoptCF(CGImageCreateWithMaskingColors(image.get(), maskingColors));
    return maskedImage ? maskedImage : image;
}

RefPtr<StringImpl> ImageDecoderCG::decodeUTI(const SharedBuffer& data) const
{
    return decodeUTI(m_nativeDecoder.get(), data);
}

RefPtr<StringImpl> ImageDecoderCG::decodeUTI(CGImageSourceRef imageSource, const SharedBuffer& data)
{
    auto uti = StringImpl::create(protect(CGImageSourceGetType(imageSource)).get());
    if (!equal(uti, "public.heif"_s) && !equal(uti, "public.heic"_s) && !equal(uti, "public.heics"_s))
        return uti;

    if (data.size() < sizeof(unsigned)) {
        ASSERT_NOT_REACHED();
        return uti;
    }

    static const FourCC ftypSignature = std::span { "ftyp" };
    static const FourCC avifBrand = std::span { "avif" };
    static const FourCC avisBrand = std::span { "avis" };

    auto boxUnsigned = [span = data.span()](unsigned index) -> unsigned {
        constexpr bool isLittleEndian = false;
        auto value = reinterpretCastSpanStartTo<const unsigned>(span.subspan(index * sizeof(unsigned)));
        // Numbers in the file are BigEndian.
        return flipBytesIfLittleEndian(value, isLittleEndian);
    };

    auto checkAVIFBrand = [](unsigned brand) -> std::optional<RefPtr<StringImpl>> {
        if (brand == avifBrand)
            return "public.avif"_s;
        if (brand == avisBrand)
            return "public.avis"_s;
        return std::nullopt;
    };

    // HEIF/AVIF files start with an ftyp box
    //
    //  aligned(8) class GeneralTypeBox(code) extends Box(code) {
    //      unsigned int(32)    major_brand;
    //      unsigned int(32)    minor_version;
    //      unsigned int(32)    compatible_brands[];    // to end of the box
    //  }
    //
    // A box starts with 4 bytes for the size (including the length bytes).
    // An image is considered an AVIF if "avif" or "avis" is present in its
    // major_brand or in one of the compatible_brands.

    // Get the box size. This size includes the length bytes.
    unsigned boxUnsignedIndex = 0;
    unsigned boxByteSize = boxUnsigned(boxUnsignedIndex++);
    if (boxByteSize % 4 || boxByteSize > data.size())
        return uti;

    unsigned boxUnsignedSize = boxByteSize / sizeof(unsigned);
    if (boxUnsignedSize < 4)
        return uti;

    // Check the box type signature.
    if (boxUnsigned(boxUnsignedIndex++) != ftypSignature)
        return uti;

    // Check major_brand.
    if (auto avifUTI = checkAVIFBrand(boxUnsigned(boxUnsignedIndex++)))
        return *avifUTI;

    // Skip minor_version.
    ++boxUnsignedIndex;

    // 100 is reasonable limit for compatible_brands length.
    static constexpr unsigned maxBoxBrandCount = 100;
    auto boxBrandCount = std::min(maxBoxBrandCount, boxUnsignedSize - boxUnsignedIndex);

    // Check compatible_brands.
    while (boxBrandCount) {
        if (auto avifUTI = checkAVIFBrand(boxUnsigned(boxUnsignedIndex++)))
            return *avifUTI;
        --boxBrandCount;
    }

    return uti;
}

void ImageDecoderCG::setData(const FragmentedSharedBuffer& data, bool allDataReceived)
{
    m_isAllDataReceived = allDataReceived;
    
    auto contiguousData = data.makeContiguous();
    
    // On Mac the NSData inside the FragmentedSharedBuffer can be secretly appended to without the FragmentedSharedBuffer's knowledge.
    // We use FragmentedSharedBuffer's ability to wrap itself inside CFData to get around this, ensuring that ImageIO is
    // really looking at the FragmentedSharedBuffer.
    CGImageSourceUpdateData(m_nativeDecoder.get(), contiguousData->createCFData().get(), allDataReceived);
    
    m_uti = decodeUTI(contiguousData.get());
    m_isXBitmapImage = equal(m_uti, "public.xbitmap-image"_s);
}

bool ImageDecoderCG::canDecodeType(StringImpl* mimeType)
{
    return MIMETypeRegistry::isSupportedImageMIMEType(mimeType);
}

#if ENABLE(QUICKLOOK_FULLSCREEN)
bool ImageDecoderCG::isMaybePanoramic() const
{
    auto imageSize = FloatSize(frameSizeAtIndex(0));
    auto aspectRatio = imageSize.aspectRatio();

    return aspectRatio > panoramicImageAspectRatioThreshold;
}

bool ImageDecoderCG::isPanorama() const
{
    auto imageSize = FloatSize(frameSizeAtIndex(0));
    auto aspectRatio = imageSize.aspectRatio();

    if (aspectRatio <= panoramicImageAspectRatioThreshold)
        return false;

    constexpr float panoramicImageMinDimension = 800;
    constexpr float panoramicImageMaxDimension = 30000;
    return imageSize.minDimension() > panoramicImageMinDimension && imageSize.maxDimension() < panoramicImageMaxDimension;
}
#endif

#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
std::optional<float> ImageDecoderCG::focalLengthIn35mm() const
{
    RetainPtr properties = adoptCF(CGImageSourceCopyPropertiesAtIndex(m_nativeDecoder.get(), primaryFrameIndex(), imageSourceOptions().get()));
    if (!properties)
        return std::nullopt;

    RetainPtr exif = dynamic_cf_cast<CFDictionaryRef>(CFDictionaryGetValue(properties.get(), kCGImagePropertyExifDictionary));
    if (!exif)
        return std::nullopt;

    RetainPtr focalLength = dynamic_cf_cast<CFNumberRef>(CFDictionaryGetValue(exif.get(), kCGImagePropertyExifFocalLenIn35mmFilm));
    if (!focalLength)
        return std::nullopt;

    float value = 0;
    if (!CFNumberGetValue(focalLength.get(), kCFNumberFloatType, &value) || !std::isfinite(value) || value <= 0)
        return std::nullopt;
    return value;
}
#endif

#if ENABLE(SPATIAL_IMAGE_DETECTION)
bool ImageDecoderCG::isSpatial() const
{
    CGImageSourceRef imageSource = m_nativeDecoder.get();

    if (!canLoad_PhotosFormats_PFMetadataImageSourceIsSpatialMedia())
        return false;

    return softLink_PhotosFormats_PFMetadataImageSourceIsSpatialMedia(imageSource);
}

std::optional<unsigned> ImageDecoderCG::spatialEyeFrameIndex(const CFStringRef groupImageIndex) const
{
    if (!isSpatial())
        return std::nullopt;

    CGImageSourceRef source = m_nativeDecoder.get();
    RetainPtr containerProps = adoptCF(CGImageSourceCopyProperties(source, nullptr));
    if (!containerProps)
        return std::nullopt;

    RetainPtr groupsArray = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(containerProps.get(), kCGImagePropertyGroups));
    if (!groupsArray || !CFArrayGetCount(groupsArray.get()))
        return std::nullopt;

    RetainPtr groupInfo = dynamic_cf_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(groupsArray.get(), 0));
    if (!groupInfo)
        return std::nullopt;

    if (RetainPtr num = dynamic_cf_cast<CFNumberRef>(CFDictionaryGetValue(groupInfo.get(), groupImageIndex))) {
        unsigned index;
        CFNumberGetValue(num.get(), kCFNumberIntType, &index);
        return index;
    }

    return std::nullopt;
}

std::optional<unsigned> ImageDecoderCG::spatialLeftEyeFrameIndex() const
{
    return spatialEyeFrameIndex(kCGImagePropertyGroupImageIndexLeft);
}

std::optional<unsigned> ImageDecoderCG::spatialRightEyeFrameIndex() const
{
    return spatialEyeFrameIndex(kCGImagePropertyGroupImageIndexRight);
}

static std::optional<SpatialImageEyeProperties> spatialImageEyePropertiesFromDictionary(CFDictionaryRef props, CFDictionaryRef groupInfo)
{
    if (!props || !groupInfo)
        return std::nullopt;

    SpatialImageEyeProperties result;

    if (RetainPtr groupIndex = dynamic_cf_cast<CFNumberRef>(CFDictionaryGetValue(groupInfo, kCGImagePropertyGroupIndex))) {
        unsigned index = 0;
        CFNumberGetValue(groupIndex.get(), kCFNumberIntType, &index);
        result.groupMetadata.groupIndex = index;
    }

    if (RetainPtr disparity = dynamic_cf_cast<CFNumberRef>(CFDictionaryGetValue(groupInfo, kCGImagePropertyGroupImageDisparityAdjustment))) {
        float value = 0.0f;
        CFNumberGetValue(disparity.get(), kCFNumberFloatType, &value);
        result.groupMetadata.disparityAdjustment = value;
    }

    if (RetainPtr heifDict = dynamic_cf_cast<CFDictionaryRef>(CFDictionaryGetValue(props, kCGImagePropertyHEIFDictionary))) {
        // Getting cameraMetadata.extrinsics.position.
        [&]() {
            RetainPtr extrinsicsDict = dynamic_cf_cast<CFDictionaryRef>(CFDictionaryGetValue(heifDict.get(), kIIOMetadata_CameraExtrinsicsKey));
            if (!extrinsicsDict)
                return;
            RetainPtr positionArray = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(extrinsicsDict.get(), kIIOCameraExtrinsics_Position));
            if (!positionArray)
                return;
            if (CFArrayGetCount(positionArray.get()) != 3)
                return;
            for (CFIndex i = 0; i < 3; ++i) {
                if (RetainPtr num = dynamic_cf_cast<CFNumberRef>(CFArrayGetValueAtIndex(positionArray.get(), i))) {
                    float value = 0.0f;
                    CFNumberGetValue(num.get(), kCFNumberFloatType, &value);
                    result.cameraMetadata.extrinsics.position[i] = value;
                }
            }
        }();

        // Getting cameraMetadata.extrinsics.rotation.
        [&]() {
            RetainPtr extrinsicsDict = dynamic_cf_cast<CFDictionaryRef>(CFDictionaryGetValue(heifDict.get(), kIIOMetadata_CameraExtrinsicsKey));
            if (!extrinsicsDict)
                return;
            RetainPtr rotationArray = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(extrinsicsDict.get(), kIIOCameraExtrinsics_Rotation));
            if (!rotationArray)
                return;
            if (CFArrayGetCount(rotationArray.get()) != 9)
                return;
            for (CFIndex i = 0; i < 9; ++i) {
                if (RetainPtr num = dynamic_cf_cast<CFNumberRef>(CFArrayGetValueAtIndex(rotationArray.get(), i))) {
                    float value = 0.0f;
                    CFNumberGetValue(num.get(), kCFNumberFloatType, &value);
                    result.cameraMetadata.extrinsics.rotation[i] = value;
                }
            }
        }();

        // Getting cameraMetadata.intrinsics.
        [&]() {
            RetainPtr modelDict = dynamic_cf_cast<CFDictionaryRef>(CFDictionaryGetValue(heifDict.get(), kIIOMetadata_CameraModelKey));
            if (!modelDict)
                return;
            RetainPtr intrinsicsArray = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(modelDict.get(), kIIOCameraModel_Intrinsics));
            if (!intrinsicsArray)
                return;
            if (CFArrayGetCount(intrinsicsArray.get()) != 9)
                return;
            for (CFIndex i = 0; i < 9; ++i) {
                if (RetainPtr num = dynamic_cf_cast<CFNumberRef>(CFArrayGetValueAtIndex(intrinsicsArray.get(), i))) {
                    float value = 0.0f;
                    CFNumberGetValue(num.get(), kCFNumberFloatType, &value);
                    result.cameraMetadata.intrinsics.matrix[i] = value;
                }
            }
        }();
    }

    return result;
}

std::optional<SpatialImageEyeProperties> ImageDecoderCG::spatialEyePropertiesAtIndex(unsigned index) const
{
    if (!isSpatial())
        return std::nullopt;

    CGImageSourceRef source = m_nativeDecoder.get();
    RetainPtr containerProps = adoptCF(CGImageSourceCopyProperties(source, nullptr));
    if (!containerProps)
        return std::nullopt;

    RetainPtr groupsArray = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(containerProps.get(), kCGImagePropertyGroups));
    if (!groupsArray || !CFArrayGetCount(groupsArray.get()))
        return std::nullopt;

    RetainPtr groupInfo = dynamic_cf_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(groupsArray.get(), 0));
    if (!groupInfo)
        return std::nullopt;

    RetainPtr props = adoptCF(CGImageSourceCopyPropertiesAtIndex(source, index, imageSourceMetadataOptions().get()));

    if (!props)
        return std::nullopt;

    return spatialImageEyePropertiesFromDictionary(props.get(), groupInfo.get());
}
#endif

} // namespace WebCore

#endif // USE(CG)
