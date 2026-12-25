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

#include "config.h"
#include "ShapeDetectionFactory.h"

#if ENABLE(GPU_PROCESS)

#include "Logging.h"
#include "RemoteBarcodeDetector.h"
#include "RemoteBarcodeDetectorMessages.h"
#include "RemoteFaceDetector.h"
#include "RemoteFaceDetectorMessages.h"
#include "RemoteRenderingBackend.h"
#include "RemoteTextDetector.h"
#include "RemoteTextDetectorMessages.h"
#include "StreamServerConnection.h"
#include <WebCore/BarcodeDetectorOptionsInterface.h>
#include <WebCore/BarcodeFormatInterface.h>
#include <WebCore/FaceDetectorOptionsInterface.h>

#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
#include <WebCore/BarcodeDetectorImplementation.h>
#include <WebCore/FaceDetectorImplementation.h>
#include <WebCore/TextDetectorImplementation.h>
#endif

#define MESSAGE_CHECK(assertion, connection) MESSAGE_CHECK_BASE(assertion, connection)

namespace WebKit::ShapeDetection {

void createBarcodeDetector(RemoteRenderingBackend& backend, ShapeDetectionIdentifier identifier, const WebCore::ShapeDetection::BarcodeDetectorOptions& options)
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    Ref receiver = RemoteBarcodeDetector::create(WebCore::ShapeDetection::BarcodeDetectorImpl::create(options), backend, identifier);
    Ref connection = backend.streamConnection();
    bool added = connection->tryStartReceivingMessages(receiver, Messages::RemoteBarcodeDetector::messageReceiverName(), identifier.toUInt64());
    MESSAGE_CHECK(added, connection);
#else
    UNUSED_PARAM(backend);
    UNUSED_PARAM(identifier);
    UNUSED_PARAM(options);
#endif
}

void createFaceDetector(RemoteRenderingBackend& backend, ShapeDetectionIdentifier identifier, const WebCore::ShapeDetection::FaceDetectorOptions& options)
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    Ref receiver = RemoteFaceDetector::create(WebCore::ShapeDetection::FaceDetectorImpl::create(options), backend, identifier);
    Ref connection = backend.streamConnection();
    bool added = connection->tryStartReceivingMessages(receiver, Messages::RemoteFaceDetector::messageReceiverName(), identifier.toUInt64());
    MESSAGE_CHECK(added, connection);
#else
    UNUSED_PARAM(backend);
    UNUSED_PARAM(identifier);
    UNUSED_PARAM(options);
#endif
}

void createTextDetector(RemoteRenderingBackend& backend, ShapeDetectionIdentifier identifier)
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    Ref receiver = RemoteTextDetector::create(WebCore::ShapeDetection::TextDetectorImpl::create(), backend, identifier);
    Ref connection = backend.streamConnection();
    bool added = connection->tryStartReceivingMessages(receiver, Messages::RemoteTextDetector::messageReceiverName(), identifier.toUInt64());
    MESSAGE_CHECK(added, connection);
#else
    UNUSED_PARAM(backend);
    UNUSED_PARAM(identifier);
#endif
}

void releaseBarcodeDetector(RemoteRenderingBackend& backend, ShapeDetectionIdentifier identifier)
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    Ref connection = backend.streamConnection();
    // After a GPU process crash, the web process releases detectors this backend never created (webkit.org/b/275245).
    connection->tryStopReceivingMessages(Messages::RemoteBarcodeDetector::messageReceiverName(), identifier.toUInt64());
#else
    UNUSED_PARAM(backend);
    UNUSED_PARAM(identifier);
#endif
}

void releaseFaceDetector(RemoteRenderingBackend& backend, ShapeDetectionIdentifier identifier)
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    Ref connection = backend.streamConnection();
    // See releaseBarcodeDetector.
    connection->tryStopReceivingMessages(Messages::RemoteFaceDetector::messageReceiverName(), identifier.toUInt64());
#else
    UNUSED_PARAM(backend);
    UNUSED_PARAM(identifier);
#endif
}

void releaseTextDetector(RemoteRenderingBackend& backend, ShapeDetectionIdentifier identifier)
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    Ref connection = backend.streamConnection();
    // See releaseBarcodeDetector.
    connection->tryStopReceivingMessages(Messages::RemoteTextDetector::messageReceiverName(), identifier.toUInt64());
#else
    UNUSED_PARAM(backend);
    UNUSED_PARAM(identifier);
#endif
}

void supportedBarcodeFormats(CompletionHandler<void(Vector<WebCore::ShapeDetection::BarcodeFormat>&&)>&& completionHandler)
{
#if HAVE(SHAPE_DETECTION_API_IMPLEMENTATION)
    WebCore::ShapeDetection::BarcodeDetectorImpl::getSupportedFormats(WTF::move(completionHandler));
#else
    completionHandler({ });
#endif
}

} // namespace WebKit::ShapeDetection

#undef MESSAGE_CHECK

#endif // ENABLE(GPU_PROCESS)
