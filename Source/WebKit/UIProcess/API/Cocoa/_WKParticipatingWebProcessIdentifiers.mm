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

#import "config.h"
#import "_WKParticipatingWebProcessIdentifiersInternal.h"

#import <wtf/RetainPtr.h>

@implementation _WKParticipatingWebProcessIdentifiers {
    NSInteger _main;
    RetainPtr<NSSet<NSNumber *>> _remotes;
}

@synthesize main = _main;

- (instancetype)_initWithProcessIDs:(const WebKit::WebPageProxy::ParticipatingWebProcessIDs&)processIDs
{
    if (!(self = [super init]))
        return nil;

    _main = static_cast<NSInteger>(processIDs.main);
    if (processIDs.remotes.isEmpty())
        _remotes = [NSSet set];
    else {
        RetainPtr remotes = adoptNS([[NSMutableSet alloc] initWithCapacity:processIDs.remotes.size()]);
        for (auto pid : processIDs.remotes)
            [remotes addObject:@(static_cast<NSInteger>(pid))];
        _remotes = WTF::move(remotes);
    }

    return self;
}

- (NSSet<NSNumber *> *)remotes
{
    return _remotes.get();
}

@end
