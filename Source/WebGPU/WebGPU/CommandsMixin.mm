/*
 * Copyright (c) 2021-2022 Apple Inc. All rights reserved.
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
#import "CommandsMixin.h"

#import "Buffer.h"
#import "Device.h"
#import "HardwareCapabilities.h"
#import "PipelineLayout.h"
#import "RenderPipeline.h"
#if ENABLE(WEBGPU_SWIFT)
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "WebGPUSwift-Generated.h"
#import <WebGPU/WebGPU.h>
#endif

namespace WebGPU::Metal {

bool CommandsMixin::prepareTheEncoderState() const
{
    // https://gpuweb.github.io/gpuweb/#abstract-opdef-prepare-the-encoder-state

    switch (m_state) {
    case EncoderState::Open:
        return true;
    case EncoderState::Locked:
        // FIXME: "Make encoder invalid"
        return false;
    case EncoderState::Ended:
        // FIXME: "Generate a validation error"
        return false;
    }
}

NSString* CommandsMixin::encoderStateName() const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::commandsMixinEncoderStateName(m_state);
#endif

    switch (m_state) {
    case EncoderState::Open:
        return @"Open";
    case EncoderState::Locked:
        return @"Locked";
    case EncoderState::Ended:
        return @"Ended";
    }
}

std::optional<uint64_t> CommandsMixin::bufferRangeSize(const Buffer& buffer, uint64_t offset, std::optional<uint64_t> size)
{
    auto bufferSize = buffer.initialSize();
    if (offset > bufferSize)
        return std::nullopt;

    auto rangeSize = size.value_or(bufferSize - offset);
    if (rangeSize > bufferSize - offset)
        return std::nullopt;

    return rangeSize;
}

} // namespace WebGPU::Metal
