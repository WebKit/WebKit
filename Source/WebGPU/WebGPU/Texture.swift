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

internal import Foundation
internal import Metal
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.Texture
internal import WebGPU_Private.WebGPUCpp

private func roundUpMultiple(_ multiple: UInt32, _ value: UInt32) -> UInt32 {
    guard multiple > 0 else { return value }
    let rem = value % multiple
    return rem == 0 ? value : value &+ (multiple - rem)
}

private func textureContainsDepthAspect(_ format: WebGPU.TextureFormat) -> Bool {
    switch format {
    case .Depth16unorm, .Depth24plus, .Depth24plusStencil8, .Depth32float, .Depth32floatStencil8:
        return true
    default:
        return false
    }
}

private func textureContainsStencilAspect(_ format: WebGPU.TextureFormat) -> Bool {
    switch format {
    case .Stencil8, .Depth24plusStencil8, .Depth32floatStencil8:
        return true
    default:
        return false
    }
}

private func textureIsDepthOrStencilFormat(_ format: WebGPU.TextureFormat) -> Bool {
    textureContainsDepthAspect(format) || textureContainsStencilAspect(format)
}

private func textureTexelBlockWidth(_ format: WebGPU.TextureFormat) -> UInt32 {
    switch format {
    case .Bc1RgbaUnorm, .Bc1RgbaUnormSRGB, .Bc2RgbaUnorm, .Bc2RgbaUnormSRGB,
        .Bc3RgbaUnorm, .Bc3RgbaUnormSRGB, .Bc4RUnorm, .Bc4RSnorm,
        .Bc5RgUnorm, .Bc5RgSnorm, .Bc6hRgbUfloat, .Bc6hRgbFloat,
        .Bc7RgbaUnorm, .Bc7RgbaUnormSRGB,
        .Etc2Rgb8unorm, .Etc2Rgb8unormSRGB, .Etc2Rgb8a1unorm, .Etc2Rgb8a1unormSRGB,
        .Etc2Rgba8unorm, .Etc2Rgba8unormSRGB,
        .EacR11unorm, .EacR11snorm, .EacRg11unorm, .EacRg11snorm,
        .Astc4x4Unorm, .Astc4x4UnormSRGB:
        return 4
    case .Astc5x4Unorm, .Astc5x4UnormSRGB, .Astc5x5Unorm, .Astc5x5UnormSRGB:
        return 5
    case .Astc6x5Unorm, .Astc6x5UnormSRGB, .Astc6x6Unorm, .Astc6x6UnormSRGB:
        return 6
    case .Astc8x5Unorm, .Astc8x5UnormSRGB, .Astc8x6Unorm, .Astc8x6UnormSRGB, .Astc8x8Unorm, .Astc8x8UnormSRGB:
        return 8
    case .Astc10x5Unorm, .Astc10x5UnormSRGB, .Astc10x6Unorm, .Astc10x6UnormSRGB,
        .Astc10x8Unorm, .Astc10x8UnormSRGB, .Astc10x10Unorm, .Astc10x10UnormSRGB:
        return 10
    case .Astc12x10Unorm, .Astc12x10UnormSRGB, .Astc12x12Unorm, .Astc12x12UnormSRGB:
        return 12
    default:
        return 1
    }
}

private func textureTexelBlockHeight(_ format: WebGPU.TextureFormat) -> UInt32 {
    switch format {
    case .Bc1RgbaUnorm, .Bc1RgbaUnormSRGB, .Bc2RgbaUnorm, .Bc2RgbaUnormSRGB,
        .Bc3RgbaUnorm, .Bc3RgbaUnormSRGB, .Bc4RUnorm, .Bc4RSnorm,
        .Bc5RgUnorm, .Bc5RgSnorm, .Bc6hRgbUfloat, .Bc6hRgbFloat,
        .Bc7RgbaUnorm, .Bc7RgbaUnormSRGB,
        .Etc2Rgb8unorm, .Etc2Rgb8unormSRGB, .Etc2Rgb8a1unorm, .Etc2Rgb8a1unormSRGB,
        .Etc2Rgba8unorm, .Etc2Rgba8unormSRGB,
        .EacR11unorm, .EacR11snorm, .EacRg11unorm, .EacRg11snorm,
        .Astc4x4Unorm, .Astc4x4UnormSRGB, .Astc5x4Unorm, .Astc5x4UnormSRGB:
        return 4
    case .Astc5x5Unorm, .Astc5x5UnormSRGB, .Astc6x5Unorm, .Astc6x5UnormSRGB,
        .Astc8x5Unorm, .Astc8x5UnormSRGB, .Astc10x5Unorm, .Astc10x5UnormSRGB:
        return 5
    case .Astc6x6Unorm, .Astc6x6UnormSRGB, .Astc8x6Unorm, .Astc8x6UnormSRGB, .Astc10x6Unorm, .Astc10x6UnormSRGB:
        return 6
    case .Astc8x8Unorm, .Astc8x8UnormSRGB, .Astc10x8Unorm, .Astc10x8UnormSRGB:
        return 8
    case .Astc10x10Unorm, .Astc10x10UnormSRGB, .Astc12x10Unorm, .Astc12x10UnormSRGB:
        return 10
    case .Astc12x12Unorm, .Astc12x12UnormSRGB:
        return 12
    default:
        return 1
    }
}

