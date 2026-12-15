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

#import "config.h"
#import "UserMediaPermissionRequestProxyCocoa.h"

#import "DisplayCaptureSessionManager.h"
#import "UserMediaPermissionRequestManagerProxy.h"
#import "WebPreferences.h"

namespace WebKit {
using namespace WebCore;

Ref<UserMediaPermissionRequestProxy> UserMediaPermissionRequestProxy::create(UserMediaPermissionRequestManagerProxy& manager, std::optional<UserMediaRequestIdentifier> userMediaID, FrameIdentifier mainFrameID, FrameInfoData&& frameInfo, Ref<SecurityOrigin>&& userMediaDocumentOrigin, Ref<SecurityOrigin>&& topLevelDocumentOrigin, Vector<CaptureDevice>&& audioDevices, Vector<CaptureDevice>&& videoDevices, MediaStreamRequest&& request, CompletionHandler<void(bool)>&& decisionCompletionHandler, Kind kind)
{
    return adoptRef(*new UserMediaPermissionRequestProxyCocoa(manager, userMediaID, mainFrameID, WTF::move(frameInfo), WTF::move(userMediaDocumentOrigin), WTF::move(topLevelDocumentOrigin), WTF::move(audioDevices), WTF::move(videoDevices), WTF::move(request), WTF::move(decisionCompletionHandler), kind));
}

UserMediaPermissionRequestProxyCocoa::UserMediaPermissionRequestProxyCocoa(UserMediaPermissionRequestManagerProxy& manager, std::optional<UserMediaRequestIdentifier> userMediaID, FrameIdentifier mainFrameID, FrameInfoData&& frameInfo, Ref<SecurityOrigin>&& userMediaDocumentOrigin, Ref<SecurityOrigin>&& topLevelDocumentOrigin, Vector<CaptureDevice>&& audioDevices, Vector<CaptureDevice>&& videoDevices, MediaStreamRequest&& request, CompletionHandler<void(bool)>&& decisionCompletionHandler, Kind kind)
    : UserMediaPermissionRequestProxy(manager, userMediaID, mainFrameID, WTF::move(frameInfo), WTF::move(userMediaDocumentOrigin), WTF::move(topLevelDocumentOrigin), WTF::move(audioDevices), WTF::move(videoDevices), WTF::move(request), WTF::move(decisionCompletionHandler), kind)
{
}

UserMediaPermissionRequestProxyCocoa::~UserMediaPermissionRequestProxyCocoa() = default;

void UserMediaPermissionRequestProxyCocoa::invalidate()
{
#if ENABLE(MEDIA_STREAM)
    bool hadPendingGetDisplayMediaPrompt = std::exchange(m_hasPendingGetDisplayMediaPrompt, false);
    RefPtr manager = this->manager();
    RefPtr page = hadPendingGetDisplayMediaPrompt && manager ? manager->page() : nullptr;
#endif

    // Cancelling the prompt may synchronously answer this request, so make it no longer be pending now.
    UserMediaPermissionRequestProxy::invalidate();

#if ENABLE(MEDIA_STREAM)
    if (page) {
        page->setIsPromptingForGetDisplayMedia({ });
        DisplayCaptureSessionManager::singleton().cancelGetDisplayMediaPrompt(*page);
    }
#endif
}

#if ENABLE(MEDIA_STREAM)
NODELETE static WebCore::MediaProducerMediaStateFlags promptingForGetDisplayMediaFlags(UserMediaDisplayCapturePromptType promptType)
{
    switch (promptType) {
    case UserMediaDisplayCapturePromptType::Window:
    case UserMediaDisplayCapturePromptType::Tab:
        // FIXME: Consider adding IsPromptingForTabCapture or IsPromptingForDisplayCapture
        return WebCore::MediaProducerMediaState::IsPromptingForWindowCapture;
    case UserMediaDisplayCapturePromptType::Screen:
        return WebCore::MediaProducerMediaState::IsPromptingForScreenCapture;
    case UserMediaDisplayCapturePromptType::WindowOrScreen:
    case UserMediaDisplayCapturePromptType::UserChoose:
        return { WebCore::MediaProducerMediaState::IsPromptingForWindowCapture, WebCore::MediaProducerMediaState::IsPromptingForScreenCapture };
    }
    ASSERT_NOT_REACHED();
    return { };
}
#endif

void UserMediaPermissionRequestProxyCocoa::promptForGetDisplayMedia(UserMediaDisplayCapturePromptType promptType)
{
#if ENABLE(MEDIA_STREAM)
    if (!manager())
        return;

    RefPtr page = manager()->page();
    if (!page)
        return;

    page->setIsPromptingForGetDisplayMedia(promptingForGetDisplayMediaFlags(promptType));

    m_hasPendingGetDisplayMediaPrompt = true;
    DisplayCaptureSessionManager::singleton().promptForGetDisplayMedia(*this, promptType, *page, topLevelDocumentSecurityOrigin().data(), [protectedThis = Ref { *this }, page = WTF::move(page)](std::optional<CaptureDevice> device) mutable {

        protectedThis->m_hasPendingGetDisplayMediaPrompt = false;

        if (!device) {
            page->setIsPromptingForGetDisplayMedia({ });
            protectedThis->deny(UserMediaPermissionRequestProxy::UserMediaAccessDenialReason::PermissionDenied);
            return;
        }

        protectedThis->setEligibleVideoDevices({ device.value() });
        protectedThis->allow(String(), device.value().persistentId());
    });
#else
    ASSERT_NOT_REACHED();
#endif
}

#if ENABLE(MEDIA_STREAM)
void UserMediaPermissionRequestProxyCocoa::showScreenCapturePermissionPrompt(CompletionHandler<void(std::optional<UserMediaDisplayCapturePromptType>)>&& completionHandler)
{
    RefPtr manager = this->manager();
    RefPtr page = manager ? manager->page() : nullptr;
    if (!page) {
        completionHandler(std::nullopt);
        return;
    }

    page->setIsPromptingForGetDisplayMedia(promptingForGetDisplayMediaFlags(UserMediaDisplayCapturePromptType::UserChoose));

    m_hasPendingGetDisplayMediaPrompt = true;
    DisplayCaptureSessionManager::singleton().showScreenCapturePermissionPrompt(*this, *page, [protectedThis = Ref { *this }, page = WTF::move(page), completionHandler = WTF::move(completionHandler)](auto promptType) mutable {
        // The prompting state is cleared here and set again when the application answers with a prompt decision.
        if (std::exchange(protectedThis->m_hasPendingGetDisplayMediaPrompt, false))
            page->setIsPromptingForGetDisplayMedia({ });

        completionHandler(promptType);
    });
}
#endif

bool UserMediaPermissionRequestProxyCocoa::canRequestDisplayCapturePermission()
{
#if ENABLE(MEDIA_STREAM)

    if (!DisplayCaptureSessionManager::singleton().overrideCanRequestDisplayCapturePermissionForTesting())
        return false;

    return DisplayCaptureSessionManager::singleton().canRequestDisplayCapturePermission();
#else
    return false;
#endif
}

} // namespace WebKit
