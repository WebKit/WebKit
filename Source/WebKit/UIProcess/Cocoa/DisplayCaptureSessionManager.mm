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

#import "config.h"
#import "DisplayCaptureSessionManager.h"

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)

#import "APIPageConfiguration.h"
#import "Logging.h"
#import "MediaPermissionUtilities.h"
#import "TabCapturePicker.h"
#import "TabCaptureWindow.h"
#import "UserMediaPermissionRequestManagerProxy.h"
#import "VisibleDomain.h"
#import "WKWebViewInternal.h"
#import "WebPageProxy.h"
#import "WebPageProxyTesting.h"
#import "WebProcess.h"
#import "WebProcessPool.h"
#import <WebCore/CaptureDeviceManager.h>
#import <WebCore/LocalizedStrings.h>
#import <WebCore/MockRealtimeMediaSourceCenter.h>
#import <WebCore/ScreenCaptureKitCaptureSource.h>
#import <WebCore/ScreenCaptureKitSharingSessionManager.h>
#import <WebCore/SecurityOriginData.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/MainThread.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/URLHelpers.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/StringToIntegerConversion.h>

namespace WebKit {

#if HAVE(SCREEN_CAPTURE_KIT)
void DisplayCaptureSessionManager::alertForGetDisplayMedia(WebPageProxy& page, const WebCore::SecurityOriginData& origin, CompletionHandler<void(DisplayCaptureSessionManager::CaptureSessionType)>&& completionHandler)
{
#if HAVE(WINDOW_CAPTURE)
    RetainPtr webView = page.cocoaView();
    RetainPtr window = [webView window];
    if (!window) {
        completionHandler(DisplayCaptureSessionManager::CaptureSessionType::None);
        return;
    }

    RetainPtr visibleOrigin = applicationVisibleNameFromOrigin(origin);
    if (!visibleOrigin)
        visibleOrigin = applicationVisibleName();

    bool canShareTab = protect(page.preferences())->screenCaptureForTabEnabled();

    SUPPRESS_UNRETAINED_ARG RetainPtr alertTitle = canShareTab
        ? adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"Allow “%@” to observe a window, screen, or tab?", "Message for window, screen and tab sharing prompt"), visibleOrigin.get()])
        : adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"Allow “%@” to observe one of your windows or screens?", "Message for window and screen sharing prompt"), visibleOrigin.get()]);
    RetainPtr<NSString> firstButtonString = canShareTab
        ? WEB_UI_NSSTRING(@"Allow to Share Window or Screen", "Allow window or screen button title in window, screen and tab sharing prompt")
        : WEB_UI_NSSTRING(@"Allow to Share Window", "Allow window button title in window and screen sharing prompt");
    RetainPtr<NSString> secondButtonString = canShareTab
        ? WEB_UI_NSSTRING(@"Allow to Share Tab", "Allow tab button title in window, screen and tab sharing prompt")
        : WEB_UI_NSSTRING(@"Allow to Share Screen", "Allow screen button title in window and screen sharing prompt");
    RetainPtr<NSString> doNotAllowButtonString = WEB_UI_NSSTRING_KEY(@"Don’t Allow", @"Don’t Allow (window and screen sharing)", "Disallow button title in window and screen sharing prompt");

    RetainPtr alert = adoptNS([[NSAlert alloc] init]);
    [alert setMessageText:alertTitle.get()];

    RetainPtr button = [alert addButtonWithTitle:firstButtonString];
    button.get().keyEquivalent = @"";

    button = [alert addButtonWithTitle:secondButtonString];
    button.get().keyEquivalent = @"";

    button = [alert addButtonWithTitle:doNotAllowButtonString];
    button.get().keyEquivalent = @"\E";

    dismissGetDisplayMediaAlert();
    m_getDisplayMediaAlert = alert;
    m_getDisplayMediaAlertPageIdentifier = page.identifier();

    [alert beginSheetModalForWindow:window completionHandler:[canShareTab, weakAlert = WeakObjCPtr<NSAlert> { alert }, completionBlock = makeBlockPtr(WTF::move(completionHandler))](NSModalResponse returnCode) {
        DisplayCaptureSessionManager::singleton().clearAlertIfNeeded(weakAlert.get());

        DisplayCaptureSessionManager::CaptureSessionType result = DisplayCaptureSessionManager::CaptureSessionType::None;
        switch (returnCode) {
        case NSAlertFirstButtonReturn:
            result = canShareTab ? DisplayCaptureSessionManager::CaptureSessionType::WindowOrScreen : DisplayCaptureSessionManager::CaptureSessionType::Window;
            break;
        case NSAlertSecondButtonReturn:
            result = canShareTab ? DisplayCaptureSessionManager::CaptureSessionType::Tab : DisplayCaptureSessionManager::CaptureSessionType::Screen;
            break;
        case NSAlertThirdButtonReturn:
            result = DisplayCaptureSessionManager::CaptureSessionType::None;
            break;
        }

        completionBlock(result);
    }];