private func textureTexelBlockSize(_ format: WebGPU.TextureFormat) -> UInt32 {
    switch format {
    case .R8unorm, .R8snorm, .R8uint, .R8sint, .Stencil8:
        return 1
    case .R16unorm, .R16snorm, .R16uint, .R16sint, .R16float,
        .Rg8unorm, .Rg8snorm, .Rg8uint, .Rg8sint, .Depth16unorm:
        return 2
    case .R32float, .R32uint, .R32sint,
        .Rg16unorm, .Rg16snorm, .Rg16uint, .Rg16sint, .Rg16float,
        .Rgba8unorm, .Rgba8unormSRGB, .Rgba8snorm, .Rgba8uint, .Rgba8sint,
        .Bgra8unorm, .Bgra8unormSRGB,
        .Rgb10a2unorm, .Rg11b10ufloat, .Rgb9e5ufloat, .Rgb10a2uint,
        .Depth24plus, .Depth32float:
        return 4
    case .Rg32float, .Rg32uint, .Rg32sint,
        .Rgba16unorm, .Rgba16snorm, .Rgba16uint, .Rgba16sint, .Rgba16float,
        .Bc1RgbaUnorm, .Bc1RgbaUnormSRGB, .Bc4RUnorm, .Bc4RSnorm,
        .Etc2Rgb8unorm, .Etc2Rgb8unormSRGB, .Etc2Rgb8a1unorm, .Etc2Rgb8a1unormSRGB,
        .EacR11unorm, .EacR11snorm:
        return 8
    case .Rgba32float, .Rgba32uint, .Rgba32sint,
        .Bc2RgbaUnorm, .Bc2RgbaUnormSRGB, .Bc3RgbaUnorm, .Bc3RgbaUnormSRGB,
        .Bc5RgUnorm, .Bc5RgSnorm, .Bc6hRgbUfloat, .Bc6hRgbFloat,
        .Bc7RgbaUnorm, .Bc7RgbaUnormSRGB,
        .Etc2Rgba8unorm, .Etc2Rgba8unormSRGB, .EacRg11unorm, .EacRg11snorm,
        .Astc4x4Unorm, .Astc4x4UnormSRGB, .Astc5x4Unorm, .Astc5x4UnormSRGB,
        .Astc5x5Unorm, .Astc5x5UnormSRGB, .Astc6x5Unorm, .Astc6x5UnormSRGB,
        .Astc6x6Unorm, .Astc6x6UnormSRGB, .Astc8x5Unorm, .Astc8x5UnormSRGB,
        .Astc8x6Unorm, .Astc8x6UnormSRGB, .Astc8x8Unorm, .Astc8x8UnormSRGB,
        .Astc10x5Unorm, .Astc10x5UnormSRGB, .Astc10x6Unorm, .Astc10x6UnormSRGB,
        .Astc10x8Unorm, .Astc10x8UnormSRGB, .Astc10x10Unorm, .Astc10x10UnormSRGB,
        .Astc12x10Unorm, .Astc12x10UnormSRGB, .Astc12x12Unorm, .Astc12x12UnormSRGB:
        return 16
    case .Depth24plusStencil8, .Depth32floatStencil8:
        return 0
    @unknown default:
        return 0
    }
}

