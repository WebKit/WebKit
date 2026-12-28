/*
 * Copyright (C) 2026 Igalia S.L.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free
 *  Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 *  Boston, MA 02110-1301 USA
 */

#include "config.h"
#include "GLShaderCache.h"

#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RunLoop.h>
#include <wtf/SHA1.h>
#include <wtf/text/WTFString.h>

#if USE(LIBEPOXY)
#include <epoxy/egl.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif

#if !USE(LIBEPOXY) && !defined(EGL_ANDROID_blob_cache)
#define EGL_ANDROID_blob_cache 1
typedef khronos_ssize_t EGLsizeiANDROID;
typedef void (*EGLSetBlobFuncANDROID) (const void* key, EGLsizeiANDROID keySize, const void* value, EGLsizeiANDROID valueSize);
typedef EGLsizeiANDROID (*EGLGetBlobFuncANDROID) (const void* key, EGLsizeiANDROID keySize, void* value, EGLsizeiANDROID valueSize);
typedef void (EGLAPIENTRYP PFNEGLSETBLOBCACHEFUNCSANDROIDPROC) (EGLDisplay, EGLSetBlobFuncANDROID, EGLGetBlobFuncANDROID);
#endif

namespace WebCore {

static constexpr Seconds storeDelay = 1_s;
static constexpr uint32_t encodingMagic = 0x43534c47;
static constexpr uint32_t encodingVersion = 1;

GLShaderCache::Mode GLShaderCache::mode()
{
    static const Mode mode = [] {
        auto value = String::fromLatin1(getenv("WEBKIT_GL_SHADER_CACHE"));
        if (value == "driver"_s)
            return Mode::Driver;
        if (value == "memory"_s)
            return Mode::Memory;
        return Mode::Persistent;
    }();
    return mode;
}

GLShaderCache& GLShaderCache::singleton()
{
    static NeverDestroyed<GLShaderCache> cache;
    return cache.get();
}

bool GLShaderCache::isValidEntry(std::span<const uint8_t> key, std::span<const uint8_t> value)
{
    return !key.empty() && key.size() <= maximumKeySize && !value.empty() && value.size() <= maximumValueSize;
}

static void appendUInt32(Vector<uint8_t>& data, uint32_t value)
{
    data.append(asByteSpan(value));
}

static std::optional<uint32_t> consumeUInt32(std::span<const uint8_t>& data)
{
    if (data.size() < sizeof(uint32_t))
        return std::nullopt;

    uint32_t value;
    memcpySpan(asMutableByteSpan(value), consumeSpan(data, sizeof(uint32_t)));
    return value;
}

static SHA1::Digest computeDigest(std::span<const uint8_t> data)
{
    SHA1 sha1;
    sha1.addBytes(data);
    SHA1::Digest digest;
    sha1.computeHash(digest);
    return digest;
}

Vector<uint8_t> GLShaderCache::encodeEntries(std::span<const Entry> entries)
{
    size_t encodedSize = 3 * sizeof(uint32_t) + SHA1::hashSize;
    for (auto& [key, value] : entries)
        encodedSize += 2 * sizeof(uint32_t) + key.size() + value.size();

    Vector<uint8_t> data;
    data.reserveInitialCapacity(encodedSize);
    appendUInt32(data, encodingMagic);
    appendUInt32(data, encodingVersion);
    appendUInt32(data, entries.size());
    for (auto& [key, value] : entries) {
        appendUInt32(data, key.size());
        appendUInt32(data, value.size());
        data.append(key.span());
        data.append(value.span());
    }
    data.append(std::span<const uint8_t> { computeDigest(data.span()) });
    return data;
}

auto GLShaderCache::decodeEntries(std::span<const uint8_t> data) -> std::optional<Vector<EntrySpan>>
{
    if (data.size() < 3 * sizeof(uint32_t) + SHA1::hashSize)
        return std::nullopt;

    auto contents = data.first(data.size() - SHA1::hashSize);
    if (!equalSpans(std::span<const uint8_t> { computeDigest(contents) }, data.last(SHA1::hashSize)))
        return std::nullopt;

    auto magic = consumeUInt32(contents);
    auto version = consumeUInt32(contents);
    auto count = consumeUInt32(contents);
    if (magic != encodingMagic || version != encodingVersion || !count)
        return std::nullopt;

    Vector<EntrySpan> entries;
    for (uint32_t i = 0; i < *count; ++i) {
        auto keySize = consumeUInt32(contents);
        auto valueSize = consumeUInt32(contents);
        if (!keySize || !valueSize || *keySize > contents.size() || *valueSize > contents.size() - *keySize)
            return std::nullopt;

        auto key = consumeSpan(contents, *keySize);
        auto value = consumeSpan(contents, *valueSize);
        if (!isValidEntry(key, value))
            return std::nullopt;

        entries.append({ key, value });
    }

    if (!contents.empty())
        return std::nullopt;

    return entries;
}

void GLShaderCache::enable(Function<void(Vector<Entry>&&)>&& storeFunction)
{
    ASSERT(RunLoop::isMain());
    ASSERT(!m_isEnabled);
    m_isPersistent = !!storeFunction;
    m_storeFunction = WTF::move(storeFunction);
    m_isEnabled = true;
}

static void setBlob(const void* key, EGLsizeiANDROID keySize, const void* value, EGLsizeiANDROID valueSize)
{
    if (keySize <= 0 || valueSize <= 0)
        return;

    GLShaderCache::singleton().set(unsafeMakeSpan(static_cast<const uint8_t*>(key), keySize), unsafeMakeSpan(static_cast<const uint8_t*>(value), valueSize));
}

static EGLsizeiANDROID getBlob(const void* key, EGLsizeiANDROID keySize, void* value, EGLsizeiANDROID valueSize)
{
    if (keySize <= 0 || valueSize < 0)
        return 0;

    return GLShaderCache::singleton().get(unsafeMakeSpan(static_cast<const uint8_t*>(key), keySize), unsafeMakeSpan(static_cast<uint8_t*>(value), valueSize));
}

void GLShaderCache::initializeForDisplay(EGLDisplay display)
{
    ASSERT(m_isEnabled);
    static auto s_setBlobCacheFuncs = reinterpret_cast<PFNEGLSETBLOBCACHEFUNCSANDROIDPROC>(eglGetProcAddress("eglSetBlobCacheFuncsANDROID"));
    if (s_setBlobCacheFuncs)
        s_setBlobCacheFuncs(display, setBlob, getBlob);
}

void GLShaderCache::set(std::span<const uint8_t> key, std::span<const uint8_t> value)
{
    if (!isValidEntry(key, value))
        return;

    Vector<uint8_t> keyVector(key);
    bool shouldScheduleStore = false;
    {
        Locker locker { m_lock };
        auto it = m_entries.find(keyVector);
        if (it != m_entries.end() && equalSpans(it->value.span(), value)) {
            m_keysByAge.appendOrMoveToLast(it->key);
            return;
        }

        auto sharedIterator = m_sharedEntries.find(keyVector);
        if (it == m_entries.end() && sharedIterator != m_sharedEntries.end() && equalSpans(sharedIterator->value, value))
            return;

        addLocked(WTF::move(keyVector), Vector<uint8_t>(value));

        if (m_isPersistent && m_pendingSize + key.size() + value.size() <= maximumSize) {
            m_pendingEntries.append({ Vector<uint8_t>(key), Vector<uint8_t>(value) });
            m_pendingSize += key.size() + value.size();
            shouldScheduleStore = m_pendingEntries.size() == 1;
        }
    }

    if (shouldScheduleStore) {
        callOnMainRunLoop([] {
            RunLoop::mainSingleton().dispatchAfter(storeDelay, [] {
                GLShaderCache::singleton().storePendingEntries();
            });
        });
    }
}

size_t GLShaderCache::get(std::span<const uint8_t> key, std::span<uint8_t> value)
{
    Vector<uint8_t> keyVector(key);
    Locker locker { m_lock };
    std::span<const uint8_t> storedValue;
    if (auto it = m_entries.find(keyVector); it != m_entries.end()) {
        m_keysByAge.appendOrMoveToLast(it->key);
        storedValue = it->value.span();
    } else if (auto sharedIterator = m_sharedEntries.find(keyVector); sharedIterator != m_sharedEntries.end())
        storedValue = sharedIterator->value;
    else
        return 0;

    if (value.empty())
        return storedValue.size();
    if (storedValue.size() > value.size())
        return 0;

    memcpySpan(value, storedValue);
    return storedValue.size();
}

size_t GLShaderCache::size()
{
    Locker locker { m_lock };
    return m_size;
}

bool GLShaderCache::setSharedEntries(Ref<SharedMemory>&& sharedMemory)
{
    auto entries = decodeEntries(sharedMemory->span());
    if (!entries)
        return false;

    HashMap<Vector<uint8_t>, std::span<const uint8_t>> sharedEntries;
    for (auto& [key, value] : *entries)
        sharedEntries.add(Vector<uint8_t>(key), value);

    Locker locker { m_lock };
    m_sharedEntries = WTF::move(sharedEntries);
    m_sharedMemory = WTF::move(sharedMemory);
    return true;
}

void GLShaderCache::addEntries(Vector<Entry>&& entries)
{
    Locker locker { m_lock };
    for (auto& [key, value] : entries) {
        if (!isValidEntry(key.span(), value.span()) || m_entries.contains(key) || m_sharedEntries.contains(key))
            continue;

        addLocked(WTF::move(key), WTF::move(value));
    }
}

void GLShaderCache::releaseMemory(WTF::Critical critical)
{
    Locker locker { m_lock };
    if (critical == WTF::Critical::No) {
        shrinkLocked(maximumSize / 4);
        return;
    }

    m_entries.clear();
    m_keysByAge.clear();
    m_size = 0;
    m_sharedEntries.clear();
    m_sharedMemory = nullptr;
}

void GLShaderCache::addLocked(Vector<uint8_t>&& key, Vector<uint8_t>&& value)
{
    auto addResult = m_entries.add(key, Vector<uint8_t> { });
    if (!addResult.isNewEntry)
        m_size -= key.size() + addResult.iterator->value.size();
    m_size += key.size() + value.size();
    addResult.iterator->value = WTF::move(value);
    m_keysByAge.appendOrMoveToLast(WTF::move(key));
    shrinkLocked(maximumSize);
}

void GLShaderCache::shrinkLocked(size_t size)
{
    while (m_size > size) {
        auto key = m_keysByAge.takeFirst();
        m_size -= key.size() + m_entries.take(key).size();
    }
}

void GLShaderCache::storePendingEntries()
{
    ASSERT(RunLoop::isMain());
    Vector<Entry> entries;
    {
        Locker locker { m_lock };
        entries = std::exchange(m_pendingEntries, { });
        m_pendingSize = 0;
    }

    if (!entries.isEmpty())
        m_storeFunction(WTF::move(entries));
}

} // namespace WebCore