#else
    UNUSED_PARAM(page);
    UNUSED_PARAM(origin);
    completionHandler(DisplayCaptureSessionManager::CaptureSessionType::None);
#endif // HAVE(WINDOW_CAPTURE)
}

#if HAVE(WINDOW_CAPTURE)
void DisplayCaptureSessionManager::clearAlertIfNeeded(NSAlert *alert)
{
    if (m_getDisplayMediaAlert != alert)
        return;

    m_getDisplayMediaAlert = nullptr;
    m_getDisplayMediaAlertPageIdentifier = std::nullopt;
}

void DisplayCaptureSessionManager::dismissGetDisplayMediaAlert()
{
    m_getDisplayMediaAlertPageIdentifier = std::nullopt;
    RetainPtr alert = std::exchange(m_getDisplayMediaAlert, nullptr);
    if (!alert)
        return;

    RetainPtr alertWindow = [alert window];
    [protect([alertWindow sheetParent]) endSheet:alertWindow returnCode:NSModalResponseCancel];
}

void DisplayCaptureSessionManager::showTabPicker(WebPageProxy& requestingPage, UserMediaPermissionRequestProxy& request, const WebCore::SecurityOriginData& origin, CompletionHandler<void(std::optional<WebCore::CaptureDevice>)>&& completionHandler)
{
    startTabPicker(requestingPage, origin, [request = Ref { request }, completionHandler = WTF::move(completionHandler)](auto&& pickedPage) mutable {
        if (!pickedPage) {
            completionHandler(std::nullopt);
            return;
        }
        DisplayCaptureSessionManager::singleton().startTabCapture(request, *pickedPage, WTF::move(completionHandler));
    });
}

Ref<TabCapturePicker> DisplayCaptureSessionManager::startTabPicker(WebPageProxy& requestingPage, const WebCore::SecurityOriginData& origin, CompletionHandler<void(RefPtr<WebPageProxy>&&)>&& completionHandler)
{
    if (RefPtr previousPicker = m_tabCapturePicker)
        previousPicker->cancel();
    ASSERT(!m_tabCapturePicker);

    Ref picker = TabCapturePicker::create(requestingPage, origin, [completionHandler = WTF::move(completionHandler)](auto&& pickedPage) mutable {
        DisplayCaptureSessionManager::singleton().m_tabCapturePicker = nullptr;
        completionHandler(WTF::move(pickedPage));
    });
    m_tabCapturePicker = picker.copyRef();
    picker->start();
    return picker;
}

Ref<TabCapturePicker> DisplayCaptureSessionManager::showTabPickerForTesting(WebPageProxy& requestingPage, CompletionHandler<void(RefPtr<WebPageProxy>&&)>&& callback)
{
    return startTabPicker(requestingPage, WebCore::SecurityOriginData::fromURL(URL { requestingPage.currentURL().releaseImpl() }), WTF::move(callback));
}

