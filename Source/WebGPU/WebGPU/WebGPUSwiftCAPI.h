/*
 * Copyright (c) 2026 Apple Inc. All rights reserved.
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
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint64_t WGPUSwiftHandle;

typedef void (*WGPUSwiftVoidCallback)(uint64_t ctx);
typedef void (*WGPUSwiftBoolCallback)(uint64_t ctx, bool success);
typedef void (*WGPUSwiftHandleCallback)(uint64_t ctx, WGPUSwiftHandle);
typedef void (*WGPUSwiftDeviceCallback)(uint64_t ctx, WGPUSwiftHandle deviceHandle, WGPUSwiftHandle errorBytesHandle);
typedef void (*WGPUSwiftPipelineCallback)(uint64_t ctx, WGPUSwiftHandle pipelineHandle, uint8_t reasonRaw, WGPUSwiftHandle errorBytesHandle);
typedef void (*WGPUSwiftPopErrorScopeCallback)(uint64_t ctx, bool ok, bool hasError, uint8_t typeRaw, WGPUSwiftHandle messageBytesHandle);
typedef void (*WGPUSwiftErrorCallback)(uint64_t ctx, uint8_t typeRaw, WGPUSwiftHandle messageBytesHandle);
typedef void (*WGPUSwiftDeviceLostCallback)(uint64_t ctx, uint8_t reasonRaw, WGPUSwiftHandle messageBytesHandle);

// MARK: - Handle, Byte Buffer, and Box Lifecycle

void wgpuSwiftReleaseHandle(WGPUSwiftHandle);
bool wgpuSwiftIsValid(WGPUSwiftHandle);
void wgpuSwiftSetLabel(WGPUSwiftHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftRunWorkItem(WGPUSwiftHandle workHandle);

WGPUSwiftHandle wgpuSwiftBytesCreate(uint64_t capacity);
void wgpuSwiftBytesAppend8Words(WGPUSwiftHandle bytesHandle, uint64_t w0, uint64_t w1, uint64_t w2, uint64_t w3, uint64_t w4, uint64_t w5, uint64_t w6, uint64_t w7, uint32_t byteCount);
uint64_t wgpuSwiftBytesLength(WGPUSwiftHandle bytesHandle);
uint64_t wgpuSwiftBytesReadWord(WGPUSwiftHandle bytesHandle, uint64_t byteOffset);
WGPUSwiftHandle wgpuSwiftBoxCocoaObject(uint8_t kind, const void* cfOrObjCObject);

// MARK: - Instance

WGPUSwiftHandle wgpuSwiftInstanceCreate(uint64_t scheduleCtx, WGPUSwiftHandleCallback scheduleFn);
uint8_t wgpuSwiftInstanceDispatchEvents(WGPUSwiftHandle instanceHandle, double timeoutSeconds);
void wgpuSwiftInstanceDestroy(WGPUSwiftHandle instanceHandle);
void wgpuSwiftInstanceRequestAdapter(WGPUSwiftHandle instanceHandle, bool hasPowerPreference, uint8_t powerPreferenceRaw, bool forceFallbackAdapter, bool xrCompatible, uint64_t cbCtx, WGPUSwiftHandleCallback cb);
WGPUSwiftHandle wgpuSwiftInstanceCreatePresentationContext(WGPUSwiftHandle instanceHandle);

// MARK: - Adapter

WGPUSwiftHandle wgpuSwiftAdapterFeatures(WGPUSwiftHandle adapterHandle);
WGPUSwiftHandle wgpuSwiftAdapterLimits(WGPUSwiftHandle adapterHandle);
WGPUSwiftHandle wgpuSwiftAdapterInfo(WGPUSwiftHandle adapterHandle);
bool wgpuSwiftAdapterIsXRCompatible(WGPUSwiftHandle adapterHandle);
void wgpuSwiftAdapterRequestDevice(WGPUSwiftHandle adapterHandle, WGPUSwiftHandle requestBytesHandle, uint64_t cbCtx, WGPUSwiftDeviceCallback cb);

// MARK: - Device

WGPUSwiftHandle wgpuSwiftDeviceFeatures(WGPUSwiftHandle deviceHandle);
WGPUSwiftHandle wgpuSwiftDeviceLimits(WGPUSwiftHandle deviceHandle);
WGPUSwiftHandle wgpuSwiftDeviceQueue(WGPUSwiftHandle deviceHandle);
void wgpuSwiftDeviceDestroy(WGPUSwiftHandle deviceHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateBuffer(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle labelBytesHandle, uint16_t usageRaw, uint64_t size, bool mappedAtCreation);
WGPUSwiftHandle wgpuSwiftDeviceCreateTexture(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateSampler(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle labelBytesHandle, uint8_t addressModeU, uint8_t addressModeV, uint8_t addressModeW, uint8_t magFilter, uint8_t minFilter, uint8_t mipmapFilter, float lodMinClamp, float lodMaxClamp, bool hasCompare, uint8_t compareRaw, uint16_t maxAnisotropy);
WGPUSwiftHandle wgpuSwiftDeviceImportExternalTexture(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle labelBytesHandle, WGPUSwiftHandle ioSurfaceHandle, uint8_t colorSpaceRaw, uint32_t visibleWidth, uint32_t visibleHeight, float linearHDRHeadroom);
WGPUSwiftHandle wgpuSwiftDeviceCreateBindGroupLayout(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreatePipelineLayout(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateBindGroup(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateShaderModule(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateComputePipeline(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
void wgpuSwiftDeviceCreateComputePipelineAsync(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle, uint64_t cbCtx, WGPUSwiftPipelineCallback cb);
WGPUSwiftHandle wgpuSwiftDeviceCreateRenderPipeline(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
void wgpuSwiftDeviceCreateRenderPipelineAsync(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle, uint64_t cbCtx, WGPUSwiftPipelineCallback cb);
WGPUSwiftHandle wgpuSwiftDeviceCreateCommandEncoder(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle labelBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateRenderBundleEncoder(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateQuerySet(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle labelBytesHandle, uint8_t typeRaw, uint32_t count);
WGPUSwiftHandle wgpuSwiftDeviceCreateXRBinding(WGPUSwiftHandle deviceHandle);
void wgpuSwiftDevicePushErrorScope(WGPUSwiftHandle deviceHandle, uint8_t filterRaw);
void wgpuSwiftDevicePopErrorScope(WGPUSwiftHandle deviceHandle, uint64_t cbCtx, WGPUSwiftPopErrorScopeCallback cb);
void wgpuSwiftDeviceSetUncapturedErrorCallback(WGPUSwiftHandle deviceHandle, uint64_t cbCtx, WGPUSwiftErrorCallback cb);
void wgpuSwiftDeviceResolveDeviceLost(WGPUSwiftHandle deviceHandle, uint64_t cbCtx, WGPUSwiftDeviceLostCallback cb);
bool wgpuSwiftDeviceIsLost(WGPUSwiftHandle deviceHandle);
void wgpuSwiftDevicePauseErrorReporting(WGPUSwiftHandle deviceHandle, bool pause);
void wgpuSwiftDeviceGenerateValidationError(WGPUSwiftHandle deviceHandle, WGPUSwiftHandle messageBytesHandle);
WGPUSwiftHandle wgpuSwiftDeviceCreateInvalid(WGPUSwiftHandle deviceHandle, uint8_t kind, WGPUSwiftHandle errorBytesHandle);

// MARK: - Queue

void wgpuSwiftQueueSubmit(WGPUSwiftHandle queueHandle, WGPUSwiftHandle commandBufferHandlesBytesHandle);
void wgpuSwiftQueueOnSubmittedWorkDone(WGPUSwiftHandle queueHandle, uint64_t cbCtx, WGPUSwiftBoolCallback cb);
void wgpuSwiftQueueWriteBytes(WGPUSwiftHandle queueHandle, bool isTexture, WGPUSwiftHandle targetHandle, uint64_t bufferOffsetOrRequestHandle, const uint8_t* data, uint64_t length);
void wgpuSwiftQueueCopyExternalImageToTexture(WGPUSwiftHandle queueHandle, WGPUSwiftHandle ioSurfaceHandle, WGPUSwiftHandle pixelDataBytesHandle, uint32_t pixelDataBytesPerRow, uint32_t sourceOriginX, uint32_t sourceOriginY, bool flipY, WGPUSwiftHandle destinationTextureHandle, uint32_t destinationMipLevel, uint32_t destinationOriginX, uint32_t destinationOriginY, uint32_t destinationOriginZ, uint32_t width, uint32_t height, uint32_t depthOrArrayLayers);

// MARK: - Buffer

void wgpuSwiftBufferMapAsync(WGPUSwiftHandle bufferHandle, uint8_t modeRaw, uint64_t offset, bool hasSize, uint64_t size, uint64_t cbCtx, WGPUSwiftBoolCallback cb);
WGPUSwiftHandle wgpuSwiftBufferValidateMappedRange(WGPUSwiftHandle bufferHandle, uint64_t offset, bool hasSize, uint64_t size);
void* wgpuSwiftBufferMappedContents(WGPUSwiftHandle bufferHandle);
uint64_t wgpuSwiftBufferMappedLength(WGPUSwiftHandle bufferHandle);
void wgpuSwiftBufferMarkInitialized(WGPUSwiftHandle bufferHandle);
void wgpuSwiftBufferUnmap(WGPUSwiftHandle bufferHandle);
void wgpuSwiftBufferDestroy(WGPUSwiftHandle bufferHandle);
uint64_t wgpuSwiftBufferSize(WGPUSwiftHandle bufferHandle);
uint16_t wgpuSwiftBufferUsage(WGPUSwiftHandle bufferHandle);
uint8_t wgpuSwiftBufferMapState(WGPUSwiftHandle bufferHandle);

// MARK: - Texture, ExternalTexture, QuerySet, BindGroup, ShaderModule, Pipelines

WGPUSwiftHandle wgpuSwiftTextureCreateView(WGPUSwiftHandle textureHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftTextureCreateInvalidView(WGPUSwiftHandle textureHandle);
void wgpuSwiftTextureDestroy(WGPUSwiftHandle textureHandle);
void wgpuSwiftTextureUndestroy(WGPUSwiftHandle textureHandle);
uint32_t wgpuSwiftTextureWidth(WGPUSwiftHandle textureHandle);
uint32_t wgpuSwiftTextureHeight(WGPUSwiftHandle textureHandle);
uint32_t wgpuSwiftTextureDepthOrArrayLayers(WGPUSwiftHandle textureHandle);
uint32_t wgpuSwiftTextureMipLevelCount(WGPUSwiftHandle textureHandle);
uint32_t wgpuSwiftTextureSampleCount(WGPUSwiftHandle textureHandle);
uint8_t wgpuSwiftTextureDimension(WGPUSwiftHandle textureHandle);
bool wgpuSwiftTextureHasFormat(WGPUSwiftHandle textureHandle);
uint8_t wgpuSwiftTextureFormat(WGPUSwiftHandle textureHandle);
uint8_t wgpuSwiftTextureUsage(WGPUSwiftHandle textureHandle);

void wgpuSwiftExternalTextureDestroy(WGPUSwiftHandle);
void wgpuSwiftExternalTextureUndestroy(WGPUSwiftHandle);
void wgpuSwiftExternalTextureUpdate(WGPUSwiftHandle, WGPUSwiftHandle ioSurfaceHandle);

void wgpuSwiftQuerySetDestroy(WGPUSwiftHandle);
uint32_t wgpuSwiftQuerySetCount(WGPUSwiftHandle);
bool wgpuSwiftQuerySetHasType(WGPUSwiftHandle);
uint8_t wgpuSwiftQuerySetType(WGPUSwiftHandle);

bool wgpuSwiftBindGroupUpdateExternalTextures(WGPUSwiftHandle bindGroupHandle, WGPUSwiftHandle externalTextureHandle);

void wgpuSwiftShaderModuleCompilationInfo(WGPUSwiftHandle shaderModuleHandle, uint64_t cbCtx, WGPUSwiftHandleCallback cb);

WGPUSwiftHandle wgpuSwiftComputePipelineGetBindGroupLayout(WGPUSwiftHandle pipelineHandle, uint32_t index);
WGPUSwiftHandle wgpuSwiftRenderPipelineGetBindGroupLayout(WGPUSwiftHandle pipelineHandle, uint32_t index);

// MARK: - CommandEncoder

WGPUSwiftHandle wgpuSwiftCommandEncoderBeginRenderPass(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle requestBytesHandle);
WGPUSwiftHandle wgpuSwiftCommandEncoderBeginComputePass(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle labelBytesHandle, WGPUSwiftHandle timestampQuerySetHandle, bool hasBeginningIndex, uint32_t beginningIndex, bool hasEndIndex, uint32_t endIndex);
void wgpuSwiftCommandEncoderCopyBufferToBuffer(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle srcHandle, uint64_t srcOffset, WGPUSwiftHandle dstHandle, uint64_t dstOffset, uint64_t size);
void wgpuSwiftCommandEncoderCopyBufferToTexture(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle srcBufferHandle, uint64_t srcOffset, bool hasBytesPerRow, uint32_t bytesPerRow, bool hasRowsPerImage, uint32_t rowsPerImage, WGPUSwiftHandle dstTextureHandle, uint32_t mipLevel, uint32_t originX, uint32_t originY, uint32_t originZ, uint8_t aspectRaw, uint32_t width, uint32_t height, uint32_t depthOrArrayLayers);
void wgpuSwiftCommandEncoderCopyTextureToBuffer(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle srcTextureHandle, uint32_t mipLevel, uint32_t originX, uint32_t originY, uint32_t originZ, uint8_t aspectRaw, WGPUSwiftHandle dstBufferHandle, uint64_t dstOffset, bool hasBytesPerRow, uint32_t bytesPerRow, bool hasRowsPerImage, uint32_t rowsPerImage, uint32_t width, uint32_t height, uint32_t depthOrArrayLayers);
void wgpuSwiftCommandEncoderCopyTextureToTexture(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle srcTextureHandle, uint32_t srcMipLevel, uint32_t srcOriginX, uint32_t srcOriginY, uint32_t srcOriginZ, WGPUSwiftHandle dstTextureHandle, uint32_t dstMipLevel, uint32_t dstOriginX, uint32_t dstOriginY, uint32_t dstOriginZ, uint32_t width, uint32_t height, uint32_t depthOrArrayLayers);
void wgpuSwiftCommandEncoderClearBuffer(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle bufferHandle, uint64_t offset, bool hasSize, uint64_t size);
void wgpuSwiftCommandEncoderPushDebugGroup(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftCommandEncoderPopDebugGroup(WGPUSwiftHandle encoderHandle);
void wgpuSwiftCommandEncoderInsertDebugMarker(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftCommandEncoderWriteTimestamp(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle querySetHandle, uint32_t queryIndex);
void wgpuSwiftCommandEncoderResolveQuerySet(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle querySetHandle, uint32_t firstQuery, uint32_t queryCount, WGPUSwiftHandle destinationHandle, uint64_t destinationOffset);
WGPUSwiftHandle wgpuSwiftCommandEncoderFinish(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle labelBytesHandle);
WGPUSwiftHandle wgpuSwiftCommandEncoderBeginInvalidRenderPass(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle errorBytesHandle);
WGPUSwiftHandle wgpuSwiftCommandEncoderBeginInvalidComputePass(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle errorBytesHandle);
void wgpuSwiftCommandEncoderMakeInvalid(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle errorBytesHandle);

// MARK: - ComputePassEncoder

void wgpuSwiftComputePassSetPipeline(WGPUSwiftHandle passHandle, WGPUSwiftHandle pipelineHandle);
void wgpuSwiftComputePassDispatch(WGPUSwiftHandle passHandle, uint32_t x, uint32_t y, uint32_t z);
void wgpuSwiftComputePassDispatchIndirect(WGPUSwiftHandle passHandle, WGPUSwiftHandle indirectBufferHandle, uint64_t indirectOffset);
void wgpuSwiftComputePassEnd(WGPUSwiftHandle passHandle);
void wgpuSwiftComputePassSetBindGroup(WGPUSwiftHandle passHandle, uint32_t index, WGPUSwiftHandle bindGroupHandle, WGPUSwiftHandle dynamicOffsetsBytesHandle);
void wgpuSwiftComputePassSetImmediates(WGPUSwiftHandle passHandle, uint32_t rangeOffset, WGPUSwiftHandle dataBytesHandle);
void wgpuSwiftComputePassPushDebugGroup(WGPUSwiftHandle passHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftComputePassPopDebugGroup(WGPUSwiftHandle passHandle);
void wgpuSwiftComputePassInsertDebugMarker(WGPUSwiftHandle passHandle, WGPUSwiftHandle labelBytesHandle);

// MARK: - RenderPassEncoder

void wgpuSwiftRenderPassSetPipeline(WGPUSwiftHandle passHandle, WGPUSwiftHandle pipelineHandle);
void wgpuSwiftRenderPassSetIndexBuffer(WGPUSwiftHandle passHandle, WGPUSwiftHandle bufferHandle, uint8_t formatRaw, uint64_t offset, bool hasSize, uint64_t size);
void wgpuSwiftRenderPassSetVertexBuffer(WGPUSwiftHandle passHandle, uint32_t slot, WGPUSwiftHandle bufferHandle, uint64_t offset, bool hasSize, uint64_t size);
void wgpuSwiftRenderPassDraw(WGPUSwiftHandle passHandle, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance);
void wgpuSwiftRenderPassDrawIndexed(WGPUSwiftHandle passHandle, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance);
void wgpuSwiftRenderPassDrawIndirect(WGPUSwiftHandle passHandle, WGPUSwiftHandle indirectBufferHandle, uint64_t indirectOffset);
void wgpuSwiftRenderPassDrawIndexedIndirect(WGPUSwiftHandle passHandle, WGPUSwiftHandle indirectBufferHandle, uint64_t indirectOffset);
void wgpuSwiftRenderPassSetBindGroup(WGPUSwiftHandle passHandle, uint32_t index, WGPUSwiftHandle bindGroupHandle, WGPUSwiftHandle dynamicOffsetsBytesHandle);
void wgpuSwiftRenderPassSetImmediates(WGPUSwiftHandle passHandle, uint32_t rangeOffset, WGPUSwiftHandle dataBytesHandle);
void wgpuSwiftRenderPassPushDebugGroup(WGPUSwiftHandle passHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftRenderPassPopDebugGroup(WGPUSwiftHandle passHandle);
void wgpuSwiftRenderPassInsertDebugMarker(WGPUSwiftHandle passHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftRenderPassSetViewport(WGPUSwiftHandle passHandle, float x, float y, float width, float height, float minDepth, float maxDepth);
void wgpuSwiftRenderPassSetScissorRect(WGPUSwiftHandle passHandle, uint32_t x, uint32_t y, uint32_t width, uint32_t height);
void wgpuSwiftRenderPassSetBlendConstant(WGPUSwiftHandle passHandle, double red, double green, double blue, double alpha);
void wgpuSwiftRenderPassSetStencilReference(WGPUSwiftHandle passHandle, uint32_t reference);
void wgpuSwiftRenderPassBeginOcclusionQuery(WGPUSwiftHandle passHandle, uint32_t queryIndex);
void wgpuSwiftRenderPassEndOcclusionQuery(WGPUSwiftHandle passHandle);
void wgpuSwiftRenderPassExecuteBundles(WGPUSwiftHandle passHandle, WGPUSwiftHandle bundleHandlesBytesHandle);
void wgpuSwiftRenderPassEnd(WGPUSwiftHandle passHandle);
void wgpuSwiftRenderPassMakeInvalid(WGPUSwiftHandle passHandle, WGPUSwiftHandle errorBytesHandle);

// MARK: - RenderBundleEncoder

void wgpuSwiftRenderBundleEncoderSetPipeline(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle pipelineHandle);
void wgpuSwiftRenderBundleEncoderSetIndexBuffer(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle bufferHandle, uint8_t formatRaw, uint64_t offset, bool hasSize, uint64_t size);
void wgpuSwiftRenderBundleEncoderSetVertexBuffer(WGPUSwiftHandle encoderHandle, uint32_t slot, WGPUSwiftHandle bufferHandle, uint64_t offset, bool hasSize, uint64_t size);
void wgpuSwiftRenderBundleEncoderDraw(WGPUSwiftHandle encoderHandle, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance);
void wgpuSwiftRenderBundleEncoderDrawIndexed(WGPUSwiftHandle encoderHandle, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance);
void wgpuSwiftRenderBundleEncoderDrawIndirect(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle indirectBufferHandle, uint64_t indirectOffset);
void wgpuSwiftRenderBundleEncoderDrawIndexedIndirect(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle indirectBufferHandle, uint64_t indirectOffset);
void wgpuSwiftRenderBundleEncoderSetBindGroup(WGPUSwiftHandle encoderHandle, uint32_t index, WGPUSwiftHandle bindGroupHandle, WGPUSwiftHandle dynamicOffsetsBytesHandle);
void wgpuSwiftRenderBundleEncoderSetImmediates(WGPUSwiftHandle encoderHandle, uint32_t rangeOffset, WGPUSwiftHandle dataBytesHandle);
void wgpuSwiftRenderBundleEncoderPushDebugGroup(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftRenderBundleEncoderPopDebugGroup(WGPUSwiftHandle encoderHandle);
void wgpuSwiftRenderBundleEncoderInsertDebugMarker(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle labelBytesHandle);
WGPUSwiftHandle wgpuSwiftRenderBundleEncoderFinish(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle labelBytesHandle);
void wgpuSwiftRenderBundleEncoderMakeInvalid(WGPUSwiftHandle encoderHandle, WGPUSwiftHandle errorBytesHandle);

// MARK: - PresentationContext

void wgpuSwiftPresentationConfigure(WGPUSwiftHandle ctxHandle, WGPUSwiftHandle deviceHandle, uint8_t formatRaw, uint8_t usageRaw, uint32_t width, uint32_t height, bool reportValidationErrors);
void wgpuSwiftPresentationUnconfigure(WGPUSwiftHandle ctxHandle);
void wgpuSwiftPresentationPresent(WGPUSwiftHandle ctxHandle, uint32_t frameIndex);
WGPUSwiftHandle wgpuSwiftPresentationGetCurrentTexture(WGPUSwiftHandle ctxHandle, uint32_t frameIndex);
void wgpuSwiftPresentationRenderBufferWasReplaced(WGPUSwiftHandle ctxHandle, uint32_t frameIndex);
double wgpuSwiftPresentationLastFrameGPUCost(WGPUSwiftHandle ctxHandle);
double wgpuSwiftPresentationLastFramePresentStall(WGPUSwiftHandle ctxHandle);
bool wgpuSwiftPresentationCopyRenderBuffer(WGPUSwiftHandle ctxHandle, uint32_t bufferIndex, WGPUSwiftHandle ioSurfaceHandle);
void wgpuSwiftPresentationBeginUpdatingIOSurfaces(WGPUSwiftHandle ctxHandle, int64_t capacity);
void wgpuSwiftPresentationAppendIOSurface(WGPUSwiftHandle ctxHandle, WGPUSwiftHandle ioSurfaceHandle);
void wgpuSwiftPresentationFinishUpdatingIOSurfaces(WGPUSwiftHandle ctxHandle);
void wgpuSwiftPresentationWaitForSubmittedWork(WGPUSwiftHandle ctxHandle, uint64_t cbCtx, WGPUSwiftVoidCallback cb);
void wgpuSwiftPresentationReplaceIOSurface(WGPUSwiftHandle ctxHandle, uint32_t index, WGPUSwiftHandle ioSurfaceHandle);

// MARK: - XR

WGPUSwiftHandle wgpuSwiftXRBindingCreateProjectionLayer(WGPUSwiftHandle bindingHandle, uint8_t colorFormatRaw, bool hasDepthStencilFormat, uint8_t depthStencilFormatRaw, uint8_t usageRaw);
WGPUSwiftHandle wgpuSwiftXRBindingGetViewSubImage(WGPUSwiftHandle bindingHandle, WGPUSwiftHandle layerHandle);
void wgpuSwiftXRProjectionLayerStartFrame(WGPUSwiftHandle layerHandle, WGPUSwiftHandle colorIOSurfaceHandle, WGPUSwiftHandle depthIOSurfaceHandle);
void wgpuSwiftXRProjectionLayerEndFrame(WGPUSwiftHandle layerHandle);
void wgpuSwiftXRProjectionLayerDestroy(WGPUSwiftHandle layerHandle);
WGPUSwiftHandle wgpuSwiftXRSubImageColorTexture(WGPUSwiftHandle subImageHandle);
WGPUSwiftHandle wgpuSwiftXRSubImageDepthStencilTexture(WGPUSwiftHandle subImageHandle);

#ifdef __cplusplus
}
#endif