@_expose(Cxx)
func textureIsColorRenderableFormat(_ format: WebGPU.TextureFormat, device: WebGPU.Metal.Device) -> Bool {
    switch format {
    case .R8unorm, .R8uint, .R8sint,
        .R16uint, .R16sint, .R16float,
        .Rg8unorm, .Rg8uint, .Rg8sint,
        .R32float, .R32uint, .R32sint,
        .Rg16uint, .Rg16sint, .Rg16float,
        .Rgba8unorm, .Rgba8unormSRGB, .Rgba8uint, .Rgba8sint,
        .Bgra8unorm, .Bgra8unormSRGB,
        .Rgb10a2uint, .Rgb10a2unorm,
        .Rg32float, .Rg32uint, .Rg32sint,
        .Rgba16uint, .Rgba16sint, .Rgba16float,
        .Rgba32float, .Rgba32uint, .Rgba32sint:
        return true
    case .R8snorm, .Rg8snorm, .Rgba8snorm,
        .R16unorm, .R16snorm, .Rg16unorm, .Rg16snorm, .Rgba16unorm, .Rgba16snorm:
        return device.hasFeature(.TextureFormatsTier1)
    case .Rg11b10ufloat:
        return device.hasFeature(.TextureFormatsTier1) || device.hasFeature(.Rg11b10ufloatRenderable)
    default:
        return false
    }
}

@_expose(Cxx)
func textureIsRenderableFormat(_ format: WebGPU.TextureFormat, device: WebGPU.Metal.Device) -> Bool {
    textureIsColorRenderableFormat(format, device: device) || textureIsDepthOrStencilFormat(format)
}

@_expose(Cxx)
func textureSupportsMultisampling(_ format: WebGPU.TextureFormat, device: WebGPU.Metal.Device) -> Bool {
    switch format {
    case .R8unorm, .R8uint, .R8sint,
        .R16uint, .R16sint, .R16float,
        .Rg8unorm, .Rg8uint, .Rg8sint,
        .R32float,
        .Rg16uint, .Rg16sint, .Rg16float,
        .Rgba8unorm, .Rgba8unormSRGB, .Rgba8uint, .Rgba8sint,
        .Bgra8unorm, .Bgra8unormSRGB,
        .Rgb10a2unorm, .Rgb10a2uint,
        .Rgba16uint, .Rgba16sint, .Rgba16float,
        .Stencil8, .Depth16unorm, .Depth24plus, .Depth24plusStencil8, .Depth32float, .Depth32floatStencil8:
        return true
    case .R8snorm, .Rg8snorm, .Rgba8snorm,
        .R16unorm, .R16snorm, .Rg16unorm, .Rg16snorm, .Rgba16unorm, .Rgba16snorm:
        return device.hasFeature(.TextureFormatsTier1)
    case .Rg11b10ufloat:
        return device.hasFeature(.TextureFormatsTier1) || device.hasFeature(.Rg11b10ufloatRenderable)
    default:
        return false
    }
}

@_expose(Cxx)
func textureSupportsResolve(_ format: WebGPU.TextureFormat, device: WebGPU.Metal.Device) -> Bool {
    switch format {
    case .R8unorm, .R16float, .Rg8unorm, .Rg16float,
        .Rgba8unorm, .Rgba8unormSRGB, .Bgra8unorm, .Bgra8unormSRGB,
        .Rgb10a2unorm, .Rgba16float:
        return true
    case .R8snorm, .Rg8snorm, .Rgba8snorm:
        return device.hasFeature(.TextureFormatsTier1)
    case .Rg11b10ufloat:
        return device.hasFeature(.TextureFormatsTier1) || device.hasFeature(.Rg11b10ufloatRenderable)
    default:
        return false
    }
}

@_expose(Cxx)
func textureSupportsBlending(_ format: WebGPU.TextureFormat, device: WebGPU.Metal.Device) -> Bool {
    switch format {
    case .R8unorm, .Rg8unorm, .Rgba8unorm, .Rgba8unormSRGB,
        .Bgra8unorm, .Bgra8unormSRGB,
        .R16float, .Rg16float, .Rgba16float, .Rgb10a2unorm:
        return true
    case .R8snorm, .Rg8snorm, .Rgba8snorm,
        .R16unorm, .R16snorm, .Rg16unorm, .Rg16snorm, .Rgba16unorm, .Rgba16snorm:
        return device.hasFeature(.TextureFormatsTier1)
    case .Rg11b10ufloat:
        return device.hasFeature(.TextureFormatsTier1) || device.hasFeature(.Rg11b10ufloatRenderable)
    case .R32float, .Rg32float, .Rgba32float:
        return device.hasFeature(.Float32Blendable)
    default:
        return false
    }
}

