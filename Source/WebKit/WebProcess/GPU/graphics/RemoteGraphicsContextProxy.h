/*
 * Copyright (C) 2021-2024 Apple Inc. All rights reserved.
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

#pragma once

#if ENABLE(GPU_PROCESS)

#include "RemoteDisplayListIdentifier.h"
#include "RemoteFreeformGradientIdentifier.h"
#include "RemoteGradientIdentifier.h"
#include "RemoteGraphicsContextIdentifier.h"
#include "RemoteMeshGradientIdentifier.h"
#include "RemotePathImplIdentifier.h"
#include <WebCore/DisplayListRecorder.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeWeakPtr.h>

namespace IPC {
class Connection;
class Signal;
class Semaphore;
class StreamClientConnection;
}

namespace WebKit {

class RemoteRenderingBackendProxy;
class RemoteImageBufferProxy;
class SharedVideoFrameWriter;

class RemoteGraphicsContextProxy : public WebCore::DisplayList::Recorder {
    WTF_MAKE_TZONE_ALLOCATED(RemoteGraphicsContextProxy);
public:
    RemoteGraphicsContextProxy(const WebCore::FloatRect& initialClip, const WebCore::AffineTransform&, const WebCore::ColorSpace&, WebCore::RenderingMode, RemoteRenderingBackendProxy&);
    RemoteGraphicsContextProxy(const WebCore::FloatRect& initialClip, const WebCore::AffineTransform&, const WebCore::ColorSpace&, WebCore::ContentsFormat, WebCore::RenderingMode, RemoteGraphicsContextIdentifier, RemoteRenderingBackendProxy&);
    ~RemoteGraphicsContextProxy();
    RemoteGraphicsContextIdentifier identifier() const { return m_identifier; }

    // Called when rendering backend connection is lost.
    void disconnect();

    // Called when rendering backend gets discarded but reference to the owning image buffer is still referenced.
    void abandon();
    using GraphicsContext::drawDisplayList;
    void drawDisplayList(const WebCore::DisplayList::DisplayList&, WebCore::ControlFactory&) final;

    void setClient(ThreadSafeWeakPtr<RemoteImageBufferProxy>&& client) { m_client = WTF::move(client); }
    // Returns false if there has not been any potential draws since last call.
    // Returns true if there has been potential draws since last call.
    bool consumeHasDrawn();

    // Single-line and single-arc strokes are coalesced into a batch message that is written
    // into the IPC stream lazily, so the buffered strokes sit *in front of* the
    // stream. They must be sent into the stream before any other command is
    // written to it (otherwise they would be reordered behind it) and before
    // any path that observes the buffer's pixels. Drawing commands call this
    // alongside appendStateChangeItemIfNecessary(); senders that do not go
    // through that path (transforms, line-style setters, clips, save/restore,
    // read-backs) call it explicitly.
    void sendPendingDrawsIfNecessary()
    {
        if (!m_pendingLineStrokes.isEmpty() || !m_pendingArcStrokes.isEmpty()) [[unlikely]]
            sendPendingDraws();
    }

protected:
    RemoteGraphicsContextProxy(const WebCore::GraphicsContextState&, const WebCore::FloatRect& initialClip, const WebCore::AffineTransform&, const WebCore::ColorSpace&, DrawGlyphsMode, std::optional<WebCore::ContentsFormat>, WebCore::RenderingMode, RemoteGraphicsContextIdentifier, RemoteRenderingBackendProxy&);

    template<typename T> void send(T&& message);

    // The GPU process context may start at another CTM than this one. SetCTM is absolute, so it is sent relative
    // to the CTM of the GPU process context. The other transforms are relative, and are sent the same either way.
    void setCTMToRemote(const WebCore::AffineTransform& ctmToRemote) { m_ctmToRemote = ctmToRemote; }

private:
    RefPtr<IPC::StreamClientConnection> connection();
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    RefPtr<IPC::Connection> gpuProcessIPCConnection();
#endif
    void didBecomeUnresponsive() const;

    bool knownToHaveFloatBasedBacking() const final;

    WebCore::RenderingMode renderingMode() const final;
    std::optional<WebCore::RenderingMethod> renderingMethod() const final { return std::nullopt; }

    void save(WebCore::GraphicsContextState::Purpose) final;
    bool restore(WebCore::GraphicsContextState::Purpose) final;
    void saveTransform() final;
    bool restoreTransform() final;
    void translate(float x, float y) final;
    void rotate(float angle) final;
    void scale(const WebCore::FloatSize&) final;
    void setCTM(const WebCore::AffineTransform&) final;
    void concatCTM(const WebCore::AffineTransform&) final;
    void setLineCap(WebCore::LineCap) final;
    void setLineDash(const WebCore::DashArray&, float dashOffset) final;
    void setLineJoin(WebCore::LineJoin) final;
    void setMiterLimit(float) final;
    void clip(const WebCore::FloatRect&) final;
    void clipRoundedRect(const WebCore::FloatRoundedRect&) final;
    void clipOut(const WebCore::FloatRect&) final;
    void clipOut(const WebCore::Path&) final;
    void clipOutRoundedRect(const WebCore::FloatRoundedRect&) final;
    void clipPath(const WebCore::Path&, WebCore::WindRule) final;
    void clipTransformedPath(const WebCore::AffineTransform&, const WebCore::Path&, WebCore::WindRule) final;
    void clipToNativeImage(const WebCore::NativeImage&, const WebCore::FloatRect& destinationRect) final;
    void resetClip() final;
    void beginTransparencyLayer(float) final;
    void beginTransparencyLayer(WebCore::CompositeOperator, WebCore::BlendMode) final;
    void endTransparencyLayer() final;
    void drawFilteredImageBuffer(WebCore::ImageBuffer*, const WebCore::FloatRect&, WebCore::Filter&, WebCore::FilterResults&) final;
    void drawImageBuffer(WebCore::ImageBuffer&, const WebCore::FloatRect& destRect, const WebCore::FloatRect& srcRect, WebCore::RasterDrawingOptions) final;
    void drawNativeImage(const WebCore::NativeImage&, const WebCore::FloatRect& destRect, const WebCore::FloatRect& srcRect, WebCore::RasterDrawingOptions) final;
    void drawSystemImage(WebCore::SystemImage&, const WebCore::FloatRect&) final;
    void drawRect(const WebCore::FloatRect&, float) final;
    void drawLine(const WebCore::FloatPoint& point1, const WebCore::FloatPoint& point2) final;
    void drawLinesForText(const WebCore::FloatPoint&, float thickness, std::span<const WebCore::FloatSegment>, bool isPrinting, bool doubleLines, WebCore::StrokeStyle) final;
    void drawDotsForDocumentMarker(const WebCore::FloatRect&, WebCore::DocumentMarkerLineStyle) final;
    void drawFreeformGradient(WebCore::FreeformGradient&, const WebCore::FloatRect& destination) final;
    void drawMeshGradient(WebCore::MeshGradient&, const WebCore::FloatRect& destination) final;
    void drawEllipse(const WebCore::FloatRect&) final;
    void drawPath(const WebCore::Path&) final;
    void drawFocusRing(const WebCore::Path&, float outlineWidth, const WebCore::Color&, float zoomFactor) final;
    void drawFocusRing(const Vector<WebCore::FloatRect>&, float outlineWidth, const WebCore::Color&, float zoomFactor) final;
    void drawPattern(const WebCore::NativeImage&, const WebCore::FloatRect& destRect, const WebCore::FloatRect& tileRect, const WebCore::AffineTransform&, const WebCore::FloatPoint& phase, const WebCore::FloatSize& spacing, WebCore::RasterDrawingOptions = { }) final;
    void drawPattern(WebCore::ImageBuffer&, const WebCore::FloatRect& destRect, const WebCore::FloatRect& tileRect, const WebCore::AffineTransform&, const WebCore::FloatPoint& phase, const WebCore::FloatSize& spacing, WebCore::RasterDrawingOptions = { }) final;
    void fillPath(const WebCore::Path&) final;
    void fillRect(const WebCore::FloatRect&, RequiresClipToRect) final;
    void fillRect(const WebCore::FloatRect&, const WebCore::Color&) final;
    void fillRect(const WebCore::FloatRect&, const WebCore::Gradient&) final;
    void fillRect(const WebCore::FloatRect&, const WebCore::Gradient&, const WebCore::AffineTransform&, RequiresClipToRect) final;
    void fillRect(const WebCore::FloatRect&, const WebCore::Color&, WebCore::CompositeOperator, WebCore::BlendMode) final;
    void fillRoundedRect(const WebCore::FloatRoundedRect&, const WebCore::Color&, WebCore::BlendMode) final;
    void fillRectWithRoundedHole(const WebCore::FloatRect&, const WebCore::FloatRoundedRect&, const WebCore::Color&) final;
    void fillEllipse(const WebCore::FloatRect&) final;
#if ENABLE(VIDEO)
    void drawVideoFrame(const WebCore::VideoFrame&, const WebCore::FloatRect& distination, WebCore::ShouldDiscardAlpha, WebCore::RasterDrawingOptions) final;
#endif
    void strokePath(const WebCore::Path&) final;
    void strokeRect(const WebCore::FloatRect&, float) final;
    void strokeEllipse(const WebCore::FloatRect&) final;
    void clearRect(const WebCore::FloatRect&) final;
    void drawControlPart(WebCore::ControlPart&, const WebCore::FloatRoundedRect& borderRect, float deviceScaleFactor, const WebCore::ControlStyle&) final;
    void drawGlyphs(const WebCore::Font&, std::span<const WebCore::GlyphBufferGlyph>, std::span<const WebCore::GlyphBufferAdvance>, const WebCore::FloatPoint& localAnchor, WebCore::FontSmoothingMode) final;
    void drawGlyphsImmediate(const WebCore::FontBase&, std::span<const WebCore::GlyphBufferGlyph>, std::span<const WebCore::GlyphBufferAdvance>, const WebCore::FloatPoint& localAnchor, WebCore::FontSmoothingMode) final;

    void applyDeviceScaleFactor(float) final;

    void beginPage(const WebCore::FloatRect&) final;
    void endPage() final;
    void setURLForRect(const URL&, const WebCore::FloatRect&) final;

    enum class ResourceUseResult : uint8_t {
        Recorded,
        Fallback,
        Abandoned,
    };
    [[nodiscard]] ResourceUseResult recordResourceUse(WebCore::ImageBuffer&);
    std::optional<RemotePathImplIdentifier> recordResourceUse(const WebCore::PathImpl&);
    [[nodiscard]] ResourceUseResult recordResourceUse(const WebCore::SourceImage&);
    bool recordResourceUse(WebCore::FontBase&);
    std::optional<RemoteGradientIdentifier> recordResourceUse(const WebCore::Gradient&);
    std::optional<RemoteFreeformGradientIdentifier> recordResourceUse(WebCore::FreeformGradient&);
    std::optional<RemoteMeshGradientIdentifier> recordResourceUse(WebCore::MeshGradient&);
    bool recordResourceUse(WebCore::Filter&);
    std::optional<RemoteDisplayListIdentifier> recordResourceUse(const WebCore::DisplayList::DisplayList&);

    // Synchronizes draw state.
protected:
    void appendStateChangeItemIfNecessary() final;

    [[nodiscard]] bool recordResourceUse(const WebCore::NativeImage&);

private:
    struct InlineStrokeData {
        WebCore::PackedColor::RGBA color;
        float thickness;
    };
    // If the only pending state changes are stroke color/thickness and the
    // stroke brush is a packed color, marks those changes applied and returns
    // the current stroke color/thickness to stamp on a buffered line. Otherwise
    // returns std::nullopt and the caller must flush pending draws and emit
    // state through appendStateChangeItemIfNecessary().
    std::optional<InlineStrokeData> inlineStrokeStateIfBatchable();

    void bufferLine(const WebCore::PathDataLine&, const InlineStrokeData&);
    void bufferArc(const WebCore::PathArc&, const InlineStrokeData&);
    void sendPendingDraws();

    static constexpr size_t maxPendingLineStrokes = 64;
    Vector<WebCore::PathDataLineColorThickness> m_pendingLineStrokes;
    // At most one of m_pendingLineStrokes and m_pendingArcStrokes is non-empty:
    // buffering one kind sends the other first, so draw order is preserved.
    static constexpr size_t maxPendingArcStrokes = 64;
    Vector<WebCore::PathArcColorThickness> m_pendingArcStrokes;

    RefPtr<WebCore::ImageBuffer> createImageBuffer(const WebCore::FloatSize&, float resolutionScale, const WebCore::ColorSpace&, std::optional<WebCore::RenderingMode>, std::optional<WebCore::RenderingMethod>, WebCore::ImageBufferFormat) const final;
    RefPtr<WebCore::ImageBuffer> createAlignedImageBuffer(const WebCore::FloatSize&, const WebCore::ColorSpace&, std::optional<WebCore::RenderingMethod>) const final;
    RefPtr<WebCore::ImageBuffer> createAlignedImageBuffer(const WebCore::FloatRect&, const WebCore::ColorSpace&, std::optional<WebCore::RenderingMethod>) const final;

#if HAVE(SUPPORT_HDR_DISPLAY)
    void setMaxEDRHeadroom(std::optional<float> headroom) final { m_maxEDRHeadroom = headroom; }
    float maxPaintedEDRHeadroom() const final { return m_maxPaintedEDRHeadroom; }
    float maxRequestedEDRHeadroom() const final { return m_maxRequestedEDRHeadroom; }
    void clearMaxEDRHeadrooms() final { m_maxPaintedEDRHeadroom = 1; m_maxRequestedEDRHeadroom = 1; }
#endif

    const WebCore::RenderingMode m_renderingMode;
    const RemoteGraphicsContextIdentifier m_identifier;
    RefPtr<IPC::StreamClientConnection> m_connection;
    WeakPtr<RemoteRenderingBackendProxy> m_renderingBackend;
    std::optional<WebCore::ContentsFormat> m_contentsFormat;
    WebCore::AffineTransform m_ctmToRemote;
    ThreadSafeWeakPtr<RemoteImageBufferProxy> m_client;
#if PLATFORM(COCOA) && ENABLE(VIDEO)
    Lock m_sharedVideoFrameWriterLock;
    std::unique_ptr<SharedVideoFrameWriter> m_sharedVideoFrameWriter WTF_GUARDED_BY_LOCK(m_sharedVideoFrameWriterLock);
#endif
#if HAVE(SUPPORT_HDR_DISPLAY)
    std::optional<float> m_maxEDRHeadroom;
    float m_maxPaintedEDRHeadroom { 1 };
    float m_maxRequestedEDRHeadroom { 1 };
#endif
    // Flag for pending draws. Start with true because we do not know what commands have been scheduled to the context.
    bool m_hasDrawn { true };
};

inline bool RemoteGraphicsContextProxy::consumeHasDrawn()
{
    sendPendingDrawsIfNecessary();
    return std::exchange(m_hasDrawn, false);
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
