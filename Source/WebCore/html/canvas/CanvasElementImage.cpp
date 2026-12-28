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

#include "config.h"
#include "CanvasElementImage.h"

#include "ElementAncestorIteratorInlines.h"
#include "HTMLCanvasElement.h"

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CanvasElementImage);

Ref<CanvasElementImage> CanvasElementImage::create(CanvasElementSnapshot&& snapshot, Element& element)
{
    ASSERT(element.isCanvasDrawable());
    RefPtr canvasElement = ancestorsOfType<HTMLCanvasElement>(element).first();
    return adoptRef(*new CanvasElementImage(WTF::move(snapshot), element.nodeIdentifier(), canvasElement->nodeIdentifier()));
}

CanvasElementImage::CanvasElementImage(CanvasElementSnapshot&& snapshot, NodeIdentifier elementIdentifier, NodeIdentifier canavsElementIdentifier)
    : m_snapshot(WTF::move(snapshot))
    , m_elementIdentifier(elementIdentifier)
    , m_canavsElementIdentifier(canavsElementIdentifier)
{
}

RefPtr<Element> CanvasElementImage::element() const
{
    ASSERT(isMainThread());
    return m_elementIdentifier ? dynamicDowncast<Element>(Node::fromIdentifier(*m_elementIdentifier)) : nullptr;
}

RefPtr<HTMLCanvasElement> CanvasElementImage::canavsElement() const
{
    ASSERT(isMainThread());
    return m_canavsElementIdentifier ? dynamicDowncast<HTMLCanvasElement>(Node::fromIdentifier(*m_canavsElementIdentifier)) : nullptr;
}

void CanvasElementImage::close()
{
    m_snapshot = std::nullopt;
    m_elementIdentifier = std::nullopt;
    m_canavsElementIdentifier = std::nullopt;
}

} // namespace WebCore
