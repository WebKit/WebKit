// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// WGSL only allows scalars and vectors as entry point inputs and outputs.  Replace every other
// user-defined shader input and output (a matrix, array or struct) with one interface variable
// per scalar or vector it is made of:
//
// * The original variable becomes a private global, so no instruction that uses it changes.
// * An input is assembled from its parts at the start of `main()`.
// * An output is copied to its parts at the end of `main()`.

use crate::ir::*;
use crate::*;

// Each IOVarPart is named `ANGLE_io_<N>_u<var>`, where `<var>` is the name of the shader input or
// output it is a part of and `<N>` is its position among the parts of that variable, counting
// from 0: array elements, struct fields and matrix columns in order, depth first.  For example,
// the columns of `in mat2 inMat` are `ANGLE_io_0_uinMat` and `ANGLE_io_1_uinMat`.  This keeps the
// IOVarParts disjoint from user names (`_u...`), temporaries and other `ANGLE_*` symbols, and
// only a few characters longer than `<var>` however deeply the variable is nested.  Must match
// `wgpu_wgsl_util.cpp`.

pub fn run(ir: &mut IR) {
    let (inputs, outputs) = inputs_and_outputs_to_flatten(&ir.meta);

    if !inputs.is_empty() {
        let preamble = assemble_inputs_from_parts(&mut ir.meta, &inputs);
        ir.prepend_to_main(preamble);
    }
    if !outputs.is_empty() {
        let postamble = copy_outputs_to_parts(&mut ir.meta, &outputs);
        ir.append_to_main(postamble);
    }
}

// Returns the user-defined shader inputs and the user-defined shader outputs whose types WGSL
// does not allow at the entry point.
fn inputs_and_outputs_to_flatten(ir_meta: &IRMeta) -> (Vec<VariableId>, Vec<VariableId>) {
    ir_meta
        .all_global_variables()
        .iter()
        .copied()
        .filter(|&variable_id| {
            let variable = ir_meta.get_variable(variable_id);
            let type_id = ir_meta.get_pointee_type(variable.type_id);
            // Every `attribute`, `varying`, `in` and `out` variable has exactly one of these two
            // decorations.  Other decorated globals, such as a `buffer` block, are left alone.
            (variable.decorations.has(Decoration::Input)
                || variable.decorations.has(Decoration::Output))
                && !variable.is_built_in()
                && !type_id.is_scalar()
                && !type_id.is_vector()
        })
        .partition(|&variable_id| {
            ir_meta.get_variable(variable_id).decorations.has(Decoration::Input)
        })
}

// Replaces each of `inputs` with its IOVarParts, and returns the code that loads the IOVarParts
// into what are now private globals.
fn assemble_inputs_from_parts(ir_meta: &mut IRMeta, inputs: &[VariableId]) -> Block {
    let mut preamble = Block::new();
    let mut builder = instruction::Builder::<&mut Block>::new(&mut preamble);

    for &variable_id in inputs {
        let mut io_var_parts = IOVarParts::replace_interface_of(ir_meta, variable_id);
        let variable = TypedId::from_variable_id(ir_meta, variable_id);
        let type_id = ir_meta.get_pointee_type(variable.type_id);
        let value =
            load_from_parts(ir_meta, &mut builder, &mut io_var_parts, type_id, variable.precision);
        builder.store(ir_meta, variable, value);
    }

    preamble
}

// Replaces each of `outputs` with its IOVarParts, and returns the code that stores what are now
// private globals into the IOVarParts.
fn copy_outputs_to_parts(ir_meta: &mut IRMeta, outputs: &[VariableId]) -> Block {
    let mut postamble = Block::new();
    let mut builder = instruction::Builder::<&mut Block>::new(&mut postamble);

    for &variable_id in outputs {
        let is_static_use = ir_meta.get_variable(variable_id).is_static_use;
        let mut io_var_parts = IOVarParts::replace_interface_of(ir_meta, variable_id);
        let variable = TypedId::from_variable_id(ir_meta, variable_id);
        let type_id = ir_meta.get_pointee_type(variable.type_id);
        // `is_static_use` is true iff the shader references the output.  If false, the private
        // global can only hold zeros (matching the zero-initialized output parts), so we skip the
        // dead copies into the parts; we still declare the parts so the entry-point output struct
        // matches the next shader stage's inputs.
        let pointer = is_static_use.then_some(variable);
        declare_parts(
            ir_meta,
            &mut builder,
            &mut io_var_parts,
            type_id,
            variable.precision,
            pointer,
        );
    }

    postamble
}

// Declares the IOVarParts that make up a value of type `type_id` and precision `precision`, and
// returns that value loaded from them.
fn load_from_parts(
    ir_meta: &mut IRMeta,
    builder: &mut instruction::Builder<&mut Block>,
    io_var_parts: &mut IOVarParts,
    type_id: TypeId,
    precision: Precision,
) -> TypedId {
    match *ir_meta.get_type(type_id) {
        Type::Matrix(element_type_id, element_count)
        | Type::Array(element_type_id, element_count) => {
            let elements = (0..element_count)
                .map(|_| {
                    load_from_parts(ir_meta, builder, io_var_parts, element_type_id, precision)
                })
                .collect();
            builder.construct(ir_meta, type_id, elements, None)
        }
        Type::Struct(_, ref fields, _) => {
            let fields = (0..fields.len() as u32)
                .map(|field| {
                    let field = ir_meta.get_type(type_id).get_struct_field(field);
                    let (field_type_id, field_precision) = (field.type_id, field.precision);
                    load_from_parts(ir_meta, builder, io_var_parts, field_type_id, field_precision)
                })
                .collect();
            builder.construct(ir_meta, type_id, fields, None)
        }
        _ => {
            let io_var_part = io_var_parts.declare(ir_meta, type_id, precision);
            builder.load(ir_meta, io_var_part)
        }
    }
}

