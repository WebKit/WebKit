/*
 * Copyright (C) 2023-2024 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/ImageBufferBackend.h>
#include <WebCore/NullGraphicsContext.h>
#include <memory>
#include <wtf/TypeCasts.h>

namespace WebCore {

// Backend for ImageBuffers that failed to allocate.
class WEBCORE_EXPORT NullImageBufferBackend final : public ImageBufferBackend {
public:
    static std::unique_ptr<NullImageBufferBackend> create(const ImageBufferParameters&, const ImageBufferCreationContext&);
    ~NullImageBufferBackend();
    size_t memoryCost() const final;

    NullGraphicsContext& context() final;
    RefPtr<NativeImage> copyNativeImage() final;
    RefPtr<NativeImage> createNativeImageReference() final;
    void getPixelBuffer(const IntRect&, PixelBuffer&) final;
    void putPixelBuffer(const PixelBufferSourceView&, const IntRect&, const IntPoint&, AlphaPremultiplication) final;
    bool canMapBackingStore() const final;
    String debugDescription() const final;

#ifndef RC_REMOVE_SEC_ACCEL_3
    void releaseGraphicsContext() final;
    bool hasGraphicsContext() const final;

#endif // RC_REMOVE_SEC_ACCEL_3
private:
    using ImageBufferBackend::ImageBufferBackend;
    unsigned bytesPerRow() const final;
    bool isNullImageBufferBackend() const final;

#ifdef RC_REMOVE_SEC_ACCEL_3
    NullGraphicsContext m_context;
#else
    std::unique_ptr<NullGraphicsContext> m_context;
#endif // RC_REMOVE_SEC_ACCEL_3
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::NullImageBufferBackend)
    static bool isType(const WebCore::ImageBufferBackend& backend) { return backend.isNullImageBufferBackend(); }
SPECIALIZE_TYPE_TRAITS_END()

