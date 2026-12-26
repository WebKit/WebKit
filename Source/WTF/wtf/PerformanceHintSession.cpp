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

#include "config.h"
#include <wtf/PerformanceHintSession.h>

#include <algorithm>
#include <cstdlib>
#include <wtf/Logging.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/UTF8CStringView.h>

#if OS(ANDROID)
#include <dlfcn.h>
#include <wtf/Threading.h>
#elif OS(LINUX)
#include <cmath>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/linux/SchedAttr.h>
#include <wtf/text/StringView.h>
#endif

#if OS(ANDROID)
struct APerformanceHintManager;
#endif

namespace WTF {

WTF_MAKE_TZONE_ALLOCATED_IMPL(PerformanceHintSession);

#if OS(ANDROID)
// APerformanceHint needs API level 33, newer than the oldest WebKit runs on: look it up at run time.
struct PerformanceHintFunctions {
    APerformanceHintManager* (*getManager)() { nullptr };
    APerformanceHintSession* (*createSession)(APerformanceHintManager*, const int32_t*, size_t, int64_t) { nullptr };
    int (*updateTargetWorkDuration)(APerformanceHintSession*, int64_t) { nullptr };
    int (*reportActualWorkDuration)(APerformanceHintSession*, int64_t) { nullptr };
    void (*closeSession)(APerformanceHintSession*) { nullptr };
};

static const PerformanceHintFunctions* performanceHintFunctions()
{
    static const PerformanceHintFunctions* functions = [] -> const PerformanceHintFunctions* {
        void* library = dlopen("libandroid.so", RTLD_NOW);
        if (!library)
            return nullptr;

        static PerformanceHintFunctions loaded;
        loaded.getManager = reinterpret_cast<decltype(loaded.getManager)>(dlsym(library, "APerformanceHint_getManager"));
        loaded.createSession = reinterpret_cast<decltype(loaded.createSession)>(dlsym(library, "APerformanceHint_createSession"));
        loaded.updateTargetWorkDuration = reinterpret_cast<decltype(loaded.updateTargetWorkDuration)>(dlsym(library, "APerformanceHint_updateTargetWorkDuration"));
        loaded.reportActualWorkDuration = reinterpret_cast<decltype(loaded.reportActualWorkDuration)>(dlsym(library, "APerformanceHint_reportActualWorkDuration"));
        loaded.closeSession = reinterpret_cast<decltype(loaded.closeSession)>(dlsym(library, "APerformanceHint_closeSession"));
        if (!loaded.getManager || !loaded.createSession || !loaded.updateTargetWorkDuration || !loaded.reportActualWorkDuration || !loaded.closeSession)
            return nullptr;
        return &loaded;
    }();
    return functions;
}
#elif OS(LINUX)
// So that a clamp of 0 can rise too.
static constexpr uint32_t s_minimumRaisedUtilizationMinimum = utilizationScale / 16;
static constexpr double s_lowerBelowTargetRatio = 0.75;
static constexpr uint32_t s_lowerDivisor = 8;
// Only lowering waits, so that frames around the target do not move the clamp on every frame.
static constexpr Seconds s_loweringInterval = 100_ms;
static constexpr Seconds s_staleInterval = 100_ms;

static RefPtr<StringImpl> defaultCPUFrequencyDirectory()
{
    return "/sys/devices/system/cpu/cpufreq"_si;
}

static RefPtr<StringImpl>& cpuFrequencyDirectory()
{
    static NeverDestroyed<RefPtr<StringImpl>> directory { defaultCPUFrequencyDirectory() };
    return directory;
}

static bool someCPUFrequencyPolicyUsesSchedutil()
{
    auto* directory = cpuFrequencyDirectory().get();
    for (StringView name : FileSystem::listDirectory(directory)) {
        if (!name.startsWith("policy"_s))
            continue;
        std::array<StringView, 2> components { name, "scaling_governor"_s };
        auto file = FileSystem::openFile(FileSystem::pathByAppendingComponents(directory, components).get(), FileSystem::FileOpenMode::Read);
        // Its size is not the length of its contents, as for other sysfs files: read what a governor name fits in.
        std::array<uint8_t, 32> governor { };
        size_t length = file ? static_cast<size_t>(file.read(governor).value_or(0)) : 0;
        if (StringView(byteCast<Latin1Character>(std::span<const uint8_t> { governor }.first(length))).trim(isASCIIWhitespace<char16_t>) == "schedutil"_s)
            return true;
    }
    return false;
}
#endif

std::unique_ptr<PerformanceHintSession> PerformanceHintSession::create(Thread& thread, Seconds targetWorkDuration)
{
    static const bool disabled = [] {
        auto value = UTF8CStringView::unsafeFromUTF8(getenv("WEBKIT_DISABLE_PERFORMANCE_HINTS"));
        return !value.isNull() && value != "0"_s;
    }();
    if (disabled)
        return nullptr;

#if OS(ANDROID)
    auto* functions = performanceHintFunctions();
    if (!functions)
        return nullptr;

    auto* manager = functions->getManager();
    if (!manager)
        return nullptr;

    int32_t threadID = thread.id();
    auto* nativeSession = functions->createSession(manager, &threadID, 1, std::max<int64_t>(targetWorkDuration.nanosecondsAs<int64_t>(), 1));
    if (!nativeSession) {
        RELEASE_LOG_WITH_LEVEL(Threading, WTFLogLevel::Info, "The system did not create a performance hint session");
        return nullptr;
    }

    return std::unique_ptr<PerformanceHintSession>(new PerformanceHintSession(nativeSession, targetWorkDuration));
#elif OS(LINUX)
    if (!someCPUFrequencyPolicyUsesSchedutil()) {
        RELEASE_LOG_WITH_LEVEL(Threading, WTFLogLevel::Info, "No CPU frequency policy uses the schedutil governor, so utilization clamps would not raise the clock");
        return nullptr;
    }

    if (!thread.setUtilizationMinimumBoost(0))
        return nullptr;

    return std::unique_ptr<PerformanceHintSession>(new PerformanceHintSession(thread, targetWorkDuration));
#else
    UNUSED_PARAM(thread);
    UNUSED_PARAM(targetWorkDuration);
    return nullptr;
#endif
}

#if OS(ANDROID)
PerformanceHintSession::PerformanceHintSession(APerformanceHintSession* session, Seconds targetWorkDuration)
    : m_targetWorkDuration(targetWorkDuration)
    , m_session(session)
{
}

PerformanceHintSession::~PerformanceHintSession()
{
    performanceHintFunctions()->closeSession(m_session);
}

void PerformanceHintSession::updateTargetWorkDuration(Seconds targetWorkDuration)
{
    if (targetWorkDuration == m_targetWorkDuration || targetWorkDuration <= 0_s)
        return;

    m_targetWorkDuration = targetWorkDuration;
    performanceHintFunctions()->updateTargetWorkDuration(m_session, targetWorkDuration.nanosecondsAs<int64_t>());
}

void PerformanceHintSession::reportActualWorkDuration(Seconds actualWorkDuration)
{
    // The system rejects durations that are not positive.
    performanceHintFunctions()->reportActualWorkDuration(m_session, std::max<int64_t>(actualWorkDuration.nanosecondsAs<int64_t>(), 1));
}
#elif OS(LINUX)
PerformanceHintSession::PerformanceHintSession(Thread& thread, Seconds targetWorkDuration)
    : m_targetWorkDuration(targetWorkDuration)
    , m_thread(thread)
    , m_staleTimer(RunLoop::currentSingleton(), "PerformanceHintSession::StaleTimer"_s, [this] {
        stopBoosting();
    })
{
}

PerformanceHintSession::~PerformanceHintSession()
{
    stopBoosting();
}

void PerformanceHintSession::setCPUFrequencyDirectoryForTesting(StringImpl* directory)
{
    cpuFrequencyDirectory() = directory ? RefPtr { directory } : defaultCPUFrequencyDirectory();
}

void PerformanceHintSession::stopBoosting()
{
    m_wantedUtilizationMinimum = 0;
    if (!m_utilizationMinimumBoost)
        return;

    m_utilizationMinimumBoost = 0;
    m_lastChange = MonotonicTime::now();
    m_thread->setUtilizationMinimumBoost(0);
}

void PerformanceHintSession::updateTargetWorkDuration(Seconds targetWorkDuration)
{
    m_targetWorkDuration = targetWorkDuration;
}

void PerformanceHintSession::reportActualWorkDuration(Seconds actualWorkDuration)
{
    if (m_targetWorkDuration <= 0_s)
        return;

    m_staleTimer.startOneShot(s_staleInterval);

    auto floor = m_thread->utilizationMinimumFloor();
    auto applied = std::max(floor, m_utilizationMinimumBoost);
    auto wanted = std::max(floor, m_wantedUtilizationMinimum);
    double ratio = actualWorkDuration / m_targetWorkDuration;
    if (ratio > 1) {
        // Work takes about as much longer as the clock is slower: scale the clamp it ran with by the overrun.
        auto raised = std::max<double>(s_minimumRaisedUtilizationMinimum, std::ceil(applied * ratio));
        wanted = static_cast<uint32_t>(std::min<double>(utilizationScale, raised));
    } else if (ratio < s_lowerBelowTargetRatio && wanted > floor)
        wanted -= std::max<uint32_t>(1, (wanted - floor) / s_lowerDivisor);
    m_wantedUtilizationMinimum = wanted;

    if (wanted == applied)
        return;
    auto now = MonotonicTime::now();
    if (wanted < applied && now - m_lastChange < s_loweringInterval)
        return;
    m_lastChange = now;
    m_utilizationMinimumBoost = wanted > floor ? wanted : 0;
    m_thread->setUtilizationMinimumBoost(m_utilizationMinimumBoost);
}
#else
PerformanceHintSession::~PerformanceHintSession() = default;

void PerformanceHintSession::updateTargetWorkDuration(Seconds)
{
    ASSERT_NOT_REACHED();
}

void PerformanceHintSession::reportActualWorkDuration(Seconds)
{
    ASSERT_NOT_REACHED();
}
#endif

} // namespace WTF
