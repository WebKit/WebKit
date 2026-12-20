/*
 * Copyright (C) 2014 Apple Inc. All rights reserved.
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

#import "config.h"
#import "ViewSnapshotStore.h"

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <WebCore/IOSurface.h>
#import <WebCore/ImageBuffer.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#if PLATFORM(IOS_FAMILY)
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#endif

namespace WebKit {

Ref<ViewSnapshot> ViewSnapshot::create(std::unique_ptr<WebCore::IOSurface> surface)
{
    return adoptRef(*new ViewSnapshot(WTF::move(surface)));
}

ViewSnapshot::ViewSnapshot(std::unique_ptr<WebCore::IOSurface> surface)
    : m_surface(WTF::move(surface))
{
    if (hasImage())
        ViewSnapshotStore::singleton().didAddImageToSnapshot(*this);
}

void ViewSnapshot::setSurface(std::unique_ptr<WebCore::IOSurface> surface)
{
    ASSERT(!m_surface);
    if (!surface) {
        clearImage();
        return;
    }

    m_surface = WTF::move(surface);
    ViewSnapshotStore::singleton().didAddImageToSnapshot(*this);
    setVolatile(true);
}

bool ViewSnapshot::hasImage() const
{
    return !!m_surface;
}

void ViewSnapshot::clearImage()
{
    if (!hasImage())
        return;

    ViewSnapshotStore::singleton().willRemoveImageFromSnapshot(*this);

    m_surface = nullptr;
}

WebCore::SetNonVolatileResult ViewSnapshot::setVolatile(bool becomeVolatile)
{
    if (ViewSnapshotStore::singleton().disableSnapshotVolatilityForTesting())
        return WebCore::SetNonVolatileResult::Valid;

    if (becomeVolatile && m_activeDisplayCount)
        return WebCore::SetNonVolatileResult::Valid;

#if PLATFORM(IOS_FAMILY)
    if (becomeVolatile && !ViewSnapshotStore::singleton().shouldMarkSnapshotsVolatile())
        return WebCore::SetNonVolatileResult::Valid;
#endif

    if (!m_surface)
        return WebCore::SetNonVolatileResult::Empty;
    return m_surface->setVolatile(becomeVolatile);
}

id ViewSnapshot::asLayerContents()
{
    if (!m_surface)
        return nullptr;

    if (setVolatile(false) != WebCore::SetNonVolatileResult::Valid) {
        clearImage();
        return nullptr;
    }

    return m_surface->asLayerContents();
}

RetainPtr<id> ViewSnapshot::beginDisplaying()
{
    RetainPtr contents = asLayerContents();
    if (contents)
        ++m_activeDisplayCount;
    return contents;
}

void ViewSnapshot::endDisplaying()
{
    ASSERT(m_activeDisplayCount);
    if (m_activeDisplayCount && !--m_activeDisplayCount)
        setVolatile(true);
}

bool ViewSnapshot::isVolatileForTesting() const
{
    return m_surface && m_surface->isVolatile();
}

RetainPtr<CGImageRef> ViewSnapshot::asImageForTesting()
{
    if (!m_surface)
        return nullptr;

    ASSERT(ViewSnapshotStore::singleton().disableSnapshotVolatilityForTesting());
    // Note: here we will destroy the context immediately, which will read back
    // the image to CPU. This should be fine for testing.
    auto context = m_surface->createPlatformContext();
    return m_surface->createImage(context.get());
}

#if PLATFORM(IOS_FAMILY)

static NSString * const lastCompletedNavigationSwipeTimeDefaultsKey = @"WebKitLastCompletedNavigationSwipeTime";
static constexpr Seconds recentNavigationSwipeWindow = 7 * 24_h;
static constexpr Seconds persistNavigationSwipeDebounceInterval = 1_h;

void ViewSnapshotStore::loadLastCompletedNavigationSwipeTimeIfNeeded()
{
    if (m_hasLoadedLastCompletedNavigationSwipeTime)
        return;
    m_hasLoadedLastCompletedNavigationSwipeTime = true;

    if (RetainPtr storedTimestamp = dynamic_objc_cast<NSNumber>([[NSUserDefaults standardUserDefaults] objectForKey:lastCompletedNavigationSwipeTimeDefaultsKey])) {
        auto timestamp = WallTime::fromRawSeconds([storedTimestamp doubleValue]);
        m_lastCompletedNavigationSwipeTime = timestamp;
        m_lastPersistedNavigationSwipeTime = timestamp;
    }
}

bool ViewSnapshotStore::shouldMarkSnapshotsVolatile()
{
    loadLastCompletedNavigationSwipeTimeIfNeeded();
    if (!m_lastCompletedNavigationSwipeTime)
        return true;

    auto elapsed = WallTime::now() - *m_lastCompletedNavigationSwipeTime;
    return elapsed >= recentNavigationSwipeWindow || elapsed < -24_h;
}

void ViewSnapshotStore::didCompleteNavigationSwipe(bool shouldPersist)
{
    loadLastCompletedNavigationSwipeTimeIfNeeded();

    auto now = WallTime::now();
    m_lastCompletedNavigationSwipeTime = now;

    if (!shouldPersist)
        return;

    if (m_lastPersistedNavigationSwipeTime) {
        auto sinceLastPersist = now - *m_lastPersistedNavigationSwipeTime;
        if (sinceLastPersist >= 0_s && sinceLastPersist < persistNavigationSwipeDebounceInterval)
            return;
    }

    m_lastPersistedNavigationSwipeTime = now;
    [[NSUserDefaults standardUserDefaults] setDouble:now.secondsSinceEpoch().value() forKey:lastCompletedNavigationSwipeTimeDefaultsKey];
}

void ViewSnapshotStore::setLastCompletedNavigationSwipeTimeForTesting(std::optional<WallTime> time)
{
    m_hasLoadedLastCompletedNavigationSwipeTime = true;
    m_lastCompletedNavigationSwipeTime = time;
    m_lastPersistedNavigationSwipeTime = time;

    if (time)
        [[NSUserDefaults standardUserDefaults] setDouble:time->secondsSinceEpoch().value() forKey:lastCompletedNavigationSwipeTimeDefaultsKey];
    else
        [[NSUserDefaults standardUserDefaults] removeObjectForKey:lastCompletedNavigationSwipeTimeDefaultsKey];
}

#endif // PLATFORM(IOS_FAMILY)

} // namespace WebKit
