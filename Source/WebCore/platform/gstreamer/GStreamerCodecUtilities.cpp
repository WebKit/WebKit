/*
 * Copyright (C) 2022 Igalia S.L
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * aint with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "GStreamerCodecUtilities.h"

#if USE(GSTREAMER)

#include "AV1Utilities.h"
#include "GStreamerCommon.h"
#include "HEVCUtilities.h"
#include "VP9Utilities.h"
#include <gst/pbutils/codec-utils.h>
#include <gst/video/video.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/text/UTF8CStringView.h>
#include <wtf/text/WTFString.h>

GST_DEBUG_CATEGORY(webkit_gst_codec_utilities_debug);
#define GST_CAT_DEFAULT webkit_gst_codec_utilities_debug

namespace WebCore {

static void ensureDebugCategoryInitialized()
{
    static std::once_flag debugRegisteredFlag;
    std::call_once(debugRegisteredFlag, [] {
        GST_DEBUG_CATEGORY_INIT(webkit_gst_codec_utilities_debug, "webkitcodec", 0, "WebKit Codecs Utilities");
    });
}

std::pair<UTF8CStringView, String> GStreamerCodecUtilities::parseH264ProfileAndLevel(const String& codec)
{
    ensureDebugCategoryInitialized();

    uint64_t spsAsInteger = 0;
    auto components = codec.split('.');
    if (components.size() > 1)
        spsAsInteger = parseInteger<uint64_t>(components[1], 16).value_or(0);

    std::array<uint8_t, 3> sps;
    sps[0] = spsAsInteger >> 16;
    sps[1] = (spsAsInteger >> 8) & 0xff;
    sps[2] = spsAsInteger & 0xff;

    auto profile = UTF8CStringView::unsafeFromUTF8(gst_codec_utils_h264_get_profile(sps.data(), 3));
    auto level = String::fromLatin1(gst_codec_utils_h264_get_level(sps.data(), 3));

    // To avoid going through a class hierarchy for such a simple
    // string conversion, we use a little trick here: See
    // https://bugs.webkit.org/show_bug.cgi?id=201870.
    char levelAsStringFallback[2] = { '\0', '\0' };
    if (!level && sps[2] > 0 && sps[2] <= 5) {
        levelAsStringFallback[0] = static_cast<char>('0' + sps[2]);
        level = String(byteCast<Latin1Character>(unsafeSpan(levelAsStringFallback)));
    }

    GST_DEBUG("Codec %s translates to H.264 profile %s and level %s", makeUTF8CString(codec), GST_STR_NULL(profile.utf8()), makeUTF8CString(level));
    return { profile, level };
}

std::optional<IntSize> GStreamerCodecUtilities::adjustToH264ProfileAndLevelConstraints(UTF8CStringView profile, UTF8CStringView level, unsigned width, unsigned height, double fps, H264LevelRequirements& outRequirements)
{
    ensureDebugCategoryInitialized();

    if (!profile) {
        GST_WARNING("Invalid profile: null");
        return std::nullopt;
    }

    if (!level) {
        GST_WARNING("Invalid level: null");
        return std::nullopt;
    }

    // H.264 Level definitions from ITU-T H.264 Annex A
    struct LevelDefinition {
        ASCIILiteral levelString;
        unsigned maxMacroblocksPerSecond;
        unsigned maxFrameSizeInMacroblocks;
        unsigned maxBitrate;
    };

    static const std::array<LevelDefinition, 19> levelTable = { {
        { "1"_s, 1485, 99, 64 },
        { "1.1"_s, 3000, 396, 192 },
        { "1.2"_s, 6000, 396, 384 },
        { "1.3"_s, 11880, 396, 768 },
        { "2"_s, 11880, 396, 2000 },
        { "2.1"_s, 19800, 792, 4000 },
        { "2.2"_s, 20250, 1620, 4000 },
        { "3"_s, 40500, 1620, 10000 },
        { "3.1"_s, 108000, 3600, 14000 },
        { "3.2"_s, 216000, 5120, 20000 },
        { "4"_s, 245760, 8192, 20000 },
        { "4.1"_s, 245760, 8192, 50000 },
        { "4.2"_s, 522240, 8704, 50000 },
        { "5"_s, 589824, 22080, 135000 },
        { "5.1"_s, 983040, 36864, 240000 },
        { "5.2"_s, 2073600, 36864, 240000 },
        { "6"_s, 4177920, 139264, 240000 },
        { "6.1"_s, 8355840, 139264, 480000 },
        { "6.2"_s, 16711680, 139264, 800000 }, }
    };

    std::optional<LevelDefinition> selectedLevel;
    for (const auto& levelDef : levelTable) {
        if (level == levelDef.levelString) {
            selectedLevel = levelDef;
            break;
        }
    }

    if (!selectedLevel) {
        GST_WARNING("Unsupported H.264 level: %s", level.utf8());
        return std::nullopt;
    }

    // Calculate actual requirements for current dimensions.
    const unsigned macroblockWidth = (width + 15) / 16;
    const unsigned macroblockHeight = (height + 15) / 16;
    const unsigned frameSizeInMacroblocks = macroblockWidth * macroblockHeight;
    const unsigned macroblocksPerSecond = static_cast<unsigned>(frameSizeInMacroblocks * fps);

    // Fill output requirements (level constraints).
    outRequirements.maxMacroblocksPerSecond = selectedLevel->maxMacroblocksPerSecond;
    outRequirements.maxFrameSizeInMacroblocks = selectedLevel->maxFrameSizeInMacroblocks;
    outRequirements.maxBitrate = selectedLevel->maxBitrate;

    if (profile == "high"_s)
        outRequirements.maxBitrate *= 1.25;
    else if (profile == "high-10"_s)
        outRequirements.maxBitrate *= 3.0;
    else if (profile == "high-4:4:4"_s)
        outRequirements.maxBitrate *= 4.0;

    // Check if current dimensions exceed level constraints.
    // x264 has additional width/height constraints beyond just frame size.
    const unsigned levelConstraint = selectedLevel->maxFrameSizeInMacroblocks * 8;
    bool isFrameSizeOk = frameSizeInMacroblocks <= selectedLevel->maxFrameSizeInMacroblocks;
    bool isWidthOk = levelConstraint >= macroblockWidth * macroblockWidth;
    bool isHeightOk = levelConstraint >= macroblockHeight * macroblockHeight;
    bool isMbpsOk = macroblocksPerSecond <= selectedLevel->maxMacroblocksPerSecond;

    GST_DEBUG("H.264 Profile %s and Level %s adjustment check: %dx%d @ %.2f fps", profile.utf8(), level.utf8(), width, height, fps);
    GST_DEBUG("  Frame size: %u MBs (max: %u) - %s", frameSizeInMacroblocks, selectedLevel->maxFrameSizeInMacroblocks, isFrameSizeOk ? "OK" : "EXCEEDS");
    GST_DEBUG("  Width constraint: %u >= %u - %s", levelConstraint, macroblockWidth * macroblockWidth, isWidthOk ? "OK" : "EXCEEDS");
    GST_DEBUG("  Height constraint: %u >= %u - %s", levelConstraint, macroblockHeight * macroblockHeight, isHeightOk ? "OK" : "EXCEEDS");
    GST_DEBUG("  MBs/second: %u (max: %u) - %s", macroblocksPerSecond, selectedLevel->maxMacroblocksPerSecond, isMbpsOk ? "OK" : "EXCEEDS");

    // If dimensions already fit all constraints, return them as-is.
    if (isFrameSizeOk && isWidthOk && isHeightOk && isMbpsOk) {
        GST_DEBUG("Dimensions already fit within level %s, no adjustment needed", level);
        return IntSize(width, height);
    }

    GST_INFO("Enforcing level %s: adjusting dimensions from %dx%d to fit constraints", level.utf8(), width, height);

    // Calculate scale factors for each constraint.
    double scaleForFrameSize = 1.0;
    double scaleForMBPS = 1.0;
    double scaleForWidth = 1.0;
    double scaleForHeight = 1.0;

    if (!isFrameSizeOk) {
        scaleForFrameSize = sqrt(static_cast<double>(selectedLevel->maxFrameSizeInMacroblocks) / frameSizeInMacroblocks);
        GST_DEBUG("  Frame size scale factor: %.3f", scaleForFrameSize);
    }

    if (!isMbpsOk) {
        scaleForMBPS = sqrt(static_cast<double>(selectedLevel->maxMacroblocksPerSecond) / macroblocksPerSecond);
        GST_DEBUG("  MB/s scale factor: %.3f", scaleForMBPS);
    }

    // x264-specific width/height constraints: levelConstraint >= mb_width^2 and mb_height^2.
    if (!isWidthOk) {
        // levelConstraint >= mb_width^2, so mb_width <= sqrt(levelConstraint).
        // We need: (width/16)^2 <= levelConstraint, so width <= 16 * sqrt(levelConstraint).
        double maxWidth = 16.0 * sqrt(static_cast<double>(levelConstraint));
        scaleForWidth = maxWidth / width;
        GST_DEBUG("  Width scale factor: %.3f", scaleForWidth);
    }

    if (!isHeightOk) {
        double maxHeight = 16.0 * sqrt(static_cast<double>(levelConstraint));
        scaleForHeight = maxHeight / height;
        GST_DEBUG("  Height scale factor: %.3f", scaleForHeight);
    }

    // Use the smallest (most restrictive) scale factor.
    double scaleFactor = std::min({ scaleForFrameSize, scaleForMBPS, scaleForWidth, scaleForHeight });

    // Apply 5% safety margin.
    scaleFactor *= 0.95;

    // Calculate new dimensions in macroblock space to avoid rounding issues.
    // We need to ensure that the rounded-up macroblock count still fits the constraints.
    unsigned targetMBWidth = static_cast<unsigned>(macroblockWidth * scaleFactor);
    unsigned targetMBHeight = static_cast<unsigned>(macroblockHeight * scaleFactor);

    // Ensure at least 1 macroblock in each dimension.
    if (targetMBWidth < 1)
        targetMBWidth = 1;
    if (targetMBHeight < 1)
        targetMBHeight = 1;

    // Convert back to pixels (macroblock size is 16x16)
    unsigned newWidth = targetMBWidth * 16;
    unsigned newHeight = targetMBHeight * 16;

    // Ensure dimensions are even (required for H.264) - already guaranteed by MB*16.
    // Ensure minimum viable dimensions.
    if (newWidth < 16)
        newWidth = 16;
    if (newHeight < 16)
        newHeight = 16;

    GST_INFO("Adjusted dimensions: %dx%d -> %dx%d (scale factor: %.3f) to fit level %s", width, height, newWidth, newHeight, scaleFactor, level.utf8());

    // Verify the adjusted dimensions actually fit all constraints.
    const unsigned newMBWidth = (newWidth + 15) / 16;
    const unsigned newMBHeight = (newHeight + 15) / 16;
    const unsigned newFrameSizeInMBs = newMBWidth * newMBHeight;
    const unsigned newMBsPerSecond = static_cast<unsigned>(newFrameSizeInMBs * fps);
    const bool isNewWidthOk = levelConstraint >= newMBWidth * newMBWidth;
    const bool isNewHeightOk = levelConstraint >= newMBHeight * newMBHeight;

    if (newFrameSizeInMBs > selectedLevel->maxFrameSizeInMacroblocks || newMBsPerSecond > selectedLevel->maxMacroblocksPerSecond || !isNewWidthOk || !isNewHeightOk) {
        GST_WARNING("Adjusted dimensions %dx%d @ %.2f fps still exceed level %s requirements (Frame: %u/%u MBs, MB/s: %u/%u, Width: %s, Height: %s)",
            newWidth, newHeight, fps, level.utf8(), newFrameSizeInMBs, selectedLevel->maxFrameSizeInMacroblocks,
            newMBsPerSecond, selectedLevel->maxMacroblocksPerSecond, isNewWidthOk ? "OK" : "EXCEEDS", isNewHeightOk ? "OK" : "EXCEEDS");
        return std::nullopt;
    }

    GST_DEBUG("Verification: adjusted dimensions fit within level %s constraints", level.utf8());
    GST_DEBUG("  New frame size: %u MBs (max: %u)", newFrameSizeInMBs, selectedLevel->maxFrameSizeInMacroblocks);
    GST_DEBUG("  New MB/s: %u (max: %u)", newMBsPerSecond, selectedLevel->maxMacroblocksPerSecond);
    GST_DEBUG("  New width constraint: %u >= %u", levelConstraint, newMBWidth * newMBWidth);
    GST_DEBUG("  New height constraint: %u >= %u", levelConstraint, newMBHeight * newMBHeight);

    return IntSize(newWidth, newHeight);
}

static std::pair<GRefPtr<GstCaps>, GRefPtr<GstCaps>> h264CapsFromCodecString(const String& codecString)
{
    GRefPtr outputCaps = adoptGRef(gst_caps_new_empty_simple("video/x-h264"));
    auto [profile, level] = GStreamerCodecUtilities::parseH264ProfileAndLevel(codecString);
    if (profile)
        gst_caps_set_simple(outputCaps.get(), "profile", G_TYPE_STRING, profile.utf8(), nullptr);
    if (!level.isEmpty())
        gst_caps_set_simple(outputCaps.get(), "level", G_TYPE_STRING, makeUTF8CString(level).legacyCStringPointer(), nullptr);

    StringBuilder formatBuilder;
    auto isY444TenBits = startsWithLettersIgnoringASCIICase(profile.span(), "high-4:4:4"_s);
    auto isY422TenBits = containsIgnoringASCIICase(profile.span(), "high-4:2:2"_s);
    auto isI420TenBits = containsIgnoringASCIICase(profile.span(), "high-10"_s);
    if (isY444TenBits)
        formatBuilder.append("Y444"_s);
    else if (isY422TenBits)
        formatBuilder.append("I422"_s);
    else
        formatBuilder.append("I420"_s);

    if (isY444TenBits || isY422TenBits || isI420TenBits) {
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
        auto endianness = "LE"_s;
#else
        auto endianness = "BE"_s;
#endif
        formatBuilder.append("_10"_s, endianness);
    }

    auto pixelFormat = formatBuilder.toString();
    GST_DEBUG("Setting pixel format %s for profile %s", makeUTF8CString(pixelFormat), profile.utf8());
    GRefPtr inputCaps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, makeUTF8CString(pixelFormat).legacyCStringPointer(), nullptr));
    return { inputCaps, outputCaps };
}

UTF8CStringView GStreamerCodecUtilities::parseHEVCProfile(const String& codec)
{
    ensureDebugCategoryInitialized();

    GST_DEBUG("Parsing HEVC codec string: %s", makeUTF8CString(codec));
    auto parameters = parseHEVCCodecParameters(codec);
    if (!parameters) {
        GST_WARNING("Invalid HEVC codec: %s", makeUTF8CString(codec));
        return nullptr;
    }

    if (parameters->generalProfileSpace > 3) {
        GST_WARNING("Invalid general_profile_space: %u", parameters->generalProfileSpace);
        return nullptr;
    }

    if (parameters->generalProfileIDC > 0x1F) {
        GST_WARNING("Invalid general_profile_idc: %u", parameters->generalProfileIDC);
        return nullptr;
    }

    std::array<uint8_t, 11> profileTierLevel = { 0 };
    profileTierLevel[0] = parameters->generalProfileIDC;

    if (profileTierLevel[0] >= 4) {
        auto& constraints = parameters->generalConstraintIndicatorFlags;
        for (unsigned i = 5, j = 0; i < 10; i++, j++)
            profileTierLevel[i] = constraints[j];
    }

    return UTF8CStringView::unsafeFromUTF8(gst_codec_utils_h265_get_profile(profileTierLevel.data(), profileTierLevel.size()));
}

static std::pair<GRefPtr<GstCaps>, GRefPtr<GstCaps>> h265CapsFromCodecString(const String& codecString)
{
    GRefPtr outputCaps = adoptGRef(gst_caps_new_empty_simple("video/x-h265"));
    auto profile = GStreamerCodecUtilities::parseHEVCProfile(codecString);
    if (profile)
        gst_caps_set_simple(outputCaps.get(), "profile", G_TYPE_STRING, profile.utf8(), nullptr);

    StringBuilder formatBuilder;
    auto isY444 = containsIgnoringASCIICase(profile.span(), "-444"_s);
    auto isY422 = containsIgnoringASCIICase(profile.span(), "-422"_s);
    if (isY444)
        formatBuilder.append("Y444"_s);
    else if (isY422)
        formatBuilder.append("I422"_s);
    else
        formatBuilder.append("I420"_s);

    if (isY444 || isY422) {
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
        auto endianness = "LE"_s;
#else
        auto endianness = "BE"_s;
#endif
        auto is12Bits = containsIgnoringASCIICase(profile.span(), "-12"_s);
        auto is10Bits = containsIgnoringASCIICase(profile.span(), "-10"_s);
        if (is10Bits)
            formatBuilder.append("_10"_s, endianness);
        else if (is12Bits)
            formatBuilder.append("_12"_s, endianness);
    }

    auto pixelFormat = formatBuilder.toString();
    GST_DEBUG("Setting pixel format %s for profile %s", makeUTF8CString(pixelFormat), profile.utf8());
    GRefPtr inputCaps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, makeUTF8CString(pixelFormat).legacyCStringPointer(), nullptr));
    return { inputCaps, outputCaps };
}

static std::pair<GRefPtr<GstCaps>, GRefPtr<GstCaps>> vpxCapsFromCodecString(const String& codecString)
{
    auto parameters = parseVPCodecParameters(codecString);
    if (!parameters)
        parameters = parseVPCodecParametersIgnoringColorFields(codecString);

    if (!parameters) {
        GST_DEBUG("Unable to parse codec string %s", makeUTF8CString(codecString));
        return { nullptr, nullptr };
    }
    GRefPtr inputCaps = adoptGRef(gst_caps_new_any());

    if (parameters->codecName.startsWith("vp8"_s) || parameters->codecName.startsWith("vp08"_s))
        return { inputCaps, adoptGRef(gst_caps_new_empty_simple("video/x-vp8")) };

    GRefPtr outputCaps = adoptGRef(gst_caps_new_empty_simple("video/x-vp9"));
    auto profile = makeString(parameters->profile);
    gst_caps_set_simple(outputCaps.get(), "profile", G_TYPE_STRING, makeUTF8CString(profile).legacyCStringPointer(), nullptr);
    auto yuvFormat = "I420"_s;
    if (parameters->chromaSubsampling == VPConfigurationChromaSubsampling::Subsampling_422)
        yuvFormat = "I422"_s;
    else if (parameters->chromaSubsampling == VPConfigurationChromaSubsampling::Subsampling_444)
        yuvFormat = "Y444"_s;
    StringBuilder formatBuilder;
    formatBuilder.append(yuvFormat);
    if (parameters->bitDepth > 8 || parameters->profile == 2) {
        if (parameters->bitDepth > 8)
            formatBuilder.append('_', parameters->bitDepth);
        else
            formatBuilder.append("_10"_s);
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
        formatBuilder.append("LE"_s);
#else
        formatBuilder.append("BE"_s);
#endif
    }

    auto formatString = formatBuilder.toString();
    auto format = gst_video_format_from_string(makeUTF8CString(formatString).legacyCStringPointer());
    GstVideoInfo info;
    // Setting a random size here, it is overridden later on.
    gst_video_info_set_format(&info, format, 320, 240);

    if (parameters->videoFullRangeFlag == VPConfigurationRange::FullRange)
        GST_VIDEO_INFO_COLORIMETRY(&info).range = GST_VIDEO_COLOR_RANGE_0_255;
    else
        GST_VIDEO_INFO_COLORIMETRY(&info).range = GST_VIDEO_COLOR_RANGE_16_235;

    auto primaries = parameters->colorPrimaries;
    if (primaries == VPConfigurationColorPrimaries::BT_709_6)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT709;
    else if (primaries == VPConfigurationColorPrimaries::BT_470_6_M)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT470M;
    else if (primaries == VPConfigurationColorPrimaries::BT_470_7_BG || primaries == VPConfigurationColorPrimaries::BT_601_7)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT470BG;
    else if (primaries == VPConfigurationColorPrimaries::SMPTE_ST_240)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTE240M;
    else if (primaries == VPConfigurationColorPrimaries::Film)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_FILM;
    else if (primaries == VPConfigurationColorPrimaries::BT_2020_Nonconstant_Luminance)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT2020;
    else if (primaries == VPConfigurationColorPrimaries::SMPTE_ST_428_1)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTEST428;
    else if (primaries == VPConfigurationColorPrimaries::SMPTE_RP_431_2)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTERP431;
    else if (primaries == VPConfigurationColorPrimaries::SMPTE_EG_432_1)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTEEG432;
    else if (primaries == VPConfigurationColorPrimaries::EBU_Tech_3213_E)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_EBU3213;
    else if (primaries == VPConfigurationColorPrimaries::Unspecified)
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_UNKNOWN;

    auto transfer = parameters->transferCharacteristics;
    if (transfer == VPConfigurationTransferCharacteristics::BT_709_6 || transfer == VPConfigurationTransferCharacteristics::BT_470_6_M || transfer == VPConfigurationTransferCharacteristics::BT_1361_0)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT709;
    else if (transfer == VPConfigurationTransferCharacteristics::BT_470_7_BG)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_GAMMA28;
    else if (transfer == VPConfigurationTransferCharacteristics::BT_601_7)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT601;
    else if (transfer == VPConfigurationTransferCharacteristics::SMPTE_ST_240)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_SMPTE240M;
    else if (transfer == VPConfigurationTransferCharacteristics::Linear)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_GAMMA10;
    else if (transfer == VPConfigurationTransferCharacteristics::Logrithmic)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_LOG100;
    else if (transfer == VPConfigurationTransferCharacteristics::Logrithmic_Sqrt)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_LOG316;
    else if (transfer == VPConfigurationTransferCharacteristics::IEC_61966_2_4)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_SRGB;
    else if (transfer == VPConfigurationTransferCharacteristics::IEC_61966_2_1) {
        GST_WARNING("VPConfigurationTransferCharacteristics::IEC_61966_2_1 not supported");
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_UNKNOWN;
    } else if (transfer == VPConfigurationTransferCharacteristics::BT_2020_10bit)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT2020_10;
    else if (transfer == VPConfigurationTransferCharacteristics::BT_2020_12bit)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT2020_12;
    else if (transfer == VPConfigurationTransferCharacteristics::SMPTE_ST_2084)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_SMPTE2084;
    else if (transfer == VPConfigurationTransferCharacteristics::SMPTE_ST_428_1) {
        GST_WARNING("VPConfigurationTransferCharacteristics::SMPTE_ST_428_1 not supported");
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_UNKNOWN;
    } else if (transfer == VPConfigurationTransferCharacteristics::BT_2100_HLG)
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_ARIB_STD_B67;

    auto matrix = parameters->matrixCoefficients;
    if (matrix == VPConfigurationMatrixCoefficients::Identity)
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_RGB;
    else if (matrix == VPConfigurationMatrixCoefficients::BT_709_6)
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_BT709;
    else if (matrix == VPConfigurationMatrixCoefficients::Unspecified)
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_UNKNOWN;
    else if (matrix == VPConfigurationMatrixCoefficients::FCC)
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_FCC;
    else if (matrix == VPConfigurationMatrixCoefficients::BT_601_7)
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_BT601;
    else if (matrix == VPConfigurationMatrixCoefficients::SMPTE_ST_240)
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_SMPTE240M;
    else if (matrix == VPConfigurationMatrixCoefficients::BT_2020_Constant_Luminance)
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_BT2020;
    else {
        GST_WARNING("Color matrix not supported: %u", matrix);
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_UNKNOWN;
    }
    inputCaps = adoptGRef(gst_video_info_to_caps(&info));

    return { inputCaps, outputCaps };
}

static std::pair<GRefPtr<GstCaps>, GRefPtr<GstCaps>> av1CapsFromCodecString(const String& codecString)
{
    auto configurationRecord = parseAV1CodecParameters(codecString);
    if (!configurationRecord)
        return { nullptr, nullptr };

    ASCIILiteral profile;
    switch (configurationRecord->profile) {
    case AV1ConfigurationProfile::Main:
        profile = "main"_s;
        break;
    case AV1ConfigurationProfile::High:
        profile = "high"_s;
        break;
    case AV1ConfigurationProfile::Professional:
        profile = "professional"_s;
        break;
    }

    GRefPtr outputCaps = adoptGRef(gst_caps_new_simple("video/x-av1", "profile", G_TYPE_STRING, profile.characters(),
        "bit-depth-luma", G_TYPE_UINT, configurationRecord->bitDepth, "bit-depth-chroma", G_TYPE_UINT,
        configurationRecord->bitDepth, nullptr));

    ASCIILiteral chromaFormat;
    auto yuvFormat = "I420"_s;
    switch (static_cast<AV1ConfigurationChromaSubsampling>(configurationRecord->chromaSubsampling)) {
    case AV1ConfigurationChromaSubsampling::Subsampling_422:
        if (configurationRecord->bitDepth == 8)
            yuvFormat = "Y42B"_s;
        else
            yuvFormat = "I422"_s;
        chromaFormat = "4:2:2"_s;
        break;
    case AV1ConfigurationChromaSubsampling::Subsampling_444:
        yuvFormat = "Y444"_s;
        chromaFormat = "4:4:4"_s;
        break;
    case AV1ConfigurationChromaSubsampling::Subsampling_420_Unknown:
    case AV1ConfigurationChromaSubsampling::Subsampling_420_Vertical:
    case AV1ConfigurationChromaSubsampling::Subsampling_420_Colocated:
        if (configurationRecord->monochrome)
            chromaFormat = "4:0:0"_s;
        else
            chromaFormat = "4:2:0"_s;
        break;
    };

    StringBuilder formatBuilder;
    formatBuilder.append(yuvFormat);
    if (configurationRecord->bitDepth > 8) {
        formatBuilder.append('_', configurationRecord->bitDepth);
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
        formatBuilder.append("LE"_s);
#else
        formatBuilder.append("BE"_s);
#endif
    }

    auto formatString = formatBuilder.toString();
    auto format = gst_video_format_from_string(makeUTF8CString(formatString).legacyCStringPointer());
    GstVideoInfo info;
    // Setting a random size here, it is overridden later on.
    gst_video_info_set_format(&info, format, 320, 240);

    if (configurationRecord->videoFullRangeFlag == AV1ConfigurationRange::FullRange)
        GST_VIDEO_INFO_COLORIMETRY(&info).range = GST_VIDEO_COLOR_RANGE_0_255;
    else
        GST_VIDEO_INFO_COLORIMETRY(&info).range = GST_VIDEO_COLOR_RANGE_16_235;

    switch (static_cast<AV1ConfigurationColorPrimaries>(configurationRecord->colorPrimaries)) {
    case AV1ConfigurationColorPrimaries::BT_709_6:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT709;
        break;
    case AV1ConfigurationColorPrimaries::Unspecified:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_UNKNOWN;
        break;
    case AV1ConfigurationColorPrimaries::BT_470_6_M:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT470M;
        break;
    case AV1ConfigurationColorPrimaries::BT_470_7_BG:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT470BG;
        break;
    case AV1ConfigurationColorPrimaries::BT_601_7:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTE170M;
        break;
    case AV1ConfigurationColorPrimaries::SMPTE_ST_240:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTE240M;
        break;
    case AV1ConfigurationColorPrimaries::Film:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_FILM;
        break;
    case AV1ConfigurationColorPrimaries::BT_2020_Nonconstant_Luminance:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_BT2020;
        break;
    case AV1ConfigurationColorPrimaries::SMPTE_ST_428_1:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTEST428;
        break;
    case AV1ConfigurationColorPrimaries::SMPTE_RP_431_2:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTERP431;
        break;
    case AV1ConfigurationColorPrimaries::SMPTE_EG_432_1:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_SMPTEEG432;
        break;
    case AV1ConfigurationColorPrimaries::EBU_Tech_3213_E:
        GST_VIDEO_INFO_COLORIMETRY(&info).primaries = GST_VIDEO_COLOR_PRIMARIES_EBU3213;
        break;
    };

    switch (static_cast<AV1ConfigurationTransferCharacteristics>(configurationRecord->transferCharacteristics)) {
    case AV1ConfigurationTransferCharacteristics::BT_709_6:
    case AV1ConfigurationTransferCharacteristics::BT_470_6_M:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT709;
        break;
    case AV1ConfigurationTransferCharacteristics::Unspecified:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_UNKNOWN;
        break;
    case AV1ConfigurationTransferCharacteristics::BT_470_7_BG:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_GAMMA28;
        break;
    case AV1ConfigurationTransferCharacteristics::BT_601_7:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT601;
        break;
    case AV1ConfigurationTransferCharacteristics::SMPTE_ST_240:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_SMPTE240M;
        break;
    case AV1ConfigurationTransferCharacteristics::Linear:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_GAMMA10;
        break;
    case AV1ConfigurationTransferCharacteristics::Logrithmic:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_LOG100;
        break;
    case AV1ConfigurationTransferCharacteristics::Logrithmic_Sqrt:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_LOG316;
        break;
    case AV1ConfigurationTransferCharacteristics::IEC_61966_2_4:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_SRGB;
        break;
    case AV1ConfigurationTransferCharacteristics::BT_1361_0:
        break;
    case AV1ConfigurationTransferCharacteristics::IEC_61966_2_1:
        GST_WARNING("AV1ConfigurationTransferCharacteristics::IEC_61966_2_1 not supported");
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_UNKNOWN;
        break;
    case AV1ConfigurationTransferCharacteristics::BT_2020_10bit:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT2020_10;
        break;
    case AV1ConfigurationTransferCharacteristics::BT_2020_12bit:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_BT2020_12;
        break;
    case AV1ConfigurationTransferCharacteristics::SMPTE_ST_2084:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_SMPTE2084;
        break;
    case AV1ConfigurationTransferCharacteristics::SMPTE_ST_428_1:
        GST_WARNING("AV1ConfigurationTransferCharacteristics::SMPTE_ST_428_1 not supported");
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_UNKNOWN;
        break;
    case AV1ConfigurationTransferCharacteristics::BT_2100_HLG:
        GST_VIDEO_INFO_COLORIMETRY(&info).transfer = GST_VIDEO_TRANSFER_ARIB_STD_B67;
        break;
    };

    switch (static_cast<AV1ConfigurationMatrixCoefficients>(configurationRecord->matrixCoefficients)) {
    case AV1ConfigurationMatrixCoefficients::Identity:
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_RGB;
        break;
    case AV1ConfigurationMatrixCoefficients::BT_709_6:
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_BT709;
        break;
    case AV1ConfigurationMatrixCoefficients::Unspecified:
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_UNKNOWN;
        break;
    case AV1ConfigurationMatrixCoefficients::FCC:
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_FCC;
        break;
    case AV1ConfigurationMatrixCoefficients::BT_470_7_BG:
        break;
    case AV1ConfigurationMatrixCoefficients::BT_601_7:
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_BT601;
        break;
    case AV1ConfigurationMatrixCoefficients::SMPTE_ST_240:
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_SMPTE240M;
        break;
    case AV1ConfigurationMatrixCoefficients::YCgCo:
        break;
    case AV1ConfigurationMatrixCoefficients::BT_2020_Nonconstant_Luminance:
    case AV1ConfigurationMatrixCoefficients::BT_2020_Constant_Luminance:
        GST_VIDEO_INFO_COLORIMETRY(&info).matrix = GST_VIDEO_COLOR_MATRIX_BT2020;
        break;
    case AV1ConfigurationMatrixCoefficients::SMPTE_ST_2085:
        break;
    case AV1ConfigurationMatrixCoefficients::Chromacity_Nonconstant_Luminance:
        break;
    case AV1ConfigurationMatrixCoefficients::Chromacity_Constant_Luminance:
        break;
    case AV1ConfigurationMatrixCoefficients::BT_2100_ICC:
        break;
    };

    if (!gst_video_colorimetry_matches(&GST_VIDEO_INFO_COLORIMETRY(&info), GST_VIDEO_COLORIMETRY_SRGB))
        gst_caps_set_simple(outputCaps.get(), "chroma-format", G_TYPE_STRING, chromaFormat.characters(), nullptr);

    GRefPtr inputCaps = adoptGRef(gst_video_info_to_caps(&info));
    GST_DEBUG("Codec %s maps to input %" GST_PTR_FORMAT " and output %" GST_PTR_FORMAT, makeUTF8CString(codecString), inputCaps.get(), outputCaps.get());
    return { inputCaps, outputCaps };
}

std::pair<GRefPtr<GstCaps>, GRefPtr<GstCaps>> GStreamerCodecUtilities::capsFromCodecString(const String& codecString, const IntSize& size, std::optional<double> frameRate)
{
    ensureDebugCategoryInitialized();

    auto completeCaps = [&](GRefPtr<GstCaps>&& caps) -> GRefPtr<GstCaps> {
        if (!caps)
            return nullptr;

        if (frameRate) {
            int framerateNumerator, framerateDenominator;
            gst_util_double_to_fraction(*frameRate, &framerateNumerator, &framerateDenominator);
            gst_caps_set_simple(caps.get(), "framerate", GST_TYPE_FRACTION, framerateNumerator, framerateDenominator, nullptr);
        } else if (!gst_caps_is_any(caps.get()) && !gst_caps_is_empty(caps.get())) {
            auto structure = gst_caps_get_structure(caps.get(), 0);
            gst_structure_remove_field(structure, "framerate");
        }

        if (!size.isEmpty())
            gst_caps_set_simple(caps.get(), "width", G_TYPE_INT, size.width(), "height", G_TYPE_INT, size.height(), nullptr);
        else if (!gst_caps_is_any(caps.get()) && !gst_caps_is_empty(caps.get())) {
            auto structure = gst_caps_get_structure(caps.get(), 0);
            gst_structure_remove_fields(structure, "width", "height", nullptr);
        }
        return caps;
    };

    if (codecString.startsWith("vp8"_s) || codecString.startsWith("vp08"_s) || codecString.startsWith("vp9"_s) || codecString.startsWith("vp09"_s)) {
        auto [inputCaps, outputCaps] = vpxCapsFromCodecString(codecString);
        return { completeCaps(WTF::move(inputCaps)), completeCaps(WTF::move(outputCaps)) };
    }

    if (codecString.startsWith("av01"_s)) {
        auto [inputCaps, outputCaps] = av1CapsFromCodecString(codecString);
        return { completeCaps(WTF::move(inputCaps)), completeCaps(WTF::move(outputCaps)) };
    }

    if (codecString.startsWith("avc1"_s)) {
        auto [inputCaps, outputCaps] = h264CapsFromCodecString(codecString);
        return { completeCaps(WTF::move(inputCaps)), completeCaps(WTF::move(outputCaps)) };
    }

    if (codecString.startsWith("hvc1"_s) || codecString.startsWith("hev1"_s)) {
        auto [inputCaps, outputCaps] = h265CapsFromCodecString(codecString);
        return { completeCaps(WTF::move(inputCaps)), completeCaps(WTF::move(outputCaps)) };
    }

    return { nullptr, nullptr };
}

#undef GST_CAT_DEFAULT

} // namespace WebCore

#endif // USE(GSTREAMER)
