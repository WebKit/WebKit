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

#if ENABLE(MODEL_CONTEXT)

#import "Helpers/Test.h"
#import "Helpers/WebCoreTestUtilities.h"
#import <WebCore/ModelContext.h>

namespace TestWebKitAPI {

TEST(ModelContext, CarriesRenderingStrategy)
{
    auto modelLayerIdentifier = WebCore::PlatformLayerIdentifier::generate();
    WebCore::LayerHostingContextIdentifier layerHostingContextIdentifier(7);
    Ref modelContext = WebCore::ModelContext::create(modelLayerIdentifier, layerHostingContextIdentifier, { 100, 50 }, { 10, 20 }, WebCore::ModelContextDisablePortal::No, WebCore::Color { WebCore::Color::red }, WebCore::ModelRenderingStrategy::Hosted);

    EXPECT_EQ(modelContext->modelLayerIdentifier(), modelLayerIdentifier);
    EXPECT_EQ(modelContext->modelContentsLayerHostingContextIdentifier(), layerHostingContextIdentifier);
    EXPECT_TRUE(modelContext->modelLayoutSize() == WebCore::LayoutSize(100, 50));
    EXPECT_TRUE(modelContext->modelLayoutOrigin() == WebCore::LayoutPoint(10, 20));
    EXPECT_EQ(modelContext->disablePortal(), WebCore::ModelContextDisablePortal::No);
    EXPECT_TRUE(modelContext->backgroundColor() == std::optional { WebCore::Color { WebCore::Color::red } });
    EXPECT_EQ(modelContext->renderingStrategy(), WebCore::ModelRenderingStrategy::Hosted);

    Ref compositedModelContext = WebCore::ModelContext::create(modelLayerIdentifier, layerHostingContextIdentifier, { 100, 50 }, { 10, 20 }, WebCore::ModelContextDisablePortal::Yes, std::nullopt, WebCore::ModelRenderingStrategy::Composited);
    EXPECT_EQ(compositedModelContext->disablePortal(), WebCore::ModelContextDisablePortal::Yes);
    EXPECT_EQ(compositedModelContext->renderingStrategy(), WebCore::ModelRenderingStrategy::Composited);
}

} // namespace TestWebKitAPI

#endif // ENABLE(MODEL_CONTEXT)
