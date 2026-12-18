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

#import <Foundation/Foundation.h>

// FIXME: Everything in this file can be moved to Swift once OS 26.2 is no longer supported.

#if __has_include(<UIKitMacHelper/UINSApplication_Private.h>)
#import <UIKitMacHelper/UINSApplication_Private.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

void TestWebKitAPIEnableAllSDKAlignedBehaviors(void);

void TestWebKitAPIIsolatePasteboards(void);

void TestWebKitAPIEnableTextCheckerTestingMode(void);

void TestWebKitAPICloseHostWindows(void);

void TestWebKitAPIInitializeTestsController(void);

BOOL TestWebKitAPIRunTests(int argc, char * _Nullable * _Nonnull argv, bool * _Nonnull didRunAnyTest);

const void * _Nonnull swt_abiv0_getEntryPoint(void); // Defined in Swift Testing

#if !__has_include(<UIKitMacHelper/UINSApplication_Private.h>)
void UINSApplicationInstantiate(void);
#endif

#ifdef __cplusplus
}
#endif
