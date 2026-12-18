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
#import <WebCore/H264Utilities.h>
#import <WebCore/H264UtilitiesCocoa.h>
#import <WebCore/TrackInfo.h>
#import <wtf/Vector.h>

namespace TestWebKitAPI {
using namespace WebCore;
// Arbitrary placeholder payloads: the Annex B conversion routines only copy these bytes, they don't need to be syntactically valid H.264 parameter sets.
static constexpr uint8_t spsBytes[] = { 0xcc, 0xdd, 0xee };
static constexpr uint8_t ppsBytes[] = { 0xff };
static constexpr uint8_t slice1Bytes[] = { 0x65, 0x11, 0x22, 0x33 };
static constexpr uint8_t slice2Bytes[] = { 0x41, 0x44, 0x55 };

static void appendByte(Vector<uint8_t>& buffer, uint8_t byte)
{
    buffer.append(byte);
}

static void appendBytes(Vector<uint8_t>& buffer, std::span<const uint8_t> bytes)
{
    buffer.append(bytes);
}

static void appendBigEndianUInt32(Vector<uint8_t>& buffer, uint32_t value)
{
    appendBytes(buffer, std::array<uint8_t, 4> { static_cast<uint8_t>(value >> 24), static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value) });
}

// Builds a valid ISO/IEC 14496-15 AVCDecoderConfigurationRecord carrying exactly one SPS and one PPS NAL unit.
static Vector<uint8_t> makeAVCCData(std::span<const uint8_t> sps, std::span<const uint8_t> pps, uint8_t lengthSizeMinusOne = 3)
{
    Vector<uint8_t> avcC;
    appendByte(avcC, 0x01); // configurationVersion
    appendByte(avcC, 0x42); // AVCProfileIndication (Baseline)
    appendByte(avcC, 0x00); // profile_compatibility
    appendByte(avcC, 0x1f); // AVCLevelIndication (level 3.1)
    appendByte(avcC, 0xfc | lengthSizeMinusOne); // reserved(6)='111111' | lengthSizeMinusOne(2)
    appendByte(avcC, 0xe1); // reserved(3)='111' | numOfSequenceParameterSets(5)=1
    appendBytes(avcC, std::array<uint8_t, 2> { static_cast<uint8_t>(sps.size() >> 8), static_cast<uint8_t>(sps.size() & 0xff) });
    appendBytes(avcC, sps);
    appendByte(avcC, 0x01); // numOfPictureParameterSets
    appendBytes(avcC, std::array<uint8_t, 2> { static_cast<uint8_t>(pps.size() >> 8), static_cast<uint8_t>(pps.size() & 0xff) });
    appendBytes(avcC, pps);
    return avcC;
}

// Builds a sequence of 4-byte-length-prefixed NAL units.
static Vector<uint8_t> makeLengthPrefixedData(std::initializer_list<std::span<const uint8_t>> nalus)
{
    Vector<uint8_t> data;
    for (auto nalu : nalus) {
        appendBigEndianUInt32(data, nalu.size());
        appendBytes(data, nalu);
    }
    return data;
}

static Vector<uint8_t> annexBStartCode()
{
    return { 0, 0, 0, 1 };
}

TEST(H264UtilitiesCocoa, MalformedAVCCWithTruncatedSPSDoesNotCrash)
{
    // The SPS size field claims 0xFFFF bytes, but only the 1-byte NAL header
    // actually follows in the buffer. createVideoInfoFromAVCC must reject this
    // before forming a span past the end of the input.
    constexpr auto avcc = WTF::toArray<uint8_t>({
        0x01,        // configurationVersion
        0x42,        // AVCProfileIndication
        0x00,        // profile_compatibility
        0x1e,        // AVCLevelIndication
        0xff,        // reserved (6) | lengthSizeMinusOne (2) = 3
        0xe1,        // reserved (3) | numOfSequenceParameterSets (5) = 1
        0xff, 0xff,  // SPS size = 65535 (attacker-chosen)
        0x07,        // NAL type = SPS, with no payload bytes following
    });
    EXPECT_FALSE(!!WebCore::createVideoInfoFromAVCC(avcc));
}