void DisplayCaptureSessionManager::startTabCapture(UserMediaPermissionRequestProxy& request, WebPageProxy& capturedPage, CompletionHandler<void(std::optional<WebCore::CaptureDevice>)>&& completionHandler)
{
    RefPtr requestingPage = request.page();
    if (!requestingPage || !protect(requestingPage->preferences())->useGPUProcessForDisplayCapture()) {
        completionHandler(std::nullopt);
        return;
    }

    RefPtr window = capturedPage.tabCaptureWindow();
    if (!window) {
        completionHandler(std::nullopt);
        return;
    }

    auto windowID = window->windowID();
    auto tabCaptureWindowIdentifier = window->identifier();
    Ref readyPromise = window->readyPromise();
    WeakPtr weakWindow = *window;
    auto pendingCaptureToken = window->pendingCaptureToken();
    request.setTabCaptureWindow(window.releaseNonNull());

    readyPromise->whenSettled(RunLoop::mainSingleton(), [request = Ref { request }, windowID, tabCaptureWindowIdentifier, weakWindow = WTF::move(weakWindow), pendingCaptureToken = WTF::move(pendingCaptureToken), completionHandler = WTF::move(completionHandler)](auto&& result) mutable {
        if (!result) {
            RELEASE_LOG_ERROR(WebRTC, "DisplayCaptureSessionManager::startTabCapture - the tab capture window has no content; aborting.");
            completionHandler(std::nullopt);
            return;
        }

        RefPtr requestingPage = request->page();
        if (!requestingPage) {
            completionHandler(std::nullopt);
            return;
        }

        Ref gpuProcess = protect(requestingPage->configuration().processPool())->ensureGPUProcess();
        gpuProcess->updateSandboxAccess(CaptureSandboxAccess::Display);
        auto consumerIdentifier = TabCaptureWindowConsumerIdentifier::generate();
        gpuProcess->selectWindowForCapture(windowID, tabCaptureWindowIdentifier, consumerIdentifier, [completionHandler = WTF::move(completionHandler), weakWindow = WTF::move(weakWindow), pendingCaptureToken = WTF::move(pendingCaptureToken), consumerIdentifier](auto&& device) mutable {
            if (RefPtr window = weakWindow.get(); window && device)
                window->addConsumer(consumerIdentifier);
            pendingCaptureToken = nullptr;
            completionHandler(WTF::move(device));
        });
    });
}
#endif // HAVE(WINDOW_CAPTURE)

#endif // HAVE(SCREEN_CAPTURE_KIT)

#if HAVE(WINDOW_CAPTURE)
void DisplayCaptureSessionManager::tabCaptureMutedStateDidChange(TabCaptureWindowIdentifier identifier, TabCaptureWindowConsumerIdentifier consumerIdentifier, bool isMuted)
{
    if (RefPtr window = TabCaptureWindow::fromIdentifier(identifier))
        window->setConsumerMuted(consumerIdentifier, isMuted);
}

void DisplayCaptureSessionManager::tabCaptureDidEnd(TabCaptureWindowIdentifier identifier, TabCaptureWindowConsumerIdentifier consumerIdentifier)
{
    RefPtr window = TabCaptureWindow::fromIdentifier(identifier);
    if (!window)
        return;

    window->removeConsumer(consumerIdentifier);
    if (window->hasConsumers())
        return;

    UserMediaPermissionRequestManagerProxy::forEach([identifier](auto& manager) {
        manager.removeTabCaptureWindow(identifier);
    });
}
#endif

std::optional<WebCore::CaptureDevice> DisplayCaptureSessionManager::deviceSelectedForTesting(WebCore::CaptureDevice::DeviceType deviceType, unsigned indexOfDeviceSelectedForTesting)
{
    unsigned index = 0;
    for (auto& device : borrow(WebCore::RealtimeMediaSourceCenter::singleton().displayCaptureFactory().displayCaptureDeviceManager().captureDevices())) {
        if (device.enabled() && device.type() == deviceType) {
            if (index == indexOfDeviceSelectedForTesting)
                return { device };
            ++index;
        }
    }

    return std::nullopt;
}

bool DisplayCaptureSessionManager::useMockCaptureDevices() const
{
    return m_indexOfDeviceSelectedForTesting || WebCore::MockRealtimeMediaSourceCenter::mockRealtimeMediaSourceCenterEnabled();
}

bool DisplayCaptureSessionManager::isAvailable()
{
#if HAVE(SCREEN_CAPTURE_KIT)
    return WebCore::ScreenCaptureKitCaptureSource::isAvailable();
#else
    return false;
#endif
}

DisplayCaptureSessionManager& DisplayCaptureSessionManager::singleton()
{
    ASSERT(isMainRunLoop());
    static NeverDestroyed<DisplayCaptureSessionManager> manager;
    return manager;
}

