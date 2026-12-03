/*
 * Copyright (C) 2012 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "SystemVersion.h"
#import <wtf/NeverDestroyed.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

namespace WebCore {

// Reads the same file as _CFCopySystemVersionDictionary(), which reports the macOS version even in Mac Catalyst processes.
static RetainPtr<NSDictionary> createSystemVersionDictionary()
{
    NSString *path = @"/System/Library/CoreServices/SystemVersion.plist";
#if PLATFORM(IOS_FAMILY_SIMULATOR)
    const char* simulatorRoot = getenv("IPHONE_SIMULATOR_ROOT");
    if (!simulatorRoot)
        simulatorRoot = getenv("CFFIXED_USER_HOME");
    if (!simulatorRoot)
        simulatorRoot = "/";
    path = [@(simulatorRoot) stringByAppendingString:path];
#endif

    RetainPtr dictionary = adoptNS([[NSMutableDictionary alloc] initWithContentsOfFile:path]);
    if (RetainPtr buildVersionOverride = [dictionary objectForKey:@"ProductBuildVersionOverride"])
        [dictionary setObject:buildVersionOverride.get() forKey:@"ProductBuildVersion"];
    return dictionary;
}

NSDictionary *systemVersionDictionarySingleton()
{
    static NeverDestroyed<RetainPtr<NSDictionary>> dictionary = createSystemVersionDictionary();
    return dictionary.get().get();
}

static RetainPtr<NSString> createSystemMarketingVersion()
{
    // Can't use -[NSProcessInfo operatingSystemVersionString] because it has too much stuff we don't want.
    return adoptNS([dynamic_objc_cast<NSString>([systemVersionDictionarySingleton() objectForKey:@"ProductVersion"]) copy]);
}

NSString *systemMarketingVersionSingleton()
{
    static NeverDestroyed<RetainPtr<NSString>> version = createSystemMarketingVersion();
    return version.get().get();
}

}
