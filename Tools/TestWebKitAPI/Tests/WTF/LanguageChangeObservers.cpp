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
#include <wtf/Language.h>

namespace TestWebKitAPI {

static unsigned firstObserverCalls;
static unsigned secondObserverCalls;
static bool firstObserverRegistered;
static bool secondObserverRegistered;

// Each observer removes the other, as a LocalDOMWindow's observer can destroy another LocalDOMWindow (through
// a garbage collection). Whichever runs first must not deadlock, and the other must then not be called.
static void firstObserver(void*)
{
    ++firstObserverCalls;
    if (secondObserverRegistered) {
        WTF::removeLanguageChangeObserver(&secondObserverCalls);
        secondObserverRegistered = false;
    }
}

static void secondObserver(void*)
{
    ++secondObserverCalls;
    if (firstObserverRegistered) {
        WTF::removeLanguageChangeObserver(&firstObserverCalls);
        firstObserverRegistered = false;
    }
}

TEST(WTF_Language, ObserverRemovesAnotherObserver)
{
    firstObserverCalls = 0;
    secondObserverCalls = 0;
    WTF::addLanguageChangeObserver(&firstObserverCalls, firstObserver);
    firstObserverRegistered = true;
    WTF::addLanguageChangeObserver(&secondObserverCalls, secondObserver);
    secondObserverRegistered = true;

    WTF::languageDidChange();

    EXPECT_EQ(firstObserverCalls + secondObserverCalls, 1u);
    EXPECT_NE(firstObserverRegistered, secondObserverRegistered);

    if (firstObserverRegistered)
        WTF::removeLanguageChangeObserver(&firstObserverCalls);
    if (secondObserverRegistered)
        WTF::removeLanguageChangeObserver(&secondObserverCalls);
    firstObserverRegistered = false;
    secondObserverRegistered = false;
}

} // namespace TestWebKitAPI
