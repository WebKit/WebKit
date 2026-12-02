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

#import <WebCore/AnnexBUtilities.h>
#import <WebCore/CMUtilities.h>
#import <WebCore/HEVCUtilitiesCocoa.h>
#import <WebCore/TrackInfo.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>

#import <pal/cf/CoreMediaSoftLink.h>

namespace TestWebKitAPI {
using namespace WebCore;

// Arbitrary placeholder payloads: convertHEVCCMSampleBufferToAnnexB() and
// CMVideoFormatDescriptionGetHEVCParameterSetAtIndex() only need to copy these bytes
// verbatim, so they don't need to be syntactically valid H.265 parameter sets.
static constexpr uint8_t vpsBytes[] = { 0xaa, 0xbb };
static constexpr uint8_t spsBytes[] = { 0xcc, 0xdd, 0xee };
static constexpr uint8_t ppsBytes[] = { 0xff };
static constexpr uint8_t slice1Bytes[] = { 0x26, 0x01, 0x11, 0x22, 0x33 };
static constexpr uint8_t slice2Bytes[] = { 0x02, 0x01, 0x44, 0x55 };

static void appendByte(Vector<uint8_t>& buffer, uint8_t byte)
{
    buffer.append(byte);
}

static void appendBytes(Vector<uint8_t>& buffer, std::span<const uint8_t> bytes)
{
    buffer.append(bytes);
}

// Builds a minimal but structurally valid ISO/IEC 14496-15 HEVCDecoderConfigurationRecord
// ("hvcC" box payload) carrying exactly one VPS, one SPS and one PPS NAL unit, with a
// 4-byte NAL length field (lengthSizeMinusOne = 3), matching the length prefixes used by
// createHEVCSampleBuffer() below.
static RetainPtr<NSData> makeHVCCData(std::span<const uint8_t> vps, std::span<const uint8_t> sps, std::span<const uint8_t> pps)
{
    Vector<uint8_t> hvcC;
    appendByte(hvcC, 0x01); // configurationVersion
    appendByte(hvcC, 0x01); // general_profile_space(2)=0 | general_tier_flag(1)=0 | general_profile_idc(5)=1 (Main)
    appendBytes(hvcC, std::array<uint8_t, 4> { 0x60, 0x00, 0x00, 0x00 }); // general_profile_compatibility_flags
    appendBytes(hvcC, std::array<uint8_t, 6> { 0x90, 0x00, 0x00, 0x00, 0x00, 0x00 }); // general_constraint_indicator_flags
    appendByte(hvcC, 0x5d); // general_level_idc (93 = level 3.1)
    appendBytes(hvcC, std::array<uint8_t, 2> { 0xf0, 0x00 }); // reserved(4) | min_spatial_segmentation_idc(12)=0
    appendByte(hvcC, 0xfc); // reserved(6) | parallelismType(2)=0
    appendByte(hvcC, 0xfd); // reserved(6) | chroma_format_idc(2)=1 (4:2:0)
    appendByte(hvcC, 0xf8); // reserved(5) | bit_depth_luma_minus8(3)=0
    appendByte(hvcC, 0xf8); // reserved(5) | bit_depth_chroma_minus8(3)=0
    appendBytes(hvcC, std::array<uint8_t, 2> { 0x00, 0x00 }); // avgFrameRate=0 (unspecified)
    appendByte(hvcC, 0x03); // constantFrameRate(2)=0 | numTemporalLayers(3)=0 | temporalIdNested(1)=0 | lengthSizeMinusOne(2)=3
    appendByte(hvcC, 0x03); // numOfArrays

    auto appendArray = [&](uint8_t naluType, std::span<const uint8_t> nalu) {
        appendByte(hvcC, static_cast<uint8_t>(0x80 | naluType)); // array_completeness=1 | reserved=0 | NAL_unit_type(6)
        appendBytes(hvcC, std::array<uint8_t, 2> { 0x00, 0x01 }); // numNalus = 1
        appendBytes(hvcC, std::array<uint8_t, 2> { static_cast<uint8_t>(nalu.size() >> 8), static_cast<uint8_t>(nalu.size() & 0xff) });
        appendBytes(hvcC, nalu);
    };
    appendArray(32, vps); // VPS
    appendArray(33, sps); // SPS
    appendArray(34, pps); // PPS

    return adoptNS([[NSData alloc] initWithBytes:hvcC.span().data() length:hvcC.size()]);
}

static RetainPtr<CMFormatDescriptionRef> createHEVCFormatDescription(std::span<const uint8_t> vps, std::span<const uint8_t> sps, std::span<const uint8_t> pps)
{
    RetainPtr hvcCData = makeHVCCData(vps, sps, pps);
    NSDictionary *extensions = @{
        (__bridge NSString *)PAL::kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms: @{ @"hvcC": hvcCData.get() },
    };
    CMFormatDescriptionRef rawDescription = nullptr;
    PAL::CMVideoFormatDescriptionCreate(kCFAllocatorDefault, kCMVideoCodecType_HEVC, 64, 64, (__bridge CFDictionaryRef)extensions, &rawDescription);
    return adoptCF(rawDescription);
}

// Builds a CMSampleBuffer whose data buffer is a sequence of 4-byte-length-prefixed NAL
// units (the "hvcC"/AVCC style convertHEVCCMSampleBufferToAnnexB() expects), matching the
// lengthSizeMinusOne encoded by createHEVCFormatDescription() above.
static RetainPtr<CMSampleBufferRef> createHEVCSampleBuffer(CMVideoFormatDescriptionRef formatDescription, std::initializer_list<std::span<const uint8_t>> nalus)
{
    Vector<uint8_t> frameData;
    for (auto nalu : nalus) {
        uint32_t length = CFSwapInt32HostToBig(static_cast<uint32_t>(nalu.size()));
        frameData.append(std::span { reinterpret_cast<const uint8_t*>(&length), 4 });
        frameData.append(nalu);
    }

    CMBlockBufferRef rawBlockBuffer = nullptr;
    if (PAL::CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, nullptr, frameData.size(), kCFAllocatorDefault, nullptr, 0, frameData.size(), kCMBlockBufferAssureMemoryNowFlag, &rawBlockBuffer))
        return nullptr;
    RetainPtr blockBuffer = adoptCF(rawBlockBuffer);

