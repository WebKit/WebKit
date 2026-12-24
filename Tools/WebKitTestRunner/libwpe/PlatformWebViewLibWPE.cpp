/*
 * Copyright (C) 2014 Igalia S.L.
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
#include "PlatformWebView.h"

#include "TestController.h"
#include <WebKit/WKPage.h>
#include <cstdio>
#include <wtf/RunLoop.h>
#include <wtf/text/WTFString.h>

#if USE(LIBWPE)
#include "PlatformWebViewClientLibWPE.h"
#endif

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
#include "PlatformWebViewClientWPE.h"
#endif

namespace WTR {

static PlatformWebViewClient* createClient(WKPageConfigurationRef configuration)
{
#if ENABLE(WPE_PLATFORM)
    if (!TestController::singleton().useWPELegacyAPI())
        return new PlatformWebViewClientWPE(configuration);
#endif
#if USE(LIBWPE)
    return new PlatformWebViewClientLibWPE(configuration);
#endif

    return nullptr;
}

PlatformWebView::PlatformWebView(WKPageConfigurationRef configuration, const TestOptions& options)
    : m_window(createClient(configuration))
    , m_windowIsKey(true)
    , m_options(options)
{
    ASSERT(m_window);
    m_window->resize({ options.viewWidth(), options.viewHeight() });
    m_view = m_window->view();
}

PlatformWebView::~PlatformWebView()
{
    delete m_window;
}

void PlatformWebView::resizeTo(unsigned width, unsigned height, WebViewSizingMode sizingMode)
{
    WKRect frame = windowFrame();
    frame.size.width = width;
    frame.size.height = height;
    setWindowFrame(frame, sizingMode);
}

WKPageRef PlatformWebView::page()
{
    return WKViewGetPage(m_view);
}

void PlatformWebView::focus()
{
    m_window->focus();
}

WKRect PlatformWebView::windowFrame()
{
    return { { 0, 0 }, m_window->size() };
}

void PlatformWebView::setWindowFrame(WKRect frame, WebViewSizingMode)
{
    m_window->resize(frame.size);
}

void PlatformWebView::didInitializeClients()
{
}

void PlatformWebView::addChromeInputField()
{
}

void PlatformWebView::removeChromeInputField()
{
}

void PlatformWebView::setTextInChromeInputField(const String&)
{
}

void PlatformWebView::selectChromeInputField()
{
}

String PlatformWebView::getSelectedTextInChromeInputField()
{
    return { };
}

void PlatformWebView::addToWindow()
{
    m_window->addToWindow();
}

void PlatformWebView::removeFromWindow()
{
    m_window->removeFromWindow();
}

void PlatformWebView::setWindowIsKey(bool windowIsKey)
{
    m_windowIsKey = windowIsKey;
}

void PlatformWebView::makeWebViewFirstResponder()
{
}

PlatformImage PlatformWebView::windowSnapshotImage()
{
    return m_window->snapshot();
}

void PlatformWebView::changeWindowScaleIfNeeded(float newScale)
{
#if ENABLE(WPE_PLATFORM)
    // Not supported with the legacy API.
    if (!TestController::singleton().useWPELegacyAPI())
        WKPageSetCustomBackingScaleFactor(page(), newScale);
#else
    UNUSED_PARAM(newScale);
#endif
}

void PlatformWebView::setNavigationGesturesEnabled(bool)
{
}

void PlatformWebView::forceWindowFramesChanged()
{
}

bool PlatformWebView::drawsBackground() const
{
    return false;
}

void PlatformWebView::setDrawsBackground(bool)
{
}

void PlatformWebView::setEditable(bool)
{
}

bool PlatformWebView::isSecureEventInputEnabled() const
{
    return false;
}

} // namespace WTR
