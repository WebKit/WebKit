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

#include <WebCore/EventTarget.h>
#include <WebCore/GCWeak.h>
#include <WebCore/IntRect.h>
#include <WebCore/TextTrackRepresentationCocoa.h>

namespace WebCore {
class HTMLMediaElement;
class WeakPtrImplWithEventTargetData;
}

namespace WebKit {

class WebPage;

class WebTextTrackRepresentationCocoa final : public WebCore::TextTrackRepresentationCocoa {
    WTF_MAKE_TZONE_ALLOCATED(WebTextTrackRepresentationCocoa);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(WebTextTrackRepresentationCocoa);
public:
    explicit WebTextTrackRepresentationCocoa(WebCore::TextTrackRepresentationClient&, WebCore::HTMLMediaElement&);
    virtual ~WebTextTrackRepresentationCocoa() = default;

private:
    void setBounds(const WebCore::IntRect&) final;
    WebCore::IntRect bounds() const final { return m_bounds; }
    void update() final;
    void setContentScale(float) final;
    void setHidden(bool) const final;

    WebCore::IntRect m_bounds;
    WeakPtr<WebPage> m_page;
    WebCore::GCWeak<WebCore::HTMLMediaElement> m_mediaElement;
};

} // namespace WebKit
