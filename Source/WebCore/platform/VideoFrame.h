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

#include <wtf/Platform.h>
#if ENABLE(VIDEO)

#include <JavaScriptCore/TypedArrays.h>
#include <WebCore/ColorSpace.h>
#include <WebCore/FloatSize.h>
#include <WebCore/ImageOrientation.h>
#include <WebCore/IntSize.h>
#include <WebCore/PlaneLayout.h>
#include <WebCore/PlatformVideoColorSpace.h>
#include <WebCore/VideoPixelFormat.h>
#include <wtf/CompletionHandler.h>
#include <wtf/MediaTime.h>
#include <wtf/ThreadSafeRefCounted.h>

#if PLATFORM(COCOA)
typedef struct CF_BRIDGED_TYPE(id) __CVBuffer *CVPixelBufferRef;
typedef struct CGAffineTransform CGAffineTransform;
#endif

namespace WebCore {

class FloatRect;
class GraphicsContext;
class NativeImage;
class PixelBuffer;
class ProcessIdentity;
#if USE(AVFOUNDATION) && PLATFORM(COCOA)
class VideoFrameCV;
#endif

struct ImageOrientation;
struct PlatformVideoColorSpace;

struct ComputedPlaneLayout {
    size_t destinationOffset { 0 };
    size_t destinationStride { 0 };
    size_t sourceTop { 0 };
    size_t sourceHeight { 0 };
    size_t sourceLeftBytes { 0 };
    size_t sourceWidthBytes { 0 };
};

enum class VideoFrameRotation : uint16_t {
    None = 0,
    UpsideDown = 180,
    Right = 90,
    Left = 270,
};

inline bool is90DegreeRotation(VideoFrameRotation rotation)
{
    return rotation == VideoFrameRotation::Left || rotation == VideoFrameRotation::Right;
}

// A class representing a video frame from a decoder, capture source, or similar.
class VideoFrame : public ThreadSafeRefCounted<VideoFrame> {
public:
    virtual ~VideoFrame() = default;

    using Rotation = VideoFrameRotation;

    struct Init {
        MediaTime presentationTime;
        Rotation rotation { Rotation::None };
        bool isMirrored { false };
        PlatformVideoColorSpace colorSpace;
    };

    static RefPtr<VideoFrame> fromNativeImage(NativeImage&);
    static RefPtr<VideoFrame> createFromPixelBuffer(Ref<PixelBuffer>&&, Init&&);
    static RefPtr<VideoFrame> createNV12(std::span<const uint8_t>, size_t width, size_t height, const ComputedPlaneLayout&, const ComputedPlaneLayout&, Init&&);
    static RefPtr<VideoFrame> createRGBA(std::span<const uint8_t>, size_t width, size_t height, const ComputedPlaneLayout&, Init&&);
    static RefPtr<VideoFrame> createRGBX(std::span<const uint8_t>, size_t width, size_t height, const ComputedPlaneLayout&, Init&&);
    static RefPtr<VideoFrame> createBGRA(std::span<const uint8_t>, size_t width, size_t height, const ComputedPlaneLayout&, Init&&);
    static RefPtr<VideoFrame> createBGRX(std::span<const uint8_t>, size_t width, size_t height, const ComputedPlaneLayout&, Init&&);
    static RefPtr<VideoFrame> createI420(std::span<const uint8_t>, size_t width, size_t height, const ComputedPlaneLayout&, const ComputedPlaneLayout&, const ComputedPlaneLayout&, Init&&);
    static RefPtr<VideoFrame> createI420A(std::span<const uint8_t>, size_t width, size_t height, const ComputedPlaneLayout&, const ComputedPlaneLayout&, const ComputedPlaneLayout&, const ComputedPlaneLayout&, Init&&);
    // I422, I444, the formats with alpha other than I420A and the 10 and 12-bit formats of planarYUVFormatLayout(). One layout per plane.
    static RefPtr<VideoFrame> createPlanarYUV(VideoPixelFormat, std::span<const uint8_t>, size_t width, size_t height, std::span<const ComputedPlaneLayout>, Init&&);

    MediaTime presentationTime() const { return m_presentationTime; }
    Rotation rotation() const { return m_rotation; }
    bool isMirrored() const { return m_isMirrored; }
    ImageOrientation orientation() const;

#if PLATFORM(COCOA)
    // The direction of the rotation depends on the coordinate system of the consumer of the transform.
    enum class RotationDirection : bool { Clockwise, CounterClockwise };
    // The transform to apply to the frame so that it is rendered properly: the frame is rotated, then mirrored.
    CGAffineTransform affineTransform(RotationDirection = RotationDirection::Clockwise) const;
#endif

#if PLATFORM(COCOA) && USE(AVFOUNDATION)
    WEBCORE_EXPORT RefPtr<VideoFrameCV> asVideoFrameCV();
#endif

