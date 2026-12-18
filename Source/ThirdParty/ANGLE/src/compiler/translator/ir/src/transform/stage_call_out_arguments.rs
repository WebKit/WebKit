// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// GLSL `out` and `inout` parameters have copy-in copy-out semantics: the callee works on its own
// copy of the argument, which is copied back to the caller's l-value when the callee returns.  In
// the IR, an `out`/`inout` operand of `OpCode::Call` can be a pointer to any l-value: a global, a
// built-in, a struct field, an array element, a vector component, or the same variable passed to
// two parameters.
//
// Output languages that pass `out` and `inout` parameters by pointer or reference (for example,
// WGSL's `ptr<function, T>`) let the callee read and write the caller's storage in place, and may
// restrict pointer arguments to whole function-local variables (e.g., WGSL without
// `unrestricted_pointer_parameters` disallows pointers to composite sub-objects such as local
// struct fields or array elements) and forbid pointer aliasing (two pointer arguments sharing a
// root variable when either is written, or a pointer aliasing a global accessed by the callee; in
// WGSL, section 11.4.1).  Enforcing these constraints also preserves GLSL's copy-in copy-out
// semantics, because nothing else can reach the variable while the callee runs.  This pass makes
// every `out`/`inout`
// operand of a call satisfy `util::is_whole_unaliased_local_out_arg`.  Each operand that does not
// is replaced with a new local temporary:
//
//     t = p              // `inout` only
//     f(t)
//     p = t
//
// Operands that already satisfy `util::is_whole_unaliased_local_out_arg` are left alone.
//
// After this pass, the validator enforces `util::is_whole_unaliased_local_out_arg` on every
// `out`/`inout` operand of `OpCode::Call`.

use crate::ir::*;
use crate::*;

pub fn run(ir: &mut IR) {
    traverser::transformer::for_each_instruction(
        &mut ir.meta,
        &mut ir.function_entries,
        &stage_call_out_arguments,
    );
    ir.meta.get_validator_options_mut().call_out_args_are_unaliased_locals = true;
}

fn stage_call_out_arguments(
    ir_meta: &mut IRMeta,
    instruction: &BlockInstruction,
) -> traverser::Transforms {
    let (opcode, result) = instruction.get_op_and_result(ir_meta);
    let &OpCode::Call(function_id, ref args) = opcode else {
        return traverser::Transforms::new();
    };
    let params = &ir_meta.get_function(function_id).params;
    if !params.iter().enumerate().any(|(i, param)| {
        param.direction != FunctionParamDirection::Input
            && !util::is_whole_unaliased_local_out_arg(ir_meta, params, args, i)
    }) {
        return traverser::Transforms::new();
    }
    let args = args.clone();

    // For every operand, the direction of the parameter and the type of the temporary if the
    // operand needs to be staged.  The temporary takes the parameter's type.
    let staging: Vec<(FunctionParamDirection, Option<TypeId>)> = params
        .iter()
        .enumerate()
        .map(|(i, param)| {
            let needs_temp = param.direction != FunctionParamDirection::Input
                && !util::is_whole_unaliased_local_out_arg(ir_meta, params, &args, i);
            (param.direction, needs_temp.then(|| ir_meta.get_variable(param.variable_id).type_id))
        })
        .collect();

    let mut builder = instruction::Builder::<traverser::Transforms>::new();
    let mut new_args = Vec::with_capacity(args.len());
    let mut copy_outs = Vec::new();
    for (&arg, (direction, temp_type)) in args.iter().zip(staging) {
        let Some(temp_type) = temp_type else {
            new_args.push(arg);
            continue;
        };
        let is_inout = direction == FunctionParamDirection::InputOutput;
        let name: &'static IrStr = if is_inout { b"inout_arg" } else { b"out_arg" };
        let (temp_id, temp_ptr) = ir_meta.declare_private_variable(
            Name::new_temp(name),
            temp_type,
            arg.precision,
            None,
            VariableScope::Local,
        );
        builder.declare(temp_id);
        if is_inout {
            let value = builder.load(ir_meta, arg);
            builder.store(ir_meta, temp_ptr, value);
        }
        new_args.push(temp_ptr);
        copy_outs.push((arg, temp_ptr));
    }

    match result {
        Some(result) => {
            let call_result = builder.call(ir_meta, function_id, new_args);
            builder.alias_result(ir_meta, result, call_result);
        }
        None => builder.call_void(ir_meta, function_id, new_args),
    }

    for (arg, temp_ptr) in copy_outs {
        let value = builder.load(ir_meta, temp_ptr);
        builder.store(ir_meta, arg, value);
    }
    builder.finish()
}
