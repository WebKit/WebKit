/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#if PLATFORM(COCOA)

#import <CoreVideo/CoreVideo.h>
#import <WebCore/PixelBufferConverterCV.h>
#import <WebCore/PlanarImageConverterCV.h>
#import <WebCore/VideoFrameCV.h>
#import <cmath>
#import <pal/spi/cf/CoreVideoSPI.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>

namespace TestWebKitAPI {

using namespace WebCore;
using namespace WebCore::PlanarImageConverter;

static constexpr size_t testWidth = 33;
static constexpr size_t testHeight = 17;

static constexpr std::array<OSType, 27> knownPixelFormats {
    kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
    kCVPixelFormatType_420YpCbCr8BiPlanarFullRange,
    kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange,
    kCVPixelFormatType_420YpCbCr10BiPlanarFullRange,
    kCVPixelFormatType_422YpCbCr8BiPlanarVideoRange,
    kCVPixelFormatType_422YpCbCr8BiPlanarFullRange,
    kCVPixelFormatType_422YpCbCr10BiPlanarVideoRange,
    kCVPixelFormatType_422YpCbCr10BiPlanarFullRange,
    kCVPixelFormatType_444YpCbCr8BiPlanarVideoRange,
    kCVPixelFormatType_444YpCbCr8BiPlanarFullRange,
    kCVPixelFormatType_444YpCbCr10BiPlanarVideoRange,
    kCVPixelFormatType_444YpCbCr10BiPlanarFullRange,
    kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar,
    kCVPixelFormatType_422YpCbCr8VideoRange_8A_TriPlanar,
    kCVPixelFormatType_444YpCbCr8VideoRange_8A_TriPlanar,
    kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar,
    kCVPixelFormatType_422YpCbCr10VideoRange_8A_TriPlanar,
    kCVPixelFormatType_444YpCbCr10VideoRange_8A_TriPlanar,
    kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar,
    kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar,
    pixelFormatWK420YpCbCr8FullRange8ATriPlanar,
    pixelFormatWK422YpCbCr8FullRange8ATriPlanar,
    pixelFormatWK444YpCbCr8FullRange8ATriPlanar,
    pixelFormatWK420YpCbCr10VideoRange16ATriPlanar,
    pixelFormatWK420YpCbCr10FullRange16ATriPlanar,
    pixelFormatWK422YpCbCr10FullRange16ATriPlanar,
    pixelFormatWK444YpCbCr10FullRange16ATriPlanar,
};

// The lookup registers WebKit's tri-planar formats with CoreVideo before they are allocated.
static RetainPtr<CVPixelBufferRef> createPixelBuffer(OSType format, size_t width = testWidth, size_t height = testHeight)
{
    pixelFormatDescription(format);
    CVPixelBufferRef pixelBuffer = nullptr;
    if (CVPixelBufferCreate(kCFAllocatorDefault, width, height, format, nullptr, &pixelBuffer) != kCVReturnSuccess)
        return nullptr;
    return adoptCF(pixelBuffer);
}

static DestinationPlane allocatePlane(Vector<uint8_t>& storage, size_t width, size_t height, SampleFormat format, uint8_t channels = 1)
{
    size_t stride = width * channels * format.sampleSize();
    storage = Vector<uint8_t>(FillWith { }, stride * height, uint8_t(0));
    return *makePlane(storage.mutableSpan(), 0, stride, width, height, format, channels);
}

static uint16_t sampleAt(const SourcePlane& plane, size_t x, size_t y, size_t channel = 0)
{
    auto row = plane.row(y);
    size_t index = (x * plane.channels + channel) * plane.format.sampleSize();
    if (plane.format.sampleSize() == 1)
        return row[index];
    return row[index] | (row[index + 1] << 8);
}

static void setSampleAt(const DestinationPlane& plane, size_t x, size_t y, uint16_t value)
{
    auto row = plane.row(y);
    size_t index = x * plane.format.sampleSize();
    row[index] = value & 0xff;
    if (plane.format.sampleSize() > 1)
        row[index + 1] = value >> 8;
}

struct FrameStorage {
    Vector<uint8_t> y;
    Vector<uint8_t> u;
    Vector<uint8_t> v;
    Vector<uint8_t> alpha;
};

static DestinationFrame allocateFrame(FrameStorage& storage, ChromaSubsampling subsampling, SampleFormat format, bool isFullRange, std::optional<SampleFormat> alphaFormat, size_t width = testWidth, size_t height = testHeight)
{
    size_t uvWidth = chromaWidth(subsampling, width);
    size_t uvHeight = chromaHeight(subsampling, height);
    std::optional<DestinationPlane> alpha;
    if (alphaFormat)
        alpha = allocatePlane(storage.alpha, width, height, *alphaFormat);
    return {
        subsampling,
        isFullRange,
        allocatePlane(storage.y, width, height, format),
        allocatePlane(storage.u, uvWidth, uvHeight, format),
        allocatePlane(storage.v, uvWidth, uvHeight, format),
        alpha,
    };
}

static SourceFrame asSource(const DestinationFrame& frame)
{
    std::optional<SourcePlane> alpha;
    if (frame.alpha)
        alpha = PlanarImageConverter::asSource(*frame.alpha);
    return { frame.subsampling, frame.isFullRange, PlanarImageConverter::asSource(frame.y), PlanarImageConverter::asSource(frame.u), PlanarImageConverter::asSource(frame.v), alpha };
}

static void fillPlaneWithPattern(const DestinationPlane& plane, unsigned seed)
{
    unsigned levels = 1u << plane.format.bitDepth;
    for (size_t y = 0; y < plane.height; ++y) {
        for (size_t x = 0; x < plane.width; ++x)
            setSampleAt(plane, x, y, (x * 7 + y * 13 + seed * 31) % levels);
    }
}

static void fillFrame(const DestinationFrame& frame)
{
    fillPlaneWithPattern(frame.y, 0);
    fillPlaneWithPattern(frame.u, 1);
    fillPlaneWithPattern(frame.v, 2);
    if (frame.alpha)
        fillPlaneWithPattern(*frame.alpha, 3);
}

static void expectEqualPlanes(const SourcePlane& expected, const SourcePlane& actual, const char* name)
{
    ASSERT_EQ(expected.width, actual.width) << name;
    ASSERT_EQ(expected.height, actual.height) << name;
    for (size_t y = 0; y < expected.height; ++y) {
        for (size_t x = 0; x < expected.width; ++x)
            ASSERT_EQ(sampleAt(expected, x, y), sampleAt(actual, x, y)) << name << " at " << x << "," << y;
    }
}

TEST(PlanarImageConverterCV, PixelFormatDescriptionsRoundTrip)
{
    for (auto format : knownPixelFormats) {
        auto description = pixelFormatDescription(format);
        ASSERT_TRUE(description);
        EXPECT_EQ(description->pixelFormat, format);
        EXPECT_EQ(PlanarImageConverter::pixelFormat(description->subsampling, description->color, description->isFullRange, description->alpha), format);
    }
    EXPECT_FALSE(pixelFormatDescription(kCVPixelFormatType_32BGRA));
    EXPECT_FALSE(PlanarImageConverter::pixelFormat(ChromaSubsampling::HorizontalAndVertical, eightBit, false, tenBitMSB));
}

TEST(PlanarImageConverterCV, RegisteredPixelFormats)
{
    static constexpr std::array<OSType, 7> registeredFormats {
        pixelFormatWK420YpCbCr8FullRange8ATriPlanar,
        pixelFormatWK422YpCbCr8FullRange8ATriPlanar,
        pixelFormatWK444YpCbCr8FullRange8ATriPlanar,
        pixelFormatWK420YpCbCr10VideoRange16ATriPlanar,
        pixelFormatWK420YpCbCr10FullRange16ATriPlanar,
        pixelFormatWK422YpCbCr10FullRange16ATriPlanar,
        pixelFormatWK444YpCbCr10FullRange16ATriPlanar,
    };
    for (auto format : registeredFormats) {
        auto description = pixelFormatDescription(format);
        ASSERT_TRUE(description) << "pixel format " << format;
        ASSERT_TRUE(description->alpha) << "pixel format " << format;

        RetainPtr coreVideoDescription = adoptCF(CVPixelFormatDescriptionCreateWithPixelFormatType(kCFAllocatorDefault, format));
        ASSERT_TRUE(coreVideoDescription) << "pixel format " << format;
        CFStringRef range = static_cast<CFStringRef>(CFDictionaryGetValue(coreVideoDescription, kCVPixelFormatComponentRange));
        EXPECT_TRUE(CFEqual(range, description->isFullRange ? kCVPixelFormatComponentRange_FullRange : kCVPixelFormatComponentRange_VideoRange)) << "pixel format " << format;
        NSArray *planes = ((__bridge NSDictionary *)coreVideoDescription.get())[(__bridge NSString *)kCVPixelFormatPlanes];
        ASSERT_EQ(planes.count, 3u) << "pixel format " << format;
        NSData *opaqueAlpha = planes[2][(__bridge NSString *)kCVPixelFormatBlackBlock];
        NSData *expectedOpaqueAlpha = description->alpha->sampleSize() > 1 ? [NSData dataWithBytes:"\xC0\xFF" length:2] : [NSData dataWithBytes:"\xFF" length:1];
        EXPECT_TRUE([opaqueAlpha isEqualToData:expectedOpaqueAlpha]) << "pixel format " << format;

        NSDictionary *attributes = @{ (__bridge NSString *)kCVPixelBufferIOSurfacePropertiesKey: @{ } };
        CVPixelBufferRef rawPixelBuffer = nullptr;
        ASSERT_EQ(CVPixelBufferCreate(kCFAllocatorDefault, testWidth, testHeight, format, (__bridge CFDictionaryRef)attributes, &rawPixelBuffer), kCVReturnSuccess) << "pixel format " << format;
        RetainPtr pixelBuffer = adoptCF(rawPixelBuffer);
        EXPECT_TRUE(CVPixelBufferGetIOSurface(pixelBuffer)) << "pixel format " << format;
        EXPECT_TRUE(ReadOnlyYUVPixelBufferPlanes { pixelBuffer }) << "pixel format " << format;
    }
}

TEST(PlanarImageConverterCV, PixelBufferSampleFormat)
{
    EXPECT_EQ(pixelBufferSampleFormat(eightBit), eightBit);
    EXPECT_EQ(pixelBufferSampleFormat(tenBitLSB), tenBitMSB);
    EXPECT_EQ(pixelBufferSampleFormat(twelveBitLSB), tenBitMSB);
    EXPECT_EQ(pixelBufferSampleFormat(tenBitMSB), tenBitMSB);
    EXPECT_EQ(pixelBufferSampleFormat(twelveBitMSB), tenBitMSB);
    EXPECT_FALSE(pixelBufferSampleFormat(sixteenBit));
}

TEST(PlanarImageConverterCV, PixelBufferPlanesMatchCoreVideo)
{
    for (auto format : knownPixelFormats) {
        RetainPtr pixelBuffer = createPixelBuffer(format);
        ASSERT_TRUE(pixelBuffer);
        EXPECT_TRUE(WritableYUVPixelBufferPlanes { pixelBuffer.get() });
        ReadOnlyYUVPixelBufferPlanes lockedPlanes { pixelBuffer.get() };
        ASSERT_TRUE(lockedPlanes);
        Borrow planes = lockedPlanes;
        auto subsampling = planes->description().subsampling;
        EXPECT_EQ(planes->y().width, testWidth);
        EXPECT_EQ(planes->y().height, testHeight);
        EXPECT_EQ(planes->y().format, planes->description().color);
        EXPECT_EQ(planes->uv().channels, 2);
        EXPECT_EQ(planes->uv().width, chromaWidth(subsampling, testWidth));
        EXPECT_EQ(planes->uv().height, chromaHeight(subsampling, testHeight));
        EXPECT_EQ(planes->alpha().has_value(), planes->description().alpha.has_value());
        if (planes->alpha())
            EXPECT_EQ(planes->alpha()->format, *planes->description().alpha);
    }

    RetainPtr bgra = createPixelBuffer(kCVPixelFormatType_32BGRA);
    EXPECT_FALSE(ReadOnlyYUVPixelBufferPlanes { bgra.get() });
}

TEST(PlanarImageConverterCV, VideoFrameColorSpaceRange)
{
    static constexpr std::array<std::pair<OSType, bool>, 8> cases { {
        { kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, false },
        { kCVPixelFormatType_420YpCbCr8BiPlanarFullRange, true },
        { kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar, false },
        { kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar, false },
        { kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar, false },
        { pixelFormatWK420YpCbCr10VideoRange16ATriPlanar, false },
        { pixelFormatWK420YpCbCr10FullRange16ATriPlanar, true },
        { pixelFormatWK422YpCbCr8FullRange8ATriPlanar, true },
    } };
    for (auto [format, isFullRange] : cases) {
        RetainPtr pixelBuffer = createPixelBuffer(format);
        ASSERT_TRUE(pixelBuffer) << "pixel format " << format;
        Ref frame = VideoFrameCV::create(MediaTime::zeroTime(), false, VideoFrame::Rotation::None, WTF::move(pixelBuffer));
        EXPECT_EQ(frame->colorSpace().fullRange, isFullRange) << "pixel format " << format;
    }
}

struct FrameCase {
    OSType pixelFormat;
    SampleFormat format;
    bool isFullRange;
    std::optional<SampleFormat> alpha;
};

static constexpr std::array frameCases {
    FrameCase { kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, eightBit, false, { } },
    FrameCase { kCVPixelFormatType_420YpCbCr8BiPlanarFullRange, eightBit, true, { } },
    FrameCase { kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange, tenBitLSB, false, { } },
    FrameCase { kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange, twelveBitLSB, false, { } },
    FrameCase { kCVPixelFormatType_422YpCbCr8BiPlanarVideoRange, eightBit, false, { } },
    FrameCase { kCVPixelFormatType_422YpCbCr10BiPlanarFullRange, tenBitLSB, true, { } },
    FrameCase { kCVPixelFormatType_444YpCbCr8BiPlanarFullRange, eightBit, true, { } },
    FrameCase { kCVPixelFormatType_444YpCbCr10BiPlanarVideoRange, twelveBitLSB, false, { } },
    FrameCase { kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar, eightBit, false, eightBit },
    FrameCase { kCVPixelFormatType_422YpCbCr8VideoRange_8A_TriPlanar, eightBit, false, eightBit },
    FrameCase { kCVPixelFormatType_444YpCbCr8VideoRange_8A_TriPlanar, eightBit, false, eightBit },
    FrameCase { kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar, tenBitLSB, false, tenBitLSB },
    FrameCase { kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar, twelveBitLSB, false, twelveBitLSB },
    FrameCase { pixelFormatWK420YpCbCr8FullRange8ATriPlanar, eightBit, true, eightBit },
    FrameCase { pixelFormatWK422YpCbCr8FullRange8ATriPlanar, eightBit, true, eightBit },
    FrameCase { pixelFormatWK444YpCbCr8FullRange8ATriPlanar, eightBit, true, eightBit },
    FrameCase { pixelFormatWK420YpCbCr10VideoRange16ATriPlanar, tenBitLSB, false, tenBitLSB },
    FrameCase { pixelFormatWK420YpCbCr10FullRange16ATriPlanar, twelveBitLSB, true, twelveBitLSB },
    FrameCase { pixelFormatWK422YpCbCr10FullRange16ATriPlanar, tenBitLSB, true, tenBitLSB },
    FrameCase { pixelFormatWK444YpCbCr10FullRange16ATriPlanar, twelveBitLSB, true, twelveBitLSB },
    // 8-bit full range, widened to 10-bit video range.
    FrameCase { kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar, eightBit, true, eightBit },
    FrameCase { kCVPixelFormatType_422YpCbCr10VideoRange_8A_TriPlanar, eightBit, true, eightBit },
    FrameCase { kCVPixelFormatType_444YpCbCr10VideoRange_8A_TriPlanar, eightBit, true, eightBit },
    FrameCase { kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange, eightBit, true, { } },
};

TEST(PlanarImageConverterCV, CopyFrameRoundTrips)
{
    for (auto& frameCase : frameCases) {
        auto description = pixelFormatDescription(frameCase.pixelFormat);
        ASSERT_TRUE(description);
        RetainPtr pixelBuffer = createPixelBuffer(frameCase.pixelFormat);
        ASSERT_TRUE(pixelBuffer);

        FrameStorage sourceStorage;
        auto source = allocateFrame(sourceStorage, description->subsampling, frameCase.format, frameCase.isFullRange, frameCase.alpha);
        fillFrame(source);
        ASSERT_TRUE(copyFrame(asSource(source), pixelBuffer.get())) << "pixel format " << frameCase.pixelFormat;

        FrameStorage resultStorage;
        auto result = allocateFrame(resultStorage, description->subsampling, frameCase.format, frameCase.isFullRange, frameCase.alpha);
        ASSERT_TRUE(copyFrame(pixelBuffer.get(), 0, 0, result)) << "pixel format " << frameCase.pixelFormat;

        expectEqualPlanes(PlanarImageConverter::asSource(source.y), PlanarImageConverter::asSource(result.y), "y");
        expectEqualPlanes(PlanarImageConverter::asSource(source.u), PlanarImageConverter::asSource(result.u), "u");
        expectEqualPlanes(PlanarImageConverter::asSource(source.v), PlanarImageConverter::asSource(result.v), "v");
        if (source.alpha)
            expectEqualPlanes(PlanarImageConverter::asSource(*source.alpha), PlanarImageConverter::asSource(*result.alpha), "alpha");
    }
}

TEST(PlanarImageConverterCV, CopyFrameStoresMSBAlignedSamples)
{
    RetainPtr pixelBuffer = createPixelBuffer(kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar);
    FrameStorage storage;
    auto frame = allocateFrame(storage, ChromaSubsampling::Horizontal, twelveBitLSB, false, twelveBitLSB);
    fillFrame(frame);
    setSampleAt(frame.y, 1, 0, 4095);
    setSampleAt(frame.u, 0, 0, 2048);
    setSampleAt(*frame.alpha, 0, 0, 1);
    ASSERT_TRUE(copyFrame(asSource(frame), pixelBuffer.get()));

    ReadOnlyYUVPixelBufferPlanes lockedPlanes { pixelBuffer.get() };
    ASSERT_TRUE(lockedPlanes);
    Borrow planes = lockedPlanes;
    EXPECT_EQ(sampleAt(planes->y(), 1, 0), 0xFFF0);
    EXPECT_EQ(sampleAt(planes->uv(), 0, 0, 0), 0x8000);
    EXPECT_EQ(sampleAt(*planes->alpha(), 0, 0), 0x0010);
}

struct OpaqueAlphaCase {
    OSType pixelFormat;
    SampleFormat format;
    bool isFullRange;
    uint16_t storedOpaqueAlpha;
};

// The registered formats store alpha MSB aligned like the color samples, CoreVideo's 16-bit alpha uses all 16 bits.
static constexpr std::array opaqueAlphaCases {
    OpaqueAlphaCase { pixelFormatWK420YpCbCr10VideoRange16ATriPlanar, tenBitLSB, false, 0xFFC0 },
    OpaqueAlphaCase { pixelFormatWK420YpCbCr10VideoRange16ATriPlanar, twelveBitLSB, false, 0xFFF0 },
    OpaqueAlphaCase { pixelFormatWK420YpCbCr10FullRange16ATriPlanar, tenBitLSB, true, 0xFFC0 },
    OpaqueAlphaCase { pixelFormatWK420YpCbCr10FullRange16ATriPlanar, twelveBitLSB, true, 0xFFF0 },
    OpaqueAlphaCase { kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar, tenBitLSB, false, 0xFFFF },
    OpaqueAlphaCase { kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar, twelveBitLSB, false, 0xFFFF },
    OpaqueAlphaCase { kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar, tenBitLSB, false, 0xFFFF },
    OpaqueAlphaCase { kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar, twelveBitLSB, false, 0xFFFF },
};

TEST(PlanarImageConverterCV, CopyFrameStoresOpaqueAlpha)
{
    for (auto& testCase : opaqueAlphaCases) {
        auto description = pixelFormatDescription(testCase.pixelFormat);
        ASSERT_TRUE(description) << "pixel format " << testCase.pixelFormat;
        RetainPtr pixelBuffer = createPixelBuffer(testCase.pixelFormat);
        ASSERT_TRUE(pixelBuffer);

        FrameStorage storage;
        auto frame = allocateFrame(storage, description->subsampling, testCase.format, testCase.isFullRange, testCase.format);
        fillFrame(frame);
        for (size_t y = 0; y < testHeight; ++y) {
            for (size_t x = 0; x < testWidth; ++x)
                setSampleAt(*frame.alpha, x, y, (1u << testCase.format.bitDepth) - 1);
        }
        ASSERT_TRUE(copyFrame(asSource(frame), pixelBuffer.get())) << "pixel format " << testCase.pixelFormat;

        ReadOnlyYUVPixelBufferPlanes lockedPlanes { pixelBuffer.get() };
        ASSERT_TRUE(lockedPlanes);
        Borrow planes = lockedPlanes;
        for (size_t y = 0; y < testHeight; ++y) {
            for (size_t x = 0; x < testWidth; ++x)
                ASSERT_EQ(sampleAt(*planes->alpha(), x, y), testCase.storedOpaqueAlpha) << "pixel format " << testCase.pixelFormat << " bit depth " << static_cast<int>(testCase.format.bitDepth) << " at " << x << "," << y;
        }
    }
}

TEST(PlanarImageConverterCV, CopyFrameWidensFullRange)
{
    RetainPtr pixelBuffer = createPixelBuffer(kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar);
    FrameStorage storage;
    auto frame = allocateFrame(storage, ChromaSubsampling::HorizontalAndVertical, eightBit, true, eightBit);
    fillFrame(frame);
    setSampleAt(frame.y, 0, 0, 0);
    setSampleAt(frame.y, 1, 0, 255);
    setSampleAt(frame.u, 0, 0, 128);
    setSampleAt(*frame.alpha, 0, 0, 255);
    ASSERT_TRUE(copyFrame(asSource(frame), pixelBuffer.get()));

    ReadOnlyYUVPixelBufferPlanes lockedPlanes { pixelBuffer.get() };
    ASSERT_TRUE(lockedPlanes);
    Borrow planes = lockedPlanes;
    EXPECT_EQ(sampleAt(planes->y(), 0, 0), 64 << 6);
    EXPECT_EQ(sampleAt(planes->y(), 1, 0), 940 << 6);
    EXPECT_EQ(sampleAt(planes->uv(), 0, 0, 0), 512 << 6);
    EXPECT_EQ(sampleAt(*planes->alpha(), 0, 0), 255);
}

TEST(PlanarImageConverterCV, CopyFrameRect)
{
    RetainPtr pixelBuffer = createPixelBuffer(kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange);
    FrameStorage sourceStorage;
    auto source = allocateFrame(sourceStorage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, false, { });
    fillFrame(source);
    ASSERT_TRUE(copyFrame(asSource(source), pixelBuffer.get()));

    FrameStorage rectStorage;
    auto rect = allocateFrame(rectStorage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, false, { }, 9, 5);
    ASSERT_TRUE(copyFrame(pixelBuffer.get(), 4, 2, rect));
    for (size_t y = 0; y < 5; ++y) {
        for (size_t x = 0; x < 9; ++x)
            EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect.y), x, y), sampleAt(PlanarImageConverter::asSource(source.y), x + 4, y + 2));
    }
    for (size_t y = 0; y < 3; ++y) {
        for (size_t x = 0; x < 5; ++x) {
            EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect.u), x, y), sampleAt(PlanarImageConverter::asSource(source.u), x + 2, y + 1));
            EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect.v), x, y), sampleAt(PlanarImageConverter::asSource(source.v), x + 2, y + 1));
        }
    }

    // The origin of a 4:2:0 rect is on even coordinates, and the rect stays inside the pixel buffer.
    EXPECT_FALSE(copyFrame(pixelBuffer.get(), 3, 2, rect));
    EXPECT_FALSE(copyFrame(pixelBuffer.get(), 4, 1, rect));
    EXPECT_FALSE(copyFrame(pixelBuffer.get(), 26, 2, rect));
}