    if (PAL::CMBlockBufferReplaceDataBytes(frameData.span().data(), blockBuffer, 0, frameData.size()))
        return nullptr;

    CMSampleTimingInfo timing = { PAL::CMTimeMake(1, 30), PAL::CMTimeMake(0, 30), PAL::CMTimeMake(0, 30) };
    size_t sampleSize = frameData.size();
    CMSampleBufferRef rawSampleBuffer = nullptr;
    if (PAL::CMSampleBufferCreate(kCFAllocatorDefault, blockBuffer, true, nullptr, nullptr, formatDescription, 1, 1, &timing, 1, &sampleSize, &rawSampleBuffer))
        return nullptr;
    return adoptCF(rawSampleBuffer);
}

static Vector<uint8_t> annexBStartCode()
{
    return { 0, 0, 0, 1 };
}

TEST(HEVCUtilitiesCocoa, KeyframePrependsParameterSets)
{
    auto description = createHEVCFormatDescription(vpsBytes, spsBytes, ppsBytes);
    ASSERT_TRUE(description);
    auto sample = createHEVCSampleBuffer(description, { slice1Bytes, slice2Bytes });
    ASSERT_TRUE(sample);

    auto annexB = convertHEVCCMSampleBufferToAnnexB(sample, true);

    Vector<uint8_t> expected;
    expected.append(annexBStartCode().span());
    expected.append(std::span { vpsBytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { spsBytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { ppsBytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice1Bytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice2Bytes });

    EXPECT_EQ(annexB, expected);
}

TEST(HEVCUtilitiesCocoa, NonKeyframeOmitsParameterSets)
{
    auto description = createHEVCFormatDescription(vpsBytes, spsBytes, ppsBytes);
    ASSERT_TRUE(description);
    auto sample = createHEVCSampleBuffer(description, { slice1Bytes, slice2Bytes });
    ASSERT_TRUE(sample);

    auto annexB = convertHEVCCMSampleBufferToAnnexB(sample, false);

    Vector<uint8_t> expected;
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice1Bytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice2Bytes });

    EXPECT_EQ(annexB, expected);
}