@_expose(Cxx)
func textureHasStorageBindingCapability(
    _ format: WebGPU.TextureFormat,
    device: WebGPU.Metal.Device,
    hasAccess: Bool,
    access: WebGPU.StorageTextureAccess
) -> Bool {
    let isReadWrite = hasAccess && access == .ReadWrite
    let isWriteOnly = !hasAccess || access == .WriteOnly
    switch format {
    case .Rgba8unorm, .Rgba8uint, .Rgba8sint,
        .Rgba16uint, .Rgba16sint, .Rgba16float,
        .Rgba32float, .Rgba32uint, .Rgba32sint:
        return !isReadWrite || device.hasFeature(.TextureFormatsTier2)
    case .Rgba8snorm, .Rg32float, .Rg32uint, .Rg32sint:
        return !isReadWrite
    case .Bgra8unorm:
        return isWriteOnly && device.hasFeature(.Bgra8unormStorage)
    case .R32float, .R32uint, .R32sint:
        return true
    case .R8unorm, .R8uint, .R8sint, .R16float, .R16uint, .R16sint:
        return (!isReadWrite || device.hasFeature(.TextureFormatsTier2)) && device.hasFeature(.TextureFormatsTier1)
    case .R8snorm, .Rg8unorm, .Rg8snorm, .Rg8uint, .Rg8sint,
        .R16unorm, .R16snorm, .Rg16uint, .Rg16sint, .Rg16unorm, .Rg16snorm,
        .Rgba16unorm, .Rgba16snorm, .Rgb10a2uint, .Rgb10a2unorm, .Rg11b10ufloat, .Rg16float:
        return !isReadWrite && device.hasFeature(.TextureFormatsTier1)
    default:
        return false
    }
}

func textureRemoveSRGBSuffix(_ format: WebGPU.TextureFormat) -> WebGPU.TextureFormat {
    switch format {
    case .Rgba8unormSRGB: return .Rgba8unorm
    case .Bgra8unormSRGB: return .Bgra8unorm
    case .Bc1RgbaUnormSRGB: return .Bc1RgbaUnorm
    case .Bc2RgbaUnormSRGB: return .Bc2RgbaUnorm
    case .Bc3RgbaUnormSRGB: return .Bc3RgbaUnorm
    case .Bc7RgbaUnormSRGB: return .Bc7RgbaUnorm
    case .Etc2Rgb8unormSRGB: return .Etc2Rgb8unorm
    case .Etc2Rgb8a1unormSRGB: return .Etc2Rgb8a1unorm
    case .Etc2Rgba8unormSRGB: return .Etc2Rgba8unorm
    case .Astc4x4UnormSRGB: return .Astc4x4Unorm
    case .Astc5x4UnormSRGB: return .Astc5x4Unorm
    case .Astc5x5UnormSRGB: return .Astc5x5Unorm
    case .Astc6x5UnormSRGB: return .Astc6x5Unorm
    case .Astc6x6UnormSRGB: return .Astc6x6Unorm
    case .Astc8x5UnormSRGB: return .Astc8x5Unorm
    case .Astc8x6UnormSRGB: return .Astc8x6Unorm
    case .Astc8x8UnormSRGB: return .Astc8x8Unorm
    case .Astc10x5UnormSRGB: return .Astc10x5Unorm
    case .Astc10x6UnormSRGB: return .Astc10x6Unorm
    case .Astc10x8UnormSRGB: return .Astc10x8Unorm
    case .Astc10x10UnormSRGB: return .Astc10x10Unorm
    case .Astc12x10UnormSRGB: return .Astc12x10Unorm
    case .Astc12x12UnormSRGB: return .Astc12x12Unorm
    default: return format
    }
}