TEST(PlanarImageConverterCV, CopyFrameDownsamplesChroma)
{
    if (!isBackendAvailable(Backend::LibYUV))
        return;

    constexpr size_t width = 8;
    constexpr size_t height = 4;
    RetainPtr pixelBuffer = createPixelBuffer(kCVPixelFormatType_422YpCbCr10BiPlanarVideoRange, width, height);
    FrameStorage sourceStorage;
    auto source = allocateFrame(sourceStorage, ChromaSubsampling::Horizontal, tenBitLSB, false, { }, width, height);
    fillPlaneWithPattern(source.y, 0);
    for (size_t y = 0; y < source.u.height; ++y) {
        for (size_t x = 0; x < source.u.width; ++x) {
            setSampleAt(source.u, x, y, 100 + 20 * y + 4 * x);
            setSampleAt(source.v, x, y, 600 - 20 * y - 4 * x);
        }
    }
    ASSERT_TRUE(copyFrame(asSource(source), pixelBuffer.get()));

    FrameStorage resultStorage;
    auto result = allocateFrame(resultStorage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, false, { }, width, height);
    ASSERT_TRUE(copyFrame(pixelBuffer.get(), 0, 0, result));
    expectEqualPlanes(PlanarImageConverter::asSource(source.y), PlanarImageConverter::asSource(result.y), "y");
    for (size_t y = 0; y < result.u.height; ++y) {
        for (size_t x = 0; x < result.u.width; ++x) {
            EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(result.u), x, y), 110 + 40 * y + 4 * x);
            EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(result.v), x, y), 590 - 40 * y - 4 * x);
        }
    }

    // Chroma is never upsampled.
    RetainPtr pixelBuffer420 = createPixelBuffer(kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange, width, height);
    EXPECT_FALSE(copyFrame(pixelBuffer420.get(), 0, 0, source));
}

