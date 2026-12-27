/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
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

#import "config.h"
#import "LocalizedDateWidthCache.h"

#import "LocalizedDateCache.h"
#import "StyleComputedStyle+GettersInlines.h"
#import "TextRun.h"
#import "TextUtil.h"
#import <CoreFoundation/CFNotificationCenter.h>
#import <wtf/cf/NotificationCenterCF.h>

namespace WebCore {

LocalizedDateWidthCache& LocalizedDateWidthCache::singleton()
{
    static NeverDestroyed<LocalizedDateWidthCache> cache;
    return cache;
}

static void localeChangedCallback(CFNotificationCenterRef, void*, CFStringRef, const void*, CFDictionaryRef)
{
    LocalizedDateWidthCache::singleton().localeChanged();
}

LocalizedDateWidthCache::LocalizedDateWidthCache()
{
    // Listen to CF Notifications for locale change, and clear the cache when it does.
    CFNotificationCenterAddObserver(CFNotificationCenterGetLocalCenterSingleton(), (void*)this, localeChangedCallback, kCFLocaleCurrentLocaleDidChangeNotification, NULL, CFNotificationSuspensionBehaviorDeliverImmediately);
}

void LocalizedDateWidthCache::localeChanged()
{
    m_maxWidthMap.clear();
}

float LocalizedDateWidthCache::estimatedMaximumWidthForDateType(DateComponentsType type, const Style::ComputedStyle& style)
{
    if (m_font == style.fontCascade()) {
        if (m_maxWidthMap.contains(type))
            return m_maxWidthMap.get(type);
    } else {
        m_font = style.fontCascade();
        m_maxWidthMap.clear();
    }

    float estimatedMaximum = localizedDateCache().estimateMaximumWidth(type, [style = CheckedRef { style }](StringView string) {
        return style->fontCascade().width(Layout::TextUtil::textRunForMeasuring(string, style));
    });
    m_maxWidthMap.set(type, estimatedMaximum);
    return estimatedMaximum;
}

} // namespace WebCore
