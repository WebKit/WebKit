/*
 * Copyright (C) 2008-2017 Apple Inc. All rights reserved.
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

#include "config.h"
#include "NetworkStateNotifier.h"

#if PLATFORM(MAC)

#include <SystemConfiguration/SystemConfiguration.h>
#include <wtf/cf/TypeCastsCF.h>

namespace WebCore {

void NetworkStateNotifier::updateStateWithoutNotifying()
{
    if (!m_store)
        return;

    auto key = adoptCF(SCDynamicStoreKeyCreateNetworkInterface(0, kSCDynamicStoreDomainState));
    auto propertyList = dynamic_cf_cast<CFDictionaryRef>(adoptCF(SCDynamicStoreCopyValue(m_store.get(), key.get())));
    if (!propertyList)
        return;

    RetainPtr netInterfaces = dynamic_cf_cast<CFArrayRef>(CFDictionaryGetValue(propertyList.get(), kSCDynamicStorePropNetInterfaces));
    if (!netInterfaces)
        return;

    for (CFIndex i = 0; i < CFArrayGetCount(netInterfaces.get()); i++) {
        RetainPtr interfaceName = dynamic_cf_cast<CFStringRef>(CFArrayGetValueAtIndex(netInterfaces.get(), i));
        if (!interfaceName)
            continue;

        // Ignore the loopback interface.
        if (CFStringHasPrefix(interfaceName.get(), CFSTR("lo")))
            continue;

        // Ignore Parallels virtual interfaces on host machine as these are always up.
        if (CFStringHasPrefix(interfaceName.get(), CFSTR("vnic")))
            continue;

        // Ignore VMWare virtual interfaces on host machine as these are always up.
        if (CFStringHasPrefix(interfaceName.get(), CFSTR("vmnet")))
            continue;

        RetainPtr ipv4Key = adoptCF(SCDynamicStoreKeyCreateNetworkInterfaceEntity(0, kSCDynamicStoreDomainState, interfaceName.get(), kSCEntNetIPv4));
        if (RetainPtr value = adoptCF(SCDynamicStoreCopyValue(m_store.get(), ipv4Key.get()))) {
            m_isOnLine = true;
            return;
        }

        RetainPtr ipv6Key = adoptCF(SCDynamicStoreKeyCreateNetworkInterfaceEntity(0, kSCDynamicStoreDomainState, interfaceName.get(), kSCEntNetIPv6));
        if (RetainPtr value = adoptCF(SCDynamicStoreCopyValue(m_store.get(), ipv6Key.get()))) {
            m_isOnLine = true;
            return;
        }
    }

    m_isOnLine = false;
}

void NetworkStateNotifier::startObserving()
{
    SCDynamicStoreContext context = { 0, this, 0, 0, 0 };
    lazyInitialize(m_store, adoptCF(SCDynamicStoreCreate(0, CFSTR("com.apple.WebCore"), [](SCDynamicStoreRef, CFArrayRef changedKeys, void*) {
        auto& notifier = singleton();
        // A proxy change can leave us online. Handle it before the next load can reuse the old route.
        if (notifier.m_proxiesKey && CFArrayContainsValue(changedKeys, CFRangeMake(0, CFArrayGetCount(changedKeys)), notifier.m_proxiesKey.get())) {
            if (notifier.m_proxyChangeListener)
                notifier.m_proxyChangeListener();
            if (CFArrayGetCount(changedKeys) == 1)
                return;
        }

        // Calling updateState() could be expensive so we coalesce calls with a timer.
        notifier.updateStateSoon();
    }, &context)));
    if (!m_store)
        return;

    auto source = adoptCF(SCDynamicStoreCreateRunLoopSource(0, m_store.get(), 0));
    if (!source)
        return;

    CFRunLoopAddSource(RetainPtr { CFRunLoopGetMain() }.get(), source.get(), kCFRunLoopCommonModes);

    auto keys = adoptCF(CFArrayCreateMutable(0, 0, &kCFTypeArrayCallBacks));
    CFArrayAppendValue(keys.get(), adoptCF(SCDynamicStoreKeyCreateNetworkGlobalEntity(0, kSCDynamicStoreDomainState, kSCEntNetIPv4)).get());
    CFArrayAppendValue(keys.get(), adoptCF(SCDynamicStoreKeyCreateNetworkGlobalEntity(0, kSCDynamicStoreDomainState, kSCEntNetIPv6)).get());
    CFArrayAppendValue(keys.get(), adoptCF(SCDynamicStoreKeyCreateNetworkGlobalEntity(0, kSCDynamicStoreDomainState, kSCEntNetDNS)).get());
    lazyInitialize(m_proxiesKey, adoptCF(SCDynamicStoreKeyCreateProxies(nullptr)));
    if (m_proxiesKey)
        CFArrayAppendValue(keys.get(), m_proxiesKey.get());

    auto patterns = adoptCF(CFArrayCreateMutable(0, 0, &kCFTypeArrayCallBacks));
    CFArrayAppendValue(patterns.get(), adoptCF(SCDynamicStoreKeyCreateNetworkInterfaceEntity(0, kSCDynamicStoreDomainState, kSCCompAnyRegex, kSCEntNetIPv4)).get());
    CFArrayAppendValue(patterns.get(), adoptCF(SCDynamicStoreKeyCreateNetworkInterfaceEntity(0, kSCDynamicStoreDomainState, kSCCompAnyRegex, kSCEntNetIPv6)).get());

    SCDynamicStoreSetNotificationKeys(m_store.get(), keys.get(), patterns.get());
}
    
}

#endif // PLATFORM(MAC)
