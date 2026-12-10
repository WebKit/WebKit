/*
 * Copyright (c) 2024 Apple Inc. All rights reserved.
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

#import "config.h"
#import "XRProjectionLayer.h"

#import "APIConversions.h"
#import "Device.h"
#import "MetalSPI.h"
#import "XRSubImage.h"
#import <algorithm>
#import <tuple>
#import <wtf/CheckedArithmetic.h>
#import <wtf/StdLibExtras.h>

#if USE(APPLE_INTERNAL_SDK) && HAVE(COMPOSITOR_SERVICES)
#import <CompositorServices/CompositorServices_Private.h>
#import <Metal/MTLRasterizationRate_Private.h>
#import <wtf/SoftLinking.h>
#import <wtf/darwin/WeakLinking.h>

SOFT_LINK_FRAMEWORK_FOR_SOURCE(WebCore, CompositorServices)

SOFT_LINK_CLASS_FOR_HEADER(WebCore, CP_OBJECT_cp_proxy_process_rasterization_rate_map)
typedef CP_OBJECT_cp_proxy_process_rasterization_rate_map* cp_proxy_process_rasterization_rate_map_t;

SOFT_LINK_FUNCTION_FOR_HEADER(WebCore, CompositorServices, cp_proxy_process_rasterization_rate_map_create, cp_proxy_process_rasterization_rate_map_t, (id<MTLDevice> device, cp_layer_renderer_layout layout, size_t view_count), (device, layout, view_count))
SOFT_LINK_FUNCTION_FOR_SOURCE(WebCore, CompositorServices, cp_proxy_process_rasterization_rate_map_create, cp_proxy_process_rasterization_rate_map_t, (id<MTLDevice> device, cp_layer_renderer_layout layout, size_t view_count), (device, layout, view_count))
#define cp_proxy_process_rasterization_rate_map_create WebCore::softLink_CompositorServices_cp_proxy_process_rasterization_rate_map_create


SOFT_LINK_FUNCTION_FOR_HEADER(WebCore, CompositorServices, cp_rasterization_rate_map_update_shared_from_layered_descriptor, void, (cp_proxy_process_rasterization_rate_map_t proxy_map, MTLRasterizationRateMapDescriptor* descriptor), (proxy_map, descriptor))
SOFT_LINK_FUNCTION_FOR_SOURCE(WebCore, CompositorServices, cp_rasterization_rate_map_update_shared_from_layered_descriptor, void, (cp_proxy_process_rasterization_rate_map_t proxy_map, MTLRasterizationRateMapDescriptor* descriptor), (proxy_map, descriptor))
#define cp_rasterization_rate_map_update_shared_from_layered_descriptor WebCore::softLink_CompositorServices_cp_rasterization_rate_map_update_shared_from_layered_descriptor


SOFT_LINK_FUNCTION_FOR_HEADER(WebCore, CompositorServices, cp_proxy_process_rasterization_rate_map_get_metal_maps, NSArray<id<MTLRasterizationRateMap>>*, (cp_proxy_process_rasterization_rate_map_t proxy_map), (proxy_map))
SOFT_LINK_FUNCTION_FOR_SOURCE(WebCore, CompositorServices, cp_proxy_process_rasterization_rate_map_get_metal_maps, NSArray<id<MTLRasterizationRateMap>>*, (cp_proxy_process_rasterization_rate_map_t proxy_map), (proxy_map))
#define cp_proxy_process_rasterization_rate_map_get_metal_maps WebCore::softLink_CompositorServices_cp_proxy_process_rasterization_rate_map_get_metal_maps


SOFT_LINK_FUNCTION_FOR_HEADER(WebCore, CompositorServices, cp_proxy_process_rasterization_rate_map_get_metal_descriptors, NSArray<MTLRasterizationRateMapDescriptor*>*, (cp_proxy_process_rasterization_rate_map_t proxy_map), (proxy_map))
SOFT_LINK_FUNCTION_FOR_HEADER(WebCore, CompositorServices, cp_rasterization_rate_map_update_from_descriptor, void, (cp_proxy_process_rasterization_rate_map_t proxy_map, __unsafe_unretained MTLRasterizationRateMapDescriptor* descriptors[2]), (proxy_map, descriptors))
SOFT_LINK_CLASS_FOR_SOURCE(WebCore, CompositorServices, CP_OBJECT_cp_proxy_process_rasterization_rate_map)

SOFT_LINK_FUNCTION_FOR_SOURCE(WebCore, CompositorServices, cp_drawable_get_layer_renderer_layout, cp_layer_renderer_layout_private, (cp_drawable_t drawable), (drawable))

SOFT_LINK_FUNCTION_FOR_SOURCE(WebCore, CompositorServices, cp_proxy_process_rasterization_rate_map_get_metal_descriptors, NSArray<MTLRasterizationRateMapDescriptor*>*, (cp_proxy_process_rasterization_rate_map_t proxy_map), (proxy_map))

SOFT_LINK_FUNCTION_FOR_SOURCE(WebCore, CompositorServices, cp_rasterization_rate_map_update_from_descriptor, void, (cp_proxy_process_rasterization_rate_map_t proxy_map, __unsafe_unretained MTLRasterizationRateMapDescriptor* descriptors[2]), (proxy_map, descriptors))

SOFT_LINK_FUNCTION_MAY_FAIL_FOR_HEADER(WebCore, CompositorServices, cp_layer_renderer_configuration_set_far_plane_discarded, void, (cp_layer_renderer_configuration_t configuration, bool far_plane_discarded), (configuration, far_plane_discarded))
SOFT_LINK_FUNCTION_MAY_FAIL_FOR_SOURCE(WebCore, CompositorServices, cp_layer_renderer_configuration_set_far_plane_discarded, void, (cp_layer_renderer_configuration_t configuration, bool far_plane_discarded), (configuration, far_plane_discarded))

#define cp_proxy_process_rasterization_rate_map_get_metal_descriptors WebCore::softLink_CompositorServices_cp_proxy_process_rasterization_rate_map_get_metal_descriptors
#define cp_proxy_process_rasterization_rate_map_get_metal_descriptors WebCore::softLink_CompositorServices_cp_proxy_process_rasterization_rate_map_get_metal_descriptors
#define cp_rasterization_rate_map_update_from_descriptor WebCore::softLink_CompositorServices_cp_rasterization_rate_map_update_from_descriptor
#define cp_drawable_get_layer_renderer_layout WebCore::softLink_CompositorServices_cp_drawable_get_layer_renderer_layout

#endif


namespace WebGPU::Metal {

XRProjectionLayer::XRProjectionLayer(const WebGPU::XRProjectionLayerDescriptor& descriptor, Device& device)
    : m_sharedEvent(std::make_pair(nil, 0))
    , m_colorFormat(descriptor.colorFormat)
    , m_optionalDepthStencilFormat(descriptor.depthStencilFormat)
    , m_flags(descriptor.textureUsage)
    , m_scale(descriptor.scaleFactor)
    , m_device(device)
{
    m_colorTextures = [NSMutableDictionary dictionary];
    m_depthTextures = [NSMutableDictionary dictionary];
}

XRProjectionLayer::XRProjectionLayer(Device& device)
    : m_sharedEvent(std::make_pair(nil, 0))
    , m_device(device)
{
}

XRProjectionLayer::~XRProjectionLayer() = default;

void XRProjectionLayer::clearDepthTexture()
{
    id<MTLTexture> depthTexture = m_depthTexture;
    if (!depthTexture)
        return;

    Ref queue = m_device->getQueue();
    queue->finalizeBlitCommandEncoder();
    id<MTLCommandBuffer> commandBuffer = queue->commandBufferWithDescriptor([MTLCommandBufferDescriptor new]);
    if (!commandBuffer)
        return;

    // The compositor renders reverse-Z, so the far plane is 0, not 1. When the layer is configured
    // to keep the far plane as content, clearing to 0 does not punch a hole through the layer. On
    // OS versions without cp_layer_renderer_configuration_set_far_plane_discarded(), fall back to
    // FLT_MIN so CompositorServices does not treat depth 0.0 pixels as transparent.
#if USE(APPLE_INTERNAL_SDK) && HAVE(COMPOSITOR_SERVICES)
    double clearDepth = WebCore::canLoad_CompositorServices_cp_layer_renderer_configuration_set_far_plane_discarded() ? 0.0 : FLT_MIN;
#else
    double clearDepth = FLT_MIN;
#endif

    bool hasStencilAspect = depthTexture.pixelFormat == MTLPixelFormatDepth32Float_Stencil8;
    for (NSUInteger slice = 0; slice < depthTexture.arrayLength; ++slice) {
        MTLRenderPassDescriptor *descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.depthAttachment.texture = depthTexture;
        descriptor.depthAttachment.slice = slice;
        descriptor.depthAttachment.loadAction = MTLLoadActionClear;
        descriptor.depthAttachment.storeAction = MTLStoreActionStore;
        descriptor.depthAttachment.clearDepth = clearDepth;
        if (hasStencilAspect) {
            descriptor.stencilAttachment.texture = depthTexture;
            descriptor.stencilAttachment.slice = slice;
            descriptor.stencilAttachment.loadAction = MTLLoadActionLoad;
            descriptor.stencilAttachment.storeAction = MTLStoreActionStore;
        }
        descriptor.renderTargetWidth = depthTexture.width;
        descriptor.renderTargetHeight = depthTexture.height;
        descriptor.defaultRasterSampleCount = depthTexture.sampleCount;

        if (id<MTLRenderCommandEncoder> clearEncoder = [commandBuffer renderCommandEncoderWithDescriptor:descriptor]) {
            queue->setEncoderForBuffer(commandBuffer, clearEncoder);
            queue->endEncoding(clearEncoder, commandBuffer);
        }
    }

    queue->commitMTLCommandBuffer(commandBuffer);
}

void XRProjectionLayer::destroy()
{
    [m_colorTextures removeAllObjects];
    [m_depthTextures removeAllObjects];
    m_colorTexture = nil;
    m_depthTexture = nil;
    m_sharedEvent = std::make_pair(nil, 0);
    m_rasterizationMapLeft = nil;
    m_rasterizationMapRight = nil;

    // The device keeps one XR subimage, which wraps the textures of the last layer it was updated
    // from. Those wrappers retain the same compositor textures; update() rewraps them on demand.
    if (RefPtr subImage = m_device->getXRViewSubImage())
        subImage->releaseTextures();
}

void XRProjectionLayer::setLabel(String&&)
{
}

bool XRProjectionLayer::isValid() const
{
    return !!m_colorTextures;
}

id<MTLTexture> XRProjectionLayer::colorTexture() const
{
    return m_colorTexture;
}

id<MTLTexture> XRProjectionLayer::depthTexture() const
{
    return m_depthTexture;
}

const std::pair<id<MTLSharedEvent>, uint64_t>& XRProjectionLayer::completionEvent() const
{
    return m_sharedEvent;
}

size_t XRProjectionLayer::reusableTextureIndex() const
{
    return m_reusableTextureIndex;
}

void XRProjectionLayer::startFrame(size_t frameIndex, WTF::MachSendRight&& colorBuffer, WTF::MachSendRight&& depthBuffer, WTF::MachSendRight&& completionSyncEvent, size_t reusableTextureIndex, unsigned screenWidth, unsigned screenHeight, Vector<float>&& horizontalSamplesLeft, Vector<float>&& horizontalSamplesRight, Vector<float>&& verticalSamples)
{
#if USE(APPLE_INTERNAL_SDK) && HAVE(COMPOSITOR_SERVICES) && !PLATFORM(IOS_FAMILY_SIMULATOR)
    id<MTLDevice> device = m_device->device();
    m_reusableTextureIndex = reusableTextureIndex;
    NSNumber* textureKey = @(reusableTextureIndex);
    if (colorBuffer.sendRight()) {
        MTLSharedTextureHandle* m_colorHandle = [[MTLSharedTextureHandle alloc] initWithMachPort:colorBuffer.sendRight()];
        m_colorTexture = [device newSharedTextureWithHandle:m_colorHandle];
        [m_colorTextures setObject:m_colorTexture forKey:textureKey];
    } else
        m_colorTexture = [m_colorTextures objectForKey:textureKey];

    if (depthBuffer.sendRight()) {
        MTLSharedTextureHandle* m_depthHandle = [[MTLSharedTextureHandle alloc] initWithMachPort:depthBuffer.sendRight()];
        m_depthTexture = [device newSharedTextureWithHandle:m_depthHandle];
        [m_depthTextures setObject:m_depthTexture forKey:textureKey];
    } else
        m_depthTexture = [m_depthTextures objectForKey:textureKey];

    // Only a layer without a depthStencilFormat needs this. With one, XRSubImage::update hands the
    // page a view onto this same texture, so the page owns its contents and clearing would both be
    // wrong and cost a command buffer and a render pass per slice every frame.
    if (!m_optionalDepthStencilFormat)
        clearDepthTexture();

    if (completionSyncEvent.sendRight())
        m_sharedEvent = std::make_pair([(id<MTLDeviceSPI>)device newSharedEventWithMachPort:completionSyncEvent.sendRight()], frameIndex);

    if (m_rasterizationMapLeft.screenSize.width != screenWidth || m_rasterizationMapLeft.screenSize.height != screenHeight) {
        MTLSize screenSize = MTLSizeMake(screenWidth, screenHeight, 0);
        MTLRasterizationRateLayerDescriptor* layerLeft = [[MTLRasterizationRateLayerDescriptor alloc] initWithSampleCount:MTLSizeMake(horizontalSamplesLeft.size(), verticalSamples.size(), 0) horizontal:horizontalSamplesLeft.span().data() vertical:verticalSamples.span().data()];

        MTLRasterizationRateLayerDescriptor* layerRight = [[MTLRasterizationRateLayerDescriptor alloc] initWithSampleCount:MTLSizeMake(horizontalSamplesRight.size(), verticalSamples.size(), 0) horizontal:horizontalSamplesRight.span().data() vertical:verticalSamples.span().data()];

        auto setSpiProperties = ^(MTLRasterizationRateMapDescriptor* desc) {
            auto spi = (id<MTLRasterizationRateMapDescriptorSPI>)desc;
            spi.skipSampleValidationAndApplySampleAtTileGranularity = YES;
            spi.mutability = MTLMutabilityMutable;
            spi.minFactor = 0.01;
        };
        MTLRasterizationRateMapDescriptor* rateMapDescriptorLeft = [MTLRasterizationRateMapDescriptor rasterizationRateMapDescriptorWithScreenSize:screenSize layer:layerLeft];
        setSpiProperties(rateMapDescriptorLeft);

        MTLRasterizationRateMapDescriptor* rateMapDescriptorRight = [MTLRasterizationRateMapDescriptor rasterizationRateMapDescriptorWithScreenSize:screenSize layer:layerRight];
        setSpiProperties(rateMapDescriptorRight);

        __unsafe_unretained MTLRasterizationRateMapDescriptor* descriptors[] = { rateMapDescriptorLeft, rateMapDescriptorRight };
        auto rateMap = cp_proxy_process_rasterization_rate_map_create(device, cp_layer_renderer_layout_dedicated, 2);
        cp_rasterization_rate_map_update_from_descriptor(rateMap, descriptors);

        NSArray<id<MTLRasterizationRateMap>>* rasterizationRateMaps = cp_proxy_process_rasterization_rate_map_get_metal_maps(rateMap);

        m_rasterizationMapLeft = rasterizationRateMaps.firstObject;
        m_rasterizationMapRight = rasterizationRateMaps.lastObject;
    }
#else
    UNUSED_PARAM(frameIndex);
    UNUSED_PARAM(colorBuffer);
    UNUSED_PARAM(depthBuffer);
    UNUSED_PARAM(completionSyncEvent);
    UNUSED_PARAM(reusableTextureIndex);
    UNUSED_PARAM(screenWidth);
    UNUSED_PARAM(screenHeight);
    UNUSED_PARAM(horizontalSamplesLeft);
    UNUSED_PARAM(horizontalSamplesRight);
    UNUSED_PARAM(verticalSamples);
#endif
}

RefPtr<WebGPU::XRProjectionLayer> XRBinding::createProjectionLayer(const WebGPU::XRProjectionLayerDescriptor& descriptor)
{
    return XRProjectionLayer::create(descriptor, m_device);
}

} // namespace WebGPU::Metal

#pragma mark WGPU Stubs
