// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

internal import CoreGraphics
internal import Metal
internal import QuartzCore
internal import WebGPU_Private.WebGPUCpp

private let resizeKernelMSL = """
    using namespace metal;
    kernel void resize(texture2d<float, access::read>  inTexture  [[texture(0)]],
        texture2d<float, access::write> outTexture [[texture(1)]],
        uint2 gid [[thread_position_in_grid]])
    {
        if (gid.x >= outTexture.get_width() || gid.y >= outTexture.get_height())
            return;

        float2 remappedGid = float2(static_cast<float>(gid.x), static_cast<float>(gid.y)) * float2(static_cast<float>(inTexture.get_width()) / outTexture.get_width(), static_cast<float>(inTexture.get_height()) / outTexture.get_height());
        float4 color = inTexture.read(uint2((uint)remappedGid.x, (uint)remappedGid.y));
        outTexture.write(color, gid);
    }
    """

private let convertToSRGBKernelMSL = """
    using namespace metal;
    struct ConvertToSRGBParameters {
        uint isPremultiplied;
        uint isOpaque;
        uint isLinear;
        uint isDisplayP3;
    };
    constant float3x3 linearDisplayP3ToLinearSRGB = float3x3(
        float3(1.2249402, -0.0420570, -0.0196376),
        float3(-0.2249402, 1.0420570, -0.0786360),
        float3(0, 0, 1.0982736));
    static float3 sRGBToLinear(float3 color)
    {
        float3 magnitude = abs(color);
        float3 linear = select(pow((magnitude + 0.055) / 1.055, 2.4), magnitude / 12.92, magnitude <= 0.04045);
        return copysign(linear, color);
    }
    static float3 linearToSRGB(float3 color)
    {
        return select(1.055 * pow(color, 1.0 / 2.4) - 0.055, color * 12.92, color <= 0.0031308);
    }
    kernel void convertToSRGB(texture2d<float, access::read> inTexture [[texture(0)]],
        texture2d<float, access::write> outTexture [[texture(1)]],
        constant ConvertToSRGBParameters& parameters [[buffer(0)]],
        uint2 gid [[thread_position_in_grid]])
    {
        if (gid.x >= outTexture.get_width() || gid.y >= outTexture.get_height())
            return;

        float4 color = inTexture.read(gid);
        float alpha = parameters.isOpaque ? 1 : saturate(color.a);
        float3 rgb = color.rgb;
        if (parameters.isPremultiplied)
            rgb = alpha > 0 ? rgb / alpha : float3(0);
        if (!parameters.isLinear)
            rgb = sRGBToLinear(rgb);
        if (parameters.isDisplayP3)
            rgb = linearDisplayP3ToLinearSRGB * rgb;
        rgb = linearToSRGB(saturate(rgb));
        if (parameters.isPremultiplied)
            rgb *= alpha;
        outTexture.write(float4(rgb, alpha), gid);
    }
    """

private let luminanceClampKernelMSL = """
    using namespace metal;
    constant float3x3 rgbToYCbCr = float3x3(
        float3(0.2126, -0.1146, 0.5),
        float3(0.7152, -0.3854, -0.4542),
        float3(0.0722, 0.5, -0.0458));
    constant float3x3 yCbCrToRGB = float3x3(
        float3(1, 1, 1),
        float3(0, -0.1873, 1.8556),
        float3(1.5748, -0.4681, 0));
    kernel void luminanceClamp(texture2d<float, access::read>  inTexture  [[texture(0)]],
        texture2d<float, access::write> outTexture [[texture(1)]],
        uint2 gid [[thread_position_in_grid]])
    {
        if (gid.x >= outTexture.get_width() || gid.y >= outTexture.get_height())
            return;

        float4 inColor  = inTexture.read(gid);
        float3 yCbCr = rgbToYCbCr * inColor.rgb;
        yCbCr.x = clamp(yCbCr.x, 0., 1.);
        float3 outColor = yCbCrToRGB * yCbCr;
        outTexture.write(float4(outColor, inColor.a), gid);
    }
    """

@_expose(Cxx)
func presentationContextCoreAnimationCanPresentFormat(
    _ format: WebGPU.TextureFormat,
    canPresentRGB10A2: Bool
) -> Bool {
    switch format {
    case .Bgra8unorm, .Bgra8unormSRGB, .Rgba16float:
        return true
    case .Rgb10a2unorm:
        return canPresentRGB10A2
    default:
        return false
    }
}