DisplayCaptureSessionManager::DisplayCaptureSessionManager()
{
}

DisplayCaptureSessionManager::~DisplayCaptureSessionManager() = default;

bool DisplayCaptureSessionManager::canRequestDisplayCapturePermission()
{
    if (useMockCaptureDevices())
        return m_systemCanPromptForTesting == PromptOverride::CanPrompt;

#if HAVE(SCREEN_CAPTURE_KIT)
    return true;
#else
    return false;
#endif
}

#if HAVE(SCREEN_CAPTURE_KIT)
NODELETE static WebCore::DisplayCapturePromptType toScreenCaptureKitPromptType(UserMediaDisplayCapturePromptType promptType)
{
    switch (promptType) {
    case UserMediaDisplayCapturePromptType::Screen:
        return WebCore::DisplayCapturePromptType::Screen;
    case UserMediaDisplayCapturePromptType::Window:
        return WebCore::DisplayCapturePromptType::Window;
    case UserMediaDisplayCapturePromptType::WindowOrScreen:
    case UserMediaDisplayCapturePromptType::UserChoose:
        return WebCore::DisplayCapturePromptType::WindowOrScreen;
    case UserMediaDisplayCapturePromptType::Tab:
        ASSERT_NOT_REACHED();
        return WebCore::DisplayCapturePromptType::Screen;
    }

    ASSERT_NOT_REACHED();
    return WebCore::DisplayCapturePromptType::Screen;
}
#endif

void DisplayCaptureSessionManager::promptForGetDisplayMedia(UserMediaPermissionRequestProxy& request, UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType promptType, WebPageProxy& page, const WebCore::SecurityOriginData& origin, CompletionHandler<void(std::optional<WebCore::CaptureDevice>)>&& completionHandler)
{
    ASSERT(request.isPending());

    if (promptType == UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::UserChoose && protect(page.preferences())->screenCaptureForTabEnabled()) {
        showScreenCapturePermissionPrompt(request, page, [this, weakPage = WeakPtr { page }, request = Ref { request }, origin, completionHandler = WTF::move(completionHandler)](auto chosenPromptType) mutable {
            RefPtr protectedPage = weakPage;
            if (!protectedPage || !chosenPromptType) {
                completionHandler(std::nullopt);
                return;
            }

            ASSERT(*chosenPromptType != UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::UserChoose);
            promptForGetDisplayMedia(request, *chosenPromptType, *protectedPage, origin, WTF::move(completionHandler));
        });
        return;
    }

    if (useMockCaptureDevices()) {
#if HAVE(WINDOW_CAPTURE)
        if (protect(page.preferences())->screenCaptureForTabEnabled()) {
            RefPtr pageForTesting = page.pageForTesting();
            RefPtr capturedPage = pageForTesting ? pageForTesting->tabPickedForGetDisplayMediaForTesting() : nullptr;
            if (!capturedPage && promptType == UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::Tab)
                capturedPage = &page;
            if (capturedPage) {
                startTabCapture(request, *capturedPage, WTF::move(completionHandler));
                return;
            }
        }
#endif

        auto index = m_indexOfDeviceSelectedForTesting.value_or(0);
        completionHandler([&] -> std::optional<WebCore::CaptureDevice> {
            switch (promptType) {
            case UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::Tab:
                return std::nullopt;
            case UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::Window:
                return deviceSelectedForTesting(WebCore::CaptureDevice::DeviceType::Window, index);
            case UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::WindowOrScreen:
            case UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::UserChoose:
            case UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::Screen:
                return deviceSelectedForTesting(WebCore::CaptureDevice::DeviceType::Screen, index);
            }
            ASSERT_NOT_REACHED();
            return std::nullopt;
        }());
        return;
    }

#if HAVE(SCREEN_CAPTURE_KIT)
    if (!isAvailable()) {
        completionHandler(std::nullopt);
        return;
    }

    if (promptType == UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType::Tab) {
#if HAVE(WINDOW_CAPTURE)
        if (protect(page.preferences())->screenCaptureForTabEnabled()) {
            showTabPicker(page, request, origin, WTF::move(completionHandler));
            return;
        }
#endif
        completionHandler(std::nullopt);
        return;
    }

    if (!WebCore::ScreenCaptureKitSharingSessionManager::isAvailable()) {
        completionHandler(std::nullopt);
        return;
    }

    if (!protect(page.preferences())->useGPUProcessForDisplayCapture()) {
        WebCore::ScreenCaptureKitSharingSessionManager::singleton().promptForGetDisplayMedia(toScreenCaptureKitPromptType(promptType), WTF::move(completionHandler));
        return;
    }

    Ref gpuProcess = protect(page.configuration().processPool())->ensureGPUProcess();
    gpuProcess->updateSandboxAccess(CaptureSandboxAccess::Display);
    gpuProcess->promptForGetDisplayMedia(toScreenCaptureKitPromptType(promptType), WTF::move(completionHandler));
#else
    UNUSED_PARAM(request);
    completionHandler(std::nullopt);
#endif // HAVE(SCREEN_CAPTURE_KIT)
}

