/*
 * Copyright (C) 2014-2026 Apple Inc. All rights reserved.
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
#import "CALayerTreeAsText.h"

#import "RemoteLayerTreeNode.h"
#import <WebCore/Color.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/HexNumber.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/TextStream.h>

namespace WebKit {

static void dumpCALayer(TextStream&, CALayer *, bool traverse, _WKCALayerTreeAsTextOptions);

static bool shouldDumpLayer(CALayer *layer, _WKCALayerTreeAsTextOptions options)
{
    return !(options & _WKCALayerTreeAsTextOptionsRemoteLayersOnly) || RemoteLayerTreeNode::forCALayer(layer);
}

static void collectSublayersToDump(CALayer *layer, _WKCALayerTreeAsTextOptions options, Vector<RetainPtr<CALayer>>& sublayers)
{
    for (CALayer *sublayer in layer.sublayers) {
        if (shouldDumpLayer(sublayer, options))
            sublayers.append(sublayer);
        else
            collectSublayersToDump(sublayer, options, sublayers);
    }
}

static void dumpSublayers(TextStream& ts, CALayer *layer, _WKCALayerTreeAsTextOptions options)
{
    const auto sublayers = [&] {
        Vector<RetainPtr<CALayer>> sublayers;
        collectSublayersToDump(layer, options, sublayers);
        return sublayers;
    }();
    if (sublayers.isEmpty())
        return;

    TextStream::GroupScope scope(ts);
    ts << "sublayers"_s;
    for (auto& sublayer : sublayers) {
        TextStream::GroupScope scope(ts);
        dumpCALayer(ts, sublayer.get(), true, options);
    }
}

// A hosting layer can be wrapped in layers that are skipped when only dumping remote layers, like for video.
static std::optional<uint32_t> hostedContextID(CALayer *layer, _WKCALayerTreeAsTextOptions options)
{
    if ([layer isKindOfClass:CALayerHost.class])
        return checked_objc_cast<CALayerHost>(layer).contextId;

    if (!(options & _WKCALayerTreeAsTextOptionsRemoteLayersOnly))
        return std::nullopt;

    for (CALayer *sublayer in layer.sublayers) {
        if (shouldDumpLayer(sublayer, options))
            continue;
        if (auto contextID = hostedContextID(sublayer, options))
            return contextID;
    }
    return std::nullopt;
}

// Identities are only meant to compare dumps from the same run.
static String identityDescription(id object)
{
    return makeString(hex(reinterpret_cast<uintptr_t>((__bridge void*)object)));
}

static String contentsDescription(id contents)
{
    return makeString(String(NSStringFromClass([contents class])), ' ', identityDescription(contents));
}

static String transformToString(const CATransform3D& transform)
{
    return makeString('[', transform.m11, ' ', transform.m12, ' ', transform.m13, ' ', transform.m14, "] ["_s,
        transform.m21, ' ', transform.m22, ' ', transform.m23, ' ', transform.m24, "] ["_s,
        transform.m31, ' ', transform.m32, ' ', transform.m33, ' ', transform.m34, "] ["_s,
        transform.m41, ' ', transform.m42, ' ', transform.m43, ' ', transform.m44, ']');
}

static void dumpCAAnimation(TextStream& ts, CAAnimation *animation)
{
    ts.dumpProperty("class"_s, String(NSStringFromClass([animation class])));
    if (RetainPtr propertyAnimation = dynamic_objc_cast<CAPropertyAnimation>(animation))
        ts.dumpProperty("key path"_s, String([propertyAnimation keyPath]));
    ts.dumpProperty("duration"_s, makeString([animation duration]));
    if ([animation beginTime])
        ts.dumpProperty("beginTime"_s, makeString([animation beginTime]));
    if ([animation timeOffset])
        ts.dumpProperty("timeOffset"_s, makeString([animation timeOffset]));
    if ([animation speed] != 1)
        ts.dumpProperty("speed"_s, makeString([animation speed]));

    RetainPtr animationGroup = dynamic_objc_cast<CAAnimationGroup>(animation);
    if (!animationGroup)
        return;

    RetainPtr groupedAnimations = [animationGroup animations];
    // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
    for (SUPPRESS_UNRETAINED_LOCAL CAAnimation *groupedAnimation in groupedAnimations.get()) {
        TextStream::GroupScope scope(ts);
        ts << "grouped animation"_s;
        dumpCAAnimation(ts, groupedAnimation);
    }
}

static void dumpCALayer(TextStream& ts, CALayer *layer, bool traverse, _WKCALayerTreeAsTextOptions options)
{
    auto rectToString = [](auto rect) {
        return makeString("[x: "_s, rect.origin.x, " y: "_s, rect.origin.y, " width: "_s, rect.size.width, " height: "_s, rect.size.height, ']');
    };

    auto pointToString = [](auto point) {
        return makeString("[x: "_s, point.x, " y: "_s, point.y, ']');
    };

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    NSNumber *interactionRegionLayerType = [layer valueForKey:@"WKInteractionRegionType"];
    if (interactionRegionLayerType) {
        traverse = false;

        ts.dumpProperty("type"_s, interactionRegionLayerType);

        if (options & _WKCALayerTreeAsTextOptionsIncludeInteractionRegionGroupNames) {
            RetainPtr remoteEffects = [layer remoteEffects];
            for (SUPPRESS_UNRETAINED_LOCAL CARemoteEffect *remoteEffect in remoteEffects.get()) {
                if (RetainPtr group = dynamic_objc_cast<CARemoteEffectGroup>(remoteEffect); group && [group groupName].length)
                    ts.dumpProperty("group name"_s, String([group groupName]));
            }
        }

        if (layer.mask) {
            TextStream::GroupScope scope(ts);
            ts << "mask"_s;
            ts.dumpProperty("frame"_s, rectToString(layer.mask.frame));
        }
    }
#endif

    ts.dumpProperty("layer bounds"_s, rectToString(layer.bounds));

    if (layer.position.x || layer.position.y)
        ts.dumpProperty("layer position"_s, pointToString(layer.position));

    if (layer.zPosition)
        ts.dumpProperty("layer zPosition"_s, makeString(layer.zPosition));

    if (layer.anchorPoint.x != 0.5 || layer.anchorPoint.y != 0.5)
        ts.dumpProperty("layer anchorPoint"_s, pointToString(layer.anchorPoint));

    if (layer.anchorPointZ)
        ts.dumpProperty("layer anchorPointZ"_s, makeString(layer.anchorPointZ));

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    if (layer.separated)
        ts.dumpProperty("separated"_s, true);
#endif

    if (layer.opacity != 1.0)
        ts.dumpProperty("layer opacity"_s, makeString(layer.opacity));

    if (layer.backgroundColor)
        ts.dumpProperty("layer background color"_s, WebCore::Color::createAndPreserveColorSpace(RetainPtr { layer.backgroundColor }.get()));

    if (layer.cornerRadius != 0.0)
        ts.dumpProperty("layer cornerRadius"_s, makeString(layer.cornerRadius));

    constexpr CACornerMask allCorners = kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner | kCALayerMinXMaxYCorner | kCALayerMaxXMaxYCorner;
    if (layer.maskedCorners != allCorners)
        ts.dumpProperty("layer masked corners"_s, makeString(layer.maskedCorners));

    if (options & _WKCALayerTreeAsTextOptionsIncludeLayerIdentifiers) {
        if (auto layerID = RemoteLayerTreeNode::layerID(layer))
            ts.dumpProperty("layer identifier"_s, makeString(layerID->object().toUInt64(), '-', layerID->processIdentifier().toUInt64()));
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeLayerClasses)
        ts.dumpProperty("layer class"_s, String(NSStringFromClass(layer.class)));

    if ((options & _WKCALayerTreeAsTextOptionsIncludeNames) && layer.name.length)
        ts.dumpProperty("layer name"_s, String(layer.name));

    if (options & _WKCALayerTreeAsTextOptionsIncludeTransforms) {
        if (!CATransform3DIsIdentity(layer.transform))
            ts.dumpProperty("layer transform"_s, transformToString(layer.transform));
        if (!CATransform3DIsIdentity(layer.sublayerTransform))
            ts.dumpProperty("layer sublayer transform"_s, transformToString(layer.sublayerTransform));
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeVisibility) {
        if (layer.hidden)
            ts.dumpProperty("layer hidden"_s, true);
        if (layer.masksToBounds)
            ts.dumpProperty("layer masks to bounds"_s, true);
        if (layer.geometryFlipped)
            ts.dumpProperty("layer geometry flipped"_s, true);
        if (!layer.doubleSided)
            ts.dumpProperty("layer double sided"_s, false);
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeContents) {
        if (RetainPtr<id> contents = layer.contents) {
            ts.dumpProperty("layer contents"_s, contentsDescription(contents.get()));
            if (!CGRectEqualToRect(layer.contentsRect, CGRectMake(0, 0, 1, 1)))
                ts.dumpProperty("layer contents rect"_s, rectToString(layer.contentsRect));
            if (layer.contentsScale != 1)
                ts.dumpProperty("layer contents scale"_s, makeString(layer.contentsScale));
        }
        if (auto contextID = hostedContextID(layer, options))
            ts.dumpProperty("layer hosted context"_s, *contextID);
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeAnimations) {
        RetainPtr keys = [layer.animationKeys sortedArrayUsingSelector:@selector(compare:)];
        // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
        for (SUPPRESS_UNRETAINED_LOCAL NSString *key in keys.get()) {
            TextStream::GroupScope scope(ts);
            ts << "animation "_s << String(key);
            RetainPtr animation = [layer animationForKey:key];
            dumpCAAnimation(ts, animation.get());
        }
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludePresentationModifiers) {
#if PLATFORM(MAC)
        RetainPtr presentationModifiers = [layer presentationModifiers];
        // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
        for (SUPPRESS_UNRETAINED_LOCAL CAPresentationModifier *presentationModifier in presentationModifiers.get())
            ts.dumpProperty("presentation modifier"_s, makeString(String([presentationModifier keyPath]), ' ', identityDescription(presentationModifier)));
#endif
    }

    if (!traverse)
        return;

    dumpSublayers(ts, layer, options);
}

String caLayerTreeAsText(CALayer *layer, _WKCALayerTreeAsTextOptions options)
{
    TextStream ts(TextStream::LineMode::MultipleLine);

    {
        TextStream::GroupScope scope(ts);
        ts << "CALayer tree root "_s;
        if (shouldDumpLayer(layer, options))
            dumpCALayer(ts, layer, true, options);
        else
            dumpSublayers(ts, layer, options);
    }

    return ts.release();
}

} // namespace WebKit
