/*
 * Copyright (C) 2014 Igalia S.L.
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

#include "config.h"

#include <WebCore/UserAgent.h>
#include <wtf/URL.h>

using WebCore::UserAgentType;

namespace TestWebKitAPI {

static void assertUserAgentForURLHasChromeBrowserQuirk(const char* url, UserAgentType type = UserAgentType::Default)
{
    String uaString = WebCore::standardUserAgentForURL(URL(String::fromLatin1(url).releaseImpl()), type);

    EXPECT_TRUE(uaString.contains("Chrome"_s));
    EXPECT_TRUE(uaString.contains("Safari"_s));
    EXPECT_FALSE(uaString.contains("Chromium"_s));
    EXPECT_FALSE(uaString.contains("Firefox"_s));
    EXPECT_FALSE(uaString.contains("Version"_s));
}

static void assertUserAgentForURLHasFirefoxBrowserQuirk(const char* url, UserAgentType type = UserAgentType::Default)
{
    String uaString = WebCore::standardUserAgentForURL(URL(String::fromLatin1(url).releaseImpl()), type);

    EXPECT_FALSE(uaString.contains("Chrome"_s));
    EXPECT_FALSE(uaString.contains("Safari"_s));
    EXPECT_FALSE(uaString.contains("Chromium"_s));
    EXPECT_TRUE(uaString.contains("Firefox"_s));
    EXPECT_FALSE(uaString.contains("Version"_s));
}

static void assertUserAgentForURLHasMacPlatformQuirk(const char* url, UserAgentType type = UserAgentType::Default)
{
    String uaString = WebCore::standardUserAgentForURL(URL(String::fromLatin1(url).releaseImpl()), type);

    EXPECT_TRUE(uaString.contains("Macintosh"_s));
    EXPECT_TRUE(uaString.contains("Mac OS X"_s));
    EXPECT_FALSE(uaString.contains("Linux"_s));
    EXPECT_FALSE(uaString.contains("Android"_s));
    EXPECT_FALSE(uaString.contains("Chrome"_s));
    EXPECT_FALSE(uaString.contains("FreeBSD"_s));
}

#if ENABLE(WEBXR) && PLATFORM(WPE)
static void assertUserAgentForURLHasAndroidQuirk(const char* url, UserAgentType type = UserAgentType::Default)
{
    String uaString = WebCore::standardUserAgentForURL(URL(String::fromLatin1(url).releaseImpl()), type);

    EXPECT_FALSE(uaString.contains("Macintosh"_s));
    EXPECT_FALSE(uaString.contains("Mac OS X"_s));
    EXPECT_TRUE(uaString.contains("Linux"_s));
    EXPECT_TRUE(uaString.contains("Android"_s));
    EXPECT_FALSE(uaString.contains("Chrome"_s));
    EXPECT_FALSE(uaString.contains("FreeBSD"_s));
}
#endif

// Some Google domains require an unbranded user agent, which is a little
// awkward to test for. We want to check that standardUserAgentForURL is
// non-null to ensure *any* quirk URL is returned, so that application branding
// does not get used. (standardUserAgentForURL returns a null string to indicate
// that the standard user agent should be used.)
static void assertUserAgentForURLHasEmptyQuirk(const char* url, UserAgentType type = UserAgentType::Default)
{
    String uaString = WebCore::standardUserAgentForURL(URL(String::fromLatin1(url).releaseImpl()), type);
    EXPECT_FALSE(uaString.isNull());
}

static void assertUserAgentForURLHasNoQuirk(const char* url, UserAgentType type = UserAgentType::Default)
{
    // A site with no quirks should return a null String.
    String uaString = WebCore::standardUserAgentForURL(URL(String::fromLatin1(url).releaseImpl()), type);
    EXPECT_TRUE(uaString.isNull());
}

TEST(UserAgentTest, Quirks)
{
    assertUserAgentForURLHasNoQuirk("http://www.webkit.org/");

    // We used to have a Chrome quirk for YouTube, added in: https://bugs.webkit.org/show_bug.cgi?id=253877
    // Removed in: https://bugs.webkit.org/show_bug.cgi?id=289194
    assertUserAgentForURLHasNoQuirk("http://youtube.com/");

    assertUserAgentForURLHasChromeBrowserQuirk("http://typekit.com/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://typekit.net/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://auth.mayohr.com/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://bankofamerica.com/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://soundcloud.com/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://www.apple.com/");

    assertUserAgentForURLHasChromeBrowserQuirk("http://www.primevideo.com/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://unagi.amazon.de/");

    assertUserAgentForURLHasChromeBrowserQuirk("http://play.xbox.com/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://chat.xboxlive.com/");

    assertUserAgentForURLHasChromeBrowserQuirk("http://luna.amazon.com/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://luna.amazon.es/");
    assertUserAgentForURLHasChromeBrowserQuirk("http://luna.amazon.fr/");

    assertUserAgentForURLHasChromeBrowserQuirk("http://tv.orange.fr/");

    assertUserAgentForURLHasChromeBrowserQuirk("http://www.rts.ch/");

    assertUserAgentForURLHasFirefoxBrowserQuirk("http://bugzilla.redhat.com/");
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://www.bilibili.com/");
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://claude.ai/");
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://www.claude.ai/");

#if ENABLE(THUNDER)
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://www.netflix.com/");
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://www.disneyplus.com/");
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://www.hbomax.com/");
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://auth.hbomax.com/");
    assertUserAgentForURLHasFirefoxBrowserQuirk("http://play.hbomax.com/");
#endif

    assertUserAgentForURLHasFirefoxBrowserQuirk("http://play.geforcenow.com/");

#if ENABLE(WEBXR) && PLATFORM(WPE)
    assertUserAgentForURLHasAndroidQuirk("https://www.ikea.com/");
#endif

    assertUserAgentForURLHasMacPlatformQuirk("http://www.yahoo.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://finance.yahoo.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://intl.taobao.com/");
    assertUserAgentForURLHasNoQuirk("http://www.yahoo.com/", UserAgentType::Mobile);
    assertUserAgentForURLHasNoQuirk("http://finance.yahoo.com/", UserAgentType::Mobile);
    assertUserAgentForURLHasNoQuirk("http://intl.taobao.com/", UserAgentType::Mobile);
    assertUserAgentForURLHasMacPlatformQuirk("http://www.whatsapp.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://web.whatsapp.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://www.chase.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://paypal.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://outlook.office.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://outlook.office365.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://mail.ntu.edu.tw/");
    assertUserAgentForURLHasMacPlatformQuirk("http://exchange.tu-berlin.de/");
    assertUserAgentForURLHasMacPlatformQuirk("http://www.sspa.juntadeandalucia.es/");
    assertUserAgentForURLHasMacPlatformQuirk("http://foobar.atlassian.net/");
    assertUserAgentForURLHasMacPlatformQuirk("http://totale.rosettastone.com/");
    assertUserAgentForURLHasMacPlatformQuirk("http://duckduckgo.com/");

    assertUserAgentForURLHasEmptyQuirk("http://accounts.google.com/");
    assertUserAgentForURLHasEmptyQuirk("http://docs.google.com/");
    assertUserAgentForURLHasEmptyQuirk("http://drive.google.com/");
}

} // namespace TestWebKitAPI