void DisplayCaptureSessionManager::showScreenCapturePermissionPrompt(UserMediaPermissionRequestProxy& request, WebPageProxy& page, CompletionHandler<void(std::optional<UserMediaPermissionRequestProxy::UserMediaDisplayCapturePromptType>)>&& completionHandler)
{
    ASSERT(request.isPending());

#if HAVE(SCREEN_CAPTURE_KIT)
    if (!isAvailable()) {
        completionHandler(std::nullopt);
        return;
    }

    alertForGetDisplayMedia(page, request.topLevelDocumentSecurityOrigin().data(), [request = Ref { request }, completionHandler = WTF::move(completionHandler)](auto sessionType) mutable {
        if (!request->isPending()) {
            completionHandler(std::nullopt);
            return;
        }

        completionHandler([&sessionType] -> std::optional<UserMediaDisplayCapturePromptType> {
            switch (sessionType) {
            case CaptureSessionType::None:
                return std::nullopt;
            case CaptureSessionType::Screen:
                return UserMediaDisplayCapturePromptType::Screen;
            case CaptureSessionType::Window:
                return UserMediaDisplayCapturePromptType::Window;
            case CaptureSessionType::WindowOrScreen:
                return UserMediaDisplayCapturePromptType::WindowOrScreen;
            case CaptureSessionType::Tab:
                return UserMediaDisplayCapturePromptType::Tab;
            }
            ASSERT_NOT_REACHED();
            return std::nullopt;
        }());
    });
#else
    UNUSED_PARAM(request);
    UNUSED_PARAM(page);
    completionHandler(std::nullopt);
#endif
}

void DisplayCaptureSessionManager::cancelGetDisplayMediaPrompt(WebPageProxy& page)
{
#if HAVE(SCREEN_CAPTURE_KIT)
    ASSERT(isAvailable());

#if HAVE(WINDOW_CAPTURE)
    if (m_getDisplayMediaAlertPageIdentifier == page.identifier()) {
        dismissGetDisplayMediaAlert();
        return;
    }

    if (RefPtr picker = m_tabCapturePicker; picker && picker->hasRequestingPage(page)) {
        picker->cancel();
        return;
    }
#endif

    if (!isAvailable() || !WebCore::ScreenCaptureKitSharingSessionManager::isAvailable())
        return;

    if (!protect(page.preferences())->useGPUProcessForDisplayCapture()) {
        WebCore::ScreenCaptureKitSharingSessionManager::singleton().cancelGetDisplayMediaPrompt();
        return;
    }

    RefPtr gpuProcess = page.configuration().processPool().gpuProcess();
    if (!gpuProcess)
        return;

    gpuProcess->cancelGetDisplayMediaPrompt();
#endif
}

void DisplayCaptureSessionManager::pageVisibilityDidChange()
{
#if HAVE(WINDOW_CAPTURE)
    if (RefPtr picker = m_tabCapturePicker)
        picker->scheduleOverlaysUpdate();
#endif
}

void DisplayCaptureSessionManager::pageObscuredContentRectDidChange()
{
#if HAVE(WINDOW_CAPTURE)
    if (RefPtr picker = m_tabCapturePicker)
        picker->scheduleOverlaysUpdate();
#endif
}

} // namespace WebKit

#endif // PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