@_expose(Cxx)
func presentationContextCoreAnimationConfigureLayer(
    _ layer: CAMetalLayer?,
    format: WebGPU.TextureFormat,
    isFramebufferOnly: Bool,
    width: UInt32,
    height: UInt32,
    isOpaque: Bool,
    device: (any MTLDevice)?
) {
    guard let layer else {
        return
    }
    layer.pixelFormat = texturePixelFormat(format)
    layer.framebufferOnly = isFramebufferOnly
    layer.drawableSize = CGSize(width: CGFloat(width), height: CGFloat(height))
    layer.isOpaque = isOpaque
    layer.device = device
}

@_expose(Cxx)
func presentationContextIOSurfaceIsAllowedFormat(_ format: WebGPU.TextureFormat) -> Bool {
    format == .Bgra8unorm || format == .Rgba8unorm || format == .Rgba16float
}

@_expose(Cxx)
func presentationContextIOSurfaceIsAllowedViewFormat(_ format: WebGPU.TextureFormat) -> Bool {
    presentationContextIOSurfaceIsAllowedFormat(textureRemoveSRGBSuffix(format))
}

@_expose(Cxx)
func presentationContextIOSurfaceMakeResizePSO(_ device: any MTLDevice) -> (any MTLComputePipelineState)? {
    let options = MTLCompileOptions()
    options.mathMode = .fast
    options.mathFloatingPointFunctions = .fast
    guard let library = try? device.makeLibrary(source: resizeKernelMSL, options: options),
        let function = library.makeFunction(name: "resize")
    else {
        return nil
    }
    return try? device.makeComputePipelineState(function: function)
}

@_expose(Cxx)
func presentationContextIOSurfaceMakeConvertToSRGBPSO(_ device: any MTLDevice) -> (any MTLComputePipelineState)? {
    let options = MTLCompileOptions()
    options.mathMode = .safe
    options.mathFloatingPointFunctions = .precise
    guard let library = try? device.makeLibrary(source: convertToSRGBKernelMSL, options: options),
        let function = library.makeFunction(name: "convertToSRGB")
    else {
        return nil
    }
    return try? device.makeComputePipelineState(function: function)
}

@_expose(Cxx)
func presentationContextIOSurfaceMakeLuminanceClampPSO(_ device: any MTLDevice) -> (any MTLComputePipelineState)? {
    let options = MTLCompileOptions()
    options.mathMode = .fast
    options.mathFloatingPointFunctions = .fast
    guard let library = try? device.makeLibrary(source: luminanceClampKernelMSL, options: options),
        let function = library.makeFunction(name: "luminanceClamp")
    else {
        return nil
    }
    return try? device.makeComputePipelineState(function: function)
}

@_expose(Cxx)
func presentationContextIOSurfaceDispatch2DCompute(
    _ computeEncoder: any MTLComputeCommandEncoder,
    pso: any MTLComputePipelineState,
    source: any MTLTexture,
    destination: any MTLTexture
) {
    computeEncoder.setComputePipelineState(pso)
    computeEncoder.setTexture(source, index: 0)
    computeEncoder.setTexture(destination, index: 1)
    let threadgroupSize = MTLSize(width: 16, height: 16, depth: 1)
    let threadgroupCount = MTLSize(
        width: (destination.width + threadgroupSize.width - 1) / threadgroupSize.width,
        height: (destination.height + threadgroupSize.height - 1) / threadgroupSize.height,
        depth: 1
    )
    computeEncoder.dispatchThreadgroups(threadgroupCount, threadsPerThreadgroup: threadgroupSize)
}

@_expose(Cxx)
func presentationContextIOSurfaceDispatchConvertToSRGB(
    _ computeEncoder: any MTLComputeCommandEncoder,
    pso: any MTLComputePipelineState,
    source: any MTLTexture,
    destination: any MTLTexture,
    isPremultiplied: Bool,
    isOpaque: Bool,
    isLinear: Bool,
    isDisplayP3: Bool
) {
    computeEncoder.setComputePipelineState(pso)
    computeEncoder.setTexture(source, index: 0)
    computeEncoder.setTexture(destination, index: 1)
    let params: (UInt32, UInt32, UInt32, UInt32) = (
        isPremultiplied ? 1 : 0,
        isOpaque ? 1 : 0,
        isLinear ? 1 : 0,
        isDisplayP3 ? 1 : 0
    )
    computeEncoder.setBytes(of: params, index: 0)
    let threadgroupSize = MTLSize(width: 16, height: 16, depth: 1)
    let threadgroupCount = MTLSize(
        width: (destination.width + threadgroupSize.width - 1) / threadgroupSize.width,
        height: (destination.height + threadgroupSize.height - 1) / threadgroupSize.height,
        depth: 1
    )
    computeEncoder.dispatchThreadgroups(threadgroupCount, threadsPerThreadgroup: threadgroupSize)
}
