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
#include <WebCore/ModelContext.h>

#if ENABLE(MODEL_CONTEXT)
#include "ArgumentCoders.h"
#include "Decoder.h"
#include "Encoder.h"
#include "GeneratedSerializers.h"
#endif

namespace TestWebKitAPI {

#if ENABLE(MODEL_CONTEXT)
TEST(ModelRenderingStrategy, IPCRoundTrip)
{
    for (auto strategy : { WebCore::ModelRenderingStrategy::Composited, WebCore::ModelRenderingStrategy::Hosted }) {
        IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
        encoder << strategy;

        auto decoder = IPC::Decoder::create(encoder.span(), { });
        ASSERT_TRUE(decoder);

        auto decoded = decoder->decode<WebCore::ModelRenderingStrategy>();
        ASSERT_TRUE(decoded.has_value());
        EXPECT_EQ(*decoded, strategy);
    }
}

TEST(ModelRenderingStrategy, IPCRejectsOutOfRangeValues)
{
    // The strategy has two cases, so the first value past the last case must not decode.
    IPC::Encoder encoder(IPC::MessageName::IPCTester_EmptyMessage, 0);
    encoder << static_cast<uint8_t>(2);

    auto decoder = IPC::Decoder::create(encoder.span(), { });
    ASSERT_TRUE(decoder);
    EXPECT_FALSE(decoder->decode<WebCore::ModelRenderingStrategy>().has_value());
}
#endif // ENABLE(MODEL_CONTEXT)

} // namespace TestWebKitAPI
