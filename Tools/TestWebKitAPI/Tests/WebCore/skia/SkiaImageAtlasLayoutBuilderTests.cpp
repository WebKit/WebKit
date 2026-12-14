/*
 * Copyright (C) 2026 Igalia S.L.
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
#include "Helpers/Test.h"
#include <WebCore/SkiaImageAtlasLayoutBuilder.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkSurface.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace TestWebKitAPI {

using namespace WebCore;

static sk_sp<SkImage> createRasterImage(int width, int height)
{
    return SkSurfaces::Raster(SkImageInfo::MakeN32Premul(width, height))->makeImageSnapshot();
}

// Five 512x512 images don't fit in the area-based atlas size, so the builder falls back to
// its largest atlas. That must not exceed the maximum texture size it was given.
TEST(SkiaImageAtlasLayoutBuilder, AtlasesFitInMaxTextureSize)
{
    constexpr int maxTextureSize = 2048;
    constexpr size_t imageCount = 5;

    SkiaImageAtlasLayoutBuilder builder(maxTextureSize);
    for (size_t i = 0; i < imageCount; ++i)
        builder.collectRasterImage(createRasterImage(512, 512));
    EXPECT_EQ(builder.imageCount(), imageCount);

    auto layouts = builder.finalize();
    EXPECT_FALSE(layouts.isEmpty());

    size_t packedCount = 0;
    for (const auto& layout : layouts) {
        EXPECT_LE(layout->atlasSize().width(), maxTextureSize);
        EXPECT_LE(layout->atlasSize().height(), maxTextureSize);
        packedCount += layout->entries().size();
    }
    EXPECT_EQ(packedCount, imageCount);
}

} // namespace TestWebKitAPI