TEST(PlanarImageConverterCV, CopyFrameReadsAlphaOverride)
{
    RetainPtr pixelBuffer = createPixelBuffer(kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar);
    FrameStorage withAlphaStorage;
    auto withAlpha = allocateFrame(withAlphaStorage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, false, eightBit);
    fillFrame(withAlpha);
    ASSERT_TRUE(copyFrame(asSource(withAlpha), pixelBuffer.get()));

    Vector<uint8_t> overrideStorage;
    auto alphaOverride = allocatePlane(overrideStorage, testWidth, testHeight, tenBitLSB);
    fillPlaneWithPattern(alphaOverride, 9);

    FrameStorage resultStorage;
    auto result = allocateFrame(resultStorage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, false, tenBitLSB);
    ASSERT_TRUE(copyFrame(pixelBuffer.get(), 0, 0, result, PlanarImageConverter::asSource(alphaOverride)));
    expectEqualPlanes(PlanarImageConverter::asSource(alphaOverride), PlanarImageConverter::asSource(*result.alpha), "alpha");

    Vector<uint8_t> smallStorage;
    auto small = allocatePlane(smallStorage, testWidth - 1, testHeight, tenBitLSB);
    EXPECT_FALSE(copyFrame(pixelBuffer.get(), 0, 0, result, PlanarImageConverter::asSource(small)));
}

