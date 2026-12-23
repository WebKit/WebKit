/*
 * Copyright (C) 2014 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE, INC. ``AS IS'' AND ANY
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
 *
 */

#pragma once

#if ENABLE(CONTEXT_MENUS)

#include <WebCore/GCPersistent.h>
#include <WebCore/HTMLMediaElementIdentifier.h>
#include <WebCore/HitTestResult.h>
#include <WebCore/NativeImage.h>

namespace WebCore {

class Event;

enum class ContextMenuContextType : uint8_t {
    ContextMenu,
#if ENABLE(SERVICE_CONTROLS)
    ServicesMenu,
#endif // ENABLE(SERVICE_CONTROLS)
#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    MediaControls,
#endif // ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
};

class ContextMenuContext {
public:
    using Type = ContextMenuContextType;

    ContextMenuContext();
    ContextMenuContext(Type, const HitTestResult&, Event*);

    ~ContextMenuContext();

    ContextMenuContext& operator=(const ContextMenuContext&);

    Type type() const { return m_type; }

    const HitTestResult& hitTestResult() const LIFETIME_BOUND { return m_hitTestResult; }
    Event* event() const LIFETIME_BOUND { return m_event.get(); }

    void setSelectedText(const String& selectedText) { m_selectedText = selectedText; }
    const String& selectedText() const LIFETIME_BOUND { return m_selectedText; }

    bool hasEntireImage() const { return m_hasEntireImage; }
    bool allowsFollowingLink() const { return m_allowsFollowingLink; }
    bool allowsFollowingImageURL() const { return m_allowsFollowingImageURL; }

#if ENABLE(CONTEXT_MENU_QR_CODE_DETECTION)
    void setPotentialQRCodeNodeSnapshotImage(NativeImage* image) { m_potentialQRCodeNodeSnapshotImage = image; }
    NativeImage* potentialQRCodeNodeSnapshotImage() const LIFETIME_BOUND { return m_potentialQRCodeNodeSnapshotImage.get(); }

    void setPotentialQRCodeViewportSnapshotImage(NativeImage* image) { m_potentialQRCodeViewportSnapshotImage = image; }
    NativeImage* potentialQRCodeViewportSnapshotImage() const LIFETIME_BOUND { return m_potentialQRCodeViewportSnapshotImage.get(); }
#endif

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    void setMediaElementIdentifier(HTMLMediaElementIdentifier identifier) { m_mediaElementIdentifier = identifier; }
    std::optional<HTMLMediaElementIdentifier> mediaElementIdentifier() const { return m_mediaElementIdentifier; }
#endif

private:
    Type m_type { Type::ContextMenu };
    HitTestResult m_hitTestResult;
    GCPersistent<Event> m_event;
    String m_selectedText;
    bool m_hasEntireImage { false };
    bool m_allowsFollowingLink { false };
    bool m_allowsFollowingImageURL { false };

#if ENABLE(CONTEXT_MENU_QR_CODE_DETECTION)
    RefPtr<NativeImage> m_potentialQRCodeNodeSnapshotImage;
    RefPtr<NativeImage> m_potentialQRCodeViewportSnapshotImage;
#endif

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    Markable<HTMLMediaElementIdentifier> m_mediaElementIdentifier;
#endif
};

} // namespace WebCore

#endif // ENABLE(CONTEXT_MENUS)
