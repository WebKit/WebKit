/*
 * Copyright (C) 2026 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "WebExtensionController.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include <WebCore/NotImplemented.h>

namespace WebKit {

void WebExtensionController::initializePlatform()
{
    notImplemented();
}

void WebExtensionController::testResult(bool, String&&, const String&, unsigned)
{
    notImplemented();
}

void WebExtensionController::testEqual(bool, const String&, const String&, String&&, const String&, unsigned)
{
    notImplemented();
}

void WebExtensionController::testLogMessage(String&&, const String&, unsigned)
{
    notImplemented();
}

void WebExtensionController::testSentMessage(const String&, const String&, const String&, unsigned)
{
    notImplemented();
}

void WebExtensionController::testAdded(const String&, const String&, unsigned)
{
    notImplemented();
}

void WebExtensionController::testStarted(const String&, const String&, unsigned)
{
    notImplemented();
}

void WebExtensionController::testFinished(String&&, bool, String&&, const String&, unsigned)
{
    notImplemented();
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