    enum class ShouldClone : bool { No, Yes };
    // updateTimestamp, updateOrientation and updateShouldIgnoreAlpha should be called before being used by VideoFrame consumers.
    Ref<VideoFrame> updateTimestamp(MediaTime, ShouldClone);
    WEBCORE_EXPORT Ref<VideoFrame> updateOrientation(Rotation, bool isMirrored, ShouldClone);
    Ref<VideoFrame> updateShouldIgnoreAlpha(bool, ShouldClone);

    using CopyCallback = CompletionHandler<void(std::optional<Vector<PlaneLayout>>&&)>;
    enum class ShouldConvertColors : bool { No, Yes };
    void copyTo(std::span<uint8_t>, VideoPixelFormat, ColorSpace, ShouldConvertColors, Vector<ComputedPlaneLayout>&&, CopyCallback&&);

    // The formats of planarYUVFormatLayout() and I420A, tightly packed: Y, U, V, then alpha for I420A.
    WEBCORE_EXPORT static Vector<ComputedPlaneLayout> planarBufferLayout(IntSize, VideoPixelFormat);
    WEBCORE_EXPORT static std::optional<size_t> planarBufferSize(IntSize, VideoPixelFormat);
    // The I420A alpha plane is alphaFrame's luma, or opaque if alphaFrame is null or can't be read.
    WEBCORE_EXPORT bool copyToPlanarBuffer(std::span<uint8_t> destination, VideoPixelFormat, VideoFrame* alphaFrame);

    virtual IntSize presentationSize() const = 0;
    virtual uint32_t pixelFormat() const = 0;
    virtual bool isEncoded() const { return false; }
    virtual bool hasSameEncodedFormat(const VideoFrame&) const { return false; }

    virtual bool isRemoteProxy() const { return false; }
    virtual bool isLibWebRTC() const { return false; }
    virtual bool isCV() const { return false; }
#if USE(GSTREAMER)
    virtual bool isGStreamer() const { return false; }
#endif
#if PLATFORM(COCOA)
    virtual CVPixelBufferRef pixelBuffer() const { return nullptr; };
#endif
    WEBCORE_EXPORT virtual void setOwnershipIdentity(const ProcessIdentity&) { }

    NODELETE void initializeCharacteristics(MediaTime presentationTime, bool isMirrored, Rotation);

    RefPtr<NativeImage> copyNativeImage() const;
    const PlatformVideoColorSpace& colorSpace() const LIFETIME_BOUND { return m_colorSpace; }

    bool hasNoTransformation() const { return m_rotation == VideoFrameRotation::None && !m_isMirrored; }
    bool has90DegreeRotation() const { return is90DegreeRotation(m_rotation); }
    IntSize rotatedSize() const { return has90DegreeRotation() ? presentationSize().transposedSize() : presentationSize(); }

    // Whether the alpha component, if any, must be ignored, the frame being then fully opaque.
    virtual bool shouldIgnoreAlpha() const { return false; }
    // Whether the colors are stored premultiplied by the alpha, as in the frames of premultiplied canvases.
    // The readers of the values of a frame, such as copyTo(), get them unpremultiplied.
    virtual bool hasPremultipliedAlpha() const { return false; }

    WEBCORE_EXPORT bool is10bits() const;

protected:
    WEBCORE_EXPORT VideoFrame(MediaTime presentationTime, bool isMirrored, Rotation, PlatformVideoColorSpace&& = { });

    void initializePresentationTime(MediaTime);

    // copyToPlanarYUV() fills a destination laid out by planarBufferLayout(); copyLumaPlane() writes the luma as tightly packed samples.
    WEBCORE_EXPORT virtual bool copyToPlanarYUV(std::span<uint8_t>, VideoPixelFormat);
    WEBCORE_EXPORT virtual bool copyLumaPlane(std::span<uint8_t>, PlanarImageConverter::SampleFormat);

private:
    virtual Ref<VideoFrame> clone() = 0;
    // Called by updateShouldIgnoreAlpha on a frame that is not shared.
    virtual void setShouldIgnoreAlpha(bool) { }

    const MediaTime m_presentationTime;
    const bool m_isMirrored;
    const Rotation m_rotation;
    const PlatformVideoColorSpace m_colorSpace;
};

VideoFrameRotation parseVideoFrameRotation(double);
VideoFrameRotation addVideoFrameRotations(VideoFrameRotation baseRotation, bool baseFlip, VideoFrameRotation rotation);
VideoFrameRotation subtractVideoFrameRotations(VideoFrameRotation, VideoFrameRotation);
VideoFrameRotation combineVideoFrameRotations(const VideoFrame&, double);

}

#endif // ENABLE(VIDEO)
