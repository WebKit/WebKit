/*
 * Copyright (C) 2022-2023 Apple Inc. All rights reserved.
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
#include "XPCUtilities.h"

#include "MessageNames.h"
#include <wtf/spi/darwin/ReasonSPI.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

namespace WebKit {

#if !USE(EXTENSIONKIT_PROCESS_TERMINATION)
void terminateWithReason(xpc_connection_t connection, WebKitReasonCode reasonCode, const char* reason, std::optional<IPC::MessageName> invalidMessageName)
{
    if (!connection)
        return;

#if ASAN_ENABLED
    // Unlike xpc_connection_kill(), this leaves a crash report that run-webkit-tests can match.
    // Not done unconditionally because the SPI is blocked for embedders with a sandbox (Bug 224499).
    if (reasonCode == WebKitReasonCode::MessageCheckKilled || reasonCode == WebKitReasonCode::WatchdogTimerFired) {
        // Name the failing IPC message in the reason string since its enum value differs between builds.
        uint64_t code = std::to_underlying(reasonCode);
        UTF8CString reasonWithMessageName;
        if (invalidMessageName) {
            code |= static_cast<uint64_t>(std::to_underlying(*invalidMessageName)) << 8;
            reasonWithMessageName = makeUTF8CString(makeString(unsafeSpan(reason), ": "_s, IPC::description(*invalidMessageName)));
            reason = reasonWithMessageName.legacyCStringPointer();
        }
        if (!terminate_with_reason(xpc_connection_get_pid(connection), OS_REASON_WEBKIT, code, reason, 0))
            return;
    }
#else
    UNUSED_PARAM(reasonCode);
    UNUSED_PARAM(reason);
    UNUSED_PARAM(invalidMessageName);
#endif

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    xpc_connection_kill(connection, SIGKILL);
ALLOW_DEPRECATED_DECLARATIONS_END
}
#endif // !USE(EXTENSIONKIT_PROCESS_TERMINATION)

}
