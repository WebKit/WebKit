/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#if ENABLE(GPU_PROCESS)

#include "ShapeDetectionIdentifier.h"
#include <wtf/CompletionHandler.h>
#include <wtf/Vector.h>

namespace WebCore::ShapeDetection {
enum class BarcodeFormat : uint8_t;
struct BarcodeDetectorOptions;
struct FaceDetectorOptions;
}

namespace WebKit {
class RemoteRenderingBackend;
}

// Creates and releases a RemoteRenderingBackend's shape detectors, which its stream connection holds as stream message receivers.
namespace WebKit::ShapeDetection {

void createBarcodeDetector(RemoteRenderingBackend&, ShapeDetectionIdentifier, const WebCore::ShapeDetection::BarcodeDetectorOptions&);
void createFaceDetector(RemoteRenderingBackend&, ShapeDetectionIdentifier, const WebCore::ShapeDetection::FaceDetectorOptions&);
void createTextDetector(RemoteRenderingBackend&, ShapeDetectionIdentifier);
void releaseBarcodeDetector(RemoteRenderingBackend&, ShapeDetectionIdentifier);
void releaseFaceDetector(RemoteRenderingBackend&, ShapeDetectionIdentifier);
void releaseTextDetector(RemoteRenderingBackend&, ShapeDetectionIdentifier);
void supportedBarcodeFormats(CompletionHandler<void(Vector<WebCore::ShapeDetection::BarcodeFormat>&&)>&&);

} // namespace WebKit::ShapeDetection

#endif // ENABLE(GPU_PROCESS)
