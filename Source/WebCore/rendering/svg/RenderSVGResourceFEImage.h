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

#pragma once

#include "RenderSVGResourceFilterPrimitive.h"
#include "StyleImage.h"

namespace WebCore {

class SVGFEImageElement;

class RenderSVGResourceFEImage final : public RenderSVGResourceFilterPrimitive {
    WTF_MAKE_TZONE_ALLOCATED(RenderSVGResourceFEImage);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderSVGResourceFEImage);
public:
    RenderSVGResourceFEImage(SVGFEImageElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderSVGResourceFEImage();

    Style::Image* styleImage() const LIFETIME_BOUND { return m_styleImage.get(); }
    void setImage(RefPtr<Style::Image>&& image) { setLoadedImage(m_styleImage, WTF::move(image)); }

private:
    void willBeDestroyed() final;
    void imageChanged(const Style::Image&, const IntRect* = nullptr) override final;
    void forEachStyleImage(NOESCAPE const ScopedLambda<void(Style::Image&)>&) override final;

    RefPtr<Style::Image> m_styleImage;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderSVGResourceFEImage, isRenderSVGResourceFEImage())