func texturePixelFormat(_ format: WebGPU.TextureFormat) -> MTLPixelFormat {
    switch format {
    case .R8unorm: return .r8Unorm
    case .R8snorm: return .r8Snorm
    case .R8uint: return .r8Uint
    case .R8sint: return .r8Sint
    case .R16unorm: return .r16Unorm
    case .R16snorm: return .r16Snorm
    case .R16uint: return .r16Uint
    case .R16sint: return .r16Sint
    case .R16float: return .r16Float
    case .Rg8unorm: return .rg8Unorm
    case .Rg8snorm: return .rg8Snorm
    case .Rg8uint: return .rg8Uint
    case .Rg8sint: return .rg8Sint
    case .R32float: return .r32Float
    case .R32uint: return .r32Uint
    case .R32sint: return .r32Sint
    case .Rg16unorm: return .rg16Unorm
    case .Rg16snorm: return .rg16Snorm
    case .Rg16uint: return .rg16Uint
    case .Rg16sint: return .rg16Sint
    case .Rg16float: return .rg16Float
    case .Rgba8unorm: return .rgba8Unorm
    case .Rgba8unormSRGB: return .rgba8Unorm_srgb
    case .Rgba8snorm: return .rgba8Snorm
    case .Rgba8uint: return .rgba8Uint
    case .Rgba8sint: return .rgba8Sint
    case .Bgra8unorm: return .bgra8Unorm
    case .Bgra8unormSRGB: return .bgra8Unorm_srgb
    case .Rgb10a2unorm: return .rgb10a2Unorm
    case .Rg11b10ufloat: return .rg11b10Float
    case .Rgb9e5ufloat: return .rgb9e5Float
    case .Rgb10a2uint: return .rgb10a2Uint
    case .Rg32float: return .rg32Float
    case .Rg32uint: return .rg32Uint
    case .Rg32sint: return .rg32Sint
    case .Rgba16unorm: return .rgba16Unorm
    case .Rgba16snorm: return .rgba16Snorm
    case .Rgba16uint: return .rgba16Uint
    case .Rgba16sint: return .rgba16Sint
    case .Rgba16float: return .rgba16Float
    case .Rgba32float: return .rgba32Float
    case .Rgba32uint: return .rgba32Uint
    case .Rgba32sint: return .rgba32Sint
    case .Stencil8: return .stencil8
    case .Depth16unorm: return .depth16Unorm
    case .Depth24plus, .Depth32float: return .depth32Float
    case .Depth24plusStencil8, .Depth32floatStencil8: return .depth32Float_stencil8
    case .Etc2Rgb8unorm: return .etc2_rgb8
    case .Etc2Rgb8unormSRGB: return .etc2_rgb8_srgb
    case .Etc2Rgb8a1unorm: return .etc2_rgb8a1
    case .Etc2Rgb8a1unormSRGB: return .etc2_rgb8a1_srgb
    case .Etc2Rgba8unorm: return .eac_rgba8
    case .Etc2Rgba8unormSRGB: return .eac_rgba8_srgb
    case .EacR11unorm: return .eac_r11Unorm
    case .EacR11snorm: return .eac_r11Snorm
    case .EacRg11unorm: return .eac_rg11Unorm
    case .EacRg11snorm: return .eac_rg11Snorm
    case .Astc4x4Unorm: return .astc_4x4_ldr
    case .Astc4x4UnormSRGB: return .astc_4x4_srgb
    case .Astc5x4Unorm: return .astc_5x4_ldr
    case .Astc5x4UnormSRGB: return .astc_5x4_srgb
    case .Astc5x5Unorm: return .astc_5x5_ldr
    case .Astc5x5UnormSRGB: return .astc_5x5_srgb
    case .Astc6x5Unorm: return .astc_6x5_ldr
    case .Astc6x5UnormSRGB: return .astc_6x5_srgb
    case .Astc6x6Unorm: return .astc_6x6_ldr
    case .Astc6x6UnormSRGB: return .astc_6x6_srgb
    case .Astc8x5Unorm: return .astc_8x5_ldr
    case .Astc8x5UnormSRGB: return .astc_8x5_srgb
    case .Astc8x6Unorm: return .astc_8x6_ldr
    case .Astc8x6UnormSRGB: return .astc_8x6_srgb
    case .Astc8x8Unorm: return .astc_8x8_ldr
    case .Astc8x8UnormSRGB: return .astc_8x8_srgb
    case .Astc10x5Unorm: return .astc_10x5_ldr
    case .Astc10x5UnormSRGB: return .astc_10x5_srgb
    case .Astc10x6Unorm: return .astc_10x6_ldr
    case .Astc10x6UnormSRGB: return .astc_10x6_srgb
    case .Astc10x8Unorm: return .astc_10x8_ldr
    case .Astc10x8UnormSRGB: return .astc_10x8_srgb
    case .Astc10x10Unorm: return .astc_10x10_ldr
    case .Astc10x10UnormSRGB: return .astc_10x10_srgb
    case .Astc12x10Unorm: return .astc_12x10_ldr
    case .Astc12x10UnormSRGB: return .astc_12x10_srgb
    case .Astc12x12Unorm: return .astc_12x12_ldr
    case .Astc12x12UnormSRGB: return .astc_12x12_srgb
    #if !WTF_PLATFORM_WATCHOS
    case .Bc1RgbaUnorm: return .bc1_rgba
    case .Bc1RgbaUnormSRGB: return .bc1_rgba_srgb
    case .Bc2RgbaUnorm: return .bc2_rgba
    case .Bc2RgbaUnormSRGB: return .bc2_rgba_srgb
    case .Bc3RgbaUnorm: return .bc3_rgba
    case .Bc3RgbaUnormSRGB: return .bc3_rgba_srgb
    case .Bc4RUnorm: return .bc4_rUnorm
    case .Bc4RSnorm: return .bc4_rSnorm
    case .Bc5RgUnorm: return .bc5_rgUnorm
    case .Bc5RgSnorm: return .bc5_rgSnorm
    case .Bc6hRgbUfloat: return .bc6H_rgbuFloat
    case .Bc6hRgbFloat: return .bc6H_rgbFloat
    case .Bc7RgbaUnorm: return .bc7_rgbaUnorm
    case .Bc7RgbaUnormSRGB: return .bc7_rgbaUnorm_srgb
    #else
    case .Bc1RgbaUnorm, .Bc1RgbaUnormSRGB, .Bc2RgbaUnorm, .Bc2RgbaUnormSRGB,
        .Bc3RgbaUnorm, .Bc3RgbaUnormSRGB, .Bc4RUnorm, .Bc4RSnorm,
        .Bc5RgUnorm, .Bc5RgSnorm, .Bc6hRgbUfloat, .Bc6hRgbFloat,
        .Bc7RgbaUnorm, .Bc7RgbaUnormSRGB:
        return .invalid
    #endif
    @unknown default:
        return .invalid
    }
}

