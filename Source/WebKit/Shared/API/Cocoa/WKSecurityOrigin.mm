/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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
#import "WKSecurityOriginInternal.h"

#import "WKObject.h"
#import <WebCore/ResourceRequest.h>
#import <WebCore/SecurityOrigin.h>
#import <wtf/AlignedStorage.h>
#import <wtf/RefPtr.h>

@implementation WKSecurityOrigin {
    AlignedStorage<API::SecurityOrigin> _securityOrigin;
}

WK_OBJECT_DISABLE_DISABLE_KVC_IVAR_ACCESS;

WK_OBJECT_DEALLOC_ON_MAIN_THREAD(WKSecurityOrigin);

- (void)dealloc
{
    SUPPRESS_UNCOUNTED_ARG _securityOrigin->~SecurityOrigin();

    [super dealloc];
}

- (NSString *)description
{
    return [NSString stringWithFormat:@"<%@: %p; protocol = %@; host = %@; port = %li>", NSStringFromClass(self.class), self, retainPtr(self.protocol).get(), retainPtr(self.host).get(), (long)self.port];
}

- (NSString *)protocol
{
    return _securityOrigin->securityOrigin().protocol().createNSString().autorelease();
}

- (NSString *)host
{
    return _securityOrigin->securityOrigin().host().createNSString().autorelease();
}

- (NSInteger)port
{
    return _securityOrigin->securityOrigin().port().value_or(0);
}

- (BOOL)isSameSiteAsOrigin:(WKSecurityOrigin *)origin
{
    auto thisOrigin = _securityOrigin->securityOrigin().securityOrigin();
    auto otherOrigin = origin->_securityOrigin->securityOrigin().securityOrigin();

    return thisOrigin->isSameSiteAs(otherOrigin.get());
}

- (BOOL)isSameSiteAsURL:(NSURL *)url
{
    auto thisOrigin = _securityOrigin->securityOrigin().securityOrigin();
    auto otherOrigin = WebCore::SecurityOrigin::create(URL { url });

    return thisOrigin->isSameSiteAs(otherOrigin.get());
}

- (API::SecurityOrigin&)_securityOrigin
{
    return *_securityOrigin;
}

#pragma mark WKObject protocol implementation

- (API::Object&)_apiObject
{
    return *_securityOrigin;
}

@end
