// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Move global variable initializers containing non-finite float constants (infinity or NaN) into
// stores at the beginning of `main()`.  Backends such as WGSL and MSL require module-scope
// initializers to be finite constant expressions.

use crate::ir::*;
use crate::*;

pub fn run(ir: &mut IR) {
    let mut init_block = Block::new();
    let mut builder = instruction::Builder::<&mut Block>::new(&mut init_block);
    for var_id in ir.meta.all_global_variables().clone() {
        let variable = ir.meta.get_variable(var_id);
        let Some(initializer) = variable.initializer else { continue };
        if !constant_has_non_finite_float(&ir.meta, initializer) {
            continue;
        }
        let value = TypedId::from_constant_id(
            initializer,
            ir.meta.get_constant(initializer).type_id,
            variable.precision,
        );
        let pointer = TypedId::from_variable_id(&ir.meta, var_id);
        ir.meta.get_variable_mut(var_id).initializer = None;
        builder.store(&mut ir.meta, pointer, value);
    }
    if !init_block.instructions.is_empty() {
        ir.prepend_to_main(init_block);
    }
}

fn constant_has_non_finite_float(ir_meta: &IRMeta, constant_id: ConstantId) -> bool {
    match &ir_meta.get_constant(constant_id).value {
        ConstantValue::Float(f) => !f.is_finite(),
        ConstantValue::Composite(elements) => {
            elements.iter().any(|&element| constant_has_non_finite_float(ir_meta, element))
        }
        _ => false,
    }
}