private func texturePhysicalExtent(
    _ dimension: WebGPU.TextureDimension,
    format: WebGPU.TextureFormat,
    logicalExtent: WebGPU.Extent3D
) -> WebGPU.Extent3D {
    let blockWidth = textureTexelBlockWidth(format)
    let blockHeight = textureTexelBlockHeight(format)
    if blockWidth == 0 || blockHeight == 0 {
        return WebGPU.Extent3D(width: 1, height: 1, depthOrArrayLayers: 1)
    }
    switch dimension {
    case ._1d:
        return WebGPU.Extent3D(
            width: roundUpMultiple(blockWidth, logicalExtent.width),
            height: 1,
            depthOrArrayLayers: logicalExtent.depthOrArrayLayers
        )
    case ._2d, ._3d:
        return WebGPU.Extent3D(
            width: roundUpMultiple(blockWidth, logicalExtent.width),
            height: roundUpMultiple(blockHeight, logicalExtent.height),
            depthOrArrayLayers: logicalExtent.depthOrArrayLayers
        )
    @unknown default:
        return logicalExtent
    }
}

@_expose(Cxx)
func textureLogicalMiplevelExtent(_ texture: WebGPU.Metal.Texture, mipLevel: UInt32) -> WebGPU.Extent3D {
    texture.logicalMiplevelExtentSwift(mipLevel: mipLevel)
}

@_expose(Cxx)
func textureSetLabel(_ texture: WebGPU.Metal.Texture, label: NSString?) {
    texture.setLabelSwift(label)
}

extension WebGPU.Metal.Texture {
    func setLabelSwift(_ label: NSString?) {
        m_texture?.label = label as Swift.String?
    }

    func logicalMiplevelExtentSwift(mipLevel: UInt32) -> WebGPU.Extent3D {
        switch m_dimension {
        case ._1d:
            return WebGPU.Extent3D(
                width: max(1, m_width >> mipLevel),
                height: 1,
                depthOrArrayLayers: m_depthOrArrayLayers
            )
        case ._2d:
            return WebGPU.Extent3D(
                width: max(1, m_width >> mipLevel),
                height: max(1, m_height >> mipLevel),
                depthOrArrayLayers: m_depthOrArrayLayers
            )
        case ._3d:
            return WebGPU.Extent3D(
                width: max(1, m_width >> mipLevel),
                height: max(1, m_height >> mipLevel),
                depthOrArrayLayers: max(1, m_depthOrArrayLayers >> mipLevel)
            )
        @unknown default:
            preconditionFailure("Unknown WebGPU.TextureDimension")
        }
    }
}

