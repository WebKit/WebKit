/*
 * Copyright (C) 2010-2021 Apple Inc. All rights reserved.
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
#import "WebInspectorUI.h"

#import "WKInspectorViewController.h"

#if PLATFORM(MAC)

namespace WebKit {
using namespace WebCore;

bool WebInspectorUI::canSave(InspectorFrontendClient::SaveMode saveMode)
{
    switch (saveMode) {
    case InspectorFrontendClient::SaveMode::SingleFile:
    case InspectorFrontendClient::SaveMode::FileVariants:
    case InspectorFrontendClient::SaveMode::MultipleFiles:
        return true;
    }

    ASSERT_NOT_REACHED();
    return false;
}

bool WebInspectorUI::canLoad()
{
    return true;
}

bool WebInspectorUI::canPickColorFromScreen()
{
    return true;
}

RefPtr<StringImpl> WebInspectorUI::localizedStringsURL() const
{
    return StringImpl::create([WKInspectorViewController URLForInspectorResource:@"localizedStrings.js"].absoluteString);
}

void WebInspectorUI::didEstablishConnection()
{
}

} // namespace WebKit

#endif // PLATFORM(MAC)
