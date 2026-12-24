/*
 * Copyright (C) 2007, 2009, 2010 Apple Inc. All rights reserved.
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

#if ENABLE(VIDEO)

#include <WebCore/RenderMedia.h>

namespace WebCore {

class HTMLVideoElement;

class RenderVideo final : public RenderMedia {
    WTF_MAKE_TZONE_ALLOCATED(RenderVideo);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderVideo);
public:
    RenderVideo(HTMLVideoElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderVideo();

    NODELETE WEBCORE_EXPORT HTMLVideoElement& videoElement() const;

    IntRect videoBox() const;
    WEBCORE_EXPORT IntRect videoBoxInMainFrameView() const;
    LayoutRect croppedVideoBoxForCompositing() const;
    LayoutRect inlineVideoBox() const;

    // True once a fullscreen-to-Picture-in-Picture transition has settled, at which point
    // object-view-box cropping is bypassed in favor of showing the full natural video (see
    // videoBox()). Shared by RenderLayerBacking::updateContentsRects() so the compositing
    // contents/clip rects agree with videoBox()/croppedVideoBoxForCompositing() on when the
    // bypass is active.
    bool isBypassingObjectViewBoxForPictureInPicture() const;

    NODELETE static IntSize defaultSize();

    bool supportsAcceleratedRendering() const;
    void acceleratedRenderingStateChanged();

    bool requiresImmediateCompositing() const;

    bool shouldDisplayVideo() const;
    bool failedToLoadPosterImage() const;

    // Synchronous, since the element tells the player about the new video box right after.
    void videoElementChanged();

    bool hasVideoMetadata() const;
    bool hasPosterFrameSize() const;
    bool hasDefaultObjectSize() const;

private:
    void willBeDestroyed() override;
    void mediaElement() const = delete;

    NaturalDimensions zoomedNaturalDimensions() const final;
    bool shouldBeSizedByNaturalDimensions() const final;

    void intrinsicSizeChanged() final;
    LayoutSize calculateIntrinsicSizeInternal();
    LayoutSize calculateIntrinsicSize();
    bool updateIntrinsicSize();

    std::optional<LayoutRect> objectFitContentsRectForFullscreenCompositing(const LayoutRect&) const;
    LayoutSize posterAwareIntrinsicSize() const;

    void imageChanged(const Style::Image&, const IntRect*) override final;

    ASCIILiteral renderName() const final { return "RenderVideo"_s; }

    bool requiresLayer() const final { return true; }

    void paintReplaced(PaintInfo&, const LayoutPoint&) const final;

    void layout() final;

    void visibleInViewportStateChanged() final;

    LayoutUnit computeReplacedLogicalWidth(IsComputingIntrinsicSize  = IsComputingIntrinsicSize::No) const final;
    LayoutUnit minimumReplacedHeight() const final;

    bool updatePlayer();

    bool foregroundIsKnownToBeOpaqueInRect(const LayoutRect& localRect, unsigned maxDepthToTest) const final;
    void invalidateLineLayout();

    RefPtr<ShareableBitmap> createShareableBitmap(const CreateShareableBitmapFromImageOptions& = { }) const final;
    Ref<NativePromise<Ref<ShareableBitmap>, void>> createShareableBitmapAsync(const CreateShareableBitmapFromImageOptions& = { }) const final;

    LayoutSize m_cachedImageSize;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderVideo, isRenderVideo())

#endif // ENABLE(VIDEO)
