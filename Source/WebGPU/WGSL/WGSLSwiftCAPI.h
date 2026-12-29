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

typedef uint64_t WGSLSwiftHandle;

WGSLSwiftHandle wgslSwiftBytesCreate(uint64_t capacity);
void wgslSwiftBytesAppend8Words(WGSLSwiftHandle bytesHandle, uint64_t w0, uint64_t w1, uint64_t w2, uint64_t w3, uint64_t w4, uint64_t w5, uint64_t w6, uint64_t w7, uint32_t byteCount);
uint64_t wgslSwiftBytesLength(WGSLSwiftHandle bytesHandle);
uint64_t wgslSwiftBytesReadWord(WGSLSwiftHandle bytesHandle, uint64_t byteOffset);
void wgslSwiftReleaseHandle(WGSLSwiftHandle);

bool wgslSwiftIsImplemented(void);
int8_t wgslSwiftReadUserDefaultBool(WGSLSwiftHandle keyBytesHandle);
void wgslSwiftPurgeCaches(void);

WGSLSwiftHandle wgslSwiftStaticCheck(WGSLSwiftHandle requestBytesHandle);
WGSLSwiftHandle wgslSwiftModulePrepare(WGSLSwiftHandle moduleHandle, WGSLSwiftHandle requestBytesHandle);
WGSLSwiftHandle wgslSwiftPreparedGenerate(WGSLSwiftHandle preparedHandle, WGSLSwiftHandle requestBytesHandle);
WGSLSwiftHandle wgslSwiftModuleEvaluateWorkgroupSize(WGSLSwiftHandle moduleHandle, uint32_t widthExprId, uint32_t heightExprId, uint32_t depthExprId, WGSLSwiftHandle constantsBytesHandle);
uint64_t wgslSwiftModuleMemoryFootprint(WGSLSwiftHandle moduleHandle);
bool wgslSwiftModuleContainsOverride(WGSLSwiftHandle moduleHandle, WGSLSwiftHandle keyBytesHandle);

#ifdef __cplusplus
}
#endif
