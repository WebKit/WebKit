// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Rewrite r32f images as r32ui images to emulate floating-point imageAtomicExchange.  Reflection
// must already be collected, so the application continues to see the original image type/format.
// monomorphize_unsupported_functions and rewrite_array_of_array_of_opaque_uniforms must also have
// run: image parameters of user-defined functions have been eliminated, and image uniform arrays
// are one-dimensional.

use crate::ir::*;
use crate::*;

struct State<'a> {
    ir_meta: &'a mut IRMeta,
    variables: HashSet<VariableId>,
    // Replacement pointers and loaded images.  Track ids, not types: r32f and other float image
    // formats can share a type.
    replacements: HashMap<RegisterId, TypedId>,
}

impl State<'_> {
    fn replacement(&self, id: TypedId) -> Option<TypedId> {
        match id.id {
            Id::Variable(variable_id) if self.variables.contains(&variable_id) => {
                Some(TypedId::from_variable_id(self.ir_meta, variable_id))
            }
            Id::Register(register_id) => self.replacements.get(&register_id).copied(),
            _ => None,
        }
    }
}

pub fn run(ir: &mut IR) {
    let mut state =
        State { ir_meta: &mut ir.meta, variables: HashSet::new(), replacements: HashMap::new() };

    rewrite_image_variables(&mut state);

    traverser::transformer::for_each_instruction(
        &mut state,
        &mut ir.function_entries,
        &transform_instruction,
    );
}

fn rewrite_image_variables(state: &mut State) {
    for variable_id in state.ir_meta.all_global_variables().clone() {
        let variable = state.ir_meta.get_variable(variable_id);
        if !variable.decorations.has(Decoration::Uniform)
            || !variable.decorations.has(Decoration::ImageInternalFormat(ImageInternalFormat::R32F))
        {
            continue;
        }

        let type_id = state.ir_meta.get_pointee_type(variable.type_id);
        let (image_type_id, array_size) = match *state.ir_meta.get_type(type_id) {
            Type::Array(element_type_id, size) => (element_type_id, Some(size)),
            _ => (type_id, None),
        };
        let (basic_type, image_type) = state.ir_meta.get_type(image_type_id).get_image_type();
        debug_assert!(basic_type == ImageBasicType::Float);
        debug_assert!(!image_type.is_sampled);
        let image_type = *image_type;
        let mut type_id = state.ir_meta.get_image_type_id(ImageBasicType::Uint, image_type);
        if let Some(size) = array_size {
            type_id = state.ir_meta.get_array_type_id(type_id, size);
        }
        let type_id = state.ir_meta.get_pointer_type_id(type_id);

        let variable = state.ir_meta.get_variable_mut(variable_id);
        variable.type_id = type_id;
        // Use highp for the uint image to preserve the 32-bit float bit patterns.
        variable.precision = Precision::High;
        for decoration in &mut variable.decorations.decorations {
            if let Decoration::ImageInternalFormat(format) = decoration {
                *format = ImageInternalFormat::R32UI;
            }
        }
        state.variables.insert(variable_id);
    }
}

fn transform_instruction(
    state: &mut State,
    instruction: &BlockInstruction,
) -> traverser::Transforms {
    let mut builder = instruction::Builder::<traverser::Transforms>::new();
    let (opcode, result) = instruction.get_op_and_result(state.ir_meta);

    let replacement = match *opcode {
        OpCode::AccessArrayElement(pointer, index) => {
            let Some(pointer) = state.replacement(pointer) else {
                return builder.finish();
            };
            builder.index(state.ir_meta, pointer, index)
        }
        OpCode::Load(pointer) => {
            let Some(pointer) = state.replacement(pointer) else {
                return builder.finish();
            };
            builder.load(state.ir_meta, pointer)
        }
        OpCode::Alias(value) => {
            let Some(value) = state.replacement(value) else {
                return builder.finish();
            };
            builder.remove();
            value
        }
        OpCode::Unary(UnaryOpCode::ImageSize, image) => {
            let Some(image) = state.replacement(image) else {
                return builder.finish();
            };
            let size = builder.built_in_unary(state.ir_meta, UnaryOpCode::ImageSize, image);
            return builder.finish_with_result(state.ir_meta, result.unwrap(), size);
        }
        OpCode::BuiltIn(
            op @ (BuiltInOpCode::ImageLoad
            | BuiltInOpCode::ImageStore
            | BuiltInOpCode::ImageAtomicExchange),
            ref args,
        ) => {
            let Some(image) = state.replacement(args[0]) else {
                return builder.finish();
            };
            let mut args = args.clone();
            args[0] = image;

            // Transform:
            //
            //     ImageStore image coord data
            //
            // Into:
            //
            //     bits = FloatBitsToUint data
            //     ImageStore image' coord bits
            //
            // Transform:
            //
            //     result = ImageAtomicExchange image coord data
            //
            // Into:
            //
            //     bits = FloatBitsToUint data
            //     previous = ImageAtomicExchange image' coord bits
            //     result = UintBitsToFloat previous
            if op == BuiltInOpCode::ImageStore || op == BuiltInOpCode::ImageAtomicExchange {
                let data = args.last_mut().unwrap();
                *data = builder.built_in_unary(state.ir_meta, UnaryOpCode::FloatBitsToUint, *data);
            }
            if op == BuiltInOpCode::ImageStore {
                builder.built_in_void(state.ir_meta, op, args);
                return builder.finish();
            }

            let loaded = builder.built_in(state.ir_meta, op, args);
            let value = if op == BuiltInOpCode::ImageLoad {
                // Transform:
                //
                //     result = ImageLoad image coord
                //
                // Into:
                //
                //     loaded = ImageLoad image' coord
                //     rgb = ExtractVectorComponentMulti loaded [0, 1, 2]
                //     rgb' = UintBitsToFloat rgb
                //     result = ConstructVectorFromMultiple rgb' 1.0
                //
                // The alpha supplied by the r32ui load is integer 1, whose bit representation is
                // not float 1.0.  Supply the original r32f alpha explicitly.
                let rgb = builder.vector_component_multi(state.ir_meta, loaded, vec![0, 1, 2]);
                let rgb = builder.built_in_unary(state.ir_meta, UnaryOpCode::UintBitsToFloat, rgb);
                let one = state.ir_meta.get_constant_float_typed(1.0, rgb.precision);
                builder.construct(state.ir_meta, TYPE_ID_VEC4, vec![rgb, one], None)
            } else {
                builder.built_in_unary(state.ir_meta, UnaryOpCode::UintBitsToFloat, loaded)
            };
            return builder.finish_with_result(state.ir_meta, result.unwrap(), value);
        }
        _ => return builder.finish(),
    };

    // Pointer and image results change type, so consumers must use the replacement TypedIds.
    // ImageSize, ImageLoad and ImageAtomicExchange retain their original result register ids.
    state.replacements.insert(result.unwrap().id, replacement);
    builder.finish()
}
