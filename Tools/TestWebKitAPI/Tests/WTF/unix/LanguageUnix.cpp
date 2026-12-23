/*
 * Copyright (C) 2026 Igalia S.L.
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
#include <wtf/Language.h>

#include "Helpers/Test.h"
#include <locale.h>
#include <string>

namespace TestWebKitAPI {

class WTF_LanguageUnix : public ::testing::Test {
protected:
    void SetUp() final
    {
        m_savedLocale = setlocale(LC_CTYPE, nullptr);
    }

    void TearDown() final
    {
        setlocale(LC_CTYPE, m_savedLocale.c_str());
        WTF::languageDidChange();
    }

private:
    std::string m_savedLocale;
};

TEST_F(WTF_LanguageUnix, CAndPOSIXLocalesAreEnglish)
{
    for (const char* locale : { "C", "POSIX", "C.UTF-8" }) {
        SCOPED_TRACE(locale);
        ASSERT_NE(setlocale(LC_CTYPE, locale), nullptr);
        WTF::languageDidChange();
        EXPECT_TRUE(equal(defaultLanguage().get(), "en-US"_s));
    }
}

} // namespace TestWebKitAPI
