/*
 * Copyright (C) 2026 Igalia S.L.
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
#include "MemoryPressureDispatcher.h"

#include "MemoryPressureDispatcherMessages.h"
#include "WebProcess.h"
#include <JavaScriptCore/VM.h>
#include <WebCore/CommonVM.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/RunLoop.h>
#include <wtf/WorkQueue.h>

#if PLATFORM(GTK) || PLATFORM(WPE)
namespace WebKit {

MemoryPressureDispatcher::MemoryPressureDispatcher(WebProcess& process)
    : m_process(process)
    , m_queue(WTF::WorkQueue::create("MemoryPressureDispatcher queue"_s, WorkQueue::QOS::UserInteractive))
{
}

MemoryPressureDispatcher::~MemoryPressureDispatcher()
{
    ASSERT_NOT_REACHED();
}

void MemoryPressureDispatcher::initializeConnection(IPC::Connection& connection)
{
    connection.addMessageReceiver(m_queue.get(), *this, Messages::MemoryPressureDispatcher::messageReceiverName());
}

void MemoryPressureDispatcher::ref() const
{
    m_process->ref();
}

void MemoryPressureDispatcher::deref() const
{
    m_process->deref();
}

void MemoryPressureDispatcher::didReceiveMemoryPressureEvent(bool isCritical)
{
    if (isCritical) {
        // For critical events, also notify the VM heap directly that we need to
        // respond ASAP. The dispatch below may take a long time to get handled
        // if we're stuck in a JS loop.
        if (auto* vm = WebCore::commonVMOrNull())
            vm->heap.notifyCriticalMemoryPressureEventPending();
    }
    RunLoop::mainSingleton().dispatch([isCritical] {
        MemoryPressureHandler::singleton().triggerMemoryPressureEvent(isCritical);
    });
}

} // namespace WebKit

#endif // PLATFORM(GTK) || PLATFORM(WPE)
