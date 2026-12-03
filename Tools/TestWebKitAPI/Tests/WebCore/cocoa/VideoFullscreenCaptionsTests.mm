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
#include <QuartzCore/QuartzCore.h>
#include <WebCore/FloatSize.h>
#include <WebCore/VideoFullscreenCaptions.h>
#include <wtf/RetainPtr.h>

namespace TestWebKitAPI {

class TestVideoFullscreenCaptions final : public WebCore::VideoFullscreenCaptions {
public:
    explicit TestVideoFullscreenCaptions(bool laidOutExternally)
        : m_laidOutExternally(laidOutExternally)
    {
    }

private:
    bool captionsLayerIsLaidOutExternally() const final { return m_laidOutExternally; }

    bool m_laidOutExternally;
};

static constexpr WebCore::FloatSize playerCaptionsSize { 2417, 1360 };
static constexpr CGRect videoLayerFrame { { 0, 0 }, { 1155, 650 } };

static RetainPtr<CALayer> setUpCaptionsLayer(WebCore::VideoFullscreenCaptions& captions)
{
    RetainPtr parentLayer = adoptNS([[CALayer alloc] init]);
    captions.setupCaptionsLayer(parentLayer.get(), playerCaptionsSize);
    return captions.captionsLayer();
}

TEST(VideoFullscreenCaptions, SetCaptionsFrameResizesLayerLaidOutByWebKit)
{
    TestVideoFullscreenCaptions captions { false };
    RetainPtr captionsLayer = setUpCaptionsLayer(captions);

    captions.setCaptionsFrame(videoLayerFrame);

    EXPECT_EQ([captionsLayer bounds].size.width, videoLayerFrame.size.width);
    EXPECT_EQ([captionsLayer bounds].size.height, videoLayerFrame.size.height);
}

TEST(VideoFullscreenCaptions, SetCaptionsFrameLeavesExternallyLaidOutLayerAlone)
{
    TestVideoFullscreenCaptions captions { true };
    RetainPtr captionsLayer = setUpCaptionsLayer(captions);

    captions.setCaptionsFrame(videoLayerFrame);

    EXPECT_EQ([captionsLayer bounds].size.width, playerCaptionsSize.width());
    EXPECT_EQ([captionsLayer bounds].size.height, playerCaptionsSize.height());
}

} // namespace TestWebKitAPI
