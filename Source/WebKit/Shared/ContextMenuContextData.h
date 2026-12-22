/*
 * Copyright (C) 2014-2020 Apple Inc. All rights reserved.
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

#include "IdentifierTypes.h"
#include "WebContextMenuItemData.h"
#include "WebHitTestResultData.h"
#include "WebKitSharedExportMacros.h"
#include <WebCore/ContextMenuContext.h>
#include <WebCore/ElementContext.h>

#if ENABLE(SERVICE_CONTROLS)
#include <WebCore/AttributedString.h>
#endif

namespace IPC {
class Decoder;
class Encoder;
}

namespace WebKit {

enum class WebEventInputSource : uint8_t;

class WEBKIT_SHARED_EXPORT ContextMenuContextData {
public:
    using Type = WebCore::ContextMenuContext::Type;

    ContextMenuContextData();
    ContextMenuContextData(Type, WebCore::IntPoint menuLocation, Vector<WebKit::WebContextMenuItemData> menuItems, WebHitTestResultData, String selectedText, bool hasEntireImage, bool allowsFollowingLink, bool allowsFollowingImageURL, std::optional<WebEventInputSource>);

    ContextMenuContextData(WebCore::ContextMenuContext::Type
        , WebCore::IntPoint&& menuLocation
        , Vector<WebContextMenuItemData>&& menuItems
        , std::optional<WebKit::WebHitTestResultData>&&
        , String&& selectedText
#if ENABLE(SERVICE_CONTROLS)
        , std::optional<WebCore::ShareableBitmapHandle>&& controlledImageHandle
        , WebCore::AttributedString&& controlledSelection
        , Vector<String>&& selectedTelephoneNumbers
        , bool selectionIsEditable
        , WebCore::IntRect&& controlledImageBounds
        , String&& controlledImageAttachmentID
        , std::optional<WebCore::ElementContext>&& controlledImageElementContext
        , String&& controlledImageMIMEType
#endif // ENABLE(SERVICE_CONTROLS)
#if ENABLE(CONTEXT_MENU_QR_CODE_DETECTION)
        , std::optional<WebCore::ShareableBitmapHandle>&& potentialQRCodeNodeSnapshotImageHandle
        , std::optional<WebCore::ShareableBitmapHandle>&& potentialQRCodeViewportSnapshotImageHandle
#endif // ENABLE(CONTEXT_MENU_QR_CODE_DETECTION)
        , bool hasEntireImage
        , bool allowsFollowingLink
        , bool allowsFollowingImageURL
#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
        , std::optional<WebCore::HTMLMediaElementIdentifier> mediaElementIdentifier
#endif
        , std::optional<WebEventInputSource> inputSource
#if HAVE(APPKIT_GESTURES_SUPPORT)
        , std::optional<ContextMenuForDragRequestIdentifier> dragRequestID
#endif
    );

    Type type() const { return m_type; }
    const WebCore::IntPoint& menuLocation() const LIFETIME_BOUND { return m_menuLocation; }
    const Vector<WebKit::WebContextMenuItemData>& menuItems() const LIFETIME_BOUND { return m_menuItems; }

    const std::optional<WebHitTestResultData>& webHitTestResultData() const LIFETIME_BOUND { return m_webHitTestResultData; }
    const String& selectedText() const LIFETIME_BOUND { return m_selectedText; }

    bool hasEntireImage() const { return m_hasEntireImage; }
    bool allowsFollowingLink() const { return m_allowsFollowingLink; }
    bool allowsFollowingImageURL() const { return m_allowsFollowingImageURL; }

#if ENABLE(SERVICE_CONTROLS)
    ContextMenuContextData(const WebCore::IntPoint& menuLocation, WebCore::AttributedString&& controlledSelection, const Vector<String>& selectedTelephoneNumbers, bool isEditable)
        : m_type(Type::ServicesMenu)
        , m_menuLocation(menuLocation)
        , m_controlledSelection(WTF::move(controlledSelection))
        , m_selectedTelephoneNumbers(selectedTelephoneNumbers)
        , m_selectionIsEditable(isEditable)
    {
    }

    ContextMenuContextData(const WebCore::IntPoint& menuLocation, bool isEditable, const WebCore::IntRect& imageRect, const String& attachmentID, const String& sourceImageMIMEType)
        : m_type(Type::ServicesMenu)
        , m_menuLocation(menuLocation)
        , m_selectionIsEditable(isEditable)
        , m_controlledImageBounds(imageRect)
        , m_controlledImageAttachmentID(attachmentID)
        , m_controlledImageMIMEType(sourceImageMIMEType)
    {
    }

    ContextMenuContextData(const WebCore::IntPoint& menuLocation, RefPtr<WebCore::ShareableBitmap>&& controlledImage, bool isEditable, const WebCore::IntRect& imageRect, const String& attachmentID, std::optional<WebCore::ElementContext>&&, const String& sourceImageMIMEType);

    WebCore::ShareableBitmap* controlledImage() const LIFETIME_BOUND { return m_controlledImage.get(); }
    std::optional<WebCore::ShareableBitmap::Handle> createControlledImageReadOnlyHandle() const;

    const WebCore::AttributedString& controlledSelection() const LIFETIME_BOUND { return m_controlledSelection; }
    const Vector<String>& selectedTelephoneNumbers() const LIFETIME_BOUND { return m_selectedTelephoneNumbers; }

    bool selectionIsEditable() const { return m_selectionIsEditable; }

    bool isServicesMenu() const { return m_type == ContextMenuContextData::Type::ServicesMenu; }
    NODELETE bool controlledDataIsEditable() const;
    WebCore::IntRect controlledImageBounds() const { return m_controlledImageBounds; };
    String controlledImageAttachmentID() const { return m_controlledImageAttachmentID; };
    std::optional<WebCore::ElementContext> controlledImageElementContext() const { return m_controlledImageElementContext; }
    String controlledImageMIMEType() const { return m_controlledImageMIMEType; }
#endif // ENABLE(SERVICE_CONTROLS)

#if ENABLE(CONTEXT_MENU_QR_CODE_DETECTION)
    WebCore::ShareableBitmap* potentialQRCodeNodeSnapshotImage() const LIFETIME_BOUND { return m_potentialQRCodeNodeSnapshotImage.get(); }
    std::optional<WebCore::ShareableBitmap::Handle> createPotentialQRCodeNodeSnapshotImageReadOnlyHandle() const;
    WebCore::ShareableBitmap* potentialQRCodeViewportSnapshotImage() const LIFETIME_BOUND { return m_potentialQRCodeViewportSnapshotImage.get(); }
    std::optional<WebCore::ShareableBitmap::Handle> createPotentialQRCodeViewportSnapshotImageReadOnlyHandle() const;

    const String& qrCodePayloadString() const LIFETIME_BOUND { return m_qrCodePayloadString; }
    void setQRCodePayloadString(const String& string) { m_qrCodePayloadString = string; }

    void setPotentialQRCodeNodeSnapshotImage(WebCore::NativeImage&);
    void setPotentialQRCodeViewportSnapshotImage(WebCore::NativeImage&);
#endif

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    void setMediaElementIdentifier(WebCore::HTMLMediaElementIdentifier identifier) { m_mediaElementIdentifier = identifier; }
    std::optional<WebCore::HTMLMediaElementIdentifier> mediaElementIdentifier() const { return m_mediaElementIdentifier; }
#endif

    std::optional<WebEventInputSource> inputSource() const { return m_inputSource; }
#if HAVE(APPKIT_GESTURES_SUPPORT)
    // The touch drag this menu was requested for, if any.
    void setDragRequestID(ContextMenuForDragRequestIdentifier requestID) { m_dragRequestID = requestID; }
    std::optional<ContextMenuForDragRequestIdentifier> dragRequestID() const { return m_dragRequestID; }
#endif

private:
    Type m_type;

    // This is in the coordinates of the main frame's view.
    // FIXME: rename to include the coordinate space.
    WebCore::IntPoint m_menuLocation;
    Vector<WebKit::WebContextMenuItemData> m_menuItems;

    std::optional<WebHitTestResultData> m_webHitTestResultData;
    String m_selectedText;
    bool m_hasEntireImage { false };
    bool m_allowsFollowingLink { false };
    bool m_allowsFollowingImageURL { false };

#if ENABLE(SERVICE_CONTROLS)
    RefPtr<WebCore::ShareableBitmap> m_controlledImage;
    WebCore::AttributedString m_controlledSelection;
    Vector<String> m_selectedTelephoneNumbers;
    bool m_selectionIsEditable;
    // This is in the coordinates of the main frame's view.
    // FIXME: rename to include the coordinate space.
    WebCore::IntRect m_controlledImageBounds;
    String m_controlledImageAttachmentID;
    std::optional<WebCore::ElementContext> m_controlledImageElementContext;
    String m_controlledImageMIMEType;
#endif

#if ENABLE(CONTEXT_MENU_QR_CODE_DETECTION)
    RefPtr<WebCore::ShareableBitmap> m_potentialQRCodeNodeSnapshotImage;
    RefPtr<WebCore::ShareableBitmap> m_potentialQRCodeViewportSnapshotImage;

    String m_qrCodePayloadString;
#endif

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    Markable<WebCore::HTMLMediaElementIdentifier> m_mediaElementIdentifier;
#endif

    std::optional<WebEventInputSource> m_inputSource;
#if HAVE(APPKIT_GESTURES_SUPPORT)
    std::optional<ContextMenuForDragRequestIdentifier> m_dragRequestID;
#endif
};

} // namespace WebKit

#endif // ENABLE(CONTEXT_MENUS)
