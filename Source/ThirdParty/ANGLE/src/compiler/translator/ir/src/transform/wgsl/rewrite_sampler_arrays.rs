// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// WGSL does not support arrays of textures or samplers.  Split every global 1-D sampler array
// (multi-dimensional sampler arrays, including arrays extracted from structs, are flattened to 1-D
// beforehand by `transform::rewrite_array_of_array_of_opaque_uniforms`) into individual scalar
// sampler uniform globals named `ANGLE_array_<index>_<base_name>`:
//
// * Every constant-index `AccessArrayElement` (and every access to a 1-element array) is replaced
//   directly with the corresponding scalar element variable (clamped to `[0, count - 1]`).
// * Every dynamic-index `AccessArrayElement` on a multi-element array is tracked through its
//   `Load`, and the consuming texture instruction is replaced with an `OpCode::Switch` over the
//   index that evaluates the texture operation on the selected element variable and stores the
//   result into a zero-initialized local variable (so out-of-bounds indices evaluate to zero).

use crate::ir::*;
use crate::*;

#[derive(Copy, Clone)]
struct DynamicSamplerAccess {
    index: TypedId,
    array_var_id: VariableId,
}

#[derive(Copy, Clone)]
enum SamplerOp<'a> {
    Texture(TextureOpCode, TypedId),
    BuiltIn(BuiltInOpCode, &'a [TypedId]),
}

struct State<'a> {
    ir_meta: &'a mut IRMeta,
    // Maps each pruned global 1D sampler array variable to its split scalar element globals.
    array_elements: &'a HashMap<VariableId, Vec<TypedId>>,
    // Tracks which of the IR's registers are pointers to samplers from an array. These are
    // produced by `AccessArrayElement` instructions (and any subsequent `Alias`es of them) on
    // multi-element sampler arrays.
    dynamic_ptrs: HashMap<RegisterId, DynamicSamplerAccess>,
    // Tracks which of the IR's registers refer directly to samplers from an array. These are
    // produced by removed `Load` instructions (and any subsequent `Alias`es of them) reading from
    // `dynamic_ptrs`.
    dynamic_samplers: HashMap<RegisterId, DynamicSamplerAccess>,
}

pub fn run(ir: &mut IR) {
    let array_elements = split_sampler_arrays(&mut ir.meta);
    if array_elements.is_empty() {
        return;
    }

    replace_sampler_array_accesses(ir, &array_elements);
}

// Splits every global 1-D sampler array into individual scalar uniform globals, prunes the
// replaced array variables, and returns a map from each array variable to its element variables.
fn split_sampler_arrays(ir_meta: &mut IRMeta) -> HashMap<VariableId, Vec<TypedId>> {
    let mut array_elements: HashMap<VariableId, Vec<TypedId>> = HashMap::new();

    for var_id in ir_meta.all_global_variables().clone() {
        let var = ir_meta.get_variable(var_id);
        let pointee_type_id = ir_meta.get_pointee_type(var.type_id);
        let Type::Array(element_type_id, count) = *ir_meta.get_type(pointee_type_id) else {
            continue;
        };
        if !ir_meta.get_type(element_type_id).is_sampled_image() {
            continue;
        }

        let base_name = var.name.name;
        let base_suffix = var.name.suffix.clone();
        let precision = var.precision;
        let precise = var.precise;
        let base_decorations = var.decorations.clone();

        let mut elements = Vec::with_capacity(count as usize);
        for element_index in 0..count {
            let index = element_index.to_string();
            let suffix = if let Some(base_suffix) = &base_suffix {
                [index.as_bytes(), b"_", base_name, b"_", base_suffix].concat()
            } else {
                [index.as_bytes(), b"_", base_name].concat()
            };
            let elem_name = Name::new_exact_with_suffix(b"ANGLE_array", suffix);
            let (_, elem_typed_id) = ir_meta.declare_variable(
                elem_name,
                element_type_id,
                precision,
                precise,
                base_decorations.clone(),
                None,
                None,
                VariableScope::Global,
            );
            elements.push(elem_typed_id);
        }

        array_elements.insert(var_id, elements);
    }

    if !array_elements.is_empty() {
        ir_meta.prune_global_variables(|var_id, _| !array_elements.contains_key(&var_id));
    }

    array_elements
}

fn replace_sampler_array_accesses(ir: &mut IR, array_elements: &HashMap<VariableId, Vec<TypedId>>) {
    let mut state = State {
        ir_meta: &mut ir.meta,
        array_elements,
        dynamic_ptrs: HashMap::new(),
        dynamic_samplers: HashMap::new(),
    };
    traverser::transformer::for_each_instruction(
        &mut state,
        &mut ir.function_entries,
        &transform_instruction,
    );
}

