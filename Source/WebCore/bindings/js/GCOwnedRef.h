/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <wtf/Ref.h>
#include <wtf/RefPtr.h>

namespace WebCore {

// Back-pointers from memory a GC cell owns to that cell, or to a cell the owner traces
// (TreeScope::m_rootNode, Style::Scope::m_document, ...). Raw, unchecked, unpinned, untraced.
// Valid because the owned memory is destroyed in the owner's destructor and the owner keeps
// the target alive. Phase 1 ships the type; Phase 3 uses it.
template<typename T>
class GCOwnedRef {
public:
    GCOwnedRef(T& object)
        : m_ptr(&object)
    {
    }
    GCOwnedRef& operator=(T& object) { m_ptr = &object; return *this; }

    T& get() const { return *m_ptr; }
    T* ptr() const { return m_ptr; }
    T* operator->() const { return m_ptr; }
    T& operator*() const { return *m_ptr; }
    operator T&() const { return *m_ptr; }

private:
    T* m_ptr;
};

// The nullable form of GCOwnedRef (Style::Scope::m_shadowRoot: the owning shadow root, or null when the
// owner is the document).
template<typename T>
class GCOwnedPtr {
public:
    constexpr GCOwnedPtr(T* object = nullptr)
        : m_ptr(object)
    {
    }
    constexpr GCOwnedPtr& operator=(T* object) { m_ptr = object; return *this; }

    constexpr T* get() const { return m_ptr; }
    constexpr T* operator->() const { return m_ptr; }
    constexpr T& operator*() const { return *m_ptr; }
    constexpr operator T*() const { return m_ptr; }
    constexpr explicit operator bool() const { return !!m_ptr; }

private:
    T* m_ptr;
};

} // namespace WebCore

// A pin built from a GCOwnedRef (`Ref element = styleable.element;`) is a Ref of the object, as for CheckedRef.
namespace WTF {

template<typename T> Ref(const WebCore::GCOwnedRef<T>&) -> Ref<T, RawPtrTraits<T>, DefaultRefDerefTraits<T>>;
template<typename T> RefPtr(const WebCore::GCOwnedPtr<T>&) -> RefPtr<T, RawPtrTraits<T>, DefaultRefDerefTraits<T>>;

template<typename T> ALWAYS_INLINE Ref<T> protect(const WebCore::GCOwnedRef<T>& reference) { return Ref<T>(reference.get()); }
template<typename T> ALWAYS_INLINE RefPtr<T> protect(const WebCore::GCOwnedPtr<T>& pointer) { return RefPtr<T>(pointer.get()); }

} // namespace WTF
