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

#include "config.h"

#include "Helpers/Test.h"
#include <WebCore/CanvasNoiseInjection.h>
#include <WebCore/PixelBuffer.h>
#include <wtf/Vector.h>

namespace TestWebKitAPI {

using namespace WebCore;

class VectorPixelBuffer final : public PixelBuffer {
public:
    static Ref<VectorPixelBuffer> create(const IntSize& size, std::span<const uint8_t, 4> rgba)
    {
        Vector<uint8_t> storage(size.area() * 4, [&](size_t index) {
            return rgba[index % 4];
        });
        return adoptRef(*new VectorPixelBuffer(size, WTF::move(storage)));
    }

    Type type() const final { return Type::Other; }
    RefPtr<PixelBuffer> createScratchPixelBuffer(const IntSize&) const final { return nullptr; }

private:
    VectorPixelBuffer(const IntSize& size, Vector<uint8_t>&& storage)
        : PixelBuffer({ AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, ColorSpace::SRGB() }, size, storage.mutableSpan())
        , m_storage(WTF::move(storage))
    {
    }

    Vector<uint8_t> m_storage;
};

static constexpr std::array<uint8_t, 4> opaqueColor { 100, 150, 200, 255 };

TEST(CanvasNoiseInjection, SaltZeroDoesNotReportModification)
{
    auto pixelBuffer = VectorPixelBuffer::create({ 3, 3 }, opaqueColor);
    auto original = Vector<uint8_t> { pixelBuffer->bytes() };

    CanvasNoiseInjection noiseInjection;
    bool wasModified = noiseInjection.postProcessPixelBufferResults(pixelBuffer.get(), 0);

    EXPECT_TRUE(std::ranges::equal(original.span(), pixelBuffer->bytes()));
    EXPECT_FALSE(wasModified);
}

TEST(CanvasNoiseInjection, UnchangedBufferDoesNotReportModification)
{
    CanvasNoiseInjection noiseInjection;
    unsigned unchangedCount = 0;
    unsigned changedCount = 0;

    for (NoiseInjectionHashSalt salt = 1; salt <= 256; ++salt) {
        auto pixelBuffer = VectorPixelBuffer::create({ 3, 3 }, opaqueColor);
        auto original = Vector<uint8_t> { pixelBuffer->bytes() };

        bool wasModified = noiseInjection.postProcessPixelBufferResults(pixelBuffer.get(), salt);
        bool bytesChanged = !std::ranges::equal(original.span(), pixelBuffer->bytes());

        EXPECT_EQ(bytesChanged, wasModified) << "salt " << salt;

        if (bytesChanged)
            ++changedCount;
        else
            ++unchangedCount;
    }

    EXPECT_GT(unchangedCount, 0u);
    EXPECT_GT(changedCount, 0u);
}

} // namespace TestWebKitAPI