TEST(H264UtilitiesCocoa, MalformedAVCCWithTruncatedPPSDoesNotCrash)
{
    // Same bug pattern as the SPS loop, but in the PPS loop. Provide one
    // well-formed (empty) SPS, then a PPS whose size field overruns the buffer.
    constexpr auto avcc = WTF::toArray<uint8_t>({
        0x01,        // configurationVersion
        0x42,        // AVCProfileIndication
        0x00,        // profile_compatibility
        0x1e,        // AVCLevelIndication
        0xff,        // reserved | lengthSizeMinusOne = 3
        0xe1,        // reserved | numOfSequenceParameterSets = 1
        0x00, 0x01,  // SPS size = 1 (NAL header only)
        0x07,        // SPS NAL type
        0x01,        // numOfPictureParameterSets = 1
        0xff, 0xff,  // PPS size = 65535 (attacker-chosen)
        0x08,        // NAL type = PPS, with no payload bytes following
    });
    EXPECT_FALSE(!!WebCore::createVideoInfoFromAVCC(avcc));
}


TEST(H264UtilitiesCocoa, KeyframePrependsParameterSets)
{
    auto parameterSets = annexBParameterSetsFromAVCDecoderConfigurationRecord(makeAVCCData(spsBytes, ppsBytes).span());
    ASSERT_TRUE(parameterSets);
    auto data = makeLengthPrefixedData({ slice1Bytes, slice2Bytes });

    auto annexB = lengthPrefixedToAnnexB(data.span(), parameterSets->span());
    ASSERT_TRUE(annexB);

    Vector<uint8_t> expected;
    expected.append(annexBStartCode().span());
    expected.append(std::span { spsBytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { ppsBytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice1Bytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice2Bytes });

    EXPECT_EQ(*annexB, expected);
}

TEST(H264UtilitiesCocoa, NonKeyframeOmitsParameterSets)
{
    auto data = makeLengthPrefixedData({ slice1Bytes, slice2Bytes });

    auto annexB = lengthPrefixedToAnnexB(data.span());
    ASSERT_TRUE(annexB);

    Vector<uint8_t> expected;
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice1Bytes });
    expected.append(annexBStartCode().span());
    expected.append(std::span { slice2Bytes });

    EXPECT_EQ(*annexB, expected);
}

// The second (and later) NAL unit's length must be read from the current position in the data, not a stale pointer.
TEST(H264UtilitiesCocoa, MultipleNALUsOfDifferentSizesAreAllExtracted)
{
    auto data = makeLengthPrefixedData({ slice1Bytes, slice2Bytes });

    auto annexB = lengthPrefixedToAnnexB(data.span());
    ASSERT_TRUE(annexB);
    ASSERT_EQ(annexB->size(), 4 + sizeof(slice1Bytes) + 4 + sizeof(slice2Bytes));

    size_t slice2Offset = 4 + sizeof(slice1Bytes) + 4;
    for (size_t i = 0; i < sizeof(slice2Bytes); ++i)
        EXPECT_EQ((*annexB)[slice2Offset + i], slice2Bytes[i]);
}

// A NAL length prefix claiming more data than actually remains must be rejected rather than read out of bounds.
TEST(H264UtilitiesCocoa, TruncatedNALULengthIsRejected)
{
    Vector<uint8_t> data;
    appendBigEndianUInt32(data, 100);
    appendBytes(data, slice1Bytes);

    EXPECT_FALSE(lengthPrefixedToAnnexB(data.span()));
}

TEST(H264UtilitiesCocoa, TruncatedAVCDecoderConfigurationRecordIsRejected)
{
    auto avcC = makeAVCCData(spsBytes, ppsBytes);
    avcC.removeLast();

    EXPECT_FALSE(annexBParameterSetsFromAVCDecoderConfigurationRecord(avcC.span()));
}

TEST(H264UtilitiesCocoa, AVCDecoderConfigurationRecordWithTwoByteNALULengthIsRejected)
{
    EXPECT_FALSE(annexBParameterSetsFromAVCDecoderConfigurationRecord(makeAVCCData(spsBytes, ppsBytes, 1).span()));
}

