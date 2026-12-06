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
 */

#include "StorageSyncManager.h"

#include "StorageThread.h"
#include <wtf/FileSystem.h>
#include <wtf/MainThread.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

Ref<StorageSyncManager> StorageSyncManager::create(StringImpl* path)
{
    return adoptRef(*new StorageSyncManager(path));
}

StorageSyncManager::StorageSyncManager(StringImpl* path)
    : m_thread(makeUnique<StorageThread>())
    , m_path(isolatedCopy(path))
{
    ASSERT(isMainThread());
    ASSERT(!isEmpty(m_path));
    protect(m_thread)->start();
}

StorageSyncManager::~StorageSyncManager()
{
    ASSERT(isMainThread());
    ASSERT(!m_thread);
}

// Called on a background thread.
RefPtr<StringImpl> StorageSyncManager::fullDatabaseFilename(StringImpl* databaseIdentifier)
{
    if (!FileSystem::makeAllDirectories(m_path)) {
        LOG_ERROR("Unabled to create LocalStorage database path %s", makeUTF8CString(m_path));
        return nullptr;
    }

    return FileSystem::pathByAppendingComponent(m_path, makeString(databaseIdentifier, ".localstorage"_s));
}

void StorageSyncManager::dispatch(Function<void ()>&& function)
{
    ASSERT(isMainThread());
    ASSERT(m_thread);

    if (CheckedPtr thread = m_thread.get())
        thread->dispatch(WTF::move(function));
}

void StorageSyncManager::assertIsCurrent() const
{
    ASSERT(m_thread);
    m_thread->assertIsCurrent();
}

void StorageSyncManager::close()
{
    ASSERT(isMainThread());

    if (CheckedPtr thread = m_thread.get())
        thread->terminate();
    m_thread = nullptr;
}

} // namespace WebCore