TEST(PlanarImageConverterCV, CopyColorPlanes)
{
    RetainPtr fullRange = createPixelBuffer(kCVPixelFormatType_420YpCbCr8BiPlanarFullRange);
    FrameStorage sourceStorage;
    auto source = allocateFrame(sourceStorage, ChromaSubsampling::HorizontalAndVertical, eightBit, true, { });
    fillFrame(source);
    ASSERT_TRUE(copyFrame(asSource(source), fullRange.get()));

    RetainPtr withAlpha = createPixelBuffer(kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar);
    ASSERT_TRUE(copyColorPlanes(fullRange.get(), withAlpha.get()));
    {
        ReadOnlyYUVPixelBufferPlanes lockedPlanes { withAlpha.get() };
        ASSERT_TRUE(lockedPlanes);
        EXPECT_EQ(sampleAt(borrow(lockedPlanes)->y(), 0, 0), 64 << 6);
    }

    RetainPtr colorOnly = createPixelBuffer(kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange);
    ASSERT_TRUE(copyColorPlanes(withAlpha.get(), colorOnly.get()));

    FrameStorage resultStorage;
    auto result = allocateFrame(resultStorage, ChromaSubsampling::HorizontalAndVertical, eightBit, true, { });
    ASSERT_TRUE(copyFrame(colorOnly.get(), 0, 0, result));
    expectEqualPlanes(PlanarImageConverter::asSource(source.y), PlanarImageConverter::asSource(result.y), "y");
    expectEqualPlanes(PlanarImageConverter::asSource(source.u), PlanarImageConverter::asSource(result.u), "u");
    expectEqualPlanes(PlanarImageConverter::asSource(source.v), PlanarImageConverter::asSource(result.v), "v");

    RetainPtr subsampled422 = createPixelBuffer(kCVPixelFormatType_422YpCbCr10BiPlanarVideoRange);
    ASSERT_TRUE(copyColorPlanes(colorOnly, subsampled422));
    {
        ReadOnlyYUVPixelBufferPlanes locked420Planes { colorOnly };
        ReadOnlyYUVPixelBufferPlanes locked422Planes { subsampled422 };
        ASSERT_TRUE(locked420Planes);
        ASSERT_TRUE(locked422Planes);
        Borrow planes420 = locked420Planes;
        Borrow planes422 = locked422Planes;
        expectEqualPlanes(planes420->y(), planes422->y(), "y");
        ASSERT_EQ(planes422->uv().height, testHeight);
        for (size_t y = 0; y < testHeight; ++y) {
            for (size_t x = 0; x < planes422->uv().width; ++x) {
                for (size_t channel = 0; channel < 2; ++channel)
                    EXPECT_EQ(sampleAt(planes422->uv(), x, y, channel), sampleAt(planes420->uv(), x, y / 2, channel)) << "chroma at " << x << "," << y;
            }
        }
    }

    RetainPtr subsampled420 = createPixelBuffer(kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange);
    EXPECT_FALSE(copyColorPlanes(subsampled422, subsampled420));
}

TEST(PlanarImageConverterCV, CopyLumaToAlpha)
{
    RetainPtr alphaSource = createPixelBuffer(kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange);
    FrameStorage sourceStorage;
    auto source = allocateFrame(sourceStorage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, false, { });
    fillFrame(source);
    ASSERT_TRUE(copyFrame(asSource(source), alphaSource.get()));

    RetainPtr destination = createPixelBuffer(kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar);
    ASSERT_TRUE(copyLumaToAlphaPlane(alphaSource.get(), destination.get()));
    {
        ReadOnlyYUVPixelBufferPlanes lockedPlanes { destination.get() };
        ASSERT_TRUE(lockedPlanes);
        Borrow planes = lockedPlanes;
        for (size_t y = 0; y < testHeight; ++y) {
            for (size_t x = 0; x < testWidth; ++x)
                EXPECT_EQ(sampleAt(*planes->alpha(), x, y), sampleAt(PlanarImageConverter::asSource(source.y), x, y) >> 2);
        }
    }

    Vector<uint8_t> alphaStorage;
    auto alpha = allocatePlane(alphaStorage, testWidth, testHeight, eightBit);
    ASSERT_TRUE(copyLumaToAlpha(alphaSource.get(), alpha));
    EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(alpha), 5, 3), sampleAt(PlanarImageConverter::asSource(source.y), 5, 3) >> 2);

    RetainPtr opaque = createPixelBuffer(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    EXPECT_FALSE(copyLumaToAlphaPlane(alphaSource.get(), opaque.get()));
}

