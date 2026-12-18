// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Some backends (such as HLSL and WGSL) do not allow non-empty switch cases to fall through. This
// pass removes fall-through from switch statements by appending a duplicate of the next case to
// every case that falls through. For example:
//
//     switch (x)                     switch (x)
//     {                              {
//         case 0:                        case 0:
//             a();                           a();
//         case 1:          ==>               b();
//             b();                           break;
//             break;                     case 1:
//     }                                      b();
//                                            break;
//                                    }
//
// Empty cases are left alone; code generators handle them natively (e.g. `case 0: case 1:` in HLSL
// or `case 0, 1: {...}` in WGSL).
//
// Variables declared directly in a case are declared in the block containing the switch by the
// builder, so they are shared by the duplicates.  Registers and variables of nested blocks are
// duplicated.
use crate::ir::*;
use crate::*;
use std::collections::HashMap;

pub fn run(ir: &mut IR) {
    traverser::transformer::for_each_function(
        &mut ir.meta,
        &mut ir.function_entries,
        &|ir_meta, _, entry| {
            traverser::transformer::for_each_block(
                ir_meta,
                entry,
                &|ir_meta, block| {
                    // Non-switch blocks have no case blocks.  Nested switches, including the ones
                    // in the duplicated blocks, are visited after this.
                    remove_fall_through(ir_meta, &mut block.case_blocks);
                    block
                },
                &|_, block| block,
            )
        },
    );
}

fn is_empty_case(block: &Block) -> bool {
    block.instructions.len() == 1
        && block.merge_block.is_none()
        && matches!(block.get_terminating_op(), OpCode::Passthrough)
}

fn remove_fall_through(ir_meta: &mut IRMeta, case_blocks: &mut [Block]) {
    // Go over the cases backwards, so the case being duplicated no longer falls through itself.
    for index in (0..case_blocks.len()).rev() {
        let (case_block, next_case_blocks) = case_blocks[index..].split_first_mut().unwrap();
        if is_empty_case(case_block) {
            continue;
        }
        let last_block = case_block.get_merge_chain_last_block_mut();
        if !matches!(last_block.get_terminating_op(), OpCode::Passthrough) {
            continue;
        }

        // Empty cases fall through as well, so skip over them.  The last case never falls
        // through, so a non-empty case is always found.
        let next_case_block = next_case_blocks.iter().find(|block| !is_empty_case(block)).unwrap();
        let duplicate = util::duplicate_block(ir_meta, &mut HashMap::new(), next_case_block);

        last_block.unterminate();
        last_block.append_block(duplicate);
    }
}
