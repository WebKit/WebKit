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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/WTFTestUtilities.h"
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKNSStringExtras.h>
#import <WebKit/_WKNSURLExtras.h>
#import <wtf/StdLibExtras.h>
#import <wtf/URL.h>
#import <wtf/Vector.h>
#import <wtf/cocoa/NSURLExtras.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/WTFString.h>

namespace TestWebKitAPI {

static NSData *literalAsData(const char* literal)
{
    return [NSData dataWithBytes:literal length:strlen(literal)];
}

static const char* dataAsString(NSData *data)
{
    static std::array<char, 1000> buffer;
    if ([data length] > buffer.size() - 1)
        return "ERROR";
    auto dataSpan = span(data);
    if (contains(dataSpan, '\0'))
        return "ERROR";
    memcpySpan(std::span { buffer }, dataSpan);
    buffer[[data length]] = '\0';
    return buffer.data();
}

static const char* originalDataAsString(NSURL *URL)
{
    return dataAsString(WTF::originalURLData(URL));
}

static const char* userVisibleString(NSURL *URL)
{
    return [URL _wk_userVisibleString].UTF8String;
}

static NSURL *literalURL(const char* literal)
{
    return WTF::URLWithData(literalAsData(literal), nil);
}

static NSURL *literalURL(const UTF8CString& string)
{
    return WTF::URLWithData(toNSData(byteCast<uint8_t>(string.span())).get(), nil);
}

TEST(URLExtras, URLExtras)
{
    EXPECT_STREQ("http://site.com", originalDataAsString(literalURL("http://site.com")));
    EXPECT_STREQ("http://%77ebsite.com", originalDataAsString(literalURL("http://%77ebsite.com")));

    EXPECT_STREQ("http://site.com", userVisibleString(literalURL("http://site.com")));
    EXPECT_STREQ("http://%77ebsite.com", userVisibleString(literalURL("http://%77ebsite.com")));

    EXPECT_WK_STREQ("-.example.com", [@"-.example.com" _wk_decodeHostName]);
    EXPECT_WK_STREQ("-a.example.com", [@"-a.example.com" _wk_decodeHostName]);
    EXPECT_WK_STREQ("a-.example.com", [@"a-.example.com" _wk_decodeHostName]);
    EXPECT_WK_STREQ("ab--cd.example.com", [@"ab--cd.example.com" _wk_decodeHostName]);
#if HAVE(NSURL_EMPTY_PUNYCODE_CHECK)
    EXPECT_NULL([@"xn--.example.com" _wk_decodeHostName]);
#else
    EXPECT_WK_STREQ(".example.com", [@"xn--.example.com" _wk_decodeHostName]);
#endif
    EXPECT_WK_STREQ("a..example.com", [@"a..example.com" _wk_decodeHostName]);
}
    
TEST(URLExtras, URLExtras_Spoof)
{
    Vector<ASCIILiteral> punycodedSpoofHosts = {
        "xn--cfa45g"_s, // U+0131, U+0307
        "xn--tma03b"_s, // U+0237, U+0307
        "xn--tma03bxga"_s, // U+0237, U+034F, U+034F, U+0307
        "xn--tma03bl01e"_s, // U+0237, U+200B, U+0307
        "xn--a-egb"_s, // a, U+034F
        "xn--a-qgn"_s, // a, U+200B
        "xn--a-mgn"_s, // a, U+2009
        "xn--u7f"_s, // U+1D04
        "xn--57f"_s, // U+1D0F
        "xn--i38a"_s, // U+A731
        "xn--j8f"_s, // U+1D1C
        "xn--n8f"_s, // U+1D20
        "xn--o8f"_s, // U+1D21
        "xn--p8f"_s, // U+1D22
        "xn--0na"_s, // U+0261
        "xn--cn-ded"_s, // U+054D
        "xn--ews-nfe.org"_s, // U+054D
        "xn--yotube-qkh"_s, // U+0578
        "xn--cla-7fe.edu"_s, // U+0578
        "xn--rsa94l"_s, // U+05D5 U+0307
        "xn--hdb9c"_s, // U+05D5 U+05B9
        "xn--idb7c"_s, // U+05D5 U+05BA
        "xn--pdb3b"_s, // U+05D5 U+05C1
        "xn--qdb1b"_s, // U+05D5 U+05C2
        "xn--sdb7a"_s, // U+05D5 U+05C4
        "xn--2-zic"_s, // U+0032 U+05E1
        "xn--uoa"_s, // U+027E
        "xn--fja"_s, // U+01C0
        "xn--jna"_s, // U+0250
        "xn--koa"_s, // U+0274
        "xn--spa"_s, // U+029F
        "xn--tma"_s, // U+0237
        "xn--8pa"_s, // U+02AF
        "xn--o-pdc"_s, // U+0585 'o'
        "xn--o-qdc"_s, // 'o' U+0585
        "xn--g-hdc"_s, // U+0581 'g'
        "xn--g-idc"_s, // 'g' U+0581
        "xn--o-00e"_s, // U+0BE6 'o'
        "xn--o-10e"_s, // 'o' U+0BE6
        "xn--a-53i"_s, // U+15AF 'a'
        "xn--a-63i"_s, // 'a' U+15AF
        "xn--a-g4i"_s, // U+15B4 'a'
        "xn--a-h4i"_s, // 'a' U+15B4
        "xn--a-80i"_s, // U+157C 'a'
        "xn--a-90i"_s, // 'a' U+157C
        "xn--a-0fj"_s, // U+166D 'a'
        "xn--a-1fj"_s, // 'a' U+166D
        "xn--a-2fj"_s, // U+166E 'a'
        "xn--a-3fj"_s, // 'a' U+166E
        "xn--a-rli"_s, // U+146D 'a'
        "xn--a-sli"_s, // 'a' U+146D
        "xn--a-vli"_s, // U+146F 'a'
        "xn--a-wli"_s, // 'a' U+146F
        "xn--a-1li"_s, // U+1472 'a'
        "xn--a-2li"_s, // 'a' U+1472
        "xn--a-8oi"_s, // U+14AA 'a'
        "xn--a-9oi"_s, // 'a' U+14AA
        "xn--a-v1i"_s, // U+1587 'a'
        "xn--a-w1i"_s, // 'a' U+1587
        "xn--a-f5i"_s, // U+15C5 'a'
        "xn--a-g5i"_s, // 'a' U+15C5
        "xn--a-u6i"_s, // U+15DE 'a'
        "xn--a-v6i"_s, // 'a' U+15DE
        "xn--a-h7i"_s, // U+15E9 'a'
        "xn--a-i7i"_s, // 'a' U+15E9
        "xn--a-x7i"_s, // U+15F1 'a'
        "xn--a-y7i"_s, // 'a' U+15F1
        "xn--a-37i"_s, // U+15F4 'a'
        "xn--a-47i"_s, // 'a' U+15F4
        "xn--n-twf"_s, // U+0E01 'n'
        "xn--n-uwf"_s, // 'n' U+0E01
        "xn--3hb112n"_s, // U+065B
        "xn--a-ypc062v"_s, // 'a' U+065B
        "xn--2j8c"_s, // U+1043D
        "xn--ikg"_s, // U+1E9C
        "xn--jkg"_s, // U+1E9D
        "xn--cng"_s, // U+1EFE or U+1EFF
        "xn--jfa"_s, // U+0138
    };
    for (auto& host : punycodedSpoofHosts) {
        auto url = makeUTF8CString(makeString("http://"_s, host, '/'));
        EXPECT_WK_STREQ(url, userVisibleString(literalURL(url)));
    }
}

TEST(URLExtras, URLExtras_NotSpoofed)
{
    // Valid mixtures of Armenian and other scripts
    EXPECT_STREQ("https://en.wikipedia.org/wiki/.\u0570\u0561\u0575", userVisibleString(literalURL("https://en.wikipedia.org/wiki/.\u0570\u0561\u0575")));
    EXPECT_STREQ("https://\u0573\u0574\u0578.\u0570\u0561\u0575", userVisibleString(literalURL("https://\u0573\u0574\u0578.\u0570\u0561\u0575")));
    EXPECT_STREQ("https://\u0573-1-\u0574\u0578.\u0570\u0561\u0575", userVisibleString(literalURL("https://\u0573-1-\u0574\u0578.\u0570\u0561\u0575")));
    EXPECT_STREQ("https://2\u0573_\u0574\u0578.\u0570\u0561\u0575", userVisibleString(literalURL("https://2\u0573_\u0574\u0578.\u0570\u0561\u0575")));
    EXPECT_STREQ("https://\u0573_\u0574\u05783.\u0570\u0561\u0575", userVisibleString(literalURL("https://\u0573_\u0574\u05783.\u0570\u0561\u0575")));
    EXPECT_STREQ("https://got%D5%91\u0535\u0543.com", userVisibleString(literalURL("https://got\u0551\u0535\u0543.com")));
    EXPECT_STREQ("https://\u0551\u0535\u0543fans.net", userVisibleString(literalURL("https://\u0551\u0535\u0543fans.net")));
    EXPECT_STREQ("https://\u0551\u0535or\u0575\u0543.biz", userVisibleString(literalURL("https://\u0551\u0535or\u0575\u0543.biz")));
    EXPECT_STREQ("https://\u0551\u0535and!$^&*()-~+={}or<>,.?\u0575\u0543.biz", userVisibleString(literalURL("https://\u0551\u0535and!$^&*()-~+={}or<>,.?\u0575\u0543.biz")));
    EXPECT_STREQ("https://\u0551%67/", userVisibleString(literalURL("https://\u0551g/")));
    EXPECT_STREQ("https://\u0581%67/", userVisibleString(literalURL("https://\u0581g/")));
    EXPECT_STREQ("https://o%D5%95/", userVisibleString(literalURL("https://o\u0555/")));
    EXPECT_STREQ("https://o%D6%85/", userVisibleString(literalURL("https://o\u0585/")));
    EXPECT_STREQ("https://example.org/anything/\xD4\xB1\xD5\x8D/test", userVisibleString(literalURL("https://example.org/anything/%D4%B1%D5%8D/test")));
    EXPECT_STREQ("https://example.\xD4\xB1\xD5\x8D:123/anything", userVisibleString(literalURL("https://example.\xD4\xB1\xD5\x8D:123/anything")));
    EXPECT_STREQ("https://example.com:123/\xD4\xB1\xD5\x8D?query", userVisibleString(literalURL("https://example.com:123/\xD4\xB1\xD5\x8D?query")));
    EXPECT_STREQ("https://example.com:123/?\xD5\x8D\xD4\xB1", userVisibleString(literalURL("https://example.com:123/?\xD5\x8D\xD4\xB1")));
    EXPECT_STREQ("https://example.com:123/\xD4\xB1\xD5\x8D#fragment", userVisibleString(literalURL("https://example.com:123/\xD4\xB1\xD5\x8D#fragment")));
    EXPECT_STREQ("https://example.com:123/#\xD5\x8D\xD4\xB1", userVisibleString(literalURL("https://example.com:123/#\xD5\x8D\xD4\xB1")));

    // Tamil
    EXPECT_STREQ("https://\u0BE6\u0BE7\u0BE8\u0BE9count/", userVisibleString(literalURL("https://\u0BE6\u0BE7\u0BE8\u0BE9count/")));

    // Canadian aboriginal
    EXPECT_STREQ("https://\u146D\u1401abc/", userVisibleString(literalURL("https://\u146D\u1401abc/")));
    EXPECT_STREQ("https://\u146F\u1401abc/", userVisibleString(literalURL("https://\u146F\u1401abc/")));
    EXPECT_STREQ("https://\u1472\u1401abc/", userVisibleString(literalURL("https://\u1472\u1401abc/")));
    EXPECT_STREQ("https://\u14AA\u1401abc/", userVisibleString(literalURL("https://\u14AA\u1401abc/")));
    EXPECT_STREQ("https://\u157C\u1401abc/", userVisibleString(literalURL("https://\u157C\u1401abc/")));
    EXPECT_STREQ("https://\u1587\u1401abc/", userVisibleString(literalURL("https://\u1587\u1401abc/")));
    EXPECT_STREQ("https://\u15AF\u1401abc/", userVisibleString(literalURL("https://\u15AF\u1401abc/")));
    EXPECT_STREQ("https://\u15B4\u1401abc/", userVisibleString(literalURL("https://\u15B4\u1401abc/")));
    EXPECT_STREQ("https://\u15C5\u1401abc/", userVisibleString(literalURL("https://\u15C5\u1401abc/")));
    EXPECT_STREQ("https://\u15DE\u1401abc/", userVisibleString(literalURL("https://\u15DE\u1401abc/")));
    EXPECT_STREQ("https://\u15E9\u1401abc/", userVisibleString(literalURL("https://\u15E9\u1401abc/")));
    EXPECT_STREQ("https://\u15F1\u1401abc/", userVisibleString(literalURL("https://\u15F1\u1401abc/")));
    EXPECT_STREQ("https://\u15F4\u1401abc/", userVisibleString(literalURL("https://\u15F4\u1401abc/")));
    EXPECT_STREQ("https://\u166D\u1401abc/", userVisibleString(literalURL("https://\u166D\u1401abc/")));
    EXPECT_STREQ("https://\u166E\u1401abc/", userVisibleString(literalURL("https://\u166E\u1401abc/")));

    // Thai
    EXPECT_STREQ("https://\u0E01\u0E02abc/", userVisibleString(literalURL("https://\u0E01\u0E02abc/")));

    // Arabic
    EXPECT_STREQ("https://\u0620\u065Babc/", userVisibleString(literalURL("https://\u0620\u065Babc/")));
    EXPECT_STREQ("https://app\u08AD\u0652e.com", userVisibleString(literalURL("https://app\u08AD\u0652e.com")));
    EXPECT_STREQ("https://\u10F3Ddee", userVisibleString(literalURL("https://\u10F3Ddee")));
    EXPECT_STREQ("https://\u0638\u0644\u0651\u0874\u0654", userVisibleString(literalURL("https://\u0638\u0644\u0651\u0874\u0654")));
    EXPECT_STREQ("https://\u08AE\u064E", userVisibleString(literalURL("https://\u08AE\u064E")));

    // Latin
    EXPECT_STREQ("https://\u00ED\u00CDabc/", userVisibleString(literalURL("https://\u00ED\u00CDabc/")));
}

TEST(URLExtras, URLExtras_DivisionSign)
{
    // Selected the division sign as an example of a non-ASCII character that is allowed in host names, since it's a lookalike character.

    // Code path similar to the one used when typing in a URL.
    EXPECT_STREQ("http://site.xn--comothersite-kjb.org", originalDataAsString(WTF::URLWithUserTypedString(@"http://site.com\xC3\xB7othersite.org", nil)));
    EXPECT_STREQ("http://site.com\xC3\xB7othersite.org", userVisibleString(WTF::URLWithUserTypedString(@"http://site.com\xC3\xB7othersite.org", nil)));

    // Code paths similar to the ones used for URLs found in webpages or HTTP responses.
    EXPECT_STREQ("http://site.com\xC3\xB7othersite.org", originalDataAsString(literalURL("http://site.com\xC3\xB7othersite.org")));
    EXPECT_STREQ("http://site.com\xC3\xB7othersite.org", userVisibleString(literalURL("http://site.com\xC3\xB7othersite.org")));
    EXPECT_STREQ("http://site.com%C3%B7othersite.org", originalDataAsString(literalURL("http://site.com%C3%B7othersite.org")));
    EXPECT_STREQ("http://site.com\xC3\xB7othersite.org", userVisibleString(literalURL("http://site.com%C3%B7othersite.org")));

    // Separate functions that deal with just a host name on its own.
    EXPECT_STREQ("site.xn--comothersite-kjb.org", [WTF::encodeHostName(@"site.com\xC3\xB7othersite.org") UTF8String]);
    EXPECT_WK_STREQ("site.com\xC3\xB7othersite.org", [@"site.com\xC3\xB7othersite.org" _wk_decodeHostName]);
}

TEST(WTF, URLExtras_Solidus)
{
    // Selected full width solidus, which looks like the solidus, which is the character that indicates the end of the host name.

    // Code path similar to the one used when typing in a URL.
    EXPECT_STREQ("http://site.com/othersite.org", originalDataAsString(WTF::URLWithUserTypedString(@"http://site.com\xEF\xBC\x8Fothersite.org", nil)));
    EXPECT_STREQ("http://site.com/othersite.org", userVisibleString(WTF::URLWithUserTypedString(@"http://site.com\xEF\xBC\x8Fothersite.org", nil)));

    // U+2215, the other solidus.
    EXPECT_STREQ("https://apple.com%E2%88%95@apple.com%E2%88%95@apple.com", originalDataAsString(WTF::URLWithUserTypedString(@"https://apple.com\xE2\x88\x95@apple.com\xE2\x88\x95@apple.com", nil)));
    EXPECT_STREQ("https://apple.com%E2%88%95@apple.com%E2%88%95@apple.com", userVisibleString(WTF::URLWithUserTypedString(@"https://apple.com\xE2\x88\x95@apple.com\xE2\x88\x95@apple.com", nil)));

    // Code paths similar to the ones used for URLs found in webpages or HTTP responses.
    EXPECT_STREQ("http://site.com\xEF\xBC\x8Fothersite.org", originalDataAsString(literalURL("http://site.com\xEF\xBC\x8Fothersite.org")));
    EXPECT_STREQ("http://site.com%EF%BC%8Fothersite.org", userVisibleString(literalURL("http://site.com\xEF\xBC\x8Fothersite.org")));
    EXPECT_STREQ("http://site.com%EF%BC%8Fothersite.org", originalDataAsString(literalURL("http://site.com%EF%BC%8Fothersite.org")));
    EXPECT_STREQ("http://site.com%EF%BC%8Fothersite.org", userVisibleString(literalURL("http://site.com%EF%BC%8Fothersite.org")));

    // Separate functions that deal with just a host name on its own.
    EXPECT_STREQ("site.com/othersite.org", [WTF::encodeHostName(@"site.com\xEF\xBC\x8Fothersite.org") UTF8String]);
    EXPECT_WK_STREQ("site.com/othersite.org", [@"site.com\xEF\xBC\x8Fothersite.org" _wk_decodeHostName]);
}

TEST(URLExtras, URLExtras_Space)
{
    // Selected ideographic space, which looks like the ASCII space, which is not allowed unescaped.

    // Code path similar to the one used when typing in a URL.
    EXPECT_STREQ("", originalDataAsString(WTF::URLWithUserTypedString(@"http://site.com\xE3\x80\x80othersite.org", nil)));
    EXPECT_NULL(userVisibleString(WTF::URLWithUserTypedString(@"http://site.com\xE3\x80\x80othersite.org", nil)));

    // Code paths similar to the ones used for URLs found in webpages or HTTP responses.
    EXPECT_STREQ("http://site.com\xE3\x80\x80othersite.org", originalDataAsString(literalURL("http://site.com\xE3\x80\x80othersite.org")));
    EXPECT_STREQ("http://site.com%E3%80%80othersite.org", userVisibleString(literalURL("http://site.com\xE3\x80\x80othersite.org")));
    EXPECT_STREQ("http://site.com%E3%80%80othersite.org", originalDataAsString(literalURL("http://site.com%E3%80%80othersite.org")));
    EXPECT_STREQ("http://site.com%E3%80%80othersite.org", userVisibleString(literalURL("http://site.com%E3%80%80othersite.org")));

    // Separate functions that deal with just a host name on its own.
    EXPECT_STREQ("site.com othersite.org", [WTF::encodeHostName(@"site.com\xE3\x80\x80othersite.org") UTF8String]);
    EXPECT_WK_STREQ("site.com\xE3\x80\x80othersite.org", [@"site.com\xE3\x80\x80othersite.org" _wk_decodeHostName]);
}

TEST(URLExtras, URLExtras_PercentEncodedIDN)
{
    // Percent-encoded IDN hostnames should be decoded before UIDNA processing.
    // m%C3%BCnchen.de should decode to münchen.de, then encode to xn--mnchen-3ya.de.
    EXPECT_STREQ("xn--mnchen-3ya.de", [WTF::encodeHostName(@"m%C3%BCnchen.de") UTF8String]);
    EXPECT_STREQ("http://xn--mnchen-3ya.de/", originalDataAsString(WTF::URLWithUserTypedString(@"http://m%C3%BCnchen.de/", nil)));
}

TEST(URLExtras, URLExtras_InvalidACELabel)
{
    // xn--8i7caa Punycode-decodes to U+FF57 U+FF57 U+FF57 (FULLWIDTH LATIN SMALL LETTER W),
    // which has UTS#46 "mapped" status — so the post-decode label fails validation. ASCII
    // inputs are nevertheless accepted as-is.

    EXPECT_STREQ("http://xn--8i7caa.example/", originalDataAsString(WTF::URLWithUserTypedString(@"http://xn--8i7caa.example/", nil)));
    EXPECT_STREQ("http://xn--8i7caa.example/", userVisibleString(WTF::URLWithUserTypedString(@"http://xn--8i7caa.example/", nil)));

    EXPECT_STREQ("http://xn--8i7caa.example/", originalDataAsString(literalURL("http://xn--8i7caa.example/")));
    EXPECT_STREQ("http://xn--8i7caa.example/", userVisibleString(literalURL("http://xn--8i7caa.example/")));

    EXPECT_STREQ("xn--8i7caa.example", [WTF::encodeHostName(@"xn--8i7caa.example") UTF8String]);
    EXPECT_NULL([@"xn--8i7caa.example" _wk_decodeHostName]);
}

TEST(URLExtras, URLExtras_IPv6)
{
    // IPv6 hosts pass through unchanged.
    EXPECT_STREQ("http://[::1]/", originalDataAsString(WTF::URLWithUserTypedString(@"http://[::1]/", nil)));
    EXPECT_STREQ("http://[::1]:8080/", originalDataAsString(WTF::URLWithUserTypedString(@"http://[::1]:8080/", nil)));

    // IPv6 hosts in URLs containing '%' must skip IDN processing rather than be
    // mistaken for a hostname starting with '['.
    EXPECT_STREQ("http://[::1]/path%20x", originalDataAsString(WTF::URLWithUserTypedString(@"http://[::1]/path%20x", nil)));
    EXPECT_STREQ("http://[::1]:8080/?q=%20", originalDataAsString(WTF::URLWithUserTypedString(@"http://[::1]:8080/?q=%20", nil)));
    EXPECT_STREQ("http://user@[::1]/path%20x", originalDataAsString(WTF::URLWithUserTypedString(@"http://user@[::1]/path%20x", nil)));

    // Same for mailto: URLs whose address is an IPv6 literal.
    EXPECT_STREQ("mailto:user@[::1]?subject=hi%20there", originalDataAsString(WTF::URLWithUserTypedString(@"mailto:user@[::1]?subject=hi%20there", nil)));
}

TEST(URLExtras, URLExtras_File)
{
    EXPECT_STREQ("file:///%E2%98%83", [[WTF::URLWithUserTypedString(@"file:///☃", nil) absoluteString] UTF8String]);
}

TEST(URLExtras, URLExtras_UserInfoColon)
{
    // A ":" in the userinfo must not be mistaken for the port separator: the host after
    // the "@" (not the username before the ":") is what gets IDN-encoded.
    EXPECT_STREQ("http://user:pass@xn--mnchen-3ya.de/", originalDataAsString(WTF::URLWithUserTypedString(@"http://user:pass@münchen.de/", nil)));

    // The real host's port is still handled, and only the host is encoded.
    EXPECT_STREQ("http://user:pass@xn--mnchen-3ya.de:8080/", originalDataAsString(WTF::URLWithUserTypedString(@"http://user:pass@münchen.de:8080/", nil)));

    // The '%' defeats the ASCII fast path so this exercises the host-parsing code.
    EXPECT_STREQ("http://user:pass@[::1]:8080/path%20x", originalDataAsString(WTF::URLWithUserTypedString(@"http://user:pass@[::1]:8080/path%20x", nil)));
}

TEST(URLExtras, URLExtras_ParsingError)
{
    // Expect IDN failure.
    NSURL *url = WTF::URLWithUserTypedString(@"http://.com", nil);
    EXPECT_TRUE(url == nil);

    RetainPtr encodedHostName = WTF::encodeHostName(@"http://.com");
    EXPECT_TRUE(encodedHostName.get() == nil);

    WTF::URL url2 { utf16String(u"http://\u2267\u222E\uFE63\u0661\u06F1").impl() };
    EXPECT_NULL([url2.createNSURL() absoluteString]);

    std::array<char16_t, 2> utf16 { 0xC2, 0xB6 };
    WTF::URL url3 { String(utf16).releaseImpl() };
    EXPECT_FALSE(is8Bit(url3.string()));
    EXPECT_FALSE(url3.isValid());
    EXPECT_NULL([url3.createNSURL() absoluteString]);
    
    std::array<Latin1Character, 2> latin1 { 0xC2, 0xB6 };
    WTF::URL url4 { String(latin1).releaseImpl() };
    EXPECT_FALSE(url4.isValid());
    EXPECT_TRUE(is8Bit(url4.string()));
    EXPECT_NULL([url4.createNSURL() absoluteString]);

    std::array<char, 100> buffer = { };
    WTF::URL url5 { "file:///A%C3%A7%C3%A3o.html"_s };
    CFURLGetFileSystemRepresentation(url5.createCFURL().get(), false, byteCast<UInt8>(buffer.data()), buffer.size());
    EXPECT_STREQ(buffer.data(), "/Ação.html");
}

TEST(URLExtras, URLExtras_Nil)
{
    NSURL *url1 = WTF::URLWithUserTypedString(nil);
    EXPECT_TRUE(url1 == nil);

    NSURL *url2 = WTF::URLWithUserTypedStringDeprecated(nil);
    EXPECT_TRUE(url2 == nil);
}

TEST(URLExtras, CreateNSArray)
{
    Vector<URL> urls { URL { "https://webkit.org/"_s } };
    auto array = createNSArray(urls);
    EXPECT_TRUE([array.get()[0] isKindOfClass:NSURL.class]);
}

TEST(URLExtras, URLByRemovingUserInfo)
{
    URL url("https://apple.com%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40%40@foo.github.io/upload/test.zip"_s);
    RetainPtr cfUrl = WTF::URLByRemovingUserInfo(url.createNSURL().get());
    URL url2(cfUrl.get());
    EXPECT_EQ("https://foo.github.io/upload/test.zip"_s, url2.string());
}

// isUserVisibleURL() is a fast-path guard that must return YES only when
// userVisibleString() is guaranteed to leave the URL unchanged.
TEST(URLExtras, IsUserVisibleURL)
{
    EXPECT_TRUE(WTF::isUserVisibleURL(@"http://webkit.org/path"));

    EXPECT_STRNE("http://example.com/%E2%82%AC", userVisibleString(literalURL("http://example.com/%E2%82%AC")));
    EXPECT_FALSE(WTF::isUserVisibleURL(@"http://example.com/%E2%82%AC"));

    EXPECT_FALSE(WTF::isUserVisibleURL(@"http://xn--nxasmq6b.com/"));
}

} // namespace TestWebKitAPI

