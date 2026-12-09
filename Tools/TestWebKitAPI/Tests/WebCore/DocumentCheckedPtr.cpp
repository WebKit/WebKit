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

#include "config.h"

#include <WebCore/DocumentInlines.h>
#include <WebCore/GCPersistent.h>
#include <WebCore/IDBBindingUtilities.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/NodeInlines.h>
#include <WebCore/ProcessWarming.h>
#include <WebCore/ScriptExecutionContext.h>
#include <WebCore/Settings.h>
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/Scope.h>

namespace TestWebKitAPI {

using namespace WebCore;

TEST(DocumentCheckedPtr, DocumentIsNoOpAndEmptyContextCounts)
{
    ProcessWarming::initializeNames();

    auto settings = Settings::create(nullptr);
    Document& document = Document::create(settings.get(), aboutBlankURL());
    GCPersistent<Document> documentRoot { &document };
    ScriptExecutionContext& context = document;

    EXPECT_EQ(document.checkedPtrCount(), 1u);
    EXPECT_EQ(document.checkedPtrCountWithoutThreadCheck(), 1u);
    EXPECT_EQ(context.checkedPtrCount(), 1u);
    EXPECT_EQ(context.checkedPtrCountWithoutThreadCheck(), 1u);

    {
        CheckedPtr<ScriptExecutionContext> contextPtr = &context;
        CheckedRef<ScriptExecutionContext> contextRef = context;
        EXPECT_EQ(contextPtr.get(), &context);
        EXPECT_EQ(contextRef.ptr(), &context);
        EXPECT_EQ(context.checkedPtrCount(), 1u);
        EXPECT_EQ(context.checkedPtrCountWithoutThreadCheck(), 1u);
        EXPECT_EQ(document.checkedPtrCount(), 1u);
    }

    EXPECT_EQ(context.checkedPtrCount(), 1u);
    EXPECT_EQ(document.checkedPtrCount(), 1u);

    bool ranEmptyContextChecks = false;
    callOnIDBSerializationThreadAndWait([&](JSC::JSGlobalObject& globalObject) {
        auto* domGlobal = static_cast<JSDOMGlobalObject*>(&globalObject);
        auto* emptyContext = domGlobal->scriptExecutionContext();
        ASSERT_NE(emptyContext, nullptr);
        EXPECT_TRUE(emptyContext->isEmptyScriptExecutionContext());

        auto initialCount = emptyContext->checkedPtrCount();
        {
            CheckedPtr<ScriptExecutionContext> contextPtr = emptyContext;
            EXPECT_EQ(emptyContext->checkedPtrCount(), initialCount + 1);
            CheckedRef<ScriptExecutionContext> contextRef = *emptyContext;
            EXPECT_EQ(emptyContext->checkedPtrCount(), initialCount + 2);
        }
        EXPECT_EQ(emptyContext->checkedPtrCount(), initialCount);
        ranEmptyContextChecks = true;
    });
    EXPECT_TRUE(ranEmptyContextChecks);
}

} // namespace TestWebKitAPI
