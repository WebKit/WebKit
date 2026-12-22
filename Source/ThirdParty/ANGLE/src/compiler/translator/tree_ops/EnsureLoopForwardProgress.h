//
// Copyright 2025 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EnsureLoopForwardProgress is an AST traverser that ensures that loops are finite, by breaking
// out of the loops that it can't prove finite when a counter of the function reaches a limit.
//

#ifndef COMPILER_TRANSLATOR_TREEOPS_ENSURELOOPFORWARDPROGRESS_H_
#define COMPILER_TRANSLATOR_TREEOPS_ENSURELOOPFORWARDPROGRESS_H_

#include "common/angleutils.h"
#include "common/debug.h"

namespace sh
{
class TCompiler;
class TIntermNode;

[[nodiscard]] bool EnsureLoopForwardProgress(TCompiler *compiler, TIntermNode *root);
}  // namespace sh

#endif  // COMPILER_TRANSLATOR_TREEOPS_ENSURELOOPFORWARDPROGRESS_H_