static void testCopyAlphaPlaneToAlphaChannel(OSType sourceFormat, OSType destinationFormat, uint8_t alphaChannel)
{
    auto description = pixelFormatDescription(sourceFormat);
    ASSERT_TRUE(description && description->alpha);
    RetainPtr source = createPixelBuffer(sourceFormat);
    FrameStorage sourceStorage;
    auto color = description->color.bitDepth > 8 ? tenBitLSB : eightBit;
    auto frame = allocateFrame(sourceStorage, description->subsampling, color, false, description->alpha);
    fillFrame(frame);
    if (description->alpha->bitDepth > 8) {
        for (size_t y = 0; y < testHeight; ++y) {
            for (size_t x = 0; x < testWidth; ++x)
                setSampleAt(*frame.alpha, x, y, ((x * 7 + y * 13) % 256) << 8 | 0x5a);
        }
    }
    ASSERT_TRUE(copyFrame(asSource(frame), source));

    RetainPtr packed = createPixelBuffer(destinationFormat);
    size_t bytesPerRow = CVPixelBufferGetBytesPerRow(packed);
    {
        PixelBufferLock lock { packed, 0 };
        auto bytes = unsafeMakeSpan(static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(packed)), bytesPerRow * testHeight);
        auto pixels = *makePlane(bytes, 0, bytesPerRow, testWidth, testHeight, eightBit, 4);
        for (size_t y = 0; y < testHeight; ++y) {
            auto row = pixels.row(y);
            for (size_t x = 0; x < testWidth; ++x) {
                for (uint8_t channel = 0; channel < 4; ++channel)
                    row[4 * x + channel] = channel + 1;
            }
        }
    }

    ASSERT_TRUE(copyAlphaPlaneToAlphaChannel(source, packed));

    PixelBufferLock lock { packed, kCVPixelBufferLock_ReadOnly };
    auto bytes = unsafeMakeSpan(static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(packed)), bytesPerRow * testHeight);
    auto pixels = *makePlane(bytes, 0, bytesPerRow, testWidth, testHeight, eightBit, 4);
    for (size_t y = 0; y < testHeight; ++y) {
        for (size_t x = 0; x < testWidth; ++x) {
            for (uint8_t channel = 0; channel < 4; ++channel) {
                if (channel == alphaChannel)
                    EXPECT_EQ(sampleAt(pixels, x, y, channel), sampleAt(PlanarImageConverter::asSource(*frame.alpha), x, y) >> (description->alpha->bitDepth - 8));
                else
                    EXPECT_EQ(sampleAt(pixels, x, y, channel), channel + 1);
            }
        }
    }
}

TEST(PlanarImageConverterCV, CopyAlphaPlaneToAlphaChannel)
{
    testCopyAlphaPlaneToAlphaChannel(kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar, kCVPixelFormatType_32BGRA, 3);
    testCopyAlphaPlaneToAlphaChannel(kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar, kCVPixelFormatType_32ARGB, 0);
    testCopyAlphaPlaneToAlphaChannel(kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar, kCVPixelFormatType_32BGRA, 3);
    testCopyAlphaPlaneToAlphaChannel(kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar, kCVPixelFormatType_32ARGB, 0);

    RetainPtr source = createPixelBuffer(kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar);
    RetainPtr opaque = createPixelBuffer(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    RetainPtr bgra = createPixelBuffer(kCVPixelFormatType_32BGRA);
    RetainPtr rgba = createPixelBuffer(kCVPixelFormatType_32RGBA);
    EXPECT_FALSE(copyAlphaPlaneToAlphaChannel(opaque, bgra));
    EXPECT_FALSE(copyAlphaPlaneToAlphaChannel(source, rgba));
}

static void testCopyAlphaPlane(OSType sourceFormat, OSType destinationFormat, uint16_t (*expectedAlpha)(uint16_t))
{
    auto description = pixelFormatDescription(sourceFormat);
    ASSERT_TRUE(description && description->alpha);
    RetainPtr source = createPixelBuffer(sourceFormat);
    FrameStorage sourceStorage;
    auto color = description->color.bitDepth > 8 ? tenBitLSB : eightBit;
    auto frame = allocateFrame(sourceStorage, description->subsampling, color, description->isFullRange, description->alpha);
    fillFrame(frame);
    if (description->alpha->isMSBAligned) {
        for (size_t y = 0; y < testHeight; ++y) {
            for (size_t x = 0; x < testWidth; ++x)
                setSampleAt(*frame.alpha, x, y, ((x * 7 + y * 13) % (1u << description->alpha->bitDepth)) << (16 - description->alpha->bitDepth));
        }
    }
    ASSERT_TRUE(copyFrame(asSource(frame), source));

    RetainPtr destination = createPixelBuffer(destinationFormat);
    ASSERT_TRUE(copyAlphaPlane(source, destination));
    EXPECT_TRUE(CFEqual(kCVImageBufferAlphaChannelMode_StraightAlpha, CVBufferGetAttachment(destination, kCVImageBufferAlphaChannelModeKey, nullptr)));

    ReadOnlyYUVPixelBufferPlanes lockedPlanes { destination };
    ASSERT_TRUE(lockedPlanes);
    Borrow planes = lockedPlanes;
    for (size_t y = 0; y < testHeight; ++y) {
        for (size_t x = 0; x < testWidth; ++x)
            EXPECT_EQ(sampleAt(*planes->alpha(), x, y), expectedAlpha(sampleAt(PlanarImageConverter::asSource(*frame.alpha), x, y))) << "at " << x << "," << y;
    }
}

TEST(PlanarImageConverterCV, CopyAlphaPlane)
{
    testCopyAlphaPlane(pixelFormatWK420YpCbCr8FullRange8ATriPlanar, kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar, [](uint16_t sample) {
        return sample;
    });
    // 10-bit MSB alpha has its top bits replicated into 16 bits, so opaque stays opaque.
    testCopyAlphaPlane(pixelFormatWK422YpCbCr10FullRange16ATriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar, [](uint16_t sample) {
        return static_cast<uint16_t>(sample | sample >> 10);
    });
    testCopyAlphaPlane(pixelFormatWK420YpCbCr10VideoRange16ATriPlanar, kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar, [](uint16_t sample) {
        return static_cast<uint16_t>(sample >> 8);
    });
}

TEST(PixelBufferConverterCV, ConvertToNearestCVPixelFormat)
{
    static constexpr std::array<OSType, 7> registeredFormats {
        pixelFormatWK420YpCbCr8FullRange8ATriPlanar,
        pixelFormatWK422YpCbCr8FullRange8ATriPlanar,
        pixelFormatWK444YpCbCr8FullRange8ATriPlanar,
        pixelFormatWK420YpCbCr10VideoRange16ATriPlanar,
        pixelFormatWK420YpCbCr10FullRange16ATriPlanar,
        pixelFormatWK422YpCbCr10FullRange16ATriPlanar,
        pixelFormatWK444YpCbCr10FullRange16ATriPlanar,
    };
    PixelBufferConverter converter { PixelBufferConverter::UseIOSurface::No };
    for (auto format : registeredFormats) {
        auto description = pixelFormatDescription(format);
        ASSERT_TRUE(description) << "pixel format " << format;
        RetainPtr source = createPixelBuffer(format);
        FrameStorage sourceStorage;
        auto color = description->color.bitDepth > 8 ? tenBitLSB : eightBit;
        auto frame = allocateFrame(sourceStorage, description->subsampling, color, description->isFullRange, description->alpha);
        unsigned shift = color.bitDepth - 8;
        uint16_t black = description->isFullRange ? 0 : 16 << shift;
        uint16_t white = description->isFullRange ? (1 << color.bitDepth) - 1 : 235 << shift;
        for (size_t y = 0; y < frame.u.height; ++y) {
            for (size_t x = 0; x < frame.u.width; ++x) {
                setSampleAt(frame.u, x, y, 128 << shift);
                setSampleAt(frame.v, x, y, 128 << shift);
            }
        }
        setSampleAt(frame.y, 0, 0, black);
        setSampleAt(frame.y, 1, 0, white);
        ASSERT_TRUE(copyFrame(asSource(frame), source)) << "pixel format " << format;

        auto destinationFormat = PixelBufferConverter::nearestCVPixelFormat(format);
        RetainPtr destination = converter.convert(source, destinationFormat);
        ASSERT_TRUE(destination) << "pixel format " << format;
        EXPECT_EQ(CVPixelBufferGetPixelFormatType(destination), destinationFormat) << "pixel format " << format;

        ReadOnlyYUVPixelBufferPlanes lockedPlanes { destination };
        ASSERT_TRUE(lockedPlanes) << "pixel format " << format;
        Borrow planes = lockedPlanes;
        EXPECT_EQ(sampleAt(planes->y(), 0, 0), 64 << 6) << "pixel format " << format;
        EXPECT_EQ(sampleAt(planes->y(), 1, 0), 940 << 6) << "pixel format " << format;
        EXPECT_EQ(sampleAt(planes->uv(), 0, 0, 0), 512 << 6) << "pixel format " << format;
        EXPECT_EQ(sampleAt(planes->uv(), 0, 0, 1), 512 << 6) << "pixel format " << format;
    }
}

TEST(PlanarImageConverterCV, CopyBiPlanarFrame)
{
    constexpr auto subsampling = ChromaSubsampling::HorizontalAndVertical;
    size_t uvWidth = chromaWidth(subsampling, testWidth);
    size_t uvHeight = chromaHeight(subsampling, testHeight);
    RetainPtr pixelBuffer = createPixelBuffer(kCVPixelFormatType_420YpCbCr8BiPlanarFullRange);

    Vector<uint8_t> yStorage;
    Vector<uint8_t> uvStorage;
    DestinationBiPlanarFrame source { subsampling, true, allocatePlane(yStorage, testWidth, testHeight, eightBit), allocatePlane(uvStorage, uvWidth, uvHeight, eightBit, 2) };
    fillPlaneWithPattern(source.y, 0);
    for (size_t y = 0; y < uvHeight; ++y) {
        auto row = source.uv.row(y);
        for (size_t index = 0; index < row.size(); ++index)
            row[index] = (index * 5 + y * 11) % 256;
    }
    ASSERT_TRUE(copyFrame(SourceBiPlanarFrame { subsampling, true, PlanarImageConverter::asSource(source.y), PlanarImageConverter::asSource(source.uv) }, pixelBuffer.get()));

    Vector<uint8_t> rectYStorage;
    Vector<uint8_t> rectUVStorage;
    DestinationBiPlanarFrame rect { subsampling, true, allocatePlane(rectYStorage, 9, 5, eightBit), allocatePlane(rectUVStorage, 5, 3, eightBit, 2) };
    ASSERT_TRUE(copyFrame(pixelBuffer.get(), 4, 2, rect));
    for (size_t y = 0; y < 5; ++y) {
        for (size_t x = 0; x < 9; ++x)
            EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect.y), x, y), sampleAt(PlanarImageConverter::asSource(source.y), x + 4, y + 2));
    }
    for (size_t y = 0; y < 3; ++y) {
        for (size_t x = 0; x < 5; ++x) {
            for (size_t channel = 0; channel < 2; ++channel)
                EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect.uv), x, y, channel), sampleAt(PlanarImageConverter::asSource(source.uv), x + 2, y + 1, channel));
        }
    }

    EXPECT_FALSE(copyFrame(pixelBuffer.get(), 3, 2, rect));
    RetainPtr subsampled422 = createPixelBuffer(kCVPixelFormatType_422YpCbCr8BiPlanarFullRange);
    EXPECT_FALSE(copyFrame(subsampled422.get(), 0, 0, rect));
}

