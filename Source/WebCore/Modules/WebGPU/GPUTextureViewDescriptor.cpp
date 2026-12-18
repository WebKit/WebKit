/*
 * Copyright (C) 2026 Devin Rousso <webkit@devinrousso.com>. All rights reserved.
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
#include "GPUTextureViewDescriptor.h"

#if ENABLE(WEBGPU)

#include "JSGPUTextureAspect.h"
#include "JSGPUTextureFormat.h"
#include "JSGPUTextureViewDimension.h"
#include <wtf/JSONValues.h>

namespace WebCore {

Ref<JSON::Object> GPUTextureViewDescriptor::toJSON() const
{
    Ref json = GPUObjectDescriptorBase::toJSON();
    if (format)
        json->setString("format"_s, convertEnumerationToString(*format).releaseImpl());
    if (dimension)
        json->setString("dimension"_s, convertEnumerationToString(*dimension).releaseImpl());
    json->setDouble("usage"_s, usage);
    json->setString("aspect"_s, convertEnumerationToString(aspect).releaseImpl());
    json->setDouble("baseMipLevel"_s, baseMipLevel);
    if (mipLevelCount)
        json->setDouble("mipLevelCount"_s, *mipLevelCount);
    json->setDouble("baseArrayLayer"_s, baseArrayLayer);
    if (arrayLayerCount)
        json->setDouble("arrayLayerCount"_s, *arrayLayerCount);
    json->setString("swizzle"_s, swizzle.impl());
    return json;
}

} // namespace WebCore

#endif // ENABLE(WEBGPU)
