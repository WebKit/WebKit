/*
 * Copyright (C) 2008 Apple Inc. All rights reserved.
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
 *
 */

#include "config.h"
#include "ContextDestructionObserver.h"

#include "ScriptExecutionContext.h"

#include "GCAllocation.h"

namespace WebCore {

ContextDestructionObserver::ContextDestructionObserver(ScriptExecutionContext* scriptExecutionContext)
{
    observeContext(scriptExecutionContext);
}

ContextDestructionObserver::~ContextDestructionObserver()
{
    // At sweep the context may be dead too, and its observer set is a WeakHashSet whose entry for this observer
    // is already null (a GC object's weak pointers are cleared at GC end; a refcounted one's when its factory
    // goes, right after this). Do not mutate the set from a sweep (phase3-spec §7.1, W).
    if (isInGCDestructor())
        return;
    observeContext(nullptr);
}

void ContextDestructionObserver::observeContext(ScriptExecutionContext* scriptExecutionContext)
{
    if (auto* context = m_scriptExecutionContext.get()) {
        ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
        context->willDestroyDestructionObserver(*this);
    }

    m_scriptExecutionContext = WeakPtr { scriptExecutionContext, EnableWeakPtrThreadingAssertions::No };

    if (auto* context = m_scriptExecutionContext.get()) {
        ASSERT_WITH_SECURITY_IMPLICATION(context->isContextThread());
        context->didCreateDestructionObserver(*this);
    }
}

void ContextDestructionObserver::contextDestroyed()
{
    m_scriptExecutionContext = nullptr;
}

} // namespace WebCore
