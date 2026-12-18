/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

#include "config.h"
#include "RenderSVGResourceFEImage.h"

#include "RenderSVGModelObjectInlines.h"
#include "SVGFEImageElement.h"
#include <wtf/ScopedLambda.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGResourceFEImage);

RenderSVGResourceFEImage::RenderSVGResourceFEImage(SVGFEImageElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderSVGResourceFilterPrimitive(Type::SVGResourceFEImage, element, WTF::move(style))
{
}

RenderSVGResourceFEImage::~RenderSVGResourceFEImage() = default;

void RenderSVGResourceFEImage::willBeDestroyed()
{
    loadedImageWillBeDestroyed(protect(m_styleImage).get());
    RenderSVGResourceFilterPrimitive::willBeDestroyed();
}

void RenderSVGResourceFEImage::forEachStyleImage(NOESCAPE const ScopedLambda<void(Style::Image&)>& function)
{
    RenderSVGResourceFilterPrimitive::forEachStyleImage(function);
    if (RefPtr image = m_styleImage)
        function(*image);
}

void RenderSVGResourceFEImage::imageChanged(const Style::Image&, const IntRect*)
{
    protect(filterPrimitiveElement())->markFilterEffectForRebuild();
}

} // namespace WebCore