// Regression test for a bug where the second (and later) NAL unit's length was read from a
// stale, non-advancing pointer instead of the current position in the block buffer, which
// corrupted every NALU after the first one in a multi-NALU sample.
TEST(HEVCUtilitiesCocoa, MultipleNALUsOfDifferentSizesAreAllExtracted)
{
    auto description = createHEVCFormatDescription(vpsBytes, spsBytes, ppsBytes);
    ASSERT_TRUE(description);
    auto sample = createHEVCSampleBuffer(description, { slice1Bytes, slice2Bytes });
    ASSERT_TRUE(sample);

    auto annexB = convertHEVCCMSampleBufferToAnnexB(sample, false);
    ASSERT_EQ(annexB.size(), 4 + sizeof(slice1Bytes) + 4 + sizeof(slice2Bytes));

    size_t slice2Offset = 4 + sizeof(slice1Bytes) + 4;
    for (size_t i = 0; i < sizeof(slice2Bytes); ++i)
        EXPECT_EQ(annexB[slice2Offset + i], slice2Bytes[i]);
}

// A NAL length prefix claiming more data than actually remains in the block buffer must be
// rejected rather than read out of bounds.
TEST(HEVCUtilitiesCocoa, TruncatedNALULengthReturnsEmpty)
{
    auto description = createHEVCFormatDescription(vpsBytes, spsBytes, ppsBytes);
    ASSERT_TRUE(description);

    Vector<uint8_t> frameData;
    uint32_t badLength = CFSwapInt32HostToBig(100);
    frameData.append(std::span { reinterpret_cast<const uint8_t*>(&badLength), 4 });
    frameData.append(std::span { slice1Bytes });

    CMBlockBufferRef rawBlockBuffer = nullptr;
    ASSERT_EQ(PAL::CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, nullptr, frameData.size(), kCFAllocatorDefault, nullptr, 0, frameData.size(), kCMBlockBufferAssureMemoryNowFlag, &rawBlockBuffer), noErr);
    RetainPtr blockBuffer = adoptCF(rawBlockBuffer);
    ASSERT_EQ(PAL::CMBlockBufferReplaceDataBytes(frameData.span().data(), blockBuffer, 0, frameData.size()), noErr);

    CMSampleTimingInfo timing = { PAL::CMTimeMake(1, 30), PAL::CMTimeMake(0, 30), PAL::CMTimeMake(0, 30) };
    size_t sampleSize = frameData.size();
    CMSampleBufferRef rawSampleBuffer = nullptr;
    ASSERT_EQ(PAL::CMSampleBufferCreate(kCFAllocatorDefault, blockBuffer, true, nullptr, nullptr, description, 1, 1, &timing, 1, &sampleSize, &rawSampleBuffer), noErr);
    RetainPtr sample = adoptCF(rawSampleBuffer);

    EXPECT_TRUE(convertHEVCCMSampleBufferToAnnexB(sample, false).isEmpty());
}

// Annex B stream carrying an SPS and an IDR slice but no VPS.
static constexpr uint8_t kHEVCAnnexBSpsThenSlice[] = {
    0x00, 0x00, 0x00, 0x01, 0x42, 0x01, 0xaa, 0xbb, 0xcc,
    0x00, 0x00, 0x00, 0x01, 0x26, 0x01, 0x11, 0x22, 0x33,
};

TEST(HEVCUtilitiesCocoa, CreateVideoInfoFromAnnexBReturnsNullptrForSpsOnlyFrame)
{
    auto naluIndices = findNaluIndices(std::span { kHEVCAnnexBSpsThenSlice });
    ASSERT_EQ(naluIndices.size(), 2u);
    EXPECT_FALSE(!!createVideoInfoFromHEVCAnnexBStream(std::span { kHEVCAnnexBSpsThenSlice }, naluIndices));
}

