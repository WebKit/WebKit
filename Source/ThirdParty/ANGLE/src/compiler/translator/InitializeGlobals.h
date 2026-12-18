//
// Copyright 2002 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#ifndef COMPILER_TRANSLATOR_INITIALIZEGLOBALS_H_
#define COMPILER_TRANSLATOR_INITIALIZEGLOBALS_H_

#include <stddef.h>

bool InitializePoolIndex();
void FreePoolIndex();

namespace sh
{
// Ref-counted, mutex-guarded entry points used by the ANGLE_IR Rust FFI workaround
// (ir/src/pool_alloc.cpp) when crossing C++ <-> Rust lands in a separate static copy of
// :translator. `callerId` identifies the initiating copy's TranslatorInitState so same-copy calls
// no-op without re-locking.
bool InitializeGlobalPoolIndex(size_t callerId);
void FreeGlobalPoolIndex(size_t callerId);
}  // namespace sh

#endif  // COMPILER_TRANSLATOR_INITIALIZEGLOBALS_H_
