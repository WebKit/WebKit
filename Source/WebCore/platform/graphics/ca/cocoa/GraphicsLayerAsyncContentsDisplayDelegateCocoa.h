/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "GraphicsLayerContentsDisplayDelegate.h"
#include <wtf/RefPtr.h>
#include <wtf/RetainPtr.h>

OBJC_CLASS CALayer;

namespace WebCore {

class GraphicsLayerCA;
class NativeImage;

class GraphicsLayerAsyncContentsDisplayDelegateCocoa : public GraphicsLayerAsyncContentsDisplayDelegate {
public:
    GraphicsLayerAsyncContentsDisplayDelegateCocoa(GraphicsLayerCA&);
    bool tryCopyToLayer(ImageBuffer&, bool opaque, PlaceholderFrameIdentifier, const std::optional<IntRect>&) final;
    void display(PlatformCALayer&) final { }

    void updateGraphicsLayerCA(GraphicsLayerCA&);

private:
    bool isGraphicsLayerAsyncContentsDisplayDelegateCocoa() const final { return true; }

    const RetainPtr<CALayer> m_layer;
    RefPtr<NativeImage> m_image;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::GraphicsLayerAsyncContentsDisplayDelegateCocoa)
    static bool isType(const WebCore::GraphicsLayerAsyncContentsDisplayDelegate& delegate) { return delegate.isGraphicsLayerAsyncContentsDisplayDelegateCocoa(); }
SPECIALIZE_TYPE_TRAITS_END()