// Rewrites instructions that access split sampler arrays:
// - Constant-index and 1-element `AccessArrayElement` instructions are aliased directly to the
//   corresponding scalar element variable.
// - Dynamic-index `AccessArrayElement` instructions on multi-element arrays, along with any
//   downstream `Alias` and `Load` instructions, are recorded in `state` and removed.
// - Consuming `OpCode::Texture` and sampler `OpCode::BuiltIn` instructions reading a tracked
//   sampler are replaced with an `OpCode::Switch` over the split element variables.
fn transform_instruction(
    state: &mut State,
    instruction: &BlockInstruction,
) -> traverser::Transforms {
    let (opcode, result) = instruction.get_op_and_result(state.ir_meta);
    match *opcode {
        OpCode::AccessArrayElement(pointer, index) => {
            if let Id::Variable(var_id) = pointer.id
                && let Some(elements) = state.array_elements.get(&var_id)
            {
                let result = result.unwrap();
                let resolved_index = match index.id {
                    Id::Register(reg) => state.ir_meta.get_aliased_id(reg),
                    _ => index,
                };
                if elements.len() == 1 || resolved_index.id.is_constant() {
                    let elem = if elements.len() == 1 {
                        elements[0]
                    } else {
                        let raw_index = match state
                            .ir_meta
                            .get_constant(resolved_index.id.get_constant())
                            .value
                        {
                            ConstantValue::Int(i) => i.max(0) as usize,
                            ConstantValue::Uint(u) => u as usize,
                            _ => panic!(
                                "Internal error: Constant sampler array index must be an integer"
                            ),
                        };
                        elements[raw_index.min(elements.len() - 1)]
                    };
                    let builder = instruction::Builder::<traverser::Transforms>::new();
                    builder.finish_with_result(state.ir_meta, result, elem)
                } else {
                    state
                        .dynamic_ptrs
                        .insert(result.id, DynamicSamplerAccess { index, array_var_id: var_id });
                    traverser::Transforms::new_single(traverser::Transform::Remove)
                }
            } else {
                traverser::Transforms::new()
            }
        }
        OpCode::Alias(aliased) => {
            if let Id::Register(reg) = aliased.id {
                if let Some(access) = state.dynamic_ptrs.get(&reg).copied() {
                    state.dynamic_ptrs.insert(result.unwrap().id, access);
                    return traverser::Transforms::new_single(traverser::Transform::Remove);
                }
                if let Some(access) = state.dynamic_samplers.get(&reg).copied() {
                    state.dynamic_samplers.insert(result.unwrap().id, access);
                    return traverser::Transforms::new_single(traverser::Transform::Remove);
                }
            }
            traverser::Transforms::new()
        }
        OpCode::Load(pointer) => {
            if let Id::Register(reg) = pointer.id
                && let Some(access) = state.dynamic_ptrs.get(&reg).copied()
            {
                state.dynamic_samplers.insert(result.unwrap().id, access);
                traverser::Transforms::new_single(traverser::Transform::Remove)
            } else {
                traverser::Transforms::new()
            }
        }
        OpCode::Texture(texture_op, sampler, coord) => {
            if let Id::Register(reg) = sampler.id
                && let Some(access) = state.dynamic_samplers.get(&reg).copied()
            {
                emit_sampler_switch(
                    state.ir_meta,
                    result.unwrap(),
                    access.index,
                    &state.array_elements[&access.array_var_id],
                    SamplerOp::Texture(texture_op, coord),
                )
            } else {
                traverser::Transforms::new()
            }
        }
        OpCode::BuiltIn(
            op @ (BuiltInOpCode::TextureSize
            | BuiltInOpCode::TextureQueryLod
            | BuiltInOpCode::TexelFetch
            | BuiltInOpCode::TexelFetchOffset),
            ref args,
        ) => {
            if let Some(&sampler) = args.first()
                && let Id::Register(reg) = sampler.id
                && let Some(access) = state.dynamic_samplers.get(&reg).copied()
            {
                let rest_args = args[1..].to_vec();
                emit_sampler_switch(
                    state.ir_meta,
                    result.unwrap(),
                    access.index,
                    &state.array_elements[&access.array_var_id],
                    SamplerOp::BuiltIn(op, &rest_args),
                )
            } else {
                traverser::Transforms::new()
            }
        }
        _ => traverser::Transforms::new(),
    }
}

fn emit_sampler_switch(
    ir_meta: &mut IRMeta,
    result: TypedRegisterId,
    index: TypedId,
    elements: &[TypedId],
    sampler_op: SamplerOp<'_>,
) -> traverser::Transforms {
    let null_init = ir_meta.get_constant_null(result.type_id);
    let (res_var_id, res_var) = ir_meta.declare_private_variable(
        Name::new_temp(b"tex"),
        result.type_id,
        result.precision,
        Some(null_init),
        VariableScope::Local,
    );

    let mut builder = instruction::Builder::<traverser::Transforms>::new();
    builder.declare(res_var_id);

    let is_signed = index.type_id == TYPE_ID_INT;
    debug_assert!(is_signed || index.type_id == TYPE_ID_UINT);
    let cases: Vec<_> = elements
        .iter()
        .enumerate()
        .map(|(i, &elem_ptr)| {
            let case_const = if is_signed {
                ir_meta.get_constant_int(i as i32)
            } else {
                ir_meta.get_constant_uint(i as u32)
            };
            (
                Some(case_const),
                move |case_builder: &mut instruction::Builder<&mut Block>, ir_meta: &mut IRMeta| {
                    let elem_sampler = case_builder.load(ir_meta, elem_ptr);
                    let sample_result = match sampler_op {
                        SamplerOp::Texture(texture_op, coord) => {
                            case_builder.built_in_texture(ir_meta, texture_op, elem_sampler, coord)
                        }
                        SamplerOp::BuiltIn(built_in_op, rest_args) => {
                            let mut args = Vec::with_capacity(1 + rest_args.len());
                            args.push(elem_sampler);
                            args.extend_from_slice(rest_args);
                            case_builder.built_in(ir_meta, built_in_op, args)
                        }
                    };
                    case_builder.store(ir_meta, res_var, sample_result);
                    case_builder.branch_break();
                },
            )
        })
        .collect();
    builder.switch(ir_meta, index, cases);

    let loaded_result = builder.load(ir_meta, res_var);
    builder.finish_with_result(ir_meta, result, loaded_result)
}
