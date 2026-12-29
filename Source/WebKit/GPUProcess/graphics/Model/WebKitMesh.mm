/*
 * Copyright (c) 2025 Apple Inc. All rights reserved.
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
#import "WebKitMesh.h"

#import "ModelTypes.h"

#import <WebCore/IOSurface.h>
#import <WebCore/ProcessIdentity.h>
#import <pal/spi/cf/CoreVideoSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/CheckedArithmetic.h>
#import <wtf/CompletionHandler.h>
#import <wtf/MathExtras.h>
#import <wtf/RunLoop.h>
#import <wtf/SHA1.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/spi/cocoa/IOSurfaceSPI.h>
#import <wtf/threads/BinarySemaphore.h>

#import "WebKitSwiftSoftLink.h"

namespace WebModel {

#if ENABLE(GPU_PROCESS_MODEL)

static RetainPtr<WKBridgeTypedResourceId> convert(const TypedResourceId& update)
{
    return adoptNS([WebKit::allocWKBridgeTypedResourceIdInstance() initWithValue:adoptNS([[NSUUID alloc] initWithUUIDString:update.value.createNSString().get()]).get() path:update.path.createNSString().get() hashValue:update.hashValue]);
}

// Helper conversion functions from WebGPU types to Metal types
static WKBridgeVertexSemantic toMetal(VertexSemantic semantic)
{
    switch (semantic) {
    case VertexSemantic::Position:
        return WKBridgeVertexSemanticPosition;
    case VertexSemantic::Color:
        return WKBridgeVertexSemanticColor;
    case VertexSemantic::Normal:
        return WKBridgeVertexSemanticNormal;
    case VertexSemantic::Tangent:
        return WKBridgeVertexSemanticTangent;
    case VertexSemantic::Bitangent:
        return WKBridgeVertexSemanticBitangent;
    case VertexSemantic::UV0:
        return WKBridgeVertexSemanticUV0;
    case VertexSemantic::UV1:
        return WKBridgeVertexSemanticUV1;
    case VertexSemantic::UV2:
        return WKBridgeVertexSemanticUV2;
    case VertexSemantic::UV3:
        return WKBridgeVertexSemanticUV3;
    case VertexSemantic::UV4:
        return WKBridgeVertexSemanticUV4;
    case VertexSemantic::UV5:
        return WKBridgeVertexSemanticUV5;
    case VertexSemantic::UV6:
        return WKBridgeVertexSemanticUV6;
    case VertexSemantic::UV7:
        return WKBridgeVertexSemanticUV7;
    case VertexSemantic::Unspecified:
        return WKBridgeVertexSemanticUnspecified;
    }
}

static MTLVertexFormat toMetal(::WebGPU::VertexFormat format)
{
    switch (format) {
    case ::WebGPU::VertexFormat::Uint8:
        return MTLVertexFormatUChar;
    case ::WebGPU::VertexFormat::Uint8x2:
        return MTLVertexFormatUChar2;
    case ::WebGPU::VertexFormat::Uint8x4:
        return MTLVertexFormatUChar4;
    case ::WebGPU::VertexFormat::Sint8:
        return MTLVertexFormatChar;
    case ::WebGPU::VertexFormat::Sint8x2:
        return MTLVertexFormatChar2;
    case ::WebGPU::VertexFormat::Sint8x4:
        return MTLVertexFormatChar4;
    case ::WebGPU::VertexFormat::Unorm8:
        return MTLVertexFormatUCharNormalized;
    case ::WebGPU::VertexFormat::Unorm8x2:
        return MTLVertexFormatUChar2Normalized;
    case ::WebGPU::VertexFormat::Unorm8x4:
        return MTLVertexFormatUChar4Normalized;
    case ::WebGPU::VertexFormat::Snorm8:
        return MTLVertexFormatCharNormalized;
    case ::WebGPU::VertexFormat::Snorm8x2:
        return MTLVertexFormatChar2Normalized;
    case ::WebGPU::VertexFormat::Snorm8x4:
        return MTLVertexFormatChar4Normalized;
    case ::WebGPU::VertexFormat::Uint16:
        return MTLVertexFormatUShort;
    case ::WebGPU::VertexFormat::Uint16x2:
        return MTLVertexFormatUShort2;
    case ::WebGPU::VertexFormat::Uint16x4:
        return MTLVertexFormatUShort4;
    case ::WebGPU::VertexFormat::Sint16:
        return MTLVertexFormatShort;
    case ::WebGPU::VertexFormat::Sint16x2:
        return MTLVertexFormatShort2;
    case ::WebGPU::VertexFormat::Sint16x4:
        return MTLVertexFormatShort4;
    case ::WebGPU::VertexFormat::Unorm16:
        return MTLVertexFormatUShortNormalized;
    case ::WebGPU::VertexFormat::Unorm16x2:
        return MTLVertexFormatUShort2Normalized;
    case ::WebGPU::VertexFormat::Unorm16x4:
        return MTLVertexFormatUShort4Normalized;
    case ::WebGPU::VertexFormat::Snorm16:
        return MTLVertexFormatShortNormalized;
    case ::WebGPU::VertexFormat::Snorm16x2:
        return MTLVertexFormatShort2Normalized;
    case ::WebGPU::VertexFormat::Snorm16x4:
        return MTLVertexFormatShort4Normalized;
    case ::WebGPU::VertexFormat::Float16:
        return MTLVertexFormatHalf;
    case ::WebGPU::VertexFormat::Float16x2:
        return MTLVertexFormatHalf2;
    case ::WebGPU::VertexFormat::Float16x4:
        return MTLVertexFormatHalf4;
    case ::WebGPU::VertexFormat::Float32:
        return MTLVertexFormatFloat;
    case ::WebGPU::VertexFormat::Float32x2:
        return MTLVertexFormatFloat2;
    case ::WebGPU::VertexFormat::Float32x3:
        return MTLVertexFormatFloat3;
    case ::WebGPU::VertexFormat::Float32x4:
        return MTLVertexFormatFloat4;
    case ::WebGPU::VertexFormat::Uint32:
        return MTLVertexFormatUInt;
    case ::WebGPU::VertexFormat::Uint32x2:
        return MTLVertexFormatUInt2;
    case ::WebGPU::VertexFormat::Uint32x3:
        return MTLVertexFormatUInt3;
    case ::WebGPU::VertexFormat::Uint32x4:
        return MTLVertexFormatUInt4;
    case ::WebGPU::VertexFormat::Sint32:
        return MTLVertexFormatInt;
    case ::WebGPU::VertexFormat::Sint32x2:
        return MTLVertexFormatInt2;
    case ::WebGPU::VertexFormat::Sint32x3:
        return MTLVertexFormatInt3;
    case ::WebGPU::VertexFormat::Sint32x4:
        return MTLVertexFormatInt4;
    case ::WebGPU::VertexFormat::Snorm1010102:
        return MTLVertexFormatInt1010102Normalized;
    case ::WebGPU::VertexFormat::Unorm1010102:
        return MTLVertexFormatUInt1010102Normalized;
    case ::WebGPU::VertexFormat::Unorm8x4Bgra:
        return MTLVertexFormatUChar4Normalized_BGRA;
    }
}

static MTLTextureType toMetal(::WebGPU::TextureViewDimension dimension)
{
    switch (dimension) {
    case ::WebGPU::TextureViewDimension::_1d:
        return MTLTextureType1D;
    case ::WebGPU::TextureViewDimension::_2d:
        return MTLTextureType2D;
    case ::WebGPU::TextureViewDimension::_2dArray:
        return MTLTextureType2DArray;
    case ::WebGPU::TextureViewDimension::Cube:
        return MTLTextureTypeCube;
    case ::WebGPU::TextureViewDimension::CubeArray:
        return MTLTextureTypeCubeArray;
    case ::WebGPU::TextureViewDimension::_3d:
        return MTLTextureType3D;
    }
}

static MTLTextureUsage toMetal(OptionSet<::WebGPU::TextureUsage> flags)
{
    MTLTextureUsage usage = 0;

    if (flags.contains(::WebGPU::TextureUsage::TextureBinding))
        usage |= MTLTextureUsageShaderRead;
    if (flags.contains(::WebGPU::TextureUsage::StorageBinding))
        usage |= MTLTextureUsageShaderWrite;
    if (flags.contains(::WebGPU::TextureUsage::RenderAttachment))
        usage |= MTLTextureUsageRenderTarget;
    if (flags.contains(::WebGPU::TextureUsage::CopySource) || flags.contains(::WebGPU::TextureUsage::CopyDestination))
        usage |= MTLTextureUsagePixelFormatView;

    return usage;
}

static MTLPrimitiveType toMetal(::WebGPU::PrimitiveTopology topology)
{
    switch (topology) {
    case ::WebGPU::PrimitiveTopology::PointList:
        return MTLPrimitiveTypePoint;
    case ::WebGPU::PrimitiveTopology::LineList:
        return MTLPrimitiveTypeLine;
    case ::WebGPU::PrimitiveTopology::LineStrip:
        return MTLPrimitiveTypeLineStrip;
    case ::WebGPU::PrimitiveTopology::TriangleList:
        return MTLPrimitiveTypeTriangle;
    case ::WebGPU::PrimitiveTopology::TriangleStrip:
        return MTLPrimitiveTypeTriangleStrip;
    }
}

static MTLIndexType toMetal(WebModel::IndexType indexType)
{
    switch (indexType) {
    case WebModel::IndexType::UInt16:
        return MTLIndexTypeUInt16;
    case WebModel::IndexType::UInt32:
        return MTLIndexTypeUInt32;
    }
}

static MTLVertexStepFunction toMetal(WebModel::VertexStepFunction stepFunction)
{
    switch (stepFunction) {
    case WebModel::VertexStepFunction::Constant:
        return MTLVertexStepFunctionConstant;
    case WebModel::VertexStepFunction::PerVertex:
        return MTLVertexStepFunctionPerVertex;
    case WebModel::VertexStepFunction::PerInstance:
        return MTLVertexStepFunctionPerInstance;
    case WebModel::VertexStepFunction::PerPatch:
        return MTLVertexStepFunctionPerPatch;
    case WebModel::VertexStepFunction::PerPatchControlPoint:
        return MTLVertexStepFunctionPerPatchControlPoint;
    }
}

static MTLPixelFormat toMetal(::WebGPU::TextureFormat textureFormat)
{
    switch (textureFormat) {
    case ::WebGPU::TextureFormat::R8unorm:
        return MTLPixelFormatR8Unorm;
    case ::WebGPU::TextureFormat::R8snorm:
        return MTLPixelFormatR8Snorm;
    case ::WebGPU::TextureFormat::R8uint:
        return MTLPixelFormatR8Uint;
    case ::WebGPU::TextureFormat::R8sint:
        return MTLPixelFormatR8Sint;
    case ::WebGPU::TextureFormat::R16unorm:
        return MTLPixelFormatR16Unorm;
    case ::WebGPU::TextureFormat::R16snorm:
        return MTLPixelFormatR16Snorm;
    case ::WebGPU::TextureFormat::R16uint:
        return MTLPixelFormatR16Uint;
    case ::WebGPU::TextureFormat::R16sint:
        return MTLPixelFormatR16Sint;
    case ::WebGPU::TextureFormat::R16float:
        return MTLPixelFormatR16Float;
    case ::WebGPU::TextureFormat::Rg8unorm:
        return MTLPixelFormatRG8Unorm;
    case ::WebGPU::TextureFormat::Rg8snorm:
        return MTLPixelFormatRG8Snorm;
    case ::WebGPU::TextureFormat::Rg8uint:
        return MTLPixelFormatRG8Uint;
    case ::WebGPU::TextureFormat::Rg8sint:
        return MTLPixelFormatRG8Sint;
    case ::WebGPU::TextureFormat::R32float:
        return MTLPixelFormatR32Float;
    case ::WebGPU::TextureFormat::R32uint:
        return MTLPixelFormatR32Uint;
    case ::WebGPU::TextureFormat::R32sint:
        return MTLPixelFormatR32Sint;
    case ::WebGPU::TextureFormat::Rg16unorm:
        return MTLPixelFormatRG16Unorm;
    case ::WebGPU::TextureFormat::Rg16snorm:
        return MTLPixelFormatRG16Snorm;
    case ::WebGPU::TextureFormat::Rg16uint:
        return MTLPixelFormatRG16Uint;
    case ::WebGPU::TextureFormat::Rg16sint:
        return MTLPixelFormatRG16Sint;
    case ::WebGPU::TextureFormat::Rg16float:
        return MTLPixelFormatRG16Float;
    case ::WebGPU::TextureFormat::Rgba8unorm:
        return MTLPixelFormatRGBA8Unorm;
    case ::WebGPU::TextureFormat::Rgba8unormSRGB:
        return MTLPixelFormatRGBA8Unorm_sRGB;
    case ::WebGPU::TextureFormat::Rgba8snorm:
        return MTLPixelFormatRGBA8Snorm;
    case ::WebGPU::TextureFormat::Rgba8uint:
        return MTLPixelFormatRGBA8Uint;
    case ::WebGPU::TextureFormat::Rgba8sint:
        return MTLPixelFormatRGBA8Sint;
    case ::WebGPU::TextureFormat::Bgra8unorm:
        return MTLPixelFormatBGRA8Unorm;
    case ::WebGPU::TextureFormat::Bgra8unormSRGB:
        return MTLPixelFormatBGRA8Unorm_sRGB;
    case ::WebGPU::TextureFormat::Rgb10a2unorm:
        return MTLPixelFormatRGB10A2Unorm;
    case ::WebGPU::TextureFormat::Rg11b10ufloat:
        return MTLPixelFormatRG11B10Float;
    case ::WebGPU::TextureFormat::Rgb9e5ufloat:
        return MTLPixelFormatRGB9E5Float;
    case ::WebGPU::TextureFormat::Rgb10a2uint:
        return MTLPixelFormatRGB10A2Uint;
    case ::WebGPU::TextureFormat::Rg32float:
        return MTLPixelFormatRG32Float;
    case ::WebGPU::TextureFormat::Rg32uint:
        return MTLPixelFormatRG32Uint;
    case ::WebGPU::TextureFormat::Rg32sint:
        return MTLPixelFormatRG32Sint;
    case ::WebGPU::TextureFormat::Rgba16unorm:
        return MTLPixelFormatRGBA16Unorm;
    case ::WebGPU::TextureFormat::Rgba16snorm:
        return MTLPixelFormatRGBA16Snorm;
    case ::WebGPU::TextureFormat::Rgba16uint:
        return MTLPixelFormatRGBA16Uint;
    case ::WebGPU::TextureFormat::Rgba16sint:
        return MTLPixelFormatRGBA16Sint;
    case ::WebGPU::TextureFormat::Rgba16float:
        return MTLPixelFormatRGBA16Float;
    case ::WebGPU::TextureFormat::Rgba32float:
        return MTLPixelFormatRGBA32Float;
    case ::WebGPU::TextureFormat::Rgba32uint:
        return MTLPixelFormatRGBA32Uint;
    case ::WebGPU::TextureFormat::Rgba32sint:
        return MTLPixelFormatRGBA32Sint;
    case ::WebGPU::TextureFormat::Stencil8:
        return MTLPixelFormatStencil8;
    case ::WebGPU::TextureFormat::Depth16unorm:
        return MTLPixelFormatDepth16Unorm;
    case ::WebGPU::TextureFormat::Depth24plus:
        return MTLPixelFormatDepth32Float;
    case ::WebGPU::TextureFormat::Depth24plusStencil8:
        return MTLPixelFormatDepth32Float_Stencil8;
    case ::WebGPU::TextureFormat::Depth32float:
        return MTLPixelFormatDepth32Float;
    case ::WebGPU::TextureFormat::Depth32floatStencil8:
        return MTLPixelFormatDepth32Float_Stencil8;
    case ::WebGPU::TextureFormat::Bc1RgbaUnorm:
        return MTLPixelFormatBC1_RGBA;
    case ::WebGPU::TextureFormat::Bc1RgbaUnormSRGB:
        return MTLPixelFormatBC1_RGBA_sRGB;
    case ::WebGPU::TextureFormat::Bc2RgbaUnorm:
        return MTLPixelFormatBC2_RGBA;
    case ::WebGPU::TextureFormat::Bc2RgbaUnormSRGB:
        return MTLPixelFormatBC2_RGBA_sRGB;
    case ::WebGPU::TextureFormat::Bc3RgbaUnorm:
        return MTLPixelFormatBC3_RGBA;
    case ::WebGPU::TextureFormat::Bc3RgbaUnormSRGB:
        return MTLPixelFormatBC3_RGBA_sRGB;
    case ::WebGPU::TextureFormat::Bc4RUnorm:
        return MTLPixelFormatBC4_RUnorm;
    case ::WebGPU::TextureFormat::Bc4RSnorm:
        return MTLPixelFormatBC4_RSnorm;
    case ::WebGPU::TextureFormat::Bc5RgUnorm:
        return MTLPixelFormatBC5_RGUnorm;
    case ::WebGPU::TextureFormat::Bc5RgSnorm:
        return MTLPixelFormatBC5_RGSnorm;
    case ::WebGPU::TextureFormat::Bc6hRgbUfloat:
        return MTLPixelFormatBC6H_RGBUfloat;
    case ::WebGPU::TextureFormat::Bc6hRgbFloat:
        return MTLPixelFormatBC6H_RGBFloat;
    case ::WebGPU::TextureFormat::Bc7RgbaUnorm:
        return MTLPixelFormatBC7_RGBAUnorm;
    case ::WebGPU::TextureFormat::Bc7RgbaUnormSRGB:
        return MTLPixelFormatBC7_RGBAUnorm_sRGB;
    case ::WebGPU::TextureFormat::Etc2Rgb8unorm:
        return MTLPixelFormatETC2_RGB8;
    case ::WebGPU::TextureFormat::Etc2Rgb8unormSRGB:
        return MTLPixelFormatETC2_RGB8_sRGB;
    case ::WebGPU::TextureFormat::Etc2Rgb8a1unorm:
        return MTLPixelFormatETC2_RGB8A1;
    case ::WebGPU::TextureFormat::Etc2Rgb8a1unormSRGB:
        return MTLPixelFormatETC2_RGB8A1_sRGB;
    case ::WebGPU::TextureFormat::Etc2Rgba8unorm:
        return MTLPixelFormatEAC_RGBA8;
    case ::WebGPU::TextureFormat::Etc2Rgba8unormSRGB:
        return MTLPixelFormatEAC_RGBA8_sRGB;
    case ::WebGPU::TextureFormat::EacR11unorm:
        return MTLPixelFormatEAC_R11Unorm;
    case ::WebGPU::TextureFormat::EacR11snorm:
        return MTLPixelFormatEAC_R11Snorm;
    case ::WebGPU::TextureFormat::EacRg11unorm:
        return MTLPixelFormatEAC_RG11Unorm;
    case ::WebGPU::TextureFormat::EacRg11snorm:
        return MTLPixelFormatEAC_RG11Snorm;
    case ::WebGPU::TextureFormat::Astc4x4Unorm:
        return MTLPixelFormatASTC_4x4_LDR;
    case ::WebGPU::TextureFormat::Astc4x4UnormSRGB:
        return MTLPixelFormatASTC_4x4_sRGB;
    case ::WebGPU::TextureFormat::Astc5x4Unorm:
        return MTLPixelFormatASTC_5x4_LDR;
    case ::WebGPU::TextureFormat::Astc5x4UnormSRGB:
        return MTLPixelFormatASTC_5x4_sRGB;
    case ::WebGPU::TextureFormat::Astc5x5Unorm:
        return MTLPixelFormatASTC_5x5_LDR;
    case ::WebGPU::TextureFormat::Astc5x5UnormSRGB:
        return MTLPixelFormatASTC_5x5_sRGB;
    case ::WebGPU::TextureFormat::Astc6x5Unorm:
        return MTLPixelFormatASTC_6x5_LDR;
    case ::WebGPU::TextureFormat::Astc6x5UnormSRGB:
        return MTLPixelFormatASTC_6x5_sRGB;
    case ::WebGPU::TextureFormat::Astc6x6Unorm:
        return MTLPixelFormatASTC_6x6_LDR;
    case ::WebGPU::TextureFormat::Astc6x6UnormSRGB:
        return MTLPixelFormatASTC_6x6_sRGB;
    case ::WebGPU::TextureFormat::Astc8x5Unorm:
        return MTLPixelFormatASTC_8x5_LDR;
    case ::WebGPU::TextureFormat::Astc8x5UnormSRGB:
        return MTLPixelFormatASTC_8x5_sRGB;
    case ::WebGPU::TextureFormat::Astc8x6Unorm:
        return MTLPixelFormatASTC_8x6_LDR;
    case ::WebGPU::TextureFormat::Astc8x6UnormSRGB:
        return MTLPixelFormatASTC_8x6_sRGB;
    case ::WebGPU::TextureFormat::Astc8x8Unorm:
        return MTLPixelFormatASTC_8x8_LDR;
    case ::WebGPU::TextureFormat::Astc8x8UnormSRGB:
        return MTLPixelFormatASTC_8x8_sRGB;
    case ::WebGPU::TextureFormat::Astc10x5Unorm:
        return MTLPixelFormatASTC_10x5_LDR;
    case ::WebGPU::TextureFormat::Astc10x5UnormSRGB:
        return MTLPixelFormatASTC_10x5_sRGB;
    case ::WebGPU::TextureFormat::Astc10x6Unorm:
        return MTLPixelFormatASTC_10x6_LDR;
    case ::WebGPU::TextureFormat::Astc10x6UnormSRGB:
        return MTLPixelFormatASTC_10x6_sRGB;
    case ::WebGPU::TextureFormat::Astc10x8Unorm:
        return MTLPixelFormatASTC_10x8_LDR;
    case ::WebGPU::TextureFormat::Astc10x8UnormSRGB:
        return MTLPixelFormatASTC_10x8_sRGB;
    case ::WebGPU::TextureFormat::Astc10x10Unorm:
        return MTLPixelFormatASTC_10x10_LDR;
    case ::WebGPU::TextureFormat::Astc10x10UnormSRGB:
        return MTLPixelFormatASTC_10x10_sRGB;
    case ::WebGPU::TextureFormat::Astc12x10Unorm:
        return MTLPixelFormatASTC_12x10_LDR;
    case ::WebGPU::TextureFormat::Astc12x10UnormSRGB:
        return MTLPixelFormatASTC_12x10_sRGB;
    case ::WebGPU::TextureFormat::Astc12x12Unorm:
        return MTLPixelFormatASTC_12x12_LDR;
    case ::WebGPU::TextureFormat::Astc12x12UnormSRGB:
        return MTLPixelFormatASTC_12x12_sRGB;
    }
}

static WKBridgeConstant convert(const Constant constant)
{
    switch (constant) {
    case Constant::kBool:
        return WKBridgeConstantBool;
    case Constant::kUchar:
        return WKBridgeConstantUchar;
    case Constant::kInt:
        return WKBridgeConstantInt;
    case Constant::kUint:
        return WKBridgeConstantUint;
    case Constant::kHalf:
        return WKBridgeConstantHalf;
    case Constant::kFloat:
        return WKBridgeConstantFloat;
    case Constant::kTimecode:
        return WKBridgeConstantTimecode;
    case Constant::kString:
        return WKBridgeConstantString;
    case Constant::kToken:
        return WKBridgeConstantToken;
    case Constant::kAsset:
        return WKBridgeConstantAsset;
    case Constant::kMatrix2f:
        return WKBridgeConstantMatrix2f;
    case Constant::kMatrix3f:
        return WKBridgeConstantMatrix3f;
    case Constant::kMatrix4f:
        return WKBridgeConstantMatrix4f;
    case Constant::kMatrix2h:
        return WKBridgeConstantMatrix2h;
    case Constant::kMatrix3h:
        return WKBridgeConstantMatrix3h;
    case Constant::kMatrix4h:
        return WKBridgeConstantMatrix4h;
    case Constant::kQuatf:
        return WKBridgeConstantQuatf;
    case Constant::kQuath:
        return WKBridgeConstantQuath;
    case Constant::kFloat2:
        return WKBridgeConstantFloat2;
    case Constant::kHalf2:
        return WKBridgeConstantHalf2;
    case Constant::kInt2:
        return WKBridgeConstantInt2;
    case Constant::kFloat3:
        return WKBridgeConstantFloat3;
    case Constant::kHalf3:
        return WKBridgeConstantHalf3;
    case Constant::kInt3:
        return WKBridgeConstantInt3;
    case Constant::kFloat4:
        return WKBridgeConstantFloat4;
    case Constant::kHalf4:
        return WKBridgeConstantHalf4;
    case Constant::kInt4:
        return WKBridgeConstantInt4;

    // semantic:
    case Constant::kPoint3f:
        return WKBridgeConstantPoint3f;
    case Constant::kPoint3h:
        return WKBridgeConstantPoint3h;
    case Constant::kNormal3f:
        return WKBridgeConstantNormal3f;
    case Constant::kNormal3h:
        return WKBridgeConstantNormal3h;
    case Constant::kVector3f:
        return WKBridgeConstantVector3f;
    case Constant::kVector3h:
        return WKBridgeConstantVector3h;
    case Constant::kColor3f:
        return WKBridgeConstantColor3f;
    case Constant::kColor3h:
        return WKBridgeConstantColor3h;
    case Constant::kColor4f:
        return WKBridgeConstantColor4f;
    case Constant::kColor4h:
        return WKBridgeConstantColor4h;
    case Constant::kTexCoord2h:
        return WKBridgeConstantTexCoord2h;
    case Constant::kTexCoord2f:
        return WKBridgeConstantTexCoord2f;
    case Constant::kTexCoord3h:
        return WKBridgeConstantTexCoord3h;
    case Constant::kTexCoord3f:
        return WKBridgeConstantTexCoord3f;
    }
}


static RetainPtr<WKBridgeMeshPart> convert(const MeshPart& part)
{
    return adoptNS([WebKit::allocWKBridgeMeshPartInstance() initWithIndexOffset:part.indexOffset indexCount:part.indexCount topology:toMetal(part.topology) materialIndex:part.materialIndex boundsMin:part.boundsMin boundsMax:part.boundsMax]);
}

static RetainPtr<NSArray<WKBridgeMeshPart *>> convert(const Vector<MeshPart>& parts)
{
    if (!parts.size())
        return nil;

    return createNSArray(parts, [](const MeshPart& part) {
        return convert(part);
    });
}

static RetainPtr<NSArray<WKBridgeTypedResourceId *>> convert(const Vector<TypedResourceId>& parts)
{
    if (!parts.size())
        return nil;

    return createNSArray(parts, [](const TypedResourceId& part) {
        return convert(part);
    });
}

template<typename T>
static RetainPtr<NSData> convert(const Vector<T>& data)
{
    if (!data.size())
        return nil;

    return adoptNS([[NSData alloc] initWithBytes:borrow(data)->span().data() length:data.sizeInBytes()]);
}

template<typename T>
static RetainPtr<NSArray<NSData *>> convert(const Vector<Vector<T>>& data)
{
    if (!data.size())
        return nil;

    return createNSArray(data, [](const Vector<T>& v) {
        return convert(v);
    });
}

static RetainPtr<NSArray<WKBridgeVertexAttributeFormat *>> convert(const Vector<VertexAttributeFormat>& formats)
{
    if (!formats.size())
        return nil;

    return createNSArray(formats, [](const VertexAttributeFormat& format) {
        return adoptNS([WebKit::allocWKBridgeVertexAttributeFormatInstance() initWithSemantic:toMetal(format.semantic) format:toMetal(format.format) layoutIndex:format.layoutIndex offset:format.offset]);
    });
}

static RetainPtr<NSArray<WKBridgeVertexLayout *>> convert(const Vector<VertexLayout>& layouts)
{
    if (!layouts.size())
        return nil;

    return createNSArray(layouts, [](const VertexLayout& layout) {
        return adoptNS([WebKit::allocWKBridgeVertexLayoutInstance() initWithBufferIndex:layout.bufferIndex bufferOffset:layout.bufferOffset bufferStride:layout.bufferStride stepFunction:toMetal(layout.stepFunction) stepRate:layout.stepRate]);
    });
}

static RetainPtr<WKBridgeMeshDescriptor> convert(const MeshDescriptor& descriptor)
{
    if (!descriptor.vertexBufferCount)
        return nil;

    return adoptNS([WebKit::allocWKBridgeMeshDescriptorInstance() initWithVertexBufferCount:descriptor.vertexBufferCount
        vertexCapacity:descriptor.vertexCapacity
        vertexAttributes:convert(descriptor.vertexAttributes).get()
        vertexLayouts:convert(descriptor.vertexLayouts).get()
        indexCapacity:descriptor.indexCapacity
        indexType:toMetal(descriptor.indexType)]);
}

static RetainPtr<WKBridgeSkinningData> convert(const std::optional<SkinningData>& data)
{
    if (!data)
        return nil;

    return adoptNS([WebKit::allocWKBridgeSkinningDataInstance() initWithInfluencePerVertexCount:data->influencePerVertexCount jointTransforms:convert(data->jointTransforms).get() inverseBindPoses:convert(data->inverseBindPoses).get() influenceJointIndices:convert(data->influenceJointIndices).get() influenceWeights:convert(data->influenceWeights).get() geometryBindTransform:data->geometryBindTransform rootJointIndices:convert(data->rootJointIndices).get()]);
}

static RetainPtr<WKBridgeBlendShapeData> convert(const std::optional<BlendShapeData>& data)
{
    if (!data)
        return nil;

    return adoptNS([WebKit::allocWKBridgeBlendShapeDataInstance() initWithWeights:convert(data->weights).get() positionOffsets:convert(data->positionOffsets).get() normalOffsets:convert(data->normalOffsets).get()]);
}

static RetainPtr<WKBridgeRenormalizationData> convert(const std::optional<RenormalizationData>& data)
{
    if (!data)
        return nil;

    return adoptNS([WebKit::allocWKBridgeRenormalizationDataInstance() initWithVertexIndicesPerTriangle:convert(data->vertexIndicesPerTriangle).get() vertexAdjacencies:convert(data->vertexAdjacencies).get() vertexAdjacencyEndIndices:convert(data->vertexAdjacencyEndIndices).get()]);
}

static RetainPtr<WKBridgeDeformationData> convert(const std::optional<DeformationData>& data)
{
    if (!data)
        return nil;

    return adoptNS([WebKit::allocWKBridgeDeformationDataInstance() initWithSkinningData:convert(data->skinningData).get() blendShapeData:convert(data->blendShapeData).get() renormalizationData:convert(data->renormalizationData).get()]);
}

static MTLTextureSwizzleChannels convert(ImageAssetSwizzle swizzle)
{
    return MTLTextureSwizzleChannels {
        .red = static_cast<MTLTextureSwizzle>(swizzle.red),
        .green = static_cast<MTLTextureSwizzle>(swizzle.green),
        .blue = static_cast<MTLTextureSwizzle>(swizzle.blue),
        .alpha = static_cast<MTLTextureSwizzle>(swizzle.alpha)
    };
}

static RetainPtr<WKBridgeImageAsset> convert(const ImageAsset& imageAsset)
{
    auto mtlPixelFormat = WebModel::toMetal(imageAsset.pixelFormat);

    RetainPtr<NSData> data;
    if (imageAsset.dataHandle) {
        if (RefPtr sharedMemory = WebCore::SharedMemory::map(WebCore::SharedMemoryHandle(*imageAsset.dataHandle), WebCore::SharedMemoryProtection::ReadOnly)) {
            auto span = sharedMemory->span();
            data = adoptNS([[NSData alloc] initWithBytesNoCopy:const_cast<uint8_t *>(span.data()) length:span.size() deallocator:^(void *, NSUInteger) {
                // Capturing the RefPtr keeps the mapping alive for the lifetime of this NSData.
                UNUSED_PARAM(sharedMemory);
            }]);
        }
    }

    return adoptNS([WebKit::allocWKBridgeImageAssetInstance() initWithData:data.get() width:imageAsset.width height:imageAsset.height depth:imageAsset.depth textureType:toMetal(imageAsset.textureType) pixelFormat:mtlPixelFormat mipmapLevelCount:imageAsset.mipmapLevelCount arrayLength:imageAsset.arrayLength textureUsage:toMetal(imageAsset.textureUsage) swizzle:convert(imageAsset.swizzle)]);
}

static RetainPtr<WKBridgeTextureLevelInfo> convert(const TextureLevelInfo& textureLevelInfo)
{
    return adoptNS([WebKit::allocWKBridgeTextureLevelInfoInstance() initWithDataOffset:textureLevelInfo.dataOffset byteCountPerRow:textureLevelInfo.byteCountPerRow byteCountPerImage:textureLevelInfo.byteCountPerImage]);
}

static WKBridgeDataType convert(DataType type)
{
    switch (type) {
    case DataType::kBool:
        return WKBridgeDataTypeBool;
    case DataType::kUchar:
        return WKBridgeDataTypeUchar;
    case DataType::kInt:
        return WKBridgeDataTypeInt;
    case DataType::kUint:
        return WKBridgeDataTypeUint;
    case DataType::kInt2:
        return WKBridgeDataTypeInt2;
    case DataType::kInt3:
        return WKBridgeDataTypeInt3;
    case DataType::kInt4:
        return WKBridgeDataTypeInt4;
    case DataType::kFloat:
        return WKBridgeDataTypeFloat;
    case DataType::kColor3f:
        return WKBridgeDataTypeCgColor3;
    case DataType::kColor3h:
        return WKBridgeDataTypeColor3h;
    case DataType::kColor4f:
        return WKBridgeDataTypeCgColor4;
    case DataType::kColor4h:
        return WKBridgeDataTypeColor4h;
    case DataType::kFloat2:
        return WKBridgeDataTypeFloat2;
    case DataType::kFloat3:
        return WKBridgeDataTypeFloat3;
    case DataType::kFloat4:
        return WKBridgeDataTypeFloat4;
    case DataType::kHalf:
        return WKBridgeDataTypeHalf;
    case DataType::kHalf2:
        return WKBridgeDataTypeHalf2;
    case DataType::kHalf3:
        return WKBridgeDataTypeHalf3;
    case DataType::kHalf4:
        return WKBridgeDataTypeHalf4;
    case DataType::kMatrix2f:
        return WKBridgeDataTypeMatrix2f;
    case DataType::kMatrix3f:
        return WKBridgeDataTypeMatrix3f;
    case DataType::kMatrix4f:
        return WKBridgeDataTypeMatrix4f;
    case DataType::kMatrix2h:
        return WKBridgeDataTypeMatrix2h;
    case DataType::kMatrix3h:
        return WKBridgeDataTypeMatrix3h;
    case DataType::kMatrix4h:
        return WKBridgeDataTypeMatrix4h;
    case DataType::kQuat:
        return WKBridgeDataTypeQuat;
    case DataType::kSurfaceShader:
        return WKBridgeDataTypeSurfaceShader;
    case DataType::kGeometryModifier:
        return WKBridgeDataTypeGeometryModifier;
    case DataType::kPostLightingShader:
        return WKBridgeDataTypePostLightingShader;
    case DataType::kString:
        return WKBridgeDataTypeString;
    case DataType::kToken:
        return WKBridgeDataTypeToken;
    case DataType::kAsset:
        return WKBridgeDataTypeAsset;
    default:
        RELEASE_ASSERT_NOT_REACHED("unknown data type");
    }
}

static RetainPtr<NSArray<WKBridgeValueString *>> convert(const Vector<Variant<String, double>>& constantValues)
{
    return createNSArray(constantValues, [](const Variant<String, double>& c) {
        return WTF::switchOn(c, [&](const String& s) -> RetainPtr<WKBridgeValueString> {
            return adoptNS([WebKit::allocWKBridgeValueStringInstance() initWithString:s.createNSString().get()]);
        }, [&](double d) -> RetainPtr<WKBridgeValueString> {
            return adoptNS([WebKit::allocWKBridgeValueStringInstance() initWithNumber:adoptNS([[NSNumber alloc] initWithDouble:d]).get()]);
        });
    });
}

static RetainPtr<WKBridgeConstantContainer> convert(const ConstantContainer& constant)
{
    RetainPtr<NSString> colorSpaceName = constant.colorSpaceName ? constant.colorSpaceName->createNSString() : nullptr;
    return adoptNS([WebKit::allocWKBridgeConstantContainerInstance() initWithConstant:convert(constant.constant) constantValues:convert(constant.constantValues).get() name:constant.name.createNSString().get() colorSpaceName:colorSpaceName.get()]);
}

static RetainPtr<NSArray<WKBridgeInputOutput *>> convert(const Vector<InputOutput>& inputOutputs)
{
    return createNSArray(inputOutputs, [](const InputOutput& io) {
        RetainPtr<NSString> semanticTypeName = io.semanticTypeName ? io.semanticTypeName->createNSString() : nullptr;

        RetainPtr<WKBridgeConstantContainer> defaultValue;
        if (io.defaultValue)
            defaultValue = convert(*io.defaultValue);

        return adoptNS([WebKit::allocWKBridgeInputOutputInstance() initWithType:convert(io.type)
            name:io.name.createNSString().get()
            semanticTypeName:semanticTypeName.get()
            defaultValue:defaultValue.get()]);
    });
}

static RetainPtr<NSArray<WKBridgeEdge *>> convert(const Vector<Edge>& edges)
{
    return createNSArray(edges, [](const Edge& e) {
        return adoptNS([WebKit::allocWKBridgeEdgeInstance() initWithOutputNode:e.outputNode.createNSString().get()
            outputPort:e.outputPort.createNSString().get()
            inputNode:e.inputNode.createNSString().get()
            inputPort:e.inputPort.createNSString().get()]);
    });
}

static WKBridgeNodeType convert(NodeType bridgeNodeType)
{
    switch (bridgeNodeType) {
    case NodeType::Builtin:
        return WKBridgeNodeTypeBuiltin;
    case NodeType::Constant:
        return WKBridgeNodeTypeConstant;
    case NodeType::Arguments:
        return WKBridgeNodeTypeArguments;
    case NodeType::Results:
        return WKBridgeNodeTypeResults;
    }
}

static RetainPtr<WKBridgeBuiltin> convert(const Builtin& builtin)
{
    return adoptNS([WebKit::allocWKBridgeBuiltinInstance() initWithDefinition:builtin.definition.createNSString().get() name:builtin.name.createNSString().get()]);
}

static RetainPtr<WKBridgeNode> convert(const Node& node)
{
    return adoptNS([WebKit::allocWKBridgeNodeInstance() initWithBridgeNodeType:convert(node.bridgeNodeType) builtin:convert(node.builtin).get() constant:convert(node.constant).get()]);
}

static RetainPtr<NSArray<WKBridgeNode *>> convert(const Vector<Node>& nodes)
{
    return createNSArray(nodes, [](const Node& node) {
        return convert(node);
    });
}

static RetainPtr<NSArray<NSString *>> convertStrings(const Vector<String>& strings)
{
    return createNSArray(strings, [](const String& s) {
        return s.createNSString();
    });
}

static RetainPtr<WKBridgeMaterialGraph> convert(const MaterialGraph& material)
{
    return adoptNS([WebKit::allocWKBridgeMaterialGraphInstance()
        initWithGraphName:material.graphName.createNSString().get()
        nodes:convert(material.nodes).get()
        edges:convert(material.edges).get()
        arguments:convert(material.arguments).get()
        results:convert(material.results).get()
        inputs:convert(material.inputs).get()
        outputs:convert(material.outputs).get()
        primvarMappingPrimvarNames:convertStrings(material.primvarMappingPrimvarNames).get()
        primvarMappingTexcoordNames:convertStrings(material.primvarMappingTexcoordNames).get()
        functionConstantInputNames:convertStrings(material.functionConstantInputNames).get()]);
}

#endif

} // namespace WebModel

namespace WebKit {

static RetainPtr<NSMutableArray> createMetalTextures(id<MTLDevice> device, const Vector<RetainPtr<IOSurfaceRef>>& ioSurfaces, unsigned width, unsigned height, MTLPixelFormat pixelFormat, MTLTextureUsage usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget)
{
    RetainPtr textures = adoptNS([[NSMutableArray alloc] init]);
    if (ioSurfaces.isEmpty() || !width || !height)
        return textures;
    MTLTextureDescriptor *textureDescriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixelFormat width:width height:height mipmapped:NO];
    textureDescriptor.usage = usage;
    for (auto& ioSurface : borrow(ioSurfaces)) {
        if (RetainPtr texture = [device newTextureWithDescriptor:textureDescriptor iosurface:ioSurface.get() plane:0])
            [textures addObject:texture.get()];
    }
    return textures;
}

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GPU_PROCESS_MODEL)
static std::optional<MTLPixelFormat> metalPixelFormatForPortalContent(IOSurfaceRef surface)
{
    switch (IOSurfaceGetPixelFormat(surface)) {
    case kCVPixelFormatType_32BGRA:
    case kCVPixelFormatType_Lossless_32BGRA:
        return MTLPixelFormatBGRA8Unorm;
    default:
        return std::nullopt;
    }
}
#endif

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebMesh);

static MTLPixelFormat pixelFormatForDynamicRange(bool standardRange)
{
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    return standardRange ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatRGBA16Float;
#else
    UNUSED_PARAM(standardRange);
    return MTLPixelFormatBGRA8Unorm;
#endif
}

WebMesh::WebMesh(const WebModelCreateMeshDescriptor& descriptor)
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    : m_standardDynamicRange(descriptor.standardDynamicRange)
#else
    : m_standardDynamicRange(true)
#endif
{
    RetainPtr device = adoptNS(MTLCreateSystemDefaultDevice());
    m_textures = createMetalTextures(device.get(), descriptor.ioSurfaces, descriptor.width, descriptor.height, pixelFormatForDynamicRange(m_standardDynamicRange));
#if ENABLE(SPATIAL_PORTAL) && ENABLE(GPU_PROCESS_MODEL)
    m_device = device;
#endif

#if ENABLE(GPU_PROCESS_MODEL)
    RetainPtr configuration = adoptNS([WebKit::allocWKBridgeUSDConfigurationInstance() initWithDevice:device.get() memoryOwner:descriptor.processIdentity ? descriptor.processIdentity->taskIdToken() : 0]);
    RetainPtr diffuseAsset = WebModel::convert(descriptor.diffuseTexture);
    RetainPtr specularAsset = WebModel::convert(descriptor.specularTexture);
    if (configuration) {
        [configuration setStandardDynamicRange:m_standardDynamicRange];
        BinarySemaphore standaloneResourcesCompletion;
        [configuration makeStandaloneResourcesWithCompletionHandler:[&standaloneResourcesCompletion] mutable {
            standaloneResourcesCompletion.signal();
        }];
        standaloneResourcesCompletion.wait();
        [configuration createMaterialCompiler];
        BinarySemaphore rendererResourcesCompletion;
        [configuration makeRendererResourcesWithCompletionHandler:[&rendererResourcesCompletion] mutable {
            rendererResourcesCompletion.signal();
        }];
        rendererResourcesCompletion.wait();
        [configuration createRenderer];
    }

    NSError *error = nil;
    m_receiver = adoptNS([WebKit::allocWKBridgeReceiverInstance() initWithConfiguration:configuration.get() diffuseAsset:diffuseAsset.get() specularAsset:specularAsset.get() error:&error]);
    if (error)
        WTFLogAlways("Could not initialize USD renderer: %@", error); // NOLINT

    lazyInitialize(m_meshIdentifier, adoptNS([[NSUUID alloc] init]));
#endif
}

bool WebMesh::isValid() const
{
    return true;
}

WebMesh::~WebMesh() = default;

void WebMesh::render(uint32_t textureIndex, Function<void(bool)>&& completionHandler) const
{
#if ENABLE(GPU_PROCESS_MODEL)
    if (!m_meshDataExists) {
        completionHandler(false);
        return;
    }

    auto texture = ^(uint32_t textureIndex) {
        return [m_textures count] > textureIndex ? [m_textures objectAtIndex:textureIndex] : nil;
    };

    if (id<MTLTexture> modelBacking = texture(textureIndex)) {
        id<MTLTexture> selectionMaskBacking = nil;
#if ENABLE(SPATIAL_PORTAL)
        if (m_hasSelectedPortalContentTextures && [m_selectionMaskTextures count] > textureIndex) {
            id<MTLTexture> candidateSelectionMask = [m_selectionMaskTextures objectAtIndex:textureIndex];
            if (candidateSelectionMask.width == modelBacking.width && candidateSelectionMask.height == modelBacking.height)
                selectionMaskBacking = candidateSelectionMask;
        }
#endif
        id<MTLCommandBuffer> commandBuffer = [m_receiver commandBuffer];
        [commandBuffer addCompletedHandler:makeBlockPtr([completionHandler = WTF::move(completionHandler)] (id<MTLCommandBuffer> mtlCommandBuffer) mutable {
            completionHandler(mtlCommandBuffer.status == MTLCommandBufferStatusCompleted);
        }).get()];
        [m_receiver renderWithTexture:modelBacking selectionMaskTexture:selectionMaskBacking commandBuffer:commandBuffer];
    } else
        completionHandler(false);
#endif
}

#if ENABLE(GPU_PROCESS_MODEL)
static RetainPtr<WKBridgeUpdateMesh> convert(const WebModel::UpdateMeshDescriptor& input)
{
    return adoptNS([WebKit::allocWKBridgeUpdateMeshInstance() initWithIdentifier:convert(input.identifier).get()
        updateType:static_cast<WKBridgeDataUpdateType>(input.updateType)
        descriptor:WebModel::convert(input.descriptor).get()
        parts:WebModel::convert(input.parts).get()
        indexData:WebModel::convert(input.indexData).get()
        vertexData:WebModel::convert(input.vertexData).get()
        instanceTransforms:WebModel::convert(input.instanceTransforms).get()
        instanceTransformsCount:input.instanceTransforms.size()
        assignedMaterials:WebModel::convert(input.assignedMaterials).get()
        deformationData:WebModel::convert(input.deformationData).get()]);
}
#endif

void WebMesh::updateMesh(WebCore::NodeIdentifier nodeIdentifier, Vector<WebModel::UpdateMeshDescriptor>&& inputArray)
{
#if ENABLE(GPU_PROCESS_MODEL)
    if (!inputArray.size())
        return;

    RELEASE_ASSERT(m_receiver);
    [m_receiver updateMesh:createNSArray(inputArray, [](const WebModel::UpdateMeshDescriptor& desc) {
        return convert(desc);
    }).get() forNode:nodeIdentifier.toUInt64()];
    m_meshDataExists = true;
#else
    UNUSED_PARAM(nodeIdentifier);
    UNUSED_PARAM(inputArray);
#endif
}

void WebMesh::removeNode(WebCore::NodeIdentifier nodeIdentifier)
{
#if ENABLE(GPU_PROCESS_MODEL)
    [m_receiver removeNode:nodeIdentifier.toUInt64()];
#else
    UNUSED_PARAM(nodeIdentifier);
#endif
}

#if ENABLE(GPU_PROCESS_MODEL)
static RetainPtr<WKBridgeUpdateTexture> convert(const WebModel::UpdateTextureDescriptor& input)
{
    return adoptNS([WebKit::allocWKBridgeUpdateTextureInstance() initWithImageAsset:WebModel::convert(input.imageAsset).get() identifier:convert(input.identifier).get() hashString:input.hashString.createNSString().get() layout:createNSArray(input.layout, [](const WebModel::TextureLevelInfo& desc) {
        return WebModel::convert(desc);
    }).get()]);
}
#endif

void WebMesh::updateTexture(Vector<WebModel::UpdateTextureDescriptor>&& inputArray)
{
#if ENABLE(GPU_PROCESS_MODEL)
    RELEASE_ASSERT(m_receiver);
    [m_receiver updateTexture:createNSArray(inputArray, [](const WebModel::UpdateTextureDescriptor& desc) {
        return convert(desc);
    }).get()];
#else
    UNUSED_PARAM(inputArray);
#endif
}

#if ENABLE(GPU_PROCESS_MODEL)
static RetainPtr<WKBridgeUpdateMaterial> convert(const WebModel::UpdateMaterialDescriptor& input)
{
    RetainPtr<WKBridgeTypedResourceId> portalContentTextureIdentifier;
#if ENABLE(SPATIAL_PORTAL)
    if (input.portalContentTextureIdentifier)
        portalContentTextureIdentifier = convert(*input.portalContentTextureIdentifier);
#endif
    return adoptNS([WebKit::allocWKBridgeUpdateMaterialInstance() initWithMaterialGraph:WebModel::convert(input.materialGraph).get() identifier:convert(input.identifier).get() portalContentTextureIdentifier:portalContentTextureIdentifier.get()]);
}
#endif

#if ENABLE(SPATIAL_PORTAL)
bool WebMesh::updatePortalContentTexture(const WebModel::TypedResourceId& identifier, IOSurfaceRef surface, bool isOpaque, uint64_t bufferIdentifier)
{
#if ENABLE(GPU_PROCESS_MODEL)
    if (!m_receiver)
        return false;

    auto it = m_portalContentTextures.find(bufferIdentifier);
    if (it == m_portalContentTextures.end()) {
        if (!surface || !m_device)
            return false;

        size_t width = IOSurfaceGetWidth(surface);
        size_t height = IOSurfaceGetHeight(surface);
        if (!width || !height || width > static_cast<size_t>(WKBridgeMaximumTextureDimension) || height > static_cast<size_t>(WKBridgeMaximumTextureDimension))
            return false;

        auto pixelFormat = metalPixelFormatForPortalContent(surface);
        if (!pixelFormat)
            return false;

        MTLTextureDescriptor *textureDescriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:*pixelFormat width:width height:height mipmapped:NO];
        id<MTLDevice> device = m_device.get();
        RetainPtr<id> texture = [device newTextureWithDescriptor:textureDescriptor iosurface:surface plane:0];
        if (!texture)
            return false;

        it = m_portalContentTextures.set(bufferIdentifier, WTF::move(texture)).iterator;
    }

    return [m_receiver updatePortalContentTexture:convert(identifier).get() texture:it->value.get() forceOpaque:isOpaque];
#else
    UNUSED_PARAM(identifier);
    UNUSED_PARAM(surface);
    UNUSED_PARAM(isOpaque);
    UNUSED_PARAM(bufferIdentifier);
    return false;
#endif
}

void WebMesh::removePortalContentTexture(uint64_t bufferIdentifier)
{
#if ENABLE(GPU_PROCESS_MODEL)
    m_portalContentTextures.remove(bufferIdentifier);
#else
    UNUSED_PARAM(bufferIdentifier);
#endif
}

void WebMesh::clearPortalContentTextures()
{
#if ENABLE(GPU_PROCESS_MODEL)
    m_portalContentTextures.clear();
#endif
}

void WebMesh::setPortalContentOrder(Vector<WebModel::TypedResourceId>&& identifiers)
{
#if ENABLE(GPU_PROCESS_MODEL)
    if (!m_receiver)
        return;
    [m_receiver setPortalContentOrder:createNSArray(identifiers, [](const WebModel::TypedResourceId& identifier) {
        return convert(identifier);
    })];
#else
    UNUSED_PARAM(identifiers);
#endif
}

void WebMesh::setSelectedPortalContentTextures(Vector<WebModel::TypedResourceId>&& identifiers)
{
    m_hasSelectedPortalContentTextures = !identifiers.isEmpty();
#if ENABLE(GPU_PROCESS_MODEL)
    if (!m_receiver)
        return;
    [m_receiver setSelectedPortalContentTextures:createNSArray(identifiers, [](const WebModel::TypedResourceId& identifier) {
        return convert(identifier);
    }).get()];
#else
    UNUSED_PARAM(identifiers);
#endif
}

void WebMesh::updateSelectionOcclusionMaskBuffers(const WebModel::ResizeMeshDescriptor& descriptor)
{
#if ENABLE(GPU_PROCESS_MODEL)
    auto ioSurfaces = descriptor.renderBuffers.map([](auto& buffer) -> RetainPtr<IOSurfaceRef> {
        return buffer->surface();
    });
    RetainPtr<id<MTLDevice>> device = static_cast<id<MTLDevice>>(m_device.get());
    if (!device)
        device = adoptNS(MTLCreateSystemDefaultDevice());
    m_selectionMaskTextures = createMetalTextures(device.get(), ioSurfaces, descriptor.width, descriptor.height, MTLPixelFormatBGRA8Unorm, MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget);
#else
    UNUSED_PARAM(descriptor);
#endif
}
#endif

void WebMesh::updateMaterial(Vector<WebModel::UpdateMaterialDescriptor>&& inputArray)
{
#if ENABLE(GPU_PROCESS_MODEL)
    RELEASE_ASSERT(m_receiver);
    [m_receiver updateMaterial:createNSArray(inputArray, [](const WebModel::UpdateMaterialDescriptor& desc) {
        return convert(desc);
    }).get()];
#else
    UNUSED_PARAM(inputArray);
#endif
}

void WebMesh::setTransform(const simd_float4x4& transform)
{
#if ENABLE(GPU_PROCESS_MODEL)
    m_transform = transform;
    [m_receiver setTransform:transform];
#else
    UNUSED_PARAM(transform);
#endif
}

void WebMesh::setTransform(WebCore::NodeIdentifier nodeIdentifier, const simd_float4x4& transform)
{
#if ENABLE(GPU_PROCESS_MODEL)
    [m_receiver setTransform:transform forNode:nodeIdentifier.toUInt64()];
#else
    UNUSED_PARAM(nodeIdentifier);
    UNUSED_PARAM(transform);
#endif
}

void WebMesh::setHidden(WebCore::NodeIdentifier nodeIdentifier, bool hidden)
{
#if ENABLE(GPU_PROCESS_MODEL)
    [m_receiver setHidden:hidden forNode:nodeIdentifier.toUInt64()];
#else
    UNUSED_PARAM(nodeIdentifier);
    UNUSED_PARAM(hidden);
#endif
}

void WebMesh::setFOV(float fovY)
{
#if ENABLE(GPU_PROCESS_MODEL)
    [m_receiver setFOV:fovY];
#else
    UNUSED_PARAM(fovY);
#endif
}

#if ENABLE(GPU_PROCESS_MODEL)
static RetainPtr<NSString> computeEnvironmentMapHash(WKBridgeImageAsset *bridgeAsset, const Vector<WebModel::TextureLevelInfo>& layout)
{
    RetainPtr data = [bridgeAsset data];
    if (!data)
        return @"";

    SHA1 sha1;
    auto width = bridgeAsset.width;
    auto height = bridgeAsset.height;
    auto depth = bridgeAsset.depth;
    auto textureType = static_cast<uint64_t>(bridgeAsset.textureType);
    auto pixelFormat = static_cast<uint64_t>(bridgeAsset.pixelFormat);
    sha1.addBytes(asByteSpan(width));
    sha1.addBytes(asByteSpan(height));
    sha1.addBytes(asByteSpan(depth));
    sha1.addBytes(asByteSpan(textureType));
    sha1.addBytes(asByteSpan(pixelFormat));
    auto layoutCount = layout.size();
    sha1.addBytes(asByteSpan(layoutCount));
    for (const auto& level : borrow(layout)) {
        sha1.addBytes(asByteSpan(level.dataOffset));
        sha1.addBytes(asByteSpan(level.byteCountPerRow));
        sha1.addBytes(asByteSpan(level.byteCountPerImage));
    }
    sha1.addBytes(span(data.get()));
    return sha1.computeHexDigest().createNSString();
}
#endif

void WebMesh::setEnvironmentMap(WebModel::UpdateTextureDescriptor&& imageAsset)
{
#if ENABLE(GPU_PROCESS_MODEL)
    RetainPtr bridgeAsset = WebModel::convert(imageAsset.imageAsset);
    RetainPtr hashString = computeEnvironmentMapHash(bridgeAsset.get(), imageAsset.layout);
    RetainPtr updateTexture = adoptNS([WebKit::allocWKBridgeUpdateTextureInstance() initWithImageAsset:bridgeAsset.get() identifier:convert(imageAsset.identifier).get() hashString:hashString.get() layout:createNSArray(imageAsset.layout, [](const WebModel::TextureLevelInfo& desc) {
        return WebModel::convert(desc);
    }).get()]);
    [m_receiver setEnvironmentMap:updateTexture.get()];
#else
    UNUSED_PARAM(imageAsset);
#endif
}

void WebMesh::setDefaultEnvironmentMap()
{
#if ENABLE(GPU_PROCESS_MODEL)
    [m_receiver setDefaultEnvironmentMap];
#endif
}

void WebMesh::removeEnvironmentMap()
{
#if ENABLE(GPU_PROCESS_MODEL)
    [m_receiver removeEnvironmentMap];
#endif
}

void WebMesh::play(bool play)
{
#if ENABLE(GPU_PROCESS_MODEL)
    [m_receiver setPlaying:play];
#else
    UNUSED_PARAM(play);
#endif
}

void WebMesh::updateRenderBuffers(const WebModel::ResizeMeshDescriptor& descriptor)
{
#if ENABLE(GPU_PROCESS_MODEL)
    auto ioSurfaces = descriptor.renderBuffers.map([](auto& buffer) -> RetainPtr<IOSurfaceRef> {
        return buffer->surface();
    });
    RetainPtr device = adoptNS(MTLCreateSystemDefaultDevice());
    m_textures = createMetalTextures(device.get(), ioSurfaces, descriptor.width, descriptor.height, pixelFormatForDynamicRange(m_standardDynamicRange));
#else
    UNUSED_PARAM(descriptor);
#endif
}

void WebMesh::processRemovals(Vector<WebModel::TypedResourceId>&& meshRemovals, Vector<WebModel::TypedResourceId>&& materialRemovals, Vector<WebModel::TypedResourceId>&& textureRemovals, CompletionHandler<void(bool)>&& completionHandler)
{
#if ENABLE(GPU_PROCESS_MODEL)
    completionHandler(!![m_receiver processRemovals:WebModel::convert(meshRemovals).get() materialRemovals:WebModel::convert(materialRemovals).get() textureRemovals:WebModel::convert(textureRemovals).get()]);
#else
    UNUSED_PARAM(meshRemovals);
    UNUSED_PARAM(materialRemovals);
    UNUSED_PARAM(textureRemovals);
    completionHandler(false);
#endif
}

} // namespace WebKit