static constexpr std::array<uint8_t, 4> rgbaToARGB { 3, 0, 1, 2 };
static constexpr std::array<uint8_t, 4> argbToRGBA { 1, 2, 3, 0 };

TEST(PlanarImageConverterCV, CopyPackedPixelBuffer)
{
    Vector<uint8_t> rgbaStorage;
    auto rgba = allocatePlane(rgbaStorage, testWidth, testHeight, eightBit, 4);
    for (size_t y = 0; y < testHeight; ++y) {
        auto row = rgba.row(y);
        for (size_t index = 0; index < row.size(); ++index)
            row[index] = (index * 3 + y * 7) % 256;
    }

    RetainPtr argb = createPixelBuffer(kCVPixelFormatType_32ARGB);
    ASSERT_TRUE(copyToPixelBuffer(PlanarImageConverter::asSource(rgba), argb.get(), rgbaToARGB));
    {
        PixelBufferLock lock { argb.get(), kCVPixelBufferLock_ReadOnly };
        size_t bytesPerRow = CVPixelBufferGetBytesPerRow(argb.get());
        auto bytes = unsafeMakeSpan(static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(argb.get())), bytesPerRow * testHeight);
        auto pixels = *makePlane(bytes, 0, bytesPerRow, testWidth, testHeight, eightBit, 4);
        for (size_t channel = 0; channel < 4; ++channel)
            EXPECT_EQ(sampleAt(pixels, 5, 3, channel), sampleAt(PlanarImageConverter::asSource(rgba), 5, 3, rgbaToARGB[channel]));
    }

    Vector<uint8_t> rectStorage;
    auto rect = allocatePlane(rectStorage, 9, 5, eightBit, 4);
    ASSERT_TRUE(copyFromPixelBuffer(argb.get(), 3, 2, rect, argbToRGBA));
    for (size_t y = 0; y < 5; ++y) {
        for (size_t x = 0; x < 9; ++x) {
            for (size_t channel = 0; channel < 4; ++channel)
                EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect), x, y, channel), sampleAt(PlanarImageConverter::asSource(rgba), x + 3, y + 2, channel));
        }
    }

    constexpr uint8_t alphaChannel = 3;
    ASSERT_TRUE(copyFromPixelBuffer(argb.get(), 3, 2, rect, argbToRGBA, alphaChannel));
    EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect), 4, 1, alphaChannel), 255);
    EXPECT_EQ(sampleAt(PlanarImageConverter::asSource(rect), 4, 1, 0), sampleAt(PlanarImageConverter::asSource(rgba), 7, 3, 0));

    EXPECT_FALSE(copyFromPixelBuffer(argb.get(), 25, 2, rect, argbToRGBA));
    RetainPtr biPlanar = createPixelBuffer(kCVPixelFormatType_420YpCbCr8BiPlanarFullRange);
    EXPECT_FALSE(copyToPixelBuffer(PlanarImageConverter::asSource(rgba), biPlanar.get(), rgbaToARGB));
}

