/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKContentWorldPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/_WKContentWorldConfiguration.h>
#import <wtf/Scope.h>
#import <wtf/spi/cocoa/MachVMSPI.h>

TEST(JSBuffer, Data)
{
    static const char constantString[] = "Hello world!";

    RetainPtr oddLength = [NSData dataWithBytes:"abc" length:3];
    RetainPtr evenLength = [NSData dataWithBytes:"abcd" length:4];
    RetainPtr invalidSurrogatePair = [NSData dataWithBytes:"\x3d\xd8\x27\x00\xff\xff\x00\x00" length:8];
    RetainPtr readOnlyBuffer = [NSData dataWithBytesNoCopy:(void *)constantString length:sizeof(constantString)-1 freeWhenDone:NO];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration.get().userContentController addBuffer:oddLength.get() name:@"oddLength" contentWorld:WKContentWorld.pageWorld];
    [configuration.get().userContentController addBuffer:evenLength.get() name:@"evenLength" contentWorld:WKContentWorld.pageWorld];
    [configuration.get().userContentController addBuffer:invalidSurrogatePair.get() name:@"invalidSurrogatePair" contentWorld:WKContentWorld.pageWorld];
    [configuration.get().userContentController addBuffer:readOnlyBuffer.get() name:@"readOnlyBuffer" contentWorld:WKContentWorld.pageWorld];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.webkit.buffers.oddLength.asLatin1String()"], "abc");
    EXPECT_WK_STREQ([webView objectByCallingAsyncFunction:@"try { return window.webkit.buffers.oddLength.asUTF16String() } catch(e) { return 'threw ' + e; }" withArguments:nil], "threw RangeError: Bad value");

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.webkit.buffers.evenLength.asLatin1String()"], "abcd");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.webkit.buffers.evenLength.asUTF16String()"], @"\u6261\u6463");

    NSArray *actual = [webView objectByCallingAsyncFunction:@"let s = window.webkit.buffers.invalidSurrogatePair.asUTF16String(); return [s.charCodeAt(0), s.charCodeAt(1), s.charCodeAt(2), s.charCodeAt(3), s.length]" withArguments:nil];
    NSArray *expected = @[
        @55357,
        @39,
        @65535,
        @0,
        @4
    ];
    EXPECT_TRUE([actual isEqual:expected]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.webkit.buffers.invalidSurrogatePair.asLatin1String()"] isEqualToString:@"\u003D\u00D8\u0027\0\u00FF\u00FF\0\0"]);

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.webkit.buffers.readOnlyBuffer.asLatin1String()"] isEqualToString:@"Hello world!"]);
}

TEST(JSBuffer, ReadOnlyBufferWithUnalignedEdges)
{
    auto pageSize = static_cast<size_t>(vm_page_size);
    auto regionSize = 5 * pageSize;
    mach_vm_address_t regionAddress = 0;
    ASSERT_EQ(mach_vm_allocate(mach_task_self(), &regionAddress, regionSize, VM_FLAGS_ANYWHERE), KERN_SUCCESS);
    auto deallocateRegion = makeScopeExit([&] {
        mach_vm_deallocate(mach_task_self(), regionAddress, regionSize);
    });
    auto region = unsafeMakeSpan(reinterpret_cast<uint8_t*>(regionAddress), regionSize);
    for (size_t i = 0; i < region.size(); ++i)
        region[i] = 'a' + (i % 26);
    ASSERT_EQ(mach_vm_protect(mach_task_self(), regionAddress, regionSize, false, VM_PROT_READ), KERN_SUCCESS);

    auto data = region.subspan(0x80, 3 * pageSize + 0x42);
    RetainPtr buffer = [NSData dataWithBytesNoCopy:data.data() length:data.size() freeWhenDone:NO];
    RetainPtr expected = adoptNS([[NSString alloc] initWithBytes:data.data() length:data.size() encoding:NSISOLatin1StringEncoding]);

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration.get().userContentController addBuffer:buffer.get() name:@"readOnlyBuffer" contentWorld:WKContentWorld.pageWorld];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.webkit.buffers.readOnlyBuffer.asLatin1String()"], expected.get());
}

TEST(JSBuffer, IDLExposed)
{
    RetainPtr webView = adoptNS([TestWKWebView new]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"!!window.WebKitBuffer"] boolValue]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"!!window.WebKitBufferNamespace"] boolValue]);
}

TEST(JSBuffer, EvaluateScript)
{
    const uint8_t script[] = "didPass = true; 'PAS' + 'S'";
    RetainPtr sourceBuffer = [NSData dataWithBytes:script length:std::size(script) - 1];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);

    RetainPtr contentWorldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    contentWorldConfiguration.get().name = @"nonMainWorld";
    RetainPtr world = [WKContentWorld _worldWithConfiguration:contentWorldConfiguration.get()];

    [configuration.get().userContentController addBuffer:sourceBuffer.get() name:@"sourceCode" contentWorld:world.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);

    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"window.didPass"] boolValue]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"window.didPass" inFrame:nil inContentWorld:world.get()] boolValue]);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.webkit.evaluateScript(window.webkit.buffers.sourceCode.asLatin1String())" inFrame:nil inContentWorld:world.get()], "PASS");
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"window.didPass"] boolValue]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.didPass" inFrame:nil inContentWorld:world.get()] boolValue]);
}
