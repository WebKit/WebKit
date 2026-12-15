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

#pragma once

#if ENABLE(SPATIAL_PORTAL)

#include <WebCore/Color.h>
#include <WebCore/FloatPoint3D.h>
#include <WebCore/FloatRect.h>
#if ENABLE(VIDEO)
#include <WebCore/LayerHostingContextIdentifier.h>
#include <WebCore/MediaPlayerIdentifier.h>
#endif
#include <WebCore/NodeIdentifier.h>
#include <WebCore/TransformationMatrix.h>
#include <optional>
#include <wtf/Markable.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
#include <WebCore/InteractionRegion.h>
#endif

namespace WebCore {

class GraphicsLayer;

constexpr size_t maximumPortalHostedLayers = 256;

enum class PortalHostedLayerKind : uint8_t {
    Content,
    Video,
    Foreground,
};

struct UsedPortalStage {
    std::optional<float> top;
    std::optional<float> right;
    std::optional<float> bottom;
    std::optional<float> left;
    std::optional<float> back;
    std::optional<float> front;

    bool isAuto() const { return !top && !right && !bottom && !left && !back && !front; }
    bool operator==(const UsedPortalStage&) const = default;
};

struct UsedPortalTransform {
    bool fitsContent { true };
    TransformationMatrix transformBeforeAuto { };
    TransformationMatrix transformAfterAuto { };
    UsedPortalStage stage;

    TransformationMatrix contentTransform() const { return transformBeforeAuto * transformAfterAuto; }
    bool hasContentTransform() const { return !transformBeforeAuto.isIdentity() || !transformAfterAuto.isIdentity(); }

    bool operator==(const UsedPortalTransform&) const = default;
};

struct PortalPromotedChild {
    NodeIdentifier nodeID;
    NodeIdentifier rootNodeID;
    PortalHostedLayerKind kind { PortalHostedLayerKind::Content };
    WeakPtr<GraphicsLayer> layer;
    FloatRect quadRectInChildSpace;
    FloatPoint childOriginInPortal;
    // The border box of the promoted child, whose center goes on the anchor when the child is anchored to a model.
    FloatSize childSize;
    TransformationMatrix transform;
    bool isStagePositioned { false };
    FloatPoint3D stagePosition;
#if ENABLE(VIDEO)
    std::optional<MediaPlayerIdentifier> videoMediaPlayerIdentifier { };
    Markable<LayerHostingContextIdentifier> videoLayerHostingContextID { };
#endif
    float cornerRadius { 0 };
};

// A PortalPromotedChild as a portal scene in another process places it; its contents are shared separately.
struct PortalHostedLayer {
    NodeIdentifier nodeID;
    NodeIdentifier rootNodeID;
    PortalHostedLayerKind kind { PortalHostedLayerKind::Content };
    FloatRect quadRectInChildSpace;
    FloatPoint childOriginInPortal;
    FloatSize childSize;
    TransformationMatrix transform;
    bool isStagePositioned { false };
    FloatPoint3D stagePosition;
    bool isOpaque { false };
#if ENABLE(VIDEO)
    Markable<LayerHostingContextIdentifier> videoLayerHostingContextID;
#endif
    float cornerRadius { 0 };

    bool operator==(const PortalHostedLayer&) const = default;
};

struct PortalHostedLayerSelection {
    NodeIdentifier nodeID;
    Vector<FloatRect> highlightRects { };
    std::optional<FloatRect> caretRect { };
    std::optional<FloatRect> startGrabberCaretRect { };
    std::optional<FloatRect> endGrabberCaretRect { };
    Color tintColor { };

    bool isEmpty() const { return highlightRects.isEmpty() && !caretRect; }
    bool operator==(const PortalHostedLayerSelection&) const = default;
};

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
struct PortalInteractionLayer {
    NodeIdentifier nodeID;
    FloatSize size;
    TransformationMatrix transform;
    Vector<InteractionRegion> interactionRegions;

    bool operator==(const PortalInteractionLayer&) const = default;
};
#endif

} // namespace WebCore

#endif // ENABLE(SPATIAL_PORTAL)
