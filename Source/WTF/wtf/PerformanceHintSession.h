/*
 * Copyright (C) 2026 Igalia S.L.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 *  You should have received a copy of the GNU Library General Public License
 *  along with this library; see the file COPYING.LIB.  If not, write to
 *  the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 *  Boston, MA 02110-1301, USA.
 */

#pragma once

#include <memory>
#include <wtf/Noncopyable.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>

#if OS(ANDROID)
struct APerformanceHintSession;
#elif OS(LINUX)
#include <wtf/MonotonicTime.h>
#include <wtf/RunLoop.h>
#include <wtf/Threading.h>
#endif

namespace WTF {

class Thread;

// Tells the system how long a thread's recurring work takes against its target, so that it raises the clock in
// time: an ADPF session on Android, a boost of the thread's uclamp.min on Linux. Use a session from one thread.
class PerformanceHintSession {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(PerformanceHintSession, WTF_EXPORT_PRIVATE);
    WTF_MAKE_NONCOPYABLE(PerformanceHintSession);
public:
    // Null when the system has no performance hints, or WEBKIT_DISABLE_PERFORMANCE_HINTS is set and not 0. On Linux,
    // the clamps only move the clock when a CPU frequency policy uses the schedutil governor.
    WTF_EXPORT_PRIVATE static std::unique_ptr<PerformanceHintSession> create(Thread&, Seconds targetWorkDuration);
    WTF_EXPORT_PRIVATE ~PerformanceHintSession();

    WTF_EXPORT_PRIVATE void updateTargetWorkDuration(Seconds);
    WTF_EXPORT_PRIVATE void reportActualWorkDuration(Seconds);

#if OS(LINUX) && !OS(ANDROID)
    WTF_EXPORT_PRIVATE static void setCPUFrequencyDirectoryForTesting(StringImpl*);
#endif

private:
#if OS(ANDROID)
    PerformanceHintSession(APerformanceHintSession*, Seconds targetWorkDuration);
#elif OS(LINUX)
    PerformanceHintSession(Thread&, Seconds targetWorkDuration);
    void stopBoosting();
#endif

#if OS(LINUX)
    Seconds m_targetWorkDuration;
#endif
#if OS(ANDROID)
    APerformanceHintSession* m_session { nullptr };
#elif OS(LINUX)
    const Ref<Thread> m_thread;
    // They differ while a lowering waits for its turn.
    uint32_t m_wantedUtilizationMinimum { 0 };
    uint32_t m_utilizationMinimumBoost { 0 };
    MonotonicTime m_lastChange;
    RunLoop::Timer m_staleTimer;
#endif
};

} // namespace WTF

using WTF::PerformanceHintSession;
