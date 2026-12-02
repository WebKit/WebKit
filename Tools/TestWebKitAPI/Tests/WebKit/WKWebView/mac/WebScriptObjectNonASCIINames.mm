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
#import "Helpers/PlatformUtilities.h"
#import <wtf/RetainPtr.h>

@interface WebScriptObjectNonASCIINamesTestObject : NSObject {
    NSString *_value;
@public
    RetainPtr<NSString> _undefinedKeySet;
}
@end

@implementation WebScriptObjectNonASCIINamesTestObject

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    _value = @"field";
    return self;
}

+ (BOOL)isSelectorExcludedFromWebScript:(SEL)selector
{
    return selector != @selector(greeting);
}

+ (NSString *)webScriptNameForSelector:(SEL)selector
{
    return selector == @selector(greeting) ? @"grüße" : nil;
}

+ (BOOL)isKeyExcludedFromWebScript:(const char *)name
{
    return !equalSpans(unsafeSpan(name), "_value"_span);
}

+ (NSString *)webScriptNameForKey:(const char *)name
{
    return equalSpans(unsafeSpan(name), "_value"_span) ? @"wërt" : nil;
}

- (NSString *)greeting
{
    return @"hello";
}

- (id)invokeUndefinedMethodFromWebScript:(NSString *)name withArguments:(NSArray *)arguments
{
    return nil;
}

- (id)valueForUndefinedKey:(NSString *)key
{
    return key;
}

- (void)setValue:(id)value forUndefinedKey:(NSString *)key
{
    _undefinedKeySet = key;
}

@end

namespace TestWebKitAPI {

TEST(WebKitLegacy, WebScriptObjectNonASCIINames)
{
    RetainPtr webView = adoptNS([[WebView alloc] initWithFrame:NSZeroRect frameName:@"" groupName:@""]);
    RetainPtr object = adoptNS([[WebScriptObjectNonASCIINamesTestObject alloc] init]);
    [[webView.get() windowScriptObject] setValue:object.get() forKey:@"bridge"];

    EXPECT_WK_STREQ(@"hello", [webView.get() stringByEvaluatingJavaScriptFromString:@"bridge['grüße']()"]);
    EXPECT_WK_STREQ(@"field", [webView.get() stringByEvaluatingJavaScriptFromString:@"bridge['wërt']"]);
    EXPECT_WK_STREQ(@"日本語", [webView.get() stringByEvaluatingJavaScriptFromString:@"String(bridge['日本語'])"]);
    [webView.get() stringByEvaluatingJavaScriptFromString:@"bridge['日本語'] = 1"];
    EXPECT_WK_STREQ(@"日本語", object->_undefinedKeySet.get());

    [webView.get() close];
}

} // namespace TestWebKitAPI
