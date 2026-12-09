/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "DeviceOrientationAndMotionAccessController.h"

#if ENABLE(DEVICE_ORIENTATION)

#include "Chrome.h"
#include "ChromeClient.h"
#include "Document.h"
#include "DocumentLoader.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "FrameLoader.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "Page.h"
#include "UserGestureIndicator.h"
#include <wtf/TZoneMallocInlines.h>
#include "FrameDestructionObserverInlines.h"
#include "DocumentPage.h"

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(DeviceOrientationAndMotionAccessController);

DeviceOrientationAndMotionAccessController::DeviceOrientationAndMotionAccessController(Page& page)
    : m_page(page)
{
}

DeviceOrientationOrMotionPermissionState DeviceOrientationAndMotionAccessController::accessState(const Document& document) const
{
    auto iterator = m_accessStatePerOrigin.find(document.securityOrigin().data());
    if (iterator != m_accessStatePerOrigin.end())
        return iterator->value;

    RefPtr page = m_page.get();
    if (!page)
        return DeviceOrientationOrMotionPermissionState::Denied;

    GCKeepAlivePtr topDocument = page->localTopDocument();
    bool topDocumentInAnotherProcess = !topDocument;
    if (topDocumentInAnotherProcess)
        return DeviceOrientationOrMotionPermissionState::Prompt;

    if (&document == topDocument.get() || protect(document.securityOrigin())->isSameOriginAs(protect(topDocument->securityOrigin()))) {
        auto* frame = topDocument->frame();
        if (auto* documentLoader = frame ? frame->loader().documentLoader() : nullptr)
            return documentLoader->deviceOrientationAndMotionAccessState();
    }

    return DeviceOrientationOrMotionPermissionState::Prompt;
}

void DeviceOrientationAndMotionAccessController::shouldAllowAccess(const Document& document, Function<void(DeviceOrientationOrMotionPermissionState)>&& callback)
{
    RefPtr page = document.page();
    RefPtr frame = document.frame();
    if (!page || !frame)
        return callback(DeviceOrientationOrMotionPermissionState::Denied);

    auto accessState = this->accessState(document);
    if (accessState != DeviceOrientationOrMotionPermissionState::Prompt)
        return callback(accessState);

    bool mayPrompt = UserGestureIndicator::processingUserGesture(&document);
    page->chrome().client().shouldAllowDeviceOrientationAndMotionAccess(protect(document.frame()).releaseNonNull(), mayPrompt, [weakThis = WeakPtr { *this }, securityOrigin = Ref { document.securityOrigin() }, callback = WTF::move(callback)](DeviceOrientationOrMotionPermissionState permissionState) mutable {
        {
            CheckedPtr checkedThis = weakThis.get();
            if (!checkedThis)
                return;

            checkedThis->m_accessStatePerOrigin.set(securityOrigin->data(), permissionState);
        }
        callback(permissionState);
        CheckedPtr checkedThis = weakThis.get();
        if (!checkedThis)
            return;

        if (permissionState != DeviceOrientationOrMotionPermissionState::Granted)
            return;

        RefPtr page = checkedThis->m_page.get();
        if (!page)
            return;

        page->forEachLocalFrame([](LocalFrame& localFrame) {
            RefPtr window = localFrame.window();
            if (!window)
                return;
            window->startListeningForDeviceOrientationIfNecessary();
            window->startListeningForDeviceMotionIfNecessary();
        });
    });
}

} // namespace WebCore

#endif // ENABLE(DEVICE_ORIENTATION)