@_expose(Cxx)
func textureErrorValidatingImageCopyTexture(
    _ texture: WebGPU.Metal.Texture,
    mipLevel: UInt32,
    originX: UInt32,
    originY: UInt32,
    copySize: WebGPU.Extent3D
) -> NSString? {
    let format = texture.format()
    let blockWidth = textureTexelBlockWidth(format)
    let blockHeight = textureTexelBlockHeight(format)

    if !texture.isValid() {
        return "imageCopyTexture is not valid"
    }
    if mipLevel >= texture.mipLevelCount() {
        return
            "imageCopyTexture mip level(\(mipLevel)) is greater than or equal to the mipLevelCount(\(texture.mipLevelCount())) in the texture"
            as NSString
    }
    if originX % blockWidth != 0 {
        return "imageCopyTexture.origin.x(\(originX)) is not a multiple of the texture blockWidth(\(blockWidth))" as NSString
    }
    if originY % blockHeight != 0 {
        return "imageCopyTexture.origin.y(\(originY)) is not a multiple of the texture blockHeight(\(blockHeight))" as NSString
    }
    if textureIsDepthOrStencilFormat(format) || texture.sampleCount() > 1 {
        let logical = texture.logicalMiplevelExtentSwift(mipLevel: mipLevel)
        let subresourceSize = texturePhysicalExtent(texture.dimension(), format: format, logicalExtent: logical)
        if subresourceSize.width != copySize.width || (copySize.height > 1 && subresourceSize.height != copySize.height) {
            return
                "subresourceSize.width(\(subresourceSize.width)) != copySize.width(\(copySize.width)) || subresourceSize.height(\(subresourceSize.height)) != copySize.height(\(copySize.height)) || subresourceSize.depthOrArrayLayers(\(subresourceSize.depthOrArrayLayers)) != copySize.depthOrArrayLayers(\(copySize.depthOrArrayLayers))"
                as NSString
        }
    }
    return nil
}

@_expose(Cxx)
func textureErrorValidatingTextureCopyRange(
    _ texture: WebGPU.Metal.Texture,
    mipLevel: UInt32,
    originX: UInt32,
    originY: UInt32,
    originZ: UInt32,
    copySize: WebGPU.Extent3D
) -> NSString? {
    let format = texture.format()
    let blockWidth = textureTexelBlockWidth(format)
    let blockHeight = textureTexelBlockHeight(format)
    let logical = texture.logicalMiplevelExtentSwift(mipLevel: mipLevel)
    let subresourceSize = texturePhysicalExtent(texture.dimension(), format: format, logicalExtent: logical)

    let (endX, ovX) = originX.addingReportingOverflow(copySize.width)
    if ovX || endX > subresourceSize.width {
        return "endX(\(ovX ? UInt32.max : endX)) > subresourceSize.width(\(subresourceSize.width))" as NSString
    }
    let (endY, ovY) = originY.addingReportingOverflow(copySize.height)
    if ovY || endY > subresourceSize.height {
        return "endY(\(ovY ? UInt32.max : endY)) > subresourceSize.height(\(subresourceSize.height))" as NSString
    }
    let (endZ, ovZ) = originZ.addingReportingOverflow(copySize.depthOrArrayLayers)
    if ovZ || endZ > subresourceSize.depthOrArrayLayers {
        return "endZ(\(ovZ ? UInt32.max : endZ)) > subresourceSize.depthOrArrayLayers(\(subresourceSize.depthOrArrayLayers))" as NSString
    }
    if copySize.width % blockWidth != 0 {
        return "copySize.width(\(copySize.width)) is not divisible by blockWidth(\(blockWidth))" as NSString
    }
    if copySize.height % blockHeight != 0 {
        return "copySize.height(\(copySize.height)) is not divisible by blockHeight(\(blockHeight))" as NSString
    }
    return nil
}

