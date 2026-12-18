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

#include "config.h"
#include "ContextMenuContextDataWebProcess.h"

#if ENABLE(CONTEXT_MENUS)

#include "WebEventConversion.h"
#include "WebHitTestResultDataWebProcess.h"
#include <WebCore/ContextMenuContext.h>
#include <WebCore/MouseEvent.h>

namespace WebKit {

using namespace WebCore;

ContextMenuContextData makeContextMenuContextData(const IntPoint& menuLocation, const Vector<WebContextMenuItemData>& menuItems, const ContextMenuContext& context)
{
    std::optional<WebEventInputSource> inputSource;
    if (RefPtr event = dynamicDowncast<WebCore::MouseEvent>(context.event())) {
        inputSource = event->inputSource()
            .transform([](auto& source) {
                return kit(source);
            });
    }

    ContextMenuContextData data(context.type(), menuLocation, menuItems, makeWebHitTestResultData(context.hitTestResult(), true), context.selectedText(), context.hasEntireImage(), context.allowsFollowingLink(), context.allowsFollowingImageURL(), inputSource);

#if ENABLE(CONTEXT_MENU_QR_CODE_DETECTION)
    if (RefPtr image = context.potentialQRCodeNodeSnapshotImage())
        data.setPotentialQRCodeNodeSnapshotImage(*image);

    if (RefPtr image = context.potentialQRCodeViewportSnapshotImage())
        data.setPotentialQRCodeViewportSnapshotImage(*image);
#endif

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS)
    if (auto identifier = context.mediaElementIdentifier())
        data.setMediaElementIdentifier(*identifier);
#endif

    return data;
}

} // namespace WebKit

#endif // ENABLE(CONTEXT_MENUS)
