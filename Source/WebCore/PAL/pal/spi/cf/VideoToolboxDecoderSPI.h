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

// FIXME: Remove the `__has_feature(modules)` condition when possible.
#if !__has_feature(modules)

#include <wtf/Compiler.h>
#include <wtf/Platform.h>

#if PLATFORM(MAC)

DECLARE_SYSTEM_HEADER

#include <VideoToolbox/VideoToolbox.h>
#include <pal/spi/cf/CoreMediaSPI.h>

#if USE(APPLE_INTERNAL_SDK)

#include <VideoToolbox/VTVideoDecoder.h>
#include <VideoToolbox/VTVideoDecoderRegistration.h>

#else

WTF_EXTERN_C_BEGIN

#pragma pack(push, 4)

#ifndef VTVIDEODECODERREF
typedef struct CF_BRIDGED_TYPE(id) OpaqueVTVideoDecoder* VTVideoDecoderRef;
#define VTVIDEODECODERREF 1
#endif

typedef struct OpaqueVTVideoDecoderSession* VTVideoDecoderSession;
typedef struct OpaqueVTVideoDecoderFrame* VTVideoDecoderFrame;

typedef OSStatus (*VTVideoDecoderFunction_CreateInstance)(CMVideoCodecType, CFAllocatorRef, VTVideoDecoderRef* instanceOut);
typedef OSStatus (*VTVideoDecoderFunction_StartSession)(VTVideoDecoderRef, VTVideoDecoderSession, CMVideoFormatDescriptionRef);
typedef OSStatus (*VTVideoDecoderFunction_DecodeFrame)(VTVideoDecoderRef, VTVideoDecoderFrame, CMSampleBufferRef, VTDecodeFrameFlags, VTDecodeInfoFlags* infoFlagsOut);
typedef OSStatus (*VTVideoDecoderFunction_CopySupportedPropertyDictionary)(VTVideoDecoderRef, CFDictionaryRef* supportedPropertyDictionaryOut);
typedef OSStatus (*VTVideoDecoderFunction_SetProperties)(VTVideoDecoderRef, CFDictionaryRef);
typedef OSStatus (*VTVideoDecoderFunction_CopySerializableProperties)(VTVideoDecoderRef, CFAllocatorRef, CFDictionaryRef* dictionaryOut);
typedef Boolean (*VTVideoDecoderFunction_CanAcceptFormatDescription)(VTVideoDecoderRef, CMFormatDescriptionRef);
typedef OSStatus (*VTVideoDecoderFunction_FinishDelayedFrames)(VTVideoDecoderRef);

enum {
    kVTVideoDecoder_ClassVersion_1 = 1,
    kVTVideoDecoder_ClassVersion_2 = 2,
};

typedef struct {
    CMBaseClassVersion version;
    VTVideoDecoderFunction_StartSession startSession;
    VTVideoDecoderFunction_DecodeFrame decodeFrame;
    VTVideoDecoderFunction_CopySupportedPropertyDictionary copySupportedPropertyDictionary;
    VTVideoDecoderFunction_SetProperties setProperties;
    VTVideoDecoderFunction_CopySerializableProperties copySerializableProperties;
    VTVideoDecoderFunction_CanAcceptFormatDescription canAcceptFormatDescription;
    VTVideoDecoderFunction_FinishDelayedFrames finishDelayedFrames;
} VTVideoDecoderClass;

typedef struct {
    CMBaseVTable base;
    const VTVideoDecoderClass* videoDecoderClass;
} VTVideoDecoderVTable;

#pragma pack(pop)

VT_EXPORT CMBaseClassID VTVideoDecoderGetClassID(void);
VT_EXPORT OSStatus VTDecoderSessionEmitDecodedFrame(VTVideoDecoderSession, VTVideoDecoderFrame, OSStatus, VTDecodeInfoFlags, CVImageBufferRef);
VT_EXPORT OSStatus VTRegisterVideoDecoder(CMVideoCodecType, VTVideoDecoderFunction_CreateInstance);
VT_EXPORT CFDictionaryRef VTDecoderSessionGetDestinationPixelBufferAttributes(VTVideoDecoderSession);
VT_EXPORT OSStatus VTDecoderSessionSetPixelBufferAttributes(VTVideoDecoderSession, CFDictionaryRef);
VT_EXPORT OSStatus VTDecoderSessionCreatePixelBuffer(VTVideoDecoderSession, VTVideoDecoderFrame, CF_RETURNS_RETAINED CVPixelBufferRef*);

WTF_EXTERN_C_END

#endif // USE(APPLE_INTERNAL_SDK)

#endif // PLATFORM(MAC)

#endif // !__has_feature(modules)