// A real, valid 1280x720 H.264 Annex B chunk (SPS + PPS + one IDR slice), borrowed verbatim from libwebrtc's h264_bitstream_parser_unittest.cc.
// Its SPS has pic_order_cnt_type == 2, so frames from this stream are never reordered.
static constexpr uint8_t kH264AnnexBChunk[] = {
    0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x80, 0x20, 0xda, 0x01, 0x40, 0x16,
    0xe8, 0x06, 0xd0, 0xa1, 0x35, 0x00, 0x00, 0x00, 0x01, 0x68, 0xce, 0x06,
    0xe2, 0x00, 0x00, 0x00, 0x01, 0x65, 0xb8, 0x40, 0xf0, 0x8c, 0x03, 0xf2,
    0x75, 0x67, 0xad, 0x41, 0x64, 0x24, 0x0e, 0xa0, 0xb2, 0x12, 0x1e, 0xf8,
};

TEST(H264UtilitiesCocoa, CreatesVideoInfoFromAnnexBSpsPpsPair)
{
    auto naluIndices = findNaluIndices(std::span { kH264AnnexBChunk });
    auto videoInfo = createVideoInfoFromAVCAnnexBStream(std::span { kH264AnnexBChunk }, naluIndices);
    ASSERT_TRUE(!!videoInfo);
    EXPECT_EQ(videoInfo->size().width(), 1280.f);
    EXPECT_EQ(videoInfo->size().height(), 720.f);

    EXPECT_EQ(findH264AnnexBMaxNumReorderFrames(std::span { kH264AnnexBChunk }, naluIndices).value_or(1), 0u);
}

TEST(H264UtilitiesCocoa, ConvertsAnnexBToLengthPrefixedSkippingLeadingParameterSets)
{
    auto naluIndices = findNaluIndices(std::span { kH264AnnexBChunk });
    auto lengthPrefixed = convertAVCAnnexBToLengthPrefixed(std::span { kH264AnnexBChunk }, naluIndices);

    // Only the trailing IDR slice (19 bytes) should remain, 4-byte length-prefixed.
    constexpr size_t sliceSize = 19;
    ASSERT_EQ(lengthPrefixed.size(), 4 + sliceSize);
    EXPECT_EQ(lengthPrefixed[0], 0);
    EXPECT_EQ(lengthPrefixed[1], 0);
    EXPECT_EQ(lengthPrefixed[2], 0);
    EXPECT_EQ(lengthPrefixed[3], sliceSize);
    EXPECT_EQ(lengthPrefixed[4], 0x65);
}

// SPS-followed-immediately-by-a-slice (i.e., no PPS between them).
static constexpr uint8_t kH264AnnexBSpsThenSlice[] = {
    // SPS (13 payload bytes, copied from kH264AnnexBChunk).
    0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x80, 0x20, 0xda, 0x01, 0x40, 0x16,
    0xe8, 0x06, 0xd0, 0xa1, 0x35,
    // IDR slice (4 payload bytes) — deliberately not a PPS.
    0x00, 0x00, 0x00, 0x01, 0x65, 0xb8, 0x40, 0xf0,
};

TEST(H264UtilitiesCocoa, CreateVideoInfoFromAnnexBReturnsNullptrWhenSpsIsNotFollowedByPps)
{
    auto naluIndices = findNaluIndices(std::span { kH264AnnexBSpsThenSlice });
    ASSERT_EQ(naluIndices.size(), 2u);
    EXPECT_FALSE(!!createVideoInfoFromAVCAnnexBStream(std::span { kH264AnnexBSpsThenSlice }, naluIndices));
}

TEST(H264UtilitiesCocoa, ConvertsAnnexBToLengthPrefixedKeepsSpsWhenPpsMissing)
{
    auto naluIndices = findNaluIndices(std::span { kH264AnnexBSpsThenSlice });
    ASSERT_EQ(naluIndices.size(), 2u);

    auto lengthPrefixed = convertAVCAnnexBToLengthPrefixed(std::span { kH264AnnexBSpsThenSlice }, naluIndices);

    constexpr size_t spsSize = 13;
    constexpr size_t sliceSize = 4;
    ASSERT_EQ(lengthPrefixed.size(), 4 + spsSize + 4 + sliceSize);
    EXPECT_EQ(lengthPrefixed[3], spsSize);
    EXPECT_EQ(lengthPrefixed[4], 0x67);
    EXPECT_EQ(lengthPrefixed[4 + spsSize + 3], sliceSize);
    EXPECT_EQ(lengthPrefixed[4 + spsSize + 4], 0x65);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(COCOA)
