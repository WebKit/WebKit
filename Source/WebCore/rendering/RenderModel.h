/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#if ENABLE(MODEL_ELEMENT)

#include "RenderReplaced.h"

namespace WebCore {

namespace Style {
struct Difference;
}

class HTMLModelElement;

class RenderModel final : public RenderReplaced {
    WTF_MAKE_TZONE_ALLOCATED(RenderModel);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderModel);
public:
    RenderModel(HTMLModelElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderModel();

    NODELETE HTMLModelElement& modelElement() const;

    // Synchronous, so the layer switches to a new player before the old one is destroyed.
    void modelChanged();

private:
    void element() const = delete;
    ASCIILiteral renderName() const final { return "RenderModel"_s; }

    NaturalDimensions zoomedNaturalDimensions() const final;
    bool isSizedByNaturalDimensions() const final { return true; }

    NODELETE bool requiresLayer() const final;
    void paintReplaced(PaintInfo&, const LayoutPoint&) const final;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderModel, isRenderModel())

#endif
