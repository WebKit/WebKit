// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Initialize a private replacement for gl_DepthRange from the driver uniforms.
// Run after reflection is collected so it retains the original built-in uniform.

use crate::ir::*;
use crate::transform::add_driver_uniforms::DriverUniforms;
use crate::*;

pub fn run(ir: &mut IR, driver_uniforms: &DriverUniforms) {
    let Some(variable_id) = ir.meta.get_built_in_variable(BuiltIn::DepthRange) else {
        return;
    };

    // Replace the built-in with a private global, preserving the variable and type IDs used
    // by existing instructions.
    let variable = ir.meta.get_variable_mut(variable_id);
    variable.name = Name::new_exact(b"DepthRange");
    variable.built_in = None;

    let variable = TypedId::from_variable_id(&ir.meta, variable_id);
    let type_id = ir.meta.get_pointee_type(variable.type_id);
    // Use a generated name to avoid declaring a struct with a built-in name.  The struct type is
    // modified to keep its type ID unchanged.
    let Type::Struct(name, _, _) = ir.meta.get_type_mut(type_id) else {
        unreachable!();
    };
    *name = Name::new_exact(b"DepthRangeParameters");

    let mut preamble = Block::new();
    let mut builder = instruction::Builder::<&mut Block>::new(&mut preamble);

    // Existing reads keep the same IDs and instructions, but now refer to the private
    // replacement.  Conceptually, reads change from:
    //
    //     field  = AccessStructField gl_DepthRange index
    //     result = Load field
    //
    // To:
    //
    //     field  = AccessStructField replacement index
    //     result = Load field
    //
    // Initialize the replacement at the start of main.  The driver uniform contains
    // (near, far); derive diff as far - near:
    //
    //     near_far = <driver uniform>
    //     near     = ExtractVectorComponent near_far 0
    //     far      = ExtractVectorComponent near_far 1
    //     diff     = Sub far near
    //     range    = ConstructStruct (near, far, diff)
    //     Store replacement range
    let near_far = driver_uniforms.depth_range_near_far(&mut ir.meta, &mut builder);
    let near = builder.vector_component(&mut ir.meta, near_far, 0);
    let far = builder.vector_component(&mut ir.meta, near_far, 1);
    let diff = builder.sub(&mut ir.meta, far, near);
    let depth_range = builder.construct(&mut ir.meta, type_id, vec![near, far, diff], None);
    builder.store(&mut ir.meta, variable, depth_range);

    // Initialize before user code, including any global initializers moved into main.
    ir.prepend_to_main(preamble);
}
