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

#pragma once

#include "SharedMemory.h"
#include <optional>
#include <span>
#include <utility>
#include <wtf/Function.h>
#include <wtf/HashMap.h>
#include <wtf/Hasher.h>
#include <wtf/ListHashSet.h>
#include <wtf/Lock.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/Noncopyable.h>
#include <wtf/StdLibExtras.h>
#include <wtf/Vector.h>

typedef void* EGLDisplay;

namespace WebCore {

class GLShaderCache {
    WTF_MAKE_NONCOPYABLE(GLShaderCache);
    friend NeverDestroyed<GLShaderCache>;
public:
    enum class Mode : uint8_t { Driver, Memory, Persistent };
    using Entry = std::pair<Vector<uint8_t>, Vector<uint8_t>>;
    using EntrySpan = std::pair<std::span<const uint8_t>, std::span<const uint8_t>>;

    static constexpr size_t maximumKeySize = 1 * KB;
    static constexpr size_t maximumValueSize = 64 * KB;
    static constexpr size_t maximumSize = 8 * MB;

    WEBCORE_EXPORT static Mode mode();
    WEBCORE_EXPORT static GLShaderCache& singleton();
    WEBCORE_EXPORT static bool isValidEntry(std::span<const uint8_t> key, std::span<const uint8_t> value);
    WEBCORE_EXPORT static Vector<uint8_t> encodeEntries(std::span<const Entry>);
    WEBCORE_EXPORT static std::optional<Vector<EntrySpan>> decodeEntries(std::span<const uint8_t>);

    WEBCORE_EXPORT void enable(Function<void(Vector<Entry>&&)>&& storeFunction);
    bool isEnabled() const { return m_isEnabled; }
    void initializeForDisplay(EGLDisplay);

    WEBCORE_EXPORT bool setSharedEntries(Ref<SharedMemory>&&);
    WEBCORE_EXPORT void addEntries(Vector<Entry>&&);
    WEBCORE_EXPORT void releaseMemory(WTF::Critical);

    WEBCORE_EXPORT void set(std::span<const uint8_t> key, std::span<const uint8_t> value);
    WEBCORE_EXPORT size_t get(std::span<const uint8_t> key, std::span<uint8_t> value);
    WEBCORE_EXPORT size_t size();

private:
    GLShaderCache() = default;

    void addLocked(Vector<uint8_t>&& key, Vector<uint8_t>&& value) WTF_REQUIRES_LOCK(m_lock);
    void shrinkLocked(size_t) WTF_REQUIRES_LOCK(m_lock);
    void storePendingEntries();

    std::atomic<bool> m_isEnabled { false };
    bool m_isPersistent { false };
    Function<void(Vector<Entry>&&)> m_storeFunction;

    Lock m_lock;
    HashMap<Vector<uint8_t>, Vector<uint8_t>> m_entries WTF_GUARDED_BY_LOCK(m_lock);
    ListHashSet<Vector<uint8_t>> m_keysByAge WTF_GUARDED_BY_LOCK(m_lock);
    size_t m_size WTF_GUARDED_BY_LOCK(m_lock) { 0 };
    Vector<Entry> m_pendingEntries WTF_GUARDED_BY_LOCK(m_lock);
    size_t m_pendingSize WTF_GUARDED_BY_LOCK(m_lock) { 0 };
    RefPtr<SharedMemory> m_sharedMemory WTF_GUARDED_BY_LOCK(m_lock);
    HashMap<Vector<uint8_t>, std::span<const uint8_t>> m_sharedEntries WTF_GUARDED_BY_LOCK(m_lock);
};

} // namespace WebCore