TEST(PixelBufferConverterCV, NearestCVPixelFormat)
{
    static constexpr std::array<std::pair<OSType, OSType>, 15> cases { {
        { pixelFormatWK420YpCbCr8FullRange8ATriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { pixelFormatWK422YpCbCr8FullRange8ATriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { pixelFormatWK444YpCbCr8FullRange8ATriPlanar, kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar },
        { pixelFormatWK420YpCbCr10VideoRange16ATriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { pixelFormatWK420YpCbCr10FullRange16ATriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { pixelFormatWK422YpCbCr10FullRange16ATriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { pixelFormatWK444YpCbCr10FullRange16ATriPlanar, kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar },
        { kCVPixelFormatType_420YpCbCr10VideoRange_8A_TriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { kCVPixelFormatType_422YpCbCr10VideoRange_8A_TriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { kCVPixelFormatType_444YpCbCr10VideoRange_8A_TriPlanar, kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar },
        { kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar },
        { kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar, kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar },
        { kCVPixelFormatType_422YpCbCr8VideoRange_8A_TriPlanar, kCVPixelFormatType_422YpCbCr8VideoRange_8A_TriPlanar },
        { kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange },
        { kCVPixelFormatType_32BGRA, kCVPixelFormatType_32BGRA },
    } };
    for (auto [format, expectedFormat] : cases)
        EXPECT_EQ(PixelBufferConverter::nearestCVPixelFormat(format), expectedFormat) << "pixel format " << format;
}

TEST(PixelBufferConverterCV, PixelFormatWithAlpha)
{
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange), kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_420YpCbCr8BiPlanarFullRange), pixelFormatWK420YpCbCr8FullRange8ATriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange), pixelFormatWK420YpCbCr10VideoRange16ATriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_420YpCbCr10BiPlanarFullRange), pixelFormatWK420YpCbCr10FullRange16ATriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_422YpCbCr10BiPlanarVideoRange), kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_422YpCbCr10BiPlanarFullRange), pixelFormatWK422YpCbCr10FullRange16ATriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_444YpCbCr8BiPlanarVideoRange), kCVPixelFormatType_444YpCbCr8VideoRange_8A_TriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_444YpCbCr10BiPlanarVideoRange), kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar), kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar);
    EXPECT_FALSE(PixelBufferConverter::pixelFormatWithAlpha(kCVPixelFormatType_32BGRA));
}

TEST(PixelBufferConverterCV, PixelFormatWithoutAlpha)
{
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithoutAlpha(pixelFormatWK420YpCbCr10FullRange16ATriPlanar), kCVPixelFormatType_420YpCbCr10BiPlanarFullRange);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithoutAlpha(pixelFormatWK422YpCbCr8FullRange8ATriPlanar), kCVPixelFormatType_422YpCbCr8BiPlanarFullRange);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithoutAlpha(kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar), kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithoutAlpha(kCVPixelFormatType_444YpCbCr10VideoRange_16A_TriPlanar), kCVPixelFormatType_444YpCbCr10BiPlanarVideoRange);
    EXPECT_EQ(PixelBufferConverter::pixelFormatWithoutAlpha(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange), kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    EXPECT_FALSE(PixelBufferConverter::pixelFormatWithoutAlpha(kCVPixelFormatType_32BGRA));
}

