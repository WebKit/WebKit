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

#pragma once

#include <WebCore/GLShaderCache.h>
#include <WebCore/SharedMemory.h>
#include <wtf/Deque.h>
#include <wtf/HashSet.h>
#include <wtf/Hasher.h>
#include <wtf/RunLoop.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/WorkQueue.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

class WebProcessProxy;

class GLShaderCacheStorage final : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<GLShaderCacheStorage, WTF::DestructionThread::MainRunLoop> {
public:
    using Entry = WebCore::GLShaderCache::Entry;

    static Ref<GLShaderCacheStorage> create(const String& directory);
    ~GLShaderCacheStorage();

    std::optional<WebCore::SharedMemory::Handle> createFileHandle();
    void sendUnwrittenEntries(WebProcessProxy&);
    void addEntries(Vector<Entry>&&);
    void clear();

private:
    explicit GLShaderCacheStorage(const String& directory);

    void load();
    void didLoad(Vector<Entry>&&);
    bool add(Entry&&);
    void writeToDisk();
    void didWriteToDisk(unsigned generation, bool success);

    String m_directory;
    Ref<WorkQueue> m_queue;
    bool m_isLoaded { false };
    bool m_isWriting { false };
    bool m_canShareFile { true };
    unsigned m_generation { 0 };
    Deque<Entry> m_entries;
    HashSet<Vector<uint8_t>> m_keys;
    HashSet<Vector<uint8_t>> m_unwrittenKeys;
    HashSet<Vector<uint8_t>> m_keysBeingWritten;
    size_t m_size { 0 };
    RunLoop::Timer m_writeTimer;
};

} // namespace WebKit
