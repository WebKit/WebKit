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
#include "GLShaderCacheStorage.h"

#include "WebProcessMessages.h"
#include "WebProcessProxy.h"
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/ProcessID.h>
#include <wtf/text/MakeString.h>

namespace WebKit {

static constexpr Seconds writeDelay = 1_s;
static constexpr size_t maximumFileSize = 2 * WebCore::GLShaderCache::maximumSize;

static String filePath(const String& directory)
{
    return FileSystem::pathByAppendingComponent(directory, "Entries"_s);
}

static Vector<GLShaderCacheStorage::Entry> readEntries(const String& path)
{
    auto contents = FileSystem::readEntireFile(path);
    if (!contents || contents->size() > maximumFileSize)
        return { };

    auto entries = WebCore::GLShaderCache::decodeEntries(contents->span());
    if (!entries)
        return { };

    return WTF::map(*entries, [](auto& entry) -> GLShaderCacheStorage::Entry {
        return { Vector<uint8_t>(entry.first), Vector<uint8_t>(entry.second) };
    });
}

static bool writeEntries(const String& directory, const Vector<GLShaderCacheStorage::Entry>& entries)
{
    auto data = WebCore::GLShaderCache::encodeEntries(entries.span());
    if (!FileSystem::makeAllDirectories(directory))
        return false;

    auto path = filePath(directory);
    auto temporaryPath = makeString(path, '.', getCurrentProcessID(), ".tmp"_s);
    auto bytesWritten = FileSystem::overwriteEntireFile(temporaryPath, data.span());
    if (!bytesWritten || *bytesWritten != data.size()) {
        FileSystem::deleteFile(temporaryPath);
        return false;
    }

    return FileSystem::moveFile(temporaryPath, path);
}

Ref<GLShaderCacheStorage> GLShaderCacheStorage::create(const String& directory)
{
    Ref storage = adoptRef(*new GLShaderCacheStorage(directory));
    storage->load();
    return storage;
}

GLShaderCacheStorage::GLShaderCacheStorage(const String& directory)
    : m_directory(directory)
    , m_queue(WorkQueue::create("org.webkit.GLShaderCacheStorage"_s, WorkQueue::QOS::Utility))
    , m_writeTimer(RunLoop::mainSingleton(), "GLShaderCacheStorage::WriteTimer"_s, this, &GLShaderCacheStorage::writeToDisk)
{
}

GLShaderCacheStorage::~GLShaderCacheStorage()
{
    if (!m_writeTimer.isActive())
        return;

    m_queue->dispatch([directory = m_directory.isolatedCopy(), entries = copyToVector(m_entries)] {
        writeEntries(directory, entries);
    });
}

void GLShaderCacheStorage::load()
{
    m_queue->dispatch([protectedThis = Ref { *this }, path = filePath(m_directory).isolatedCopy()] mutable {
        auto entries = readEntries(path);
        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), entries = WTF::move(entries)] mutable {
            protectedThis->didLoad(WTF::move(entries));
        });
    });
}

void GLShaderCacheStorage::didLoad(Vector<Entry>&& loadedEntries)
{
    if (m_isLoaded)
        return;

    m_isLoaded = true;
    auto entriesAddedWhileLoading = std::exchange(m_entries, { });
    m_keys.clear();
    m_size = 0;
    for (auto& entry : loadedEntries)
        add(WTF::move(entry));

    if (!entriesAddedWhileLoading.isEmpty()) {
        while (!entriesAddedWhileLoading.isEmpty())
            add(entriesAddedWhileLoading.takeFirst());
        m_writeTimer.startOneShot(writeDelay);
    }
}

std::optional<WebCore::SharedMemory::Handle> GLShaderCacheStorage::createFileHandle()
{
    if (!m_canShareFile)
        return std::nullopt;

    auto file = FileSystem::openFile(filePath(m_directory), FileSystem::FileOpenMode::Read);
    if (!file)
        return std::nullopt;

    auto size = file.size();
    if (!size || !*size || *size > maximumFileSize)
        return std::nullopt;

    UnixFileDescriptor fileDescriptor { file.platformHandle(), UnixFileDescriptor::Duplicate };
    if (!fileDescriptor)
        return std::nullopt;

    return WebCore::SharedMemory::Handle { WTF::move(fileDescriptor), *size };
}

void GLShaderCacheStorage::sendUnwrittenEntries(WebProcessProxy& process)
{
    if (m_unwrittenKeys.isEmpty() && m_keysBeingWritten.isEmpty())
        return;

    Vector<Entry> entries;
    for (auto& entry : m_entries) {
        if (m_unwrittenKeys.contains(entry.first) || m_keysBeingWritten.contains(entry.first))
            entries.append(entry);
    }

    if (!entries.isEmpty())
        process.send(Messages::WebProcess::AddGLShaderCacheEntries(WTF::move(entries)), 0);
}

void GLShaderCacheStorage::addEntries(Vector<Entry>&& entries)
{
    bool didAddEntries = false;
    for (auto& entry : entries) {
        auto key = entry.first;
        if (add(WTF::move(entry))) {
            m_unwrittenKeys.add(WTF::move(key));
            didAddEntries = true;
        }
    }

    if (didAddEntries && m_isLoaded && !m_writeTimer.isActive())
        m_writeTimer.startOneShot(writeDelay);
}

void GLShaderCacheStorage::clear()
{
    m_isLoaded = true;
    m_canShareFile = false;
    m_generation++;
    m_writeTimer.stop();
    m_entries.clear();
    m_keys.clear();
    m_unwrittenKeys.clear();
    m_keysBeingWritten.clear();
    m_size = 0;
    m_queue->dispatch([path = filePath(m_directory).isolatedCopy()] {
        FileSystem::deleteFile(path);
    });
}

bool GLShaderCacheStorage::add(Entry&& entry)
{
    if (!m_keys.add(entry.first).isNewEntry)
        return false;

    m_size += entry.first.size() + entry.second.size();
    m_entries.append(WTF::move(entry));
    while (m_size > WebCore::GLShaderCache::maximumSize) {
        auto oldestEntry = m_entries.takeFirst();
        m_keys.remove(oldestEntry.first);
        m_unwrittenKeys.remove(oldestEntry.first);
        m_size -= oldestEntry.first.size() + oldestEntry.second.size();
    }
    return true;
}

void GLShaderCacheStorage::writeToDisk()
{
    if (m_isWriting) {
        m_writeTimer.startOneShot(writeDelay);
        return;
    }

    m_isWriting = true;
    m_keysBeingWritten = std::exchange(m_unwrittenKeys, { });
    m_queue->dispatch([weakThis = ThreadSafeWeakPtr { *this }, generation = m_generation, directory = m_directory.isolatedCopy(), entries = copyToVector(m_entries)] mutable {
        bool success = writeEntries(directory, entries);
        RunLoop::mainSingleton().dispatch([weakThis = WTF::move(weakThis), generation, success] {
            if (RefPtr protectedThis = weakThis)
                protectedThis->didWriteToDisk(generation, success);
        });
    });
}

void GLShaderCacheStorage::didWriteToDisk(unsigned generation, bool success)
{
    m_isWriting = false;
    if (generation != m_generation)
        return;

    auto keysBeingWritten = std::exchange(m_keysBeingWritten, { });
    if (success) {
        m_canShareFile = true;
        return;
    }

    for (auto& key : keysBeingWritten)
        m_unwrittenKeys.add(key);
}

} // namespace WebKit