TEST(PixelBufferConverterCV, ConvertReturnsSourceAlreadyInFormatAndColorSpace)
{
    RetainPtr source = createPixelBuffer(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    ASSERT_TRUE(source);
    PixelBufferConverter converter { PixelBufferConverter::UseIOSurface::No, PixelBufferConverter::UsePixelBufferPool::No };
    EXPECT_TRUE(converter.convert(source, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) == source);

    CVBufferSetAttachment(source, kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(source, kCVImageBufferTransferFunctionKey, kCVImageBufferTransferFunction_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(source, kCVImageBufferYCbCrMatrixKey, kCVImageBufferYCbCrMatrix_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    PlatformVideoColorSpace bt709ColorSpace { .primaries = PlatformVideoColorPrimaries::Bt709, .transfer = PlatformVideoTransferCharacteristics::Bt709, .matrix = PlatformVideoMatrixCoefficients::Bt709 };
    EXPECT_TRUE(converter.convert(source, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, bt709ColorSpace) == source);

    RetainPtr converted = converter.convert(source, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, srgbColorSpace());
    ASSERT_TRUE(converted);
    EXPECT_FALSE(converted == source);
    EXPECT_EQ(CVPixelBufferGetPixelFormatType(converted), kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
}

TEST(PixelBufferConverterCV, ConvertRegisteredFormatToNearestCVPixelFormat)
{
    constexpr size_t width = 64;
    constexpr size_t height = 48;
    RetainPtr source = createPixelBuffer(pixelFormatWK420YpCbCr10VideoRange16ATriPlanar, width, height);
    ASSERT_TRUE(source);

    auto alphaAt = [](size_t x, size_t y) {
        return static_cast<uint16_t>((x * 7 + y * 13) % 1024);
    };
    FrameStorage storage;
    auto frame = allocateFrame(storage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, false, tenBitLSB, width, height);
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            setSampleAt(frame.y, x, y, 403);
            setSampleAt(*frame.alpha, x, y, alphaAt(x, y));
        }
    }
    for (size_t y = 0; y < frame.u.height; ++y) {
        for (size_t x = 0; x < frame.u.width; ++x) {
            setSampleAt(frame.u, x, y, 507);
            setSampleAt(frame.v, x, y, 516);
        }
    }
    ASSERT_TRUE(copyFrame(asSource(frame), source));

    auto destinationFormat = PixelBufferConverter::nearestCVPixelFormat(pixelFormatWK420YpCbCr10VideoRange16ATriPlanar);
    EXPECT_EQ(destinationFormat, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar);
    RetainPtr converted = PixelBufferConverter(PixelBufferConverter::UseIOSurface::No, PixelBufferConverter::UsePixelBufferPool::No).convert(source, destinationFormat);
    ASSERT_TRUE(converted);
    EXPECT_EQ(CVPixelBufferGetPixelFormatType(converted), kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar);
    EXPECT_TRUE(CFEqual(kCVImageBufferAlphaChannelMode_StraightAlpha, CVBufferGetAttachment(converted, kCVImageBufferAlphaChannelModeKey, nullptr)));

    ReadOnlyYUVPixelBufferPlanes lockedPlanes { converted };
    ASSERT_TRUE(lockedPlanes);
    Borrow planes = lockedPlanes;
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            ASSERT_EQ(sampleAt(planes->y(), x, y) >> 6, 403) << "luma at " << x << "," << y;
            uint16_t alpha = alphaAt(x, y);
            ASSERT_EQ(sampleAt(*planes->alpha(), x, y), static_cast<uint16_t>(alpha << 6 | alpha >> 4)) << "alpha at " << x << "," << y;
        }
    }
    ASSERT_EQ(planes->uv().height, height);
    for (size_t y = 0; y < planes->uv().height; ++y) {
        for (size_t x = 0; x < planes->uv().width; ++x) {
            ASSERT_EQ(sampleAt(planes->uv(), x, y, 0) >> 6, 507) << "Cb at " << x << "," << y;
            ASSERT_EQ(sampleAt(planes->uv(), x, y, 1) >> 6, 516) << "Cr at " << x << "," << y;
        }
    }
}

// Every 8-bit chroma level, converted to 10-bit video range as ITU-T H.273 specifies, with each 4:2:0 chroma row repeated.
TEST(PixelBufferConverterCV, ConvertFullRangeChromaToVideoRange)
{
    constexpr size_t width = 512;
    constexpr size_t height = 5;
    auto cbAt = [](size_t x, size_t y) {
        return static_cast<uint16_t>((x + 37 * y) % 256);
    };
    auto crAt = [](size_t x, size_t y) {
        return static_cast<uint16_t>(255 - (x + 91 * y) % 256);
    };
    auto expectedChroma = [](uint16_t value) {
        return static_cast<uint16_t>(std::lround(4 * (224 * ((value - 128.0) / 255) + 128)) << 6);
    };

    RetainPtr source = createPixelBuffer(pixelFormatWK420YpCbCr8FullRange8ATriPlanar, width, height);
    ASSERT_TRUE(source);
    FrameStorage storage;
    auto frame = allocateFrame(storage, ChromaSubsampling::HorizontalAndVertical, eightBit, true, eightBit, width, height);
    for (size_t y = 0; y < frame.u.height; ++y) {
        for (size_t x = 0; x < frame.u.width; ++x) {
            setSampleAt(frame.u, x, y, cbAt(x, y));
            setSampleAt(frame.v, x, y, crAt(x, y));
        }
    }
    ASSERT_TRUE(copyFrame(asSource(frame), source));

    auto destinationFormat = PixelBufferConverter::nearestCVPixelFormat(pixelFormatWK420YpCbCr8FullRange8ATriPlanar);
    EXPECT_EQ(destinationFormat, kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar);
    for (auto useIOSurface : { PixelBufferConverter::UseIOSurface::No, PixelBufferConverter::UseIOSurface::Yes }) {
        RetainPtr converted = PixelBufferConverter { useIOSurface }.convert(source, destinationFormat);
        ASSERT_TRUE(converted);
        EXPECT_EQ(CVPixelBufferGetPixelFormatType(converted), destinationFormat);

        ReadOnlyYUVPixelBufferPlanes lockedPlanes { converted };
        ASSERT_TRUE(lockedPlanes);
        Borrow planes = lockedPlanes;
        ASSERT_EQ(planes->uv().width, width / 2);
        ASSERT_EQ(planes->uv().height, height);
        for (size_t y = 0; y < height; ++y) {
            for (size_t x = 0; x < width / 2; ++x) {
                ASSERT_EQ(sampleAt(planes->uv(), x, y, 0), expectedChroma(cbAt(x, y / 2))) << "Cb at " << x << "," << y << " IOSurface " << (useIOSurface == PixelBufferConverter::UseIOSurface::Yes);
                ASSERT_EQ(sampleAt(planes->uv(), x, y, 1), expectedChroma(crAt(x, y / 2))) << "Cr at " << x << "," << y << " IOSurface " << (useIOSurface == PixelBufferConverter::UseIOSurface::Yes);
            }
        }
    }
}

// A source without alpha takes the same single pass, and its added alpha plane is filled opaque only when asked.
TEST(PixelBufferConverterCV, ConvertSourceWithoutAlpha)
{
    using FillAddedAlpha = PixelBufferConverter::FillAddedAlpha;
    using UseIOSurface = PixelBufferConverter::UseIOSurface;
    using UsePixelBufferPool = PixelBufferConverter::UsePixelBufferPool;

    constexpr size_t width = 2048;
    constexpr size_t height = 3;
    auto cbAt = [](size_t x, size_t y) {
        return static_cast<uint16_t>((x + 37 * y) % 1024);
    };
    auto crAt = [](size_t x, size_t y) {
        return static_cast<uint16_t>(1023 - (x + 91 * y) % 1024);
    };
    auto expectedChroma = [](uint16_t value) {
        return static_cast<uint16_t>(std::lround(4 * (224 * ((value - 512.0) / 1023) + 128)) << 6);
    };

    RetainPtr source = createPixelBuffer(kCVPixelFormatType_420YpCbCr10BiPlanarFullRange, width, height);
    ASSERT_TRUE(source);
    FrameStorage storage;
    auto frame = allocateFrame(storage, ChromaSubsampling::HorizontalAndVertical, tenBitLSB, true, { }, width, height);
    for (size_t y = 0; y < frame.u.height; ++y) {
        for (size_t x = 0; x < frame.u.width; ++x) {
            setSampleAt(frame.u, x, y, cbAt(x, y));
            setSampleAt(frame.v, x, y, crAt(x, y));
        }
    }
    ASSERT_TRUE(copyFrame(asSource(frame), source));

    constexpr OSType destinationFormat = kCVPixelFormatType_422YpCbCr10VideoRange_16A_TriPlanar;
    for (auto fillAddedAlpha : { FillAddedAlpha::No, FillAddedAlpha::Yes }) {
        for (auto useIOSurface : { UseIOSurface::No, UseIOSurface::Yes }) {
            RetainPtr converted = PixelBufferConverter { useIOSurface, UsePixelBufferPool::Yes, fillAddedAlpha }.convert(source, destinationFormat);
            ASSERT_TRUE(converted);
            EXPECT_EQ(CVPixelBufferGetPixelFormatType(converted), destinationFormat);
            bool isTaggedOpaque = CVBufferGetAttachment(converted, kCVImageBufferAlphaChannelIsOpaque, nullptr) == kCFBooleanTrue;
            EXPECT_EQ(isTaggedOpaque, fillAddedAlpha == FillAddedAlpha::Yes);

            ReadOnlyYUVPixelBufferPlanes lockedPlanes { converted };
            ASSERT_TRUE(lockedPlanes);
            Borrow planes = lockedPlanes;
            ASSERT_EQ(planes->uv().height, height);
            for (size_t y = 0; y < height; ++y) {
                for (size_t x = 0; x < width / 2; ++x) {
                    ASSERT_EQ(sampleAt(planes->uv(), x, y, 0), expectedChroma(cbAt(x, y / 2))) << "Cb at " << x << "," << y;
                    ASSERT_EQ(sampleAt(planes->uv(), x, y, 1), expectedChroma(crAt(x, y / 2))) << "Cr at " << x << "," << y;
                }
            }
            if (fillAddedAlpha == FillAddedAlpha::No)
                continue;
            for (size_t y = 0; y < height; ++y) {
                for (size_t x = 0; x < width; ++x)
                    ASSERT_EQ(sampleAt(*planes->alpha(), x, y), 0xFFFF) << "alpha at " << x << "," << y;
            }
        }
    }
}

TEST(PlanarImageConverterCV, FillAlphaPlaneOpaque)
{
    for (auto [format, opaque] : { std::pair<OSType, uint16_t> { kCVPixelFormatType_420YpCbCr8VideoRange_8A_TriPlanar, 0xFF }, std::pair<OSType, uint16_t> { pixelFormatWK420YpCbCr10FullRange16ATriPlanar, 0xFFC0 } }) {
        RetainPtr pixelBuffer = createPixelBuffer(format);
        ASSERT_TRUE(pixelBuffer);
        CVBufferSetAttachment(pixelBuffer, kCVImageBufferAlphaChannelModeKey, kCVImageBufferAlphaChannelMode_StraightAlpha, kCVAttachmentMode_ShouldPropagate);
        ASSERT_TRUE(fillAlphaPlaneOpaque(pixelBuffer)) << "pixel format " << format;
        EXPECT_EQ(CVBufferGetAttachment(pixelBuffer, kCVImageBufferAlphaChannelIsOpaque, nullptr), kCFBooleanTrue) << "pixel format " << format;
        EXPECT_FALSE(CVBufferGetAttachment(pixelBuffer, kCVImageBufferAlphaChannelModeKey, nullptr)) << "pixel format " << format;

        ReadOnlyYUVPixelBufferPlanes lockedPlanes { pixelBuffer };
        ASSERT_TRUE(lockedPlanes);
        Borrow planes = lockedPlanes;
        ASSERT_TRUE(planes->alpha());
        for (size_t y = 0; y < testHeight; ++y) {
            for (size_t x = 0; x < testWidth; ++x)
                ASSERT_EQ(sampleAt(*planes->alpha(), x, y), opaque) << "pixel format " << format << " at " << x << "," << y;
        }
    }

    RetainPtr withoutAlpha = createPixelBuffer(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
    EXPECT_FALSE(fillAlphaPlaneOpaque(withoutAlpha));
}

TEST(PixelBufferConverterCV, UseIOSurface)
{
    using UsePixelBufferPool = PixelBufferConverter::UsePixelBufferPool;
    using UseIOSurface = PixelBufferConverter::UseIOSurface;

    RetainPtr registeredSource = createPixelBuffer(pixelFormatWK420YpCbCr10VideoRange16ATriPlanar);
    ASSERT_TRUE(registeredSource);
    auto nearestFormat = PixelBufferConverter::nearestCVPixelFormat(pixelFormatWK420YpCbCr10VideoRange16ATriPlanar);

    auto usesIOSurface = [&](UseIOSurface useIOSurface, UsePixelBufferPool usePixelBufferPool) {
        RetainPtr destination = PixelBufferConverter(useIOSurface, usePixelBufferPool).convert(registeredSource, nearestFormat);
        EXPECT_TRUE(destination);
        return destination && CVPixelBufferGetIOSurface(destination);
    };
    for (auto usePixelBufferPool : { UsePixelBufferPool::No, UsePixelBufferPool::Yes }) {
        EXPECT_TRUE(usesIOSurface(UseIOSurface::Yes, usePixelBufferPool));
        EXPECT_FALSE(usesIOSurface(UseIOSurface::No, usePixelBufferPool));
    }
}

} // namespace TestWebKitAPI

#endif // PLATFORM(COCOA)
