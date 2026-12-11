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

#include "Logging.h"
#include "MessageNames.h"
#include <cerrno>
#include <cinttypes>
#include <signal.h>
#include <wtf/spi/darwin/ReasonSPI.h>
#include <wtf/spi/darwin/SandboxSPI.h>
#include <wtf/spi/darwin/XPCSPI.h>

namespace WebKit {

#if !USE(EXTENSIONKIT_PROCESS_TERMINATION)
// Name the failing IPC message in the reason string since its enum value differs between builds.
ConnectionKillReason::ConnectionKillReason(IPC::MessageName invalidMessageName)
    : reasonCode(WebKitReasonCode::MessageCheckKilled)
    , invalidMessageName(invalidMessageName)
    , reason(IPC::description(invalidMessageName))
{
}

// terminate_with_reason() signals directly, so the sandbox can block it unlike xpc_connection_kill().
static bool canSignal(xpc_connection_t connection)
{
#if PLATFORM(MAC)
    // Zero-initialize since xpc_connection_get_audit_token() returns void and may leave it unwritten.
    audit_token_t auditToken { };
    xpc_connection_get_audit_token(connection, &auditToken);
    return !sandbox_check_self_signal_target(SIGKILL, auditToken, SANDBOX_CHECK_NO_REPORT);
#elif ASAN_ENABLED
    UNUSED_PARAM(connection);
    return true;
#else
    UNUSED_PARAM(connection);
    return false;
#endif
}

void terminateWithReason(xpc_connection_t connection, ConnectionKillReason killReason)
{
    if (!connection)
        return;

    auto pid = xpc_connection_get_pid(connection);
    if (pid > 0) {
        if (canSignal(connection)) {
            uint64_t code = std::to_underlying(killReason.reasonCode);
            if (killReason.reasonCode == WebKitReasonCode::MessageCheckKilled)
                code |= static_cast<uint64_t>(std::to_underlying(killReason.invalidMessageName)) << 8;
            if (!terminate_with_reason(pid, OS_REASON_WEBKIT, code, killReason.reason.characters(), 0)) {
                RELEASE_LOG(Process, "terminateWithReason: Terminated PID %d with reason code %" PRIu64, pid, code);
                return;
            }
            RELEASE_LOG_ERROR(Process, "terminateWithReason: terminate_with_reason failed for PID %d (errno %d), falling back to xpc_connection_kill", pid, errno);
        } else
            RELEASE_LOG(Process, "terminateWithReason: Not allowed to signal PID %d, falling back to xpc_connection_kill", pid);
    }

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    xpc_connection_kill(connection, SIGKILL);
ALLOW_DEPRECATED_DECLARATIONS_END
}
#endif // !USE(EXTENSIONKIT_PROCESS_TERMINATION)

}