// Declares the IOVarParts that make up a value of type `type_id` and precision `precision`.  If
// `pointer` is given, also stores the value it points to into them.
fn declare_parts(
    ir_meta: &mut IRMeta,
    builder: &mut instruction::Builder<&mut Block>,
    io_var_parts: &mut IOVarParts,
    type_id: TypeId,
    precision: Precision,
    pointer: Option<TypedId>,
) {
    match *ir_meta.get_type(type_id) {
        Type::Matrix(element_type_id, element_count)
        | Type::Array(element_type_id, element_count) => {
            for index in 0..element_count {
                let element_pointer = pointer.map(|pointer| {
                    let index = ir_meta.get_constant_uint_typed(index, Precision::Low);
                    builder.index(ir_meta, pointer, index)
                });
                declare_parts(
                    ir_meta,
                    builder,
                    io_var_parts,
                    element_type_id,
                    precision,
                    element_pointer,
                );
            }
        }
        Type::Struct(_, ref fields, _) => {
            for field in 0..fields.len() as u32 {
                let field_info = ir_meta.get_type(type_id).get_struct_field(field);
                let (field_type_id, field_precision) = (field_info.type_id, field_info.precision);
                let field_pointer =
                    pointer.map(|pointer| builder.struct_field(ir_meta, pointer, field));
                declare_parts(
                    ir_meta,
                    builder,
                    io_var_parts,
                    field_type_id,
                    field_precision,
                    field_pointer,
                );
            }
        }
        _ => {
            let io_var_part = io_var_parts.declare(ir_meta, type_id, precision);
            if let Some(pointer) = pointer {
                let value = builder.load(ir_meta, pointer);
                builder.store(ir_meta, io_var_part, value);
            }
        }
    }
}

// Properties of a shader input or output shared by all of its IOVarParts, used to declare them.
struct IOVarParts {
    name: &'static IrStr,
    // How many IOVarParts have been declared so far.
    count: u32,
    precise: bool,
    decorations: Decorations,
}

impl IOVarParts {
    // Turns `variable_id` into a private global by taking away all its decorations.  The
    // IOVarParts are declared with those of the decorations that apply to each of them.
    fn replace_interface_of(ir_meta: &mut IRMeta, variable_id: VariableId) -> IOVarParts {
        let variable = ir_meta.get_variable_mut(variable_id);
        let mut decorations = std::mem::replace(&mut variable.decorations, Decorations::new_none());
        decorations.decorations.retain(|decoration| match decoration {
            // Qualifiers of the variable that each of its IOVarParts has as well.
            Decoration::Input
            | Decoration::Output
            | Decoration::Invariant
            | Decoration::Smooth
            | Decoration::Flat
            | Decoration::NoPerspective
            | Decoration::Centroid
            | Decoration::Sample
            | Decoration::Patch => true,
            // Stripped because `Location` applies only to the first part, and the WGSL generator
            // ignores `Decoration::Location` anyway (reflection already captured it for link-time
            // assignment).  Dropping it leaves the IR without explicit locations, which is fine
            // because this is a WGSL-only pass.
            Decoration::Location(_) => false,
            // Decorations of other kinds of variables, and of shader inputs and outputs this
            // transformation does not support.
            Decoration::Shared
            | Decoration::ReadOnly
            | Decoration::WriteOnly
            | Decoration::Coherent
            | Decoration::Restrict
            | Decoration::Volatile
            | Decoration::Uniform
            | Decoration::Buffer
            | Decoration::PushConstant
            | Decoration::NonCoherent
            | Decoration::Yuv
            | Decoration::InputOutput
            | Decoration::Index(_)
            | Decoration::InputAttachmentIndex(_)
            | Decoration::SpecConst(_)
            | Decoration::Block(_)
            | Decoration::Binding(_)
            | Decoration::Offset(_)
            | Decoration::MatrixPacking(_)
            | Decoration::Depth(_)
            | Decoration::ImageInternalFormat(_)
            | Decoration::Interpolant
            | Decoration::RasterOrdered
            | Decoration::EmulatedViewIDOut
            | Decoration::EmulatedViewIDIn
            | Decoration::EmulatedMultiDrawBuiltIn(_) => {
                unreachable!("Internal error: unexpected decoration on shader input or output")
            }
        });
        IOVarParts { name: variable.name.name, count: 0, precise: variable.precise, decorations }
    }

    // Declares the next IOVarPart, which has type `type_id` and precision `precision`.
    fn declare(&mut self, ir_meta: &mut IRMeta, type_id: TypeId, precision: Precision) -> TypedId {
        // The name is `ANGLE_io` and everything after its underscore is the suffix.
        let name = Name::new_exact_with_suffix(
            b"ANGLE_io",
            [self.count.to_string().as_bytes(), USER_VARIABLE_PREFIX, self.name].concat(),
        );
        self.count += 1;
        ir_meta
            .declare_variable(
                name,
                type_id,
                precision,
                self.precise,
                self.decorations.clone(),
                None,
                None,
                VariableScope::Global,
            )
            .1
    }
}
