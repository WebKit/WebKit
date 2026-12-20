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

#include "config.h"

#include <WebCore/ColorSpace.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/NativeImage.h>
#include <WebCore/NowPlayingInfo.h>
#include <WebCore/NowPlayingManager.h>

namespace TestWebKitAPI {

static void testEmptyArtwork(const WebCore::NowPlayingInfoArtwork& artwork)
{
    EXPECT_TRUE(artwork.src.isEmpty());
    EXPECT_TRUE(artwork.mimeType.isEmpty());
    EXPECT_EQ(nullptr, artwork.image.get());
}

TEST(NowPlayingInfoArtwork, DefaultConstruction)
{
    WebCore::NowPlayingInfoArtwork test;

    testEmptyArtwork(test);
}

TEST(NowPlayingInfoArtwork, ValueConstruction)
{
    WebCore::NowPlayingInfoArtwork test { "http://artwork.com/how_so_pretty.jpeg"_s, "image/jpeg"_s, nullptr };

    EXPECT_EQ("http://artwork.com/how_so_pretty.jpeg"_s, test.src);
    EXPECT_EQ("image/jpeg"_s, test.mimeType);
}

TEST(NowPlayingInfoArtwork, OperatorEqual)
{
    WebCore::NowPlayingInfoArtwork test1 { "http://artwork.com/how_so_pretty.jpeg"_s, "image/jpeg"_s, nullptr };
    WebCore::NowPlayingInfoArtwork test2 { "http://artwork.com/how_so_pretty.jpeg"_s, "image/jpeg"_s, nullptr };

    EXPECT_TRUE(test1 == test2);
    EXPECT_FALSE(test1 != test2);
}

TEST(NowPlayingInfoArtwork, OperatorDifferent)
{
    WebCore::NowPlayingInfoArtwork test1 { "http://artwork.com/how_so_pretty.jpeg"_s, "image/jpeg"_s, nullptr };
    WebCore::NowPlayingInfoArtwork test2 { "http://artwork.com/how_so_visually_challenging.png"_s, "image/png"_s, nullptr };

    EXPECT_FALSE(test1 == test2);
    EXPECT_TRUE(test1 != test2);
}

TEST(NowPlayingManager, ClearReleasesArtworkAndResendsOnNextSet)
{
    class TestNowPlayingManager final : public WebCore::NowPlayingManager {
    public:
        unsigned setCount { 0 };
        unsigned clearCount { 0 };
        std::optional<WebCore::NowPlayingInfo> lastSentInfo;

    private:
        void clearNowPlayingInfoPrivate(std::optional<WebCore::PageIdentifier>) final
        {
            ++clearCount;
            lastSentInfo = std::nullopt;
        }

        void setNowPlayingInfoPrivate(const WebCore::NowPlayingInfo& info, bool, std::optional<WebCore::PageIdentifier>) final
        {
            ++setCount;
            lastSentInfo = info;
        }
    };

    auto imageBuffer = WebCore::ImageBuffer::create({ 16, 16 }, WebCore::RenderingMode::Unaccelerated, WebCore::RenderingPurpose::Unspecified, 1, WebCore::ColorSpace::SRGB(), WebCore::PixelFormat::BGRA8);
    ASSERT_NE(imageBuffer, nullptr);
    auto artworkImage = imageBuffer->copyNativeImage();
    ASSERT_NE(artworkImage, nullptr);

    WebCore::NowPlayingInfo info;
    info.metadata.title = "Track"_s;
    info.metadata.artwork = WebCore::NowPlayingInfoArtwork { "https://example.com/art.png"_s, "image/png"_s, artworkImage };

    TestNowPlayingManager manager;
    EXPECT_TRUE(manager.setNowPlayingInfo(info));
    EXPECT_EQ(manager.setCount, 1u);
    ASSERT_TRUE(manager.lastSentInfo && manager.lastSentInfo->metadata.artwork);
    EXPECT_EQ(manager.lastSentInfo->metadata.artwork->image.get(), artworkImage.get());

    // Subsequent update with the same artwork src strips the image on the wire.
    WebCore::NowPlayingInfo updatedInfo = info;
    updatedInfo.currentTime = 1.0;
    EXPECT_TRUE(manager.setNowPlayingInfo(updatedInfo));
    EXPECT_EQ(manager.setCount, 2u);
    ASSERT_TRUE(manager.lastSentInfo && manager.lastSentInfo->metadata.artwork);
    EXPECT_EQ(manager.lastSentInfo->metadata.artwork->image.get(), nullptr);

    // Clearing must release both m_nowPlayingInfo and m_nowPlayingInfoArtwork.
    manager.clearNowPlayingInfoForPage(std::nullopt);
    EXPECT_EQ(manager.clearCount, 1u);
    info.metadata.artwork->image = nullptr;
    updatedInfo.metadata.artwork->image = nullptr;
    EXPECT_TRUE(artworkImage->hasOneRef());

    // Re-setting identical NowPlayingInfo with the same artwork src must not be skipped
    // and must resend the artwork image since the receiver dropped its cached candidate.
    info.metadata.artwork->image = artworkImage;
    EXPECT_TRUE(manager.setNowPlayingInfo(info));
    EXPECT_EQ(manager.setCount, 3u);
    ASSERT_TRUE(manager.lastSentInfo && manager.lastSentInfo->metadata.artwork);
    EXPECT_EQ(manager.lastSentInfo->metadata.artwork->image.get(), artworkImage.get());

    // Local cache-only clear (used when GPUProcess withdraws a candidate) must release artwork and
    // force a full resend without bouncing a clear back to the receiver.
    manager.clearCachedNowPlayingInfo();
    EXPECT_EQ(manager.clearCount, 1u);
    info.metadata.artwork->image = nullptr;
    manager.lastSentInfo = std::nullopt;
    EXPECT_TRUE(artworkImage->hasOneRef());

    info.metadata.artwork->image = artworkImage;
    EXPECT_TRUE(manager.setNowPlayingInfo(info));
    EXPECT_EQ(manager.setCount, 4u);
    ASSERT_TRUE(manager.lastSentInfo && manager.lastSentInfo->metadata.artwork);
    EXPECT_EQ(manager.lastSentInfo->metadata.artwork->image.get(), artworkImage.get());
}

}