TEST(HEVCUtilitiesCocoa, ConvertsAnnexBToLengthPrefixedKeepsAllNalusWhenVpsMissing)
{
    auto naluIndices = findNaluIndices(std::span { kHEVCAnnexBSpsThenSlice });
    ASSERT_EQ(naluIndices.size(), 2u);

    auto lengthPrefixed = convertHEVCAnnexBToLengthPrefixed(std::span { kHEVCAnnexBSpsThenSlice }, naluIndices);
    constexpr size_t spsSize = 5;
    constexpr size_t sliceSize = 5;
    ASSERT_EQ(lengthPrefixed.size(), 4 + spsSize + 4 + sliceSize);
    EXPECT_EQ(lengthPrefixed[3], spsSize);
    EXPECT_EQ(lengthPrefixed[4], 0x42);
    EXPECT_EQ(lengthPrefixed[4 + spsSize + 3], sliceSize);
    EXPECT_EQ(lengthPrefixed[4 + spsSize + 4], 0x26);
}

// VPS present but not followed by SPS/PPS.
static constexpr uint8_t kHEVCAnnexBVpsThenSlice[] = {
    0x00, 0x00, 0x00, 0x01, 0x40, 0x01, 0xaa, 0xbb,
    0x00, 0x00, 0x00, 0x01, 0x26, 0x01, 0x11, 0x22, 0x33,
};

TEST(HEVCUtilitiesCocoa, CreateVideoInfoFromAnnexBReturnsNullptrWhenVpsNotFollowedBySpsAndPps)
{
    auto naluIndices = findNaluIndices(std::span { kHEVCAnnexBVpsThenSlice });
    ASSERT_EQ(naluIndices.size(), 2u);
    EXPECT_FALSE(!!createVideoInfoFromHEVCAnnexBStream(std::span { kHEVCAnnexBVpsThenSlice }, naluIndices));
}

TEST(HEVCUtilitiesCocoa, ConvertsAnnexBToLengthPrefixedKeepsVpsWhenSpsAndPpsMissing)
{
    auto naluIndices = findNaluIndices(std::span { kHEVCAnnexBVpsThenSlice });
    ASSERT_EQ(naluIndices.size(), 2u);

    auto lengthPrefixed = convertHEVCAnnexBToLengthPrefixed(std::span { kHEVCAnnexBVpsThenSlice }, naluIndices);
    constexpr size_t vpsSize = 4;
    constexpr size_t sliceSize = 5;
    ASSERT_EQ(lengthPrefixed.size(), 4 + vpsSize + 4 + sliceSize);
    EXPECT_EQ(lengthPrefixed[3], vpsSize);
    EXPECT_EQ(lengthPrefixed[4], 0x40);
    EXPECT_EQ(lengthPrefixed[4 + vpsSize + 3], sliceSize);
    EXPECT_EQ(lengthPrefixed[4 + vpsSize + 4], 0x26);
}

// Access unit delimiter, VPS, an SPS and a PPS for each of two layers, a prefix SEI, then an IDR slice.
static constexpr uint8_t kHEVCAnnexBTwoLayerParameterSets[] = {
    0x00, 0x00, 0x00, 0x01, 0x46, 0x01, 0x10,
    0x00, 0x00, 0x00, 0x01, 0x40, 0x01, 0xaa,
    0x00, 0x00, 0x00, 0x01, 0x42, 0x01, 0xbb,
    0x00, 0x00, 0x00, 0x01, 0x42, 0x09, 0xcc,
    0x00, 0x00, 0x00, 0x01, 0x44, 0x01, 0xdd,
    0x00, 0x00, 0x00, 0x01, 0x44, 0x09, 0xee,
    0x00, 0x00, 0x00, 0x01, 0x4e, 0x01, 0xa5,
    0x00, 0x00, 0x00, 0x01, 0x26, 0x01, 0x11, 0x22, 0x33,
};

