/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <wtf/MainThread.h>
#include <wtf/Platform.h>
#include <wtf/RuntimeApplicationChecks.h>

#if PLATFORM(IOS_FAMILY)
#include <WebCore/WebCoreThread.h>
#endif

namespace WebCore {

class ScriptDisallowedScope {
public:
    // This variant is expensive. Use ScriptDisallowedScope::InMainThread whenever possible.
    ScriptDisallowedScope()
    {
        ++count();
    }

    ScriptDisallowedScope(const ScriptDisallowedScope&)
        : ScriptDisallowedScope()
    {
    }

    ~ScriptDisallowedScope()
    {
        ASSERT(count());
        count()--;
    }

    ScriptDisallowedScope& operator=(const ScriptDisallowedScope&)
    {
        return *this;
    }

    static bool isScriptAllowedInMainThread()
    {
        return !isInWebProcess() || !isMainThread() || !count();
    }

    static bool isScriptAllowedInCurrentThread()
    {
        return !isInWebProcess() || !count();
    }

    class InMainThread {
    public:
        InMainThread()
        {
            ASSERT(isMainThread());
            ++count();
        }

        ~InMainThread()
        {
            ASSERT(isMainThread());
            ASSERT(count());
            --count();
        }

        static bool hasDisallowedScope()
        {
            ASSERT(isMainThread());
            return count();
        }

        static bool isScriptAllowed()
        {
            ASSERT(isMainThread());
#if PLATFORM(IOS_FAMILY)
            return !count() || !isInWebProcess() || webThreadDelegateMessageScopeCount;
#else
            return !count() || !isInWebProcess();
#endif
        }
    };

    // FIXME: Remove this class once the sync layout inside SVGImage::draw is removed,
    // CachedSVGFont::ensureCustomFontData no longer synchronously creates a document during style resolution,
    // and refactored the code in RenderFrameBase::performLayoutWithFlattening.
    class DisableAssertionsInScope {
    public:
        DisableAssertionsInScope()
        {
            ASSERT(isMainThread());
            std::swap(count(), m_originalCount);
        }

        ~DisableAssertionsInScope()
        {
            count() = m_originalCount;
        }
    private:
        unsigned m_originalCount { 0 };
    };

private:
#if OS(WINDOWS) || PLATFORM(PLAYSTATION)
    // A thread_local data member cannot be dllexport.
    WEBCORE_EXPORT static unsigned& count();
#else
    static unsigned& count() { return s_count; }
    WEBCORE_EXPORT static thread_local unsigned s_count;
#endif
};

} // namespace WebCore
