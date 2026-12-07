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
#import "WKNSURLRequest.h"

#import "WKNSURLExtras.h"

@implementation WKNSURLRequest

- (NSObject *)_web_createTarget
{
    auto& request = downcast<API::URLRequest>(&self._apiObject)->resourceRequest();
    RetainPtr target = adoptNS([protect(request.nsURLRequest(WebCore::HTTPBodyUpdatePolicy::DoNotUpdateHTTPBody)) copy]);
    // -isKindOfClass: relies on this to answer without creating the target NSURLRequest.
    ASSERT(request.isNull() || [target isKindOfClass:NSURLRequest.class]);
    return target.leakRef();
}

- (NSURL *)URL
{
    return downcast<API::URLRequest>(&self._apiObject)->resourceRequest().url().createNSURL().autorelease();
}

- (BOOL)isKindOfClass:(Class)aClass
{
    if ([NSURLRequest.class isSubclassOfClass:aClass] && !downcast<API::URLRequest>(&self._apiObject)->resourceRequest().isNull())
        return YES;

    return [super isKindOfClass:aClass];
}

#pragma mark NSCopying protocol implementation

- (id)copyWithZone:(NSZone *)zone
{
    return retainPtr(self).leakRef();
}

@end