TEST(HEVCUtilitiesCocoa, ConvertsAnnexBToLengthPrefixedRemovesEveryParameterSet)
{
    auto naluIndices = findNaluIndices(std::span { kHEVCAnnexBTwoLayerParameterSets });
    ASSERT_EQ(naluIndices.size(), 8u);

    auto lengthPrefixed = convertHEVCAnnexBToLengthPrefixed(std::span { kHEVCAnnexBTwoLayerParameterSets }, naluIndices);
    constexpr size_t audSize = 3;
    constexpr size_t seiSize = 3;
    constexpr size_t sliceSize = 5;
    ASSERT_EQ(lengthPrefixed.size(), 4 + audSize + 4 + seiSize + 4 + sliceSize);
    EXPECT_EQ(lengthPrefixed[3], audSize);
    EXPECT_EQ(lengthPrefixed[4], 0x46);
    EXPECT_EQ(lengthPrefixed[4 + audSize + 3], seiSize);
    EXPECT_EQ(lengthPrefixed[4 + audSize + 4], 0x4e);
    EXPECT_EQ(lengthPrefixed[4 + audSize + 4 + seiSize + 3], sliceSize);
    EXPECT_EQ(lengthPrefixed[4 + audSize + 4 + seiSize + 4], 0x26);
}

// Parameter sets of a 128x96 frame encoded by VideoToolbox with kCMVideoCodecType_HEVCWithAlpha at HEVC Main:
// VPS, then an SPS and a PPS for each of the colour and alpha layers, followed by a placeholder IDR slice.
static constexpr uint8_t kHEVCAnnexBWithAlphaLayer[] = {
    0x00, 0x00, 0x00, 0x01,
    0x40, 0x01, 0x0c, 0x11, 0xff, 0xff, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xb0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00,
    0x1e, 0x15, 0xc1, 0xbf, 0x1e, 0x08, 0x00, 0x08, 0x30, 0x28, 0x53, 0x80, 0x50, 0x00, 0x30, 0x50, 0x0c, 0x23, 0xf1, 0x5e, 0x90,
    0x00, 0x00, 0x00, 0x01,
    0x42, 0x01, 0x01, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xb0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x1e, 0xa0, 0x14,
    0x20, 0x61, 0xc2, 0x3e, 0x20, 0x57, 0xb9, 0x16, 0x54, 0x40,
    0x00, 0x00, 0x00, 0x01,
    0x42, 0x09, 0x01, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xb0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x1e, 0x48, 0x05,
    0x08, 0x18, 0x70, 0x8f, 0x88, 0x15, 0xee, 0x45, 0x95, 0x4d, 0xc0, 0x80, 0x80, 0x90, 0x20,
    0x00, 0x00, 0x00, 0x01,
    0x44, 0x01, 0xc0, 0x2c, 0xbd, 0x14, 0xd9,
    0x00, 0x00, 0x00, 0x01,
    0x44, 0x09, 0x48, 0x02, 0x8b, 0x1a, 0x29, 0xb2,
    0x00, 0x00, 0x00, 0x01,
    0x26, 0x01, 0x11, 0x22, 0x33,
};

TEST(HEVCUtilitiesCocoa, CreateVideoInfoFromAnnexBKeepsAlphaLayer)
{
    auto naluIndices = findNaluIndices(std::span { kHEVCAnnexBWithAlphaLayer });
    ASSERT_EQ(naluIndices.size(), 6u);

    RefPtr videoInfo = createVideoInfoFromHEVCAnnexBStream(std::span { kHEVCAnnexBWithAlphaLayer }, naluIndices);
    ASSERT_TRUE(!!videoInfo);
    EXPECT_EQ(videoInfo->size(), FloatSize(128, 96));
    EXPECT_EQ(videoInfo->alphaChannelMode(), AlphaPremultiplication::Unpremultiplied);

    RetainPtr format = createFormatDescriptionFromTrackInfo(*videoInfo);
    ASSERT_TRUE(!!format);
    EXPECT_EQ(PAL::CMFormatDescriptionGetExtension(format, PAL::kCMFormatDescriptionExtension_ContainsAlphaChannel), kCFBooleanTrue);
    EXPECT_TRUE(CFEqual(PAL::CMFormatDescriptionGetExtension(format, PAL::kCMFormatDescriptionExtension_AlphaChannelMode), PAL::kCMFormatDescriptionAlphaChannelMode_StraightAlpha));
}

} // namespace TestWebKitAPI

#endif // PLATFORM(COCOA)