@_expose(Cxx)
func textureErrorValidatingLinearTextureData(
    offset: UInt64,
    hasBytesPerRow: Bool,
    bytesPerRowValue: UInt32,
    hasRowsPerImage: Bool,
    rowsPerImageValue: UInt32,
    byteSize: UInt64,
    format: WebGPU.TextureFormat,
    copyExtent: WebGPU.Extent3D
) -> NSString? {
    let undefinedStride = UInt32.max
    let blockWidth = textureTexelBlockWidth(format)
    let blockHeight = textureTexelBlockHeight(format)
    let blockSize = textureTexelBlockSize(format)

    let bytesPerRow = hasBytesPerRow ? bytesPerRowValue : undefinedStride
    let rowsPerImage = hasRowsPerImage ? rowsPerImageValue : undefinedStride

    if copyExtent.width % blockWidth != 0 {
        return "GPUTexture.validateLinearTextureData: copyExtent.width(\(copyExtent.width)) is not divisible by blockWidth(\(blockWidth))"
            as NSString
    }
    let widthInBlocks = copyExtent.width / blockWidth

    if copyExtent.height % blockHeight != 0 {
        return
            "GPUTexture.validateLinearTextureData: copyExtent.height(\(copyExtent.height)) is not divisible by blockHeight(\(blockHeight))"
            as NSString
    }
    let heightInBlocks = copyExtent.height / blockHeight

    let (bytesInLastRow, ovLastRow) = UInt64(blockSize).multipliedReportingOverflow(by: UInt64(widthInBlocks))
    if ovLastRow {
        return "GPUTexture.validateLinearTextureData: bytesInLastRow = blockSize(\(blockSize) + widthInBlocks(\(widthInBlocks)) overflowed"
            as NSString
    }

    if heightInBlocks > 1 && bytesPerRow == undefinedStride {
        return
            "GPUTexture.validateLinearTextureData: bytesPerRow is undefined, but heightInBlocks(\(heightInBlocks)) > 1, this is not allowed"
            as NSString
    }

    if copyExtent.depthOrArrayLayers > 1 && (bytesPerRow == undefinedStride || rowsPerImage == undefinedStride) {
        return
            "GPUTexture.validateLinearTextureData: depthOrArrayLayers(\(copyExtent.depthOrArrayLayers)) > 1 but bytesPerRow(\(bytesPerRow)) or rowsPerImage(\(rowsPerImage)) is undefined, this is not allowed"
            as NSString
    }

    if bytesPerRow != undefinedStride && UInt64(bytesPerRow) < bytesInLastRow {
        return "GPUTexture.validateLinearTextureData: bytesPerRow(\(bytesPerRow)) is less than bytesInLastRow(\(bytesInLastRow))"
            as NSString
    }

    if rowsPerImage != undefinedStride && rowsPerImage < heightInBlocks {
        return "GPUTexture.validateLinearTextureData: rowsPerImage(\(rowsPerImage)) is less than heightInBlocks(\(heightInBlocks))"
            as NSString
    }

    var requiredBytesInCopy: UInt64 = 0
    var requiredOverflow = false

    if copyExtent.depthOrArrayLayers > 1 {
        let (bytesPerImage, ov1) = UInt64(bytesPerRow).multipliedReportingOverflow(by: UInt64(rowsPerImage))
        let (bytesBeforeLastImage, ov2) = bytesPerImage.multipliedReportingOverflow(by: UInt64(copyExtent.depthOrArrayLayers - 1))
        let (sum1, ov3) = requiredBytesInCopy.addingReportingOverflow(bytesBeforeLastImage)
        requiredBytesInCopy = sum1
        requiredOverflow = requiredOverflow || ov1 || ov2 || ov3
    }

    if copyExtent.depthOrArrayLayers > 0 {
        if heightInBlocks > 1 {
            let (rowsBytes, ov1) = UInt64(bytesPerRow).multipliedReportingOverflow(by: UInt64(heightInBlocks - 1))
            let (sum2, ov2) = requiredBytesInCopy.addingReportingOverflow(rowsBytes)
            requiredBytesInCopy = sum2
            requiredOverflow = requiredOverflow || ov1 || ov2
        }
        if heightInBlocks > 0 {
            let (sum3, ov3) = requiredBytesInCopy.addingReportingOverflow(bytesInLastRow)
            requiredBytesInCopy = sum3
            requiredOverflow = requiredOverflow || ov3
        }
    }

    let (end, ovEnd) = offset.addingReportingOverflow(requiredBytesInCopy)
    if requiredOverflow || ovEnd {
        return
            "GPUTexture.validateLinearTextureData: layout.offset(\(offset)) + requiredBytesInCopy(\(requiredOverflow ? UInt64.max : requiredBytesInCopy)) overflows"
            as NSString
    }

    if end > byteSize {
        return "GPUTexture.validateLinearTextureData: (layout.offset + requiredBytesInCopy)(\(end)) is less than byteSize(\(byteSize))"
            as NSString
    }

    return nil
}
