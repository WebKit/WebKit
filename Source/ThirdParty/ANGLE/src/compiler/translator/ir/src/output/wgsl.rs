// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

use super::utils::{self, BinaryOpInfo, Precedence};
use crate::ir::*;
use crate::transform::add_driver_uniforms::DRIVER_UNIFORMS_VAR_NAME;
use crate::*;
use std::collections::{HashMap, HashSet};
use std::fmt::Write;

mod prelude;

// Names and bindings of the default uniform block synthesized by
// `transform::gather_default_uniforms`.
const DEFAULT_UNIFORM_BLOCK_STRUCT_NAME: &IrStr = b"ANGLE_DefaultUniformBlock";
const DEFAULT_UNIFORM_BLOCK_INSTANCE_NAME: &IrStr = b"ANGLE_defaultUniformBlock";
const DEFAULT_UNIFORM_BLOCK_BIND_GROUP: u32 = 0;
const DEFAULT_VERTEX_UNIFORM_BLOCK_BINDING: u32 = 0;
const DEFAULT_FRAGMENT_UNIFORM_BLOCK_BINDING: u32 = 1;

// Bind group of the driver uniforms block declared by `transform::add_driver_uniforms`.  The
// WebGPU backend binds it separately from the default uniform block and the textures/samplers; see
// `setBindGroup(sh::kDriverUniformBindGroup, ...)` in `src/libANGLE/renderer/wgpu/ContextWgpu.cpp`
// and the pipeline layout in `src/libANGLE/renderer/wgpu/ProgramExecutableWgpu.cpp`.
const DRIVER_UNIFORMS_BIND_GROUP: u32 = 2;

// Binding of every texture and companion sampler declaration, which the WebGPU backend replaces
// with real bindings. Must match `bindingMarker` in `WgslReplaceMarkers` in
// `src/libANGLE/renderer/wgpu/wgpu_wgsl_util.cpp`.
const TEXTURE_SAMPLER_BINDING_MARKER: &str = "@group(1) @binding(@@@@@@)";

// Prefixes used by `WgslAssignLocationsAndSamplerBindings` in
// `src/libANGLE/renderer/wgpu/wgpu_wgsl_util.cpp` to assign bindings.
const ANGLE_TEXTURE_PREFIX: &str = "ANGLE_texture_";
const ANGLE_SAMPLER_PREFIX: &str = "ANGLE_sampler_";
const ANGLE_ARRAY_TEXTURE_PREFIX: &str = "ANGLE_array_texture_";
const ANGLE_ARRAY_SAMPLER_PREFIX: &str = "ANGLE_array_sampler_";

#[cfg_attr(debug_assertions, derive(Debug))]
/// Formatted WGSL literal or composite constructor for an IR `ConstantId`.
struct WgslConstant {
    /// WGSL expression text for the constant (e.g. `"1.0f"`, `"42i"`, `"vec2<f32>(1.0f, 2.0f)"`).
    ///
    /// This is not a WGSL const-expression if the constant is or contains a non-finite float,
    /// which is emitted as a call to a helper function.  It must not be emitted where WGSL
    /// requires a const-expression (`const` and `override` declarations, module-scope variable
    /// initializers).  Integer and bool constants are always const-expressions.
    text: String,
    precedence: Precedence,
}

#[cfg_attr(debug_assertions, derive(Debug))]
/// Metadata and declaration text for an IR `VariableId`.
struct WgslVariable {
    /// Full WGSL declaration statement (e.g. `"var _utmp : f32 = 0.0f;"` or `"var<private> _uv :
    /// vec4<f32>;"`).
    declaration_text: String,
    /// WGSL identifier used to reference the variable in expressions (e.g. `"_ux"`,
    /// `"gl_Position"`).
    name: String,
    /// Companion WGSL sampler identifier (e.g. `"ANGLE_sampler_s"`) for global sampled-image
    /// variables.
    sampler_name: Option<String>,
    /// IR `TypeId` of the variable (typically a `Type::Pointer` to the value type).
    type_id: TypeId,
    /// True if the variable is emitted at module scope (`global_variables`) rather than inside a
    /// function body.
    skip_declaration: bool,
    is_pointer_param: bool,
}

#[cfg_attr(debug_assertions, derive(Debug))]
/// Signature metadata for an IR `FunctionId`.
struct WgslFunction {
    /// WGSL function header without body braces (e.g. `"fn _uf(p0: f32) -> vec2<f32>"`).
    declaration_text: String,
    /// WGSL function identifier (e.g. `"main"`, `"tfmyFunc_1"`).
    name: String,
    param_is_pointer: Vec<bool>,
}

#[derive(Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
/// Tracks the formatted WGSL expression for an SSA `RegisterId` or operand.
struct ExprInfo {
    /// Formatted WGSL expression string (e.g. `"(_ua + _ub)"`, `"r1.xy"`).
    text: String,
    precedence: Precedence,
}

#[derive(Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
/// Represents a shader stage input or output entry in `ANGLE_Input_Annotated` /
/// `ANGLE_Output_Annotated`.
struct PipelineVar {
    /// WGSL identifier of the backing private variable and struct field (e.g. `"gl_Position"`,
    /// `"_ucolor"`).
    name: String,
    /// WGSL type string in the pipeline I/O struct (e.g. `"vec4<f32>"`, `"u32"`).
    type_str: String,
    /// WGSL attribute annotation on the struct member (e.g. `"@builtin(position)"`,
    /// `"@location(0)"`).
    annotation: String,
    /// Built-in variable kind, if this pipeline I/O entry corresponds to a GLSL built-in.
    built_in: Option<BuiltIn>,
}

/// AST-target code generator that translates ANGLE IR into WGSL source text.
pub struct WgslOutputGenerator {
    types: HashMap<TypeId, String>,
    constants: HashMap<ConstantId, WgslConstant>,
    variables: HashMap<VariableId, WgslVariable>,
    functions: HashMap<FunctionId, WgslFunction>,

    type_declarations: String,
    global_variables: String,
    function_declarations: String,

    /// Helper functions implementing `BuiltInOpCode::ConvertFromUniformLayout`, and the name of
    /// the helper for each (stored type, original type).  Array and struct helpers are numbered
    /// separately, in declaration order.
    uniform_layout_conversion_functions: String,
    uniform_layout_conversions: HashMap<(TypeId, TypeId), String>,
    uniform_layout_array_conversion_count: u32,
    uniform_layout_struct_conversion_count: u32,

    /// On-demand WGSL helper functions (`ANGLE_*`) for GLSL built-ins that WGSL lacks.
    prelude: prelude::Prelude,

    expressions: HashMap<RegisterId, ExprInfo>,

    /// Set of struct `TypeId`s that appear in `std140` uniform interface blocks and therefore
    /// require `std140` uniform layout adjustments.
    std140_uniform_structs: HashSet<TypeId>,

    pipeline_inputs: Vec<PipelineVar>,
    pipeline_outputs: Vec<PipelineVar>,
    shader_type: ShaderType,
}

pub type Generator = WgslOutputGenerator;

impl WgslOutputGenerator {
    pub fn new() -> WgslOutputGenerator {
        WgslOutputGenerator {
            types: HashMap::new(),
            constants: HashMap::new(),
            variables: HashMap::new(),
            functions: HashMap::new(),
            type_declarations: String::new(),
            global_variables: String::new(),
            function_declarations: String::new(),
            uniform_layout_conversion_functions: String::new(),
            uniform_layout_conversions: HashMap::new(),
            uniform_layout_array_conversion_count: 0,
            uniform_layout_struct_conversion_count: 0,
            prelude: prelude::Prelude::new(),
            expressions: HashMap::new(),
            std140_uniform_structs: HashSet::new(),
            pipeline_inputs: Vec::new(),
            pipeline_outputs: Vec::new(),
            shader_type: ShaderType::Vertex,
        }
    }

    fn basic_type_str(id: TypeId) -> String {
        match id {
            TYPE_ID_VOID => "void",
            TYPE_ID_FLOAT => "f32",
            TYPE_ID_INT => "i32",
            TYPE_ID_UINT => "u32",
            TYPE_ID_BOOL => "bool",
            TYPE_ID_ATOMIC_COUNTER => "atomic<u32>",
            TYPE_ID_YUV_CSC_STANDARD => "u32",
            TYPE_ID_VEC2 => "vec2<f32>",
            TYPE_ID_VEC3 => "vec3<f32>",
            TYPE_ID_VEC4 => "vec4<f32>",
            TYPE_ID_IVEC2 => "vec2<i32>",
            TYPE_ID_IVEC3 => "vec3<i32>",
            TYPE_ID_IVEC4 => "vec4<i32>",
            TYPE_ID_UVEC2 => "vec2<u32>",
            TYPE_ID_UVEC3 => "vec3<u32>",
            TYPE_ID_UVEC4 => "vec4<u32>",
            TYPE_ID_BVEC2 => "vec2<bool>",
            TYPE_ID_BVEC3 => "vec3<bool>",
            TYPE_ID_BVEC4 => "vec4<bool>",
            TYPE_ID_MAT2 => "mat2x2<f32>",
            TYPE_ID_MAT2X3 => "mat2x3<f32>",
            TYPE_ID_MAT2X4 => "mat2x4<f32>",
            TYPE_ID_MAT3X2 => "mat3x2<f32>",
            TYPE_ID_MAT3 => "mat3x3<f32>",
            TYPE_ID_MAT3X4 => "mat3x4<f32>",
            TYPE_ID_MAT4X2 => "mat4x2<f32>",
            TYPE_ID_MAT4X3 => "mat4x3<f32>",
            TYPE_ID_MAT4 => "mat4x4<f32>",
            _ => unreachable!(),
        }
        .to_string()
    }

    fn image_type_str(basic_type: ImageBasicType, image_type: ImageType) -> String {
        assert!(image_type.is_sampled);
        let component = match basic_type {
            ImageBasicType::Float => "f32",
            ImageBasicType::Int => "i32",
            ImageBasicType::Uint => "u32",
        };
        if image_type.is_shadow {
            match image_type.dimension {
                ImageDimension::D2 => {
                    if image_type.is_array {
                        "texture_depth_2d_array".to_string()
                    } else {
                        "texture_depth_2d".to_string()
                    }
                }
                ImageDimension::Cube => {
                    if image_type.is_array {
                        "texture_depth_cube_array".to_string()
                    } else {
                        "texture_depth_cube".to_string()
                    }
                }
                _ => unreachable!(),
            }
        } else {
            let base = match image_type.dimension {
                ImageDimension::D2 => {
                    if image_type.is_ms {
                        "texture_multisampled_2d"
                    } else if image_type.is_array {
                        "texture_2d_array"
                    } else {
                        "texture_2d"
                    }
                }
                ImageDimension::D3 => "texture_3d",
                ImageDimension::Cube => {
                    if image_type.is_array {
                        "texture_cube_array"
                    } else {
                        "texture_cube"
                    }
                }
                ImageDimension::Buffer => "texture_storage_1d",
                _ => "texture_2d",
            };
            format!("{base}<{component}>")
        }
    }

    fn name_str(name: &Name, temp_prefix: &'static IrStr, id: u32) -> String {
        if name.name.is_empty() {
            return format!("{}_{id}", utils::display_name(temp_prefix));
        }
        let prefix = match name.source {
            NameSource::ShaderInterface => USER_VARIABLE_PREFIX,
            NameSource::Temporary => temp_prefix,
            _ => b"",
        };
        let prefix = utils::display_name(prefix);
        let base = utils::display_name(name.name);
        if name.source == NameSource::Temporary {
            format!("{prefix}{base}_{id}")
        } else if let Some(suffix) = &name.suffix {
            format!("{prefix}{base}_{}", utils::display_name(suffix))
        } else {
            format!("{prefix}{base}")
        }
    }

    fn builtin_annotation_str(built_in: BuiltIn) -> String {
        match built_in {
            BuiltIn::Position | BuiltIn::FragCoord => "@builtin(position)",
            BuiltIn::VertexIndex | BuiltIn::VertexID => "@builtin(vertex_index)",
            BuiltIn::InstanceIndex | BuiltIn::InstanceID => "@builtin(instance_index)",
            BuiltIn::FrontFacing => "@builtin(front_facing)",
            BuiltIn::FragDepth => "@builtin(frag_depth)",
            BuiltIn::GlobalInvocationID => "@builtin(global_invocation_id)",
            BuiltIn::LocalInvocationID => "@builtin(local_invocation_id)",
            BuiltIn::WorkGroupID => "@builtin(workgroup_id)",
            BuiltIn::LocalInvocationIndex => "@builtin(local_invocation_index)",
            BuiltIn::NumWorkGroups => "@builtin(num_workgroups)",
            BuiltIn::SampleID => "@builtin(sample_index)",
            BuiltIn::SampleMask => "@builtin(sample_mask)",
            _ => unreachable!(),
        }
        .to_string()
    }

    /// Recursively records any `Type::Struct` reachable from `type_id` (peeling pointer and
    /// array wrappers and descending into struct fields) in `self.std140_uniform_structs`.
    fn mark_std140_uniform_struct(&mut self, ir_meta: &IRMeta, type_id: TypeId) {
        let type_info = ir_meta.get_type(type_id);
        debug_assert!(!matches!(*type_info, Type::UnsizedArray(_)));
        match *type_info {
            Type::Pointer(pointee) | Type::Array(pointee, _) => {
                self.mark_std140_uniform_struct(ir_meta, pointee);
            }
            Type::Struct(_, ref fields, _) if self.std140_uniform_structs.insert(type_id) => {
                for field in fields {
                    self.mark_std140_uniform_struct(ir_meta, field.type_id);
                }
            }
            _ => {}
        }
    }

    /// Resolves an IR operand (`TypedId`) to its formatted WGSL expression.
    fn get_expr(&self, id: TypedId) -> ExprInfo {
        match &id.id {
            Id::Register(id) => self.expressions[id].clone(),
            Id::Constant(id) => {
                let constant = &self.constants[id];
                ExprInfo { text: constant.text.clone(), precedence: constant.precedence }
            }
            Id::Variable(id) => {
                let var = &self.variables[id];
                ExprInfo { text: var.name.clone(), precedence: Precedence::Primary }
            }
        }
    }

    fn get_expression(&self, id: TypedId) -> String {
        self.get_expr(id).text
    }

    fn get_expressions(&self, ids: &[TypedId]) -> String {
        ids.iter().map(|&id| self.get_expression(id)).collect::<Vec<_>>().join(", ")
    }

    fn indent_block(block: String, times: usize) -> String {
        if block.is_empty() {
            return "".to_string();
        }
        let indent = "    ".repeat(times);
        block
            .lines()
            .map(|line| {
                if line.is_empty() {
                    "".to_string()
                } else {
                    format!(
                        "{indent}{line}
"
                    )
                }
            })
            .collect()
    }

    /// Returns the WGSL expression that converts `value`, loaded from a uniform block field whose
    /// type was changed by `transform::wgsl::rewrite_uniform_layouts`, back to `to_type_id`, the
    /// original type.  Declares the `ANGLE_Convert_*` helper functions the conversion needs.
    fn convert_from_uniform_layout(
        &mut self,
        ir_meta: &IRMeta,
        value: String,
        from_type_id: TypeId,
        to_type_id: TypeId,
    ) -> String {
        if from_type_id == to_type_id {
            return value;
        }
        match (ir_meta.get_type(from_type_id), ir_meta.get_type(to_type_id)) {
            // `bool`/`bvecN` stored as `u32`/`vecN<u32>`.
            (Type::Scalar(_) | Type::Vector(..), _) => {
                format!("{}({value})", self.types[&to_type_id])
            }
            _ => {
                let function_name = self.get_or_declare_uniform_layout_conversion(
                    ir_meta,
                    from_type_id,
                    to_type_id,
                );
                format!("{function_name}({value})")
            }
        }
    }

    /// Appends a `fn <name>(value : <from>) -> <to>` helper to
    /// `self.uniform_layout_conversion_functions`, records it in `self.uniform_layout_conversions`,
    /// and returns `name`.  Callers must finish recursive `convert_from_uniform_layout` calls
    /// first so nested helpers are emitted before the outer function rather than inside its body.
    fn declare_uniform_layout_conversion(
        &mut self,
        from_type_id: TypeId,
        to_type_id: TypeId,
        name: String,
        write_body: impl FnOnce(&mut String, &str),
    ) -> String {
        let from_type = &self.types[&from_type_id];
        let to_type = &self.types[&to_type_id];
        writeln!(
            self.uniform_layout_conversion_functions,
            "fn {name}(value : {from_type}) -> {to_type}\n{{"
        )
        .unwrap();
        write_body(&mut self.uniform_layout_conversion_functions, to_type);
        self.uniform_layout_conversion_functions.push_str("}\n\n");
        self.uniform_layout_conversions.insert((from_type_id, to_type_id), name.clone());
        name
    }

    /// Returns the name of the helper function that converts an array or struct from the type
    /// uniform blocks store, declaring it if needed.
    fn get_or_declare_uniform_layout_conversion(
        &mut self,
        ir_meta: &IRMeta,
        from_type_id: TypeId,
        to_type_id: TypeId,
    ) -> String {
        if let Some(name) = self.uniform_layout_conversions.get(&(from_type_id, to_type_id)) {
            return name.clone();
        }
        let from_type = ir_meta.get_type(from_type_id);
        match *ir_meta.get_type(to_type_id) {
            Type::Array(to_element_type_id, count) => {
                let element = self.convert_from_uniform_layout(
                    ir_meta,
                    "value[i]".to_string(),
                    from_type.get_element_type_id().unwrap(),
                    to_element_type_id,
                );
                let index = self.uniform_layout_array_conversion_count;
                self.uniform_layout_array_conversion_count += 1;
                self.declare_uniform_layout_conversion(
                    from_type_id,
                    to_type_id,
                    format!("ANGLE_Convert_Array_{index}"),
                    |out, to_type| {
                        writeln!(
                            out,
                            "  var result : {to_type};\n  for (var i = 0u; i < {count}u; i++)\n  \
                             {{\n    result[i] = {element};\n  }}\n  return result;"
                        )
                        .unwrap();
                    },
                )
            }
            Type::Struct(_, ref to_fields, _) => {
                let Type::Struct(_, ref from_fields, _) = *from_type else {
                    unreachable!("Internal error: Expected a struct type");
                };
                let fields = from_fields
                    .iter()
                    .zip(to_fields)
                    .enumerate()
                    .map(|(i, (from_field, to_field))| {
                        let field_name =
                            Self::name_str(&from_field.name, TEMP_STRUCT_FIELD_PREFIX, i as u32);
                        self.convert_from_uniform_layout(
                            ir_meta,
                            format!("value.{field_name}"),
                            from_field.type_id,
                            to_field.type_id,
                        )
                    })
                    .collect::<Vec<_>>();
                let index = self.uniform_layout_struct_conversion_count;
                self.uniform_layout_struct_conversion_count += 1;
                self.declare_uniform_layout_conversion(
                    from_type_id,
                    to_type_id,
                    format!("ANGLE_Convert_Struct_{index}"),
                    |out, to_type| {
                        write!(out, "  return {to_type}(").unwrap();
                        for (i, field) in fields.iter().enumerate() {
                            if i > 0 {
                                out.push_str(", ");
                            }
                            out.push_str(field);
                        }
                        out.push_str(");\n");
                    },
                )
            }
            _ => unreachable!("Internal error: Unexpected type requiring a uniform conversion"),
        }
    }

    fn unary_builtin_str(op: UnaryOpCode) -> Option<&'static str> {
        match op {
            UnaryOpCode::Radians => Some("radians"),
            UnaryOpCode::Degrees => Some("degrees"),
            UnaryOpCode::Sin => Some("sin"),
            UnaryOpCode::Cos => Some("cos"),
            UnaryOpCode::Tan => Some("tan"),
            UnaryOpCode::Asin => Some("asin"),
            UnaryOpCode::Acos => Some("acos"),
            UnaryOpCode::Atan => Some("atan"),
            UnaryOpCode::Sinh => Some("sinh"),
            UnaryOpCode::Cosh => Some("cosh"),
            UnaryOpCode::Tanh => Some("tanh"),
            UnaryOpCode::Asinh => Some("asinh"),
            UnaryOpCode::Acosh => Some("acosh"),
            UnaryOpCode::Atanh => Some("atanh"),
            UnaryOpCode::Exp => Some("exp"),
            UnaryOpCode::Log => Some("log"),
            UnaryOpCode::Exp2 => Some("exp2"),
            UnaryOpCode::Log2 => Some("log2"),
            UnaryOpCode::Sqrt => Some("sqrt"),
            UnaryOpCode::Inversesqrt => Some("inverseSqrt"),
            UnaryOpCode::Abs => Some("abs"),
            UnaryOpCode::Sign => Some("sign"),
            UnaryOpCode::Floor => Some("floor"),
            UnaryOpCode::Trunc => Some("trunc"),
            UnaryOpCode::Round | UnaryOpCode::RoundEven => Some("round"),
            UnaryOpCode::Ceil => Some("ceil"),
            UnaryOpCode::Fract => Some("fract"),
            UnaryOpCode::Length => Some("length"),
            // Handled in `unary()` because WGSL `normalize()` only accepts vectors, not scalars.
            UnaryOpCode::Normalize => {
                unreachable!("Internal error: Normalize is handled in unary()")
            }
            UnaryOpCode::Transpose => Some("transpose"),
            UnaryOpCode::Determinant => Some("determinant"),
            UnaryOpCode::Any => Some("any"),
            UnaryOpCode::All => Some("all"),
            UnaryOpCode::DFdx => Some("dpdx"),
            UnaryOpCode::DFdy => Some("dpdy"),
            UnaryOpCode::Fwidth => Some("fwidth"),
            UnaryOpCode::PackSnorm2x16 => Some("pack2x16snorm"),
            UnaryOpCode::UnpackSnorm2x16 => Some("unpack2x16snorm"),
            UnaryOpCode::PackUnorm2x16 => Some("pack2x16unorm"),
            UnaryOpCode::UnpackUnorm2x16 => Some("unpack2x16unorm"),
            UnaryOpCode::PackHalf2x16 => Some("pack2x16float"),
            UnaryOpCode::UnpackHalf2x16 => Some("unpack2x16float"),
            UnaryOpCode::PackSnorm4x8 => Some("pack4x8snorm"),
            UnaryOpCode::PackUnorm4x8 => Some("pack4x8unorm"),
            UnaryOpCode::UnpackSnorm4x8 => Some("unpack4x8snorm"),
            UnaryOpCode::UnpackUnorm4x8 => Some("unpack4x8unorm"),
            UnaryOpCode::BitfieldReverse => Some("reverseBits"),
            _ => None,
        }
    }

    fn binary_builtin_str(op: BinaryOpCode) -> Option<&'static str> {
        match op {
            BinaryOpCode::Atan => Some("atan2"),
            BinaryOpCode::Pow => Some("pow"),
            BinaryOpCode::Min => Some("min"),
            BinaryOpCode::Max => Some("max"),
            BinaryOpCode::Step => Some("step"),
            BinaryOpCode::Distance => Some("distance"),
            BinaryOpCode::Cross => Some("cross"),
            BinaryOpCode::Ldexp => Some("ldexp"),
            _ => None,
        }
    }

    fn array_layer_expr(layer: &str) -> String {
        format!("i32(floor({layer} + 0.5))")
    }

    // Returns the WGSL coordinates of a texture lookup and, for array textures, the array index.
    fn get_sample_coords(
        &self,
        ir_meta: &IRMeta,
        sampler: TypedId,
        coord: TypedId,
        is_proj: bool,
    ) -> (String, Option<String>) {
        let (_, image_type) = ir_meta.get_type(sampler.type_id).get_image_type();
        let coord_expr = self.get_expr(coord);
        if !is_proj && !image_type.is_array {
            return (coord_expr.text, None);
        }

        let coord_text =
            coord_expr.precedence.parenthesize_if_needed(&coord_expr.text, Precedence::Primary);
        let coord_size = coord
            .type_id
            .get_vector_size()
            .expect("Internal error: Texture coordinates must be a vector");
        let last_component = utils::get_swizzle(coord_size - 1);
        let coords_swizzle = match image_type.dimension {
            ImageDimension::D3 | ImageDimension::Cube => "xyz",
            _ => "xy",
        };

        if is_proj {
            (format!("({coord_text}.{coords_swizzle} / {coord_text}.{last_component})"), None)
        } else {
            let layer = Self::array_layer_expr(&format!("{coord_text}.{last_component}"));
            (format!("{coord_text}.{coords_swizzle}"), Some(layer))
        }
    }

    fn raw_sampler_name(name: &Name) -> String {
        let base = utils::display_name(name.name);
        if let Some(suffix) = &name.suffix {
            format!("{base}_{}", utils::display_name(suffix))
        } else {
            format!("{base}")
        }
    }

    // Returns the WGSL texture and companion sampler identifiers for `sampler`.
    fn get_texture_and_sampler_names(
        &self,
        ir_meta: &IRMeta,
        sampler: TypedId,
    ) -> (String, String) {
        let Id::Register(reg) = sampler.id else {
            unreachable!("Internal error: Texture sampler operand must be a register");
        };
        let OpCode::Load(pointer) = ir_meta.get_instruction(reg).op else {
            unreachable!("Internal error: Texture sampler operand must be produced by Load");
        };
        // `transform::wgsl::rewrite_sampler_arrays` replaces every sampler array element access
        // with the corresponding scalar global.
        let Id::Variable(var_id) = pointer.id else {
            unreachable!("Internal error: Texture sampler pointer must be a variable");
        };
        let var = &self.variables[&var_id];
        let sampler_name = var
            .sampler_name
            .as_ref()
            .expect("Internal error: Sampled-image variable is missing a companion sampler");
        (var.name.clone(), sampler_name.clone())
    }

    // Emits `fn_name(prefix_args, texture, sampler, coords[, array_index], suffix_args[, offset])`,
    // the argument order of WGSL's texture built-ins.
    fn emit_texture_sample_call(
        &mut self,
        ir_meta: &IRMeta,
        result: RegisterId,
        sampler: TypedId,
        coord: TypedId,
        is_proj: bool,
        fn_name: &str,
        prefix_args: &[&str],
        suffix_args: &[&str],
        offset: Option<TypedId>,
    ) {
        let (texture_name, sampler_name) = self.get_texture_and_sampler_names(ir_meta, sampler);
        let (coords, array_index) = self.get_sample_coords(ir_meta, sampler, coord, is_proj);

        let mut args: Vec<String> = prefix_args.iter().map(|arg| arg.to_string()).collect();
        args.extend([texture_name, sampler_name, coords]);
        args.extend(array_index);
        args.extend(suffix_args.iter().map(|arg| arg.to_string()));
        args.extend(offset.map(|offset| self.get_expression(offset)));
        self.expressions.insert(
            result,
            ExprInfo {
                text: format!("{fn_name}({})", args.join(", ")),
                precedence: Precedence::Primary,
            },
        );
    }
}

impl ast::Target for WgslOutputGenerator {
    type BlockResult = String;

    fn begin(&mut self) {}

    fn end(&mut self) -> String {
        let mut output = String::new();
        // GLSL allows derivatives to be calculated as long as control flow is dynamically uniform.
        // WGSL triggers a derivative_uniformity diagnostic whenever it cannot statically
        // determine that control flow is uniform, which is by default an error. Since this
        // compiler must implement GLSL semantics, use a global diagnostic filter to turn
        // derivative_uniformity diagnostics into warnings instead of the default error.
        // See https://github.com/gpuweb/gpuweb/issues/3479 and the spec:
        // https://www.w3.org/TR/WGSL/#uniformity
        output.push_str("diagnostic(warning,derivative_uniformity);\n");

        if self.shader_type == ShaderType::Vertex
            && !self.pipeline_outputs.iter().any(|v| v.built_in == Some(BuiltIn::Position))
        {
            self.global_variables.push_str("var<private> gl_Position : vec4<f32>;\n");
            self.pipeline_outputs.push(PipelineVar {
                name: "gl_Position".to_string(),
                type_str: "vec4<f32>".to_string(),
                annotation: "@builtin(position)".to_string(),
                built_in: Some(BuiltIn::Position),
            });
        }

        if !self.global_variables.is_empty() {
            output.push_str(&self.global_variables);
            output.push('\n');
        }

        if !self.pipeline_inputs.is_empty() {
            output.push_str("struct ANGLE_Input_Annotated {\n");
            for v in &self.pipeline_inputs {
                writeln!(output, "  {} {} : {},", v.annotation, v.name, v.type_str).unwrap();
            }
            output.push_str("};\n\n");
        }

        if !self.pipeline_outputs.is_empty() {
            output.push_str("struct ANGLE_Output_Annotated {\n");
            for v in &self.pipeline_outputs {
                writeln!(output, "  {} {} : {},", v.annotation, v.name, v.type_str).unwrap();
            }
            output.push_str("};\n\n");
        }

        if !self.type_declarations.is_empty() {
            output.push_str(&self.type_declarations);
            output.push('\n');
        }
        output.push_str(&self.uniform_layout_conversion_functions);
        output.push_str(self.prelude.text());
        if !self.function_declarations.is_empty() {
            output.push_str(&self.function_declarations);
        }

        let stage_attr = match self.shader_type {
            ShaderType::Vertex => "@vertex",
            ShaderType::Fragment => "@fragment",
            ShaderType::Compute => unimplemented!(),
            _ => unreachable!(),
        };

        let has_inputs = !self.pipeline_inputs.is_empty();
        let has_outputs = !self.pipeline_outputs.is_empty();

        let param_str =
            if has_inputs { "ANGLE_input_annotated : ANGLE_Input_Annotated" } else { "" };
        let ret_str = if has_outputs { " -> ANGLE_Output_Annotated" } else { "" };

        writeln!(output, "{stage_attr}\nfn wgslMain({param_str}){ret_str}\n{{").unwrap();
        if has_inputs {
            for input_var in &self.pipeline_inputs {
                let vname = &input_var.name;
                let expr = if matches!(
                    input_var.built_in,
                    Some(
                        BuiltIn::VertexIndex
                            | BuiltIn::VertexID
                            | BuiltIn::InstanceIndex
                            | BuiltIn::InstanceID
                    )
                ) {
                    format!("i32(ANGLE_input_annotated.{vname})")
                } else {
                    format!("ANGLE_input_annotated.{vname}")
                };
                writeln!(output, "  {vname} = {expr};").unwrap();
            }
        }
        output.push_str("  main();\n");
        if has_outputs {
            output.push_str("  var ANGLE_output_annotated : ANGLE_Output_Annotated;\n");
            for output_var in &self.pipeline_outputs {
                let vname = &output_var.name;
                writeln!(output, "  ANGLE_output_annotated.{vname} = {vname};").unwrap();
            }
            output.push_str("  return ANGLE_output_annotated;\n");
        }
        output.push_str("}\n\n");
        output
    }

    fn new_type(&mut self, _ir_meta: &IRMeta, id: TypeId, type_info: &Type) {
        let type_str = match type_info {
            Type::Scalar(..) | Type::Vector(..) | Type::Matrix(..) => Self::basic_type_str(id),
            Type::Array(type_id, count) => {
                let base_type = &self.types[type_id];
                format!("array<{base_type}, {count}>")
            }
            Type::UnsizedArray(type_id) => {
                let base_type = &self.types[type_id];
                format!("array<{base_type}>")
            }
            Type::Image(basic_type, image_type) => Self::image_type_str(*basic_type, *image_type),
            Type::Struct(name, ..) => {
                // The `struct` declaration itself is emitted in `global_scope` after
                // `self.std140_uniform_structs` and `self.types` are populated.
                Self::name_str(name, TEMP_STRUCT_PREFIX, id.id)
            }
            Type::Pointer(pointee_type_id) => self.types[pointee_type_id].clone(),
            Type::DeadCodeEliminated => return,
        };

        self.types.insert(id, type_str);
    }

    fn new_constant(&mut self, _ir_meta: &IRMeta, id: ConstantId, constant: &Constant) {
        let type_info = &self.types[&constant.type_id];
        let (constant_text, precedence) = match &constant.value {
            &ConstantValue::Float(f) if !f.is_finite() => {
                (self.prelude.non_finite_float_call(f), Precedence::Primary)
            }
            &ConstantValue::Float(f) => (
                utils::format_finite_float(f, "f"),
                if f.is_sign_negative() { Precedence::Negate } else { Precedence::Primary },
            ),
            &ConstantValue::Int(i) => {
                (format!("{i}i"), if i < 0 { Precedence::Negate } else { Precedence::Primary })
            }
            &ConstantValue::Uint(u) => (format!("{u}u"), Precedence::Primary),
            &ConstantValue::Bool(b) => (b.to_string(), Precedence::Primary),
            &ConstantValue::YuvCsc(_) => ("0".to_string(), Precedence::Primary),
            ConstantValue::Composite(elements) => (
                format!(
                    "{type_info}({})",
                    elements
                        .iter()
                        .map(|element| self.constants[element].text.as_str())
                        .collect::<Vec<_>>()
                        .join(", ")
                ),
                Precedence::Primary,
            ),
        };
        self.constants.insert(id, WgslConstant { text: constant_text, precedence });
    }

    fn new_variable(&mut self, ir_meta: &IRMeta, id: VariableId, variable: &Variable) {
        self.shader_type = ir_meta.get_shader_type();

        let is_sampled_image =
            ir_meta.get_type(ir_meta.get_pointee_type(variable.type_id)).is_sampled_image();

        // Only block-backed uniforms (including `ANGLE_defaultUniformBlock` and `ANGLEUniforms`)
        // are emitted in the `uniform` address space; opaque uniforms are emitted in the `handle`
        // address space (`var`) and other non-block globals use `var<private>`.
        let is_uniform = variable.decorations.has(Decoration::Uniform)
            && has_decoration!(variable.decorations, Decoration::Block);

        let is_global = variable.is_interface_variable() || variable.scope == VariableScope::Global;

        let (name, sampler_name) = if is_sampled_image {
            debug_assert!(is_global);
            debug_assert!(!variable.name.name.is_empty());
            if variable.name.source == NameSource::Internal && variable.name.name == b"ANGLE_array"
            {
                let suffix =
                    variable.name.suffix.as_deref().expect(
                        "Internal error: Flattened sampler array element must have a suffix",
                    );
                let suffix = utils::display_name(suffix);
                (
                    format!("{ANGLE_ARRAY_TEXTURE_PREFIX}{suffix}"),
                    Some(format!("{ANGLE_ARRAY_SAMPLER_PREFIX}{suffix}")),
                )
            } else {
                let raw_name = Self::raw_sampler_name(&variable.name);
                (
                    format!("{ANGLE_TEXTURE_PREFIX}{raw_name}"),
                    Some(format!("{ANGLE_SAMPLER_PREFIX}{raw_name}")),
                )
            }
        } else if let Some(built_in) = variable.built_in {
            let built_in_name = match built_in {
                BuiltIn::Position => "gl_Position".to_string(),
                BuiltIn::FragCoord => "gl_FragCoord".to_string(),
                BuiltIn::FragColor => "gl_FragColor".to_string(),
                BuiltIn::FragDepth => "gl_FragDepth".to_string(),
                BuiltIn::FrontFacing => "gl_FrontFacing".to_string(),
                BuiltIn::PointCoord => "gl_PointCoord".to_string(),
                BuiltIn::VertexID => "gl_VertexID".to_string(),
                BuiltIn::InstanceID => "gl_InstanceID".to_string(),
                BuiltIn::VertexIndex => "gl_VertexIndex".to_string(),
                BuiltIn::InstanceIndex => "gl_InstanceIndex".to_string(),
                BuiltIn::GlobalInvocationID => "gl_GlobalInvocationID".to_string(),
                BuiltIn::LocalInvocationID => "gl_LocalInvocationID".to_string(),
                BuiltIn::WorkGroupID => "gl_WorkGroupID".to_string(),
                BuiltIn::LocalInvocationIndex => "gl_LocalInvocationIndex".to_string(),
                BuiltIn::NumWorkGroups => "gl_NumWorkGroups".to_string(),
                BuiltIn::SampleID => "gl_SampleID".to_string(),
                BuiltIn::SampleMask => "gl_SampleMask".to_string(),
                _ => "UnsupportedBuiltIn".to_string(),
            };
            (built_in_name, None)
        } else {
            (Self::name_str(&variable.name, TEMP_VARIABLE_PREFIX, id.id), None)
        };
        let type_info = &self.types[&variable.type_id];
        let mut decl_text = String::new();

        if is_global {
            if let Some(sampler_name) = &sampler_name {
                writeln!(
                    self.global_variables,
                    "{TEXTURE_SAMPLER_BINDING_MARKER} var {sampler_name} : sampler;"
                )
                .unwrap();
                write!(decl_text, "{TEXTURE_SAMPLER_BINDING_MARKER} ").unwrap();
            } else if is_uniform {
                // The driver uniforms block (`DRIVER_UNIFORMS_VAR_NAME`) is bound in its own
                // group (`DRIVER_UNIFORMS_BIND_GROUP` = 2). The default uniform block uses
                // bind group 0 at binding 0 (vertex) or 1 (fragment), matching the WebGPU
                // backend's default uniform bind group layout.
                let (bind_group, binding_val) = if name.as_bytes() == DRIVER_UNIFORMS_VAR_NAME {
                    (DRIVER_UNIFORMS_BIND_GROUP, 0)
                } else if name.as_bytes() == DEFAULT_UNIFORM_BLOCK_INSTANCE_NAME {
                    let default_uniform_binding = if self.shader_type == ShaderType::Vertex {
                        DEFAULT_VERTEX_UNIFORM_BLOCK_BINDING
                    } else {
                        DEFAULT_FRAGMENT_UNIFORM_BLOCK_BINDING
                    };
                    (DEFAULT_UNIFORM_BLOCK_BIND_GROUP, default_uniform_binding)
                } else {
                    unimplemented!()
                };
                write!(decl_text, "@group({bind_group}) @binding({binding_val}) ").unwrap();
            }

            let address_space = if is_sampled_image {
                "var"
            } else if is_uniform {
                "var<uniform>"
            } else {
                "var<private>"
            };
            if let Some(init) = variable.initializer
                && !is_uniform
            {
                let init_expr = &self.constants[&init].text;
                write!(decl_text, "{address_space} {name} : {type_info} = {init_expr};").unwrap();
            } else {
                write!(decl_text, "{address_space} {name} : {type_info};").unwrap();
            }
            self.global_variables.push_str(&decl_text);
            self.global_variables.push('\n');

            // Record pipeline inputs and outputs
            if !is_uniform {
                if let Some(built_in) = variable.built_in {
                    match (built_in, self.shader_type) {
                        (BuiltIn::Position, ShaderType::Vertex) => {
                            // WGSL only allows @invariant on the vertex position output.
                            let annotation = if variable.decorations.has(Decoration::Invariant) {
                                "@builtin(position) @invariant".to_string()
                            } else {
                                Self::builtin_annotation_str(built_in)
                            };
                            self.pipeline_outputs.push(PipelineVar {
                                name: name.clone(),
                                type_str: type_info.clone(),
                                annotation,
                                built_in: Some(built_in),
                            });
                        }
                        (BuiltIn::FragDepth, ShaderType::Fragment) => {
                            self.pipeline_outputs.push(PipelineVar {
                                name: name.clone(),
                                type_str: type_info.clone(),
                                annotation: Self::builtin_annotation_str(built_in),
                                built_in: Some(built_in),
                            });
                        }
                        (BuiltIn::FragColor, ShaderType::Fragment) => {
                            self.pipeline_outputs.push(PipelineVar {
                                name: name.clone(),
                                type_str: type_info.clone(),
                                annotation: "@location(0)".to_string(),
                                built_in: Some(built_in),
                            });
                        }
                        (BuiltIn::FragCoord | BuiltIn::FrontFacing, ShaderType::Fragment) => {
                            self.pipeline_inputs.push(PipelineVar {
                                name: name.clone(),
                                type_str: type_info.clone(),
                                annotation: Self::builtin_annotation_str(built_in),
                                built_in: Some(built_in),
                            });
                        }
                        (
                            BuiltIn::VertexIndex
                            | BuiltIn::VertexID
                            | BuiltIn::InstanceIndex
                            | BuiltIn::InstanceID,
                            ShaderType::Vertex,
                        ) => {
                            self.pipeline_inputs.push(PipelineVar {
                                name: name.clone(),
                                type_str: "u32".to_string(),
                                annotation: Self::builtin_annotation_str(built_in),
                                built_in: Some(built_in),
                            });
                        }
                        _ => {}
                    }
                } else if variable.is_interface_variable()
                    && !variable.decorations.has(Decoration::Uniform)
                {
                    let is_in = variable.decorations.has(Decoration::Input)
                        || (self.shader_type == ShaderType::Vertex
                            && !variable.decorations.has(Decoration::Output));
                    let is_out = variable.decorations.has(Decoration::Output)
                        || (self.shader_type == ShaderType::Fragment
                            && !variable.decorations.has(Decoration::Input));
                    if is_in {
                        self.pipeline_inputs.push(PipelineVar {
                            name: name.clone(),
                            type_str: type_info.clone(),
                            annotation: "@location(@@@@@@)".to_string(),
                            built_in: None,
                        });
                    } else if is_out {
                        self.pipeline_outputs.push(PipelineVar {
                            name: name.clone(),
                            type_str: type_info.clone(),
                            annotation: "@location(@@@@@@)".to_string(),
                            built_in: None,
                        });
                    }
                }
            }
        } else if let Some(init) = variable.initializer {
            let init_expr = &self.constants[&init].text;
            write!(decl_text, "var {name} : {type_info} = {init_expr};").unwrap();
        } else {
            write!(decl_text, "var {name} : {type_info};").unwrap();
        }

        self.variables.insert(
            id,
            WgslVariable {
                declaration_text: decl_text,
                name,
                sampler_name,
                type_id: variable.type_id,
                skip_declaration: is_global,
                is_pointer_param: false,
            },
        );
    }

    fn new_function(&mut self, _ir_meta: &IRMeta, id: FunctionId, function: &Function) {
        let return_type = &self.types[&function.return_type_id];
        let name = Self::name_str(&function.name, TEMP_FUNCTION_PREFIX, id.id);
        let ret_str = if function.return_type_id == TYPE_ID_VOID {
            "".to_string()
        } else {
            format!(" -> {return_type}")
        };

        let mut param_is_pointer = Vec::with_capacity(function.params.len());
        let mut param_decls = Vec::with_capacity(function.params.len());
        for param in &function.params {
            let is_ptr = param.direction != FunctionParamDirection::Input;
            param_is_pointer.push(is_ptr);
            let param_var = self.variables.get_mut(&param.variable_id).unwrap();
            param_var.is_pointer_param = is_ptr;
            let type_info = &self.types[&param_var.type_id];
            param_decls.push(if is_ptr {
                format!("{}: ptr<function, {type_info}>", param_var.name)
            } else {
                format!("{}: {type_info}", param_var.name)
            });
        }
        let params_str = param_decls.join(", ");

        let declaration_text = format!("fn {name}({params_str}){ret_str}");
        self.functions.insert(id, WgslFunction { declaration_text, name, param_is_pointer });
    }

    fn global_scope(&mut self, ir_meta: &IRMeta) {
        // Scan global variables once to identify all struct types (including nested structs)
        // used by `std140` uniform interface blocks; `std430` blocks (such as
        // `ANGLE_defaultUniformBlock`) already match WGSL's `uniform` address space layout.
        for &var_id in ir_meta.all_global_variables() {
            let var = ir_meta.get_variable(var_id);
            if var.decorations.has(Decoration::Uniform) {
                if has_decoration!(var.decorations, Decoration::Block) {
                    if !var.decorations.has(Decoration::Block(BlockStorage::Std430)) {
                        self.mark_std140_uniform_struct(ir_meta, var.type_id);
                    }
                } else {
                    // All gatherable default uniforms have been moved into
                    // `ANGLE_defaultUniformBlock` by `gather_default_uniforms`. Any remaining
                    // non-block `Uniform` global must be an inactive variable or an opaque
                    // uniform.
                    let base_type = ir_meta.get_type(
                        ir_meta.get_base_element_type(ir_meta.get_pointee_type(var.type_id)),
                    );
                    debug_assert!(
                        var.is_dead_code_eliminated
                            || ir_meta.get_type(var.type_id).is_dead_code_eliminated()
                            || base_type.is_opaque()
                    );
                }
            }
        }

        // Emit WGSL `struct` declarations now that `self.std140_uniform_structs` and `self.types`
        // are populated.
        for (id, type_info) in ir_meta.all_types().iter().enumerate() {
            if type_info.is_dead_code_eliminated() {
                continue;
            }
            let id = TypeId { id: id as u32 };
            if let Type::Struct(_name, fields, _) = type_info {
                let is_std140_uniform = self.std140_uniform_structs.contains(&id);
                let struct_name = &self.types[&id];

                let mut struct_def = format!(
                    "struct {struct_name}
{{
"
                );
                let mut prev_was_struct = false;
                for (i, field) in fields.iter().enumerate() {
                    let field_info = ir_meta.get_type(field.type_id);
                    let is_struct_field = field_info.is_struct()
                        || (field_info.is_array()
                            && ir_meta
                                .get_type(field_info.get_element_type_id().unwrap())
                                .is_struct());
                    let is_array_field = field_info.is_array();

                    let field_type_str = &self.types[&field.type_id];

                    // In GLSL `std140` layout, struct types and array types are aligned to 16
                    // bytes, and a struct's size is rounded up to a multiple of 16 bytes so the
                    // member immediately following a struct also starts on a 16-byte boundary.
                    // WGSL's `uniform` address space requires explicit `@align(16)` annotations to
                    // match these `std140` alignment rules (as well as on the first field).
                    let align_attr = if is_std140_uniform {
                        if i == 0 || is_struct_field || is_array_field || prev_was_struct {
                            "@align(16) "
                        } else {
                            ""
                        }
                    } else {
                        ""
                    };

                    let field_name =
                        Self::name_str(&field.name, TEMP_STRUCT_FIELD_PREFIX, i as u32);

                    writeln!(struct_def, "  {align_attr}{field_name} : {field_type_str},").unwrap();
                    prev_was_struct = is_struct_field;
                }
                struct_def.push_str(
                    "};

",
                );
                self.type_declarations.push_str(&struct_def);
            }
        }
    }

    fn begin_block(
        &mut self,
        _ir_meta: &IRMeta,
        variables: &[VariableId],
        for_loop_variable: Option<VariableId>,
    ) -> String {
        let mut block = String::new();
        for &id in variables {
            let var = &self.variables[&id];
            if !var.skip_declaration && for_loop_variable != Some(id) {
                writeln!(block, "{}", var.declaration_text).unwrap();
            }
        }
        block
    }

    fn merge_blocks(&mut self, blocks: Vec<String>) -> String {
        blocks.join("")
    }

    fn swizzle_single(&mut self, _block: &mut String, result: RegisterId, id: TypedId, index: u32) {
        let base = self.get_expr(id);
        let res_expr = format!(
            "{}.{}",
            base.precedence.parenthesize_if_needed(&base.text, Precedence::Primary),
            utils::get_swizzle(index)
        );
        self.expressions
            .insert(result, ExprInfo { text: res_expr, precedence: Precedence::Primary });
    }

    fn swizzle_multi(
        &mut self,
        _block: &mut String,
        result: RegisterId,
        id: TypedId,
        indices: &[u32],
    ) {
        let base = self.get_expr(id);
        let res_expr = format!(
            "{}.{}",
            base.precedence.parenthesize_if_needed(&base.text, Precedence::Primary),
            utils::get_swizzle_multi(indices)
        );
        self.expressions
            .insert(result, ExprInfo { text: res_expr, precedence: Precedence::Primary });
    }

    fn index(&mut self, _block: &mut String, result: RegisterId, id: TypedId, index: TypedId) {
        let base = self.get_expr(id);
        let idx = self.get_expr(index);

        self.expressions.insert(
            result,
            ExprInfo {
                text: format!(
                    "{}[{}]",
                    base.precedence.parenthesize_if_needed(&base.text, Precedence::Primary),
                    idx.text
                ),
                precedence: Precedence::Primary,
            },
        );
    }

    fn select_field(
        &mut self,
        _block: &mut String,
        result: RegisterId,
        id: TypedId,
        index: u32,
        field: &Field,
    ) {
        let base = self.get_expr(id);
        let field_name = if field.built_in.is_some() {
            panic!("Internal error: Unsupported gl_PerVertex")
        } else {
            Self::name_str(&field.name, TEMP_STRUCT_FIELD_PREFIX, index)
        };

        let text = format!(
            "{}.{field_name}",
            base.precedence.parenthesize_if_needed(&base.text, Precedence::Primary)
        );
        self.expressions.insert(result, ExprInfo { text, precedence: Precedence::Primary });
    }

    fn construct_single(
        &mut self,
        _block: &mut String,
        result: RegisterId,
        type_id: TypeId,
        id: TypedId,
    ) {
        let type_name = Self::basic_type_str(type_id);
        let expr = self.get_expression(id);
        self.expressions.insert(
            result,
            ExprInfo { text: format!("{type_name}({expr})"), precedence: Precedence::Primary },
        );
    }

    fn construct_multi(
        &mut self,
        _block: &mut String,
        result: RegisterId,
        type_id: TypeId,
        ids: &[TypedId],
    ) {
        let type_name =
            self.types.get(&type_id).cloned().unwrap_or_else(|| Self::basic_type_str(type_id));
        let args = self.get_expressions(ids);
        self.expressions.insert(
            result,
            ExprInfo { text: format!("{type_name}({args})"), precedence: Precedence::Primary },
        );
    }

    fn load(&mut self, _block: &mut String, result: RegisterId, pointer: TypedId) {
        // Composite accesses on `ptr<function, T>` parameters (`p.field`, `p[i]`, `p.x`) use
        // WGSL's core `pointer_composite_access` directly without dereferencing; only whole-pointer
        // loads require `*p`.
        //
        // `*p` is a WGSL unary expression, so it gets `Precedence::Unary`: postfix operations on
        // the loaded value (`Extract*`) parenthesize it as `(*p).field`, `(*p)[i]` and `(*p).x`,
        // while unary and binary operators bind it directly (`-*p`, `*p * *q`).
        let expr = match &pointer.id {
            Id::Variable(var_id) if self.variables[var_id].is_pointer_param => ExprInfo {
                text: format!("*{}", self.variables[var_id].name),
                precedence: Precedence::Unary,
            },
            _ => self.get_expr(pointer),
        };
        self.expressions.insert(result, expr);
    }

    fn store(&mut self, block: &mut String, pointer: TypedId, value: TypedId) {
        let ptr_expr = match &pointer.id {
            Id::Variable(var_id) if self.variables[var_id].is_pointer_param => {
                format!("*{}", self.variables[var_id].name)
            }
            _ => self.get_expression(pointer),
        };
        let val_expr = self.get_expression(value);
        writeln!(block, "{ptr_expr} = {val_expr};").unwrap();
    }

    fn call(
        &mut self,
        block: &mut String,
        result: Option<RegisterId>,
        function_id: FunctionId,
        params: &[TypedId],
        has_side_effect_with_unused_result: bool,
    ) {
        let call_expr = {
            let func = &self.functions[&function_id];
            let mut arg_strings = Vec::with_capacity(params.len());
            for (i, &param) in params.iter().enumerate() {
                if func.param_is_pointer[i] {
                    // `IRMeta::get_validator_options().call_out_args_are_unaliased_locals`
                    // guarantees `out`/`inout` operands are whole local variables or parameters
                    // (`util::is_whole_unaliased_local_out_arg`).
                    let Id::Variable(var_id) = &param.id else {
                        unreachable!("Internal error: out/inout argument must be a variable");
                    };
                    let var = &self.variables[var_id];
                    arg_strings.push(if var.is_pointer_param {
                        var.name.clone()
                    } else {
                        format!("&{}", var.name)
                    });
                } else {
                    // `in` operands may remain pointers to l-values; dereference whole pointer
                    // parameters since WGSL does not auto-load `ptr<function, T>` (unlike
                    // composite accesses via `pointer_composite_access`).
                    arg_strings.push(match &param.id {
                        Id::Variable(var_id) if self.variables[var_id].is_pointer_param => {
                            format!("*{}", self.variables[var_id].name)
                        }
                        _ => self.get_expression(param),
                    });
                }
            }
            format!("{}({})", func.name, arg_strings.join(", "))
        };
        if let Some(res) = result {
            if has_side_effect_with_unused_result {
                writeln!(block, "{call_expr};").unwrap();
            } else {
                self.expressions
                    .insert(res, ExprInfo { text: call_expr, precedence: Precedence::Primary });
            }
        } else {
            writeln!(block, "{call_expr};").unwrap();
        }
    }

    fn unary(
        &mut self,
        block: &mut String,
        result: RegisterId,
        unary_op: UnaryOpCode,
        id: TypedId,
        has_side_effect_with_unused_result: bool,
    ) {
        let expr = self.get_expr(id);
        let (res_expr, precedence) = match unary_op {
            UnaryOpCode::Normalize => {
                if id.type_id.is_vector() {
                    (format!("normalize({})", expr.text), Precedence::Primary)
                } else {
                    (format!("sign({})", expr.text), Precedence::Primary)
                }
            }
            UnaryOpCode::Negate => {
                if id.type_id.is_matrix() {
                    // WGSL unary `-` is only defined on scalars and vectors; negate matrices
                    // via scalar multiplication by `-1.0`, which flips each component's sign bit
                    // (including `-0.0`) with no precision loss.
                    BinaryOpInfo::new("*", Precedence::Multiplicative).format_expr(
                        &expr.text,
                        expr.precedence,
                        "-1.0",
                        Precedence::Negate,
                    )
                } else {
                    let inner =
                        expr.precedence.parenthesize_if_needed(&expr.text, Precedence::Unary);
                    if id.type_id.get_scalar_type() == Some(TYPE_ID_UINT) {
                        // WGSL unary `-` is only defined on signed integers and floats; emulate
                        // GLSL modular unsigned negation via subtraction from 0u.
                        (format!("(0u - {inner})"), Precedence::Primary)
                    } else {
                        (format!("-{inner}"), Precedence::Negate)
                    }
                }
            }
            UnaryOpCode::LogicalNot | UnaryOpCode::Not => (
                format!(
                    "!{}",
                    expr.precedence.parenthesize_if_needed(&expr.text, Precedence::Unary)
                ),
                Precedence::Unary,
            ),
            UnaryOpCode::BitwiseNot => (
                format!(
                    "~{}",
                    expr.precedence.parenthesize_if_needed(&expr.text, Precedence::Unary)
                ),
                Precedence::Unary,
            ),
            UnaryOpCode::FloatBitsToInt
            | UnaryOpCode::FloatBitsToUint
            | UnaryOpCode::IntBitsToFloat
            | UnaryOpCode::UintBitsToFloat => {
                let elem = match unary_op {
                    UnaryOpCode::FloatBitsToInt => "i32",
                    UnaryOpCode::FloatBitsToUint => "u32",
                    _ => "f32",
                };
                let ty = if let Some(size) = id.type_id.get_vector_size() {
                    format!("vec{size}<{elem}>")
                } else {
                    elem.to_string()
                };
                (format!("bitcast<{ty}>({})", expr.text), Precedence::Primary)
            }
            UnaryOpCode::BitCount | UnaryOpCode::FindLSB | UnaryOpCode::FindMSB => {
                let fn_name = match unary_op {
                    UnaryOpCode::BitCount => "countOneBits",
                    UnaryOpCode::FindLSB => "firstTrailingBit",
                    _ => "firstLeadingBit",
                };
                if id.type_id.get_scalar_type() == Some(TYPE_ID_UINT) {
                    if let Some(size) = id.type_id.get_vector_size() {
                        (format!("vec{size}<i32>({fn_name}({}))", expr.text), Precedence::Primary)
                    } else {
                        (format!("i32({fn_name}({}))", expr.text), Precedence::Primary)
                    }
                } else {
                    (format!("{fn_name}({})", expr.text), Precedence::Primary)
                }
            }
            UnaryOpCode::Isinf | UnaryOpCode::Isnan => {
                // WGSL has no isinf/isnan, and fast-math may fold `x != x`. Test the IEEE-754
                // exponent/mantissa bits directly: `(bitcast<u32>(x) & 0x7fffffffu) ==
                // 0x7f800000u` for isinf, `> 0x7f800000u` for isnan.
                let cmp = if unary_op == UnaryOpCode::Isinf { "==" } else { ">" };
                let uint_type = match id.type_id.get_vector_size() {
                    Some(size) => format!("vec{size}<u32>"),
                    None => "u32".to_string(),
                };
                let formatted = format!(
                    "(bitcast<{uint_type}>({}) & {uint_type}(0x7fffffffu)) {cmp} \
                     {uint_type}(0x7f800000u)",
                    expr.text
                );
                (formatted, Precedence::Relational)
            }
            UnaryOpCode::Inverse => {
                (self.prelude.inverse_call(id.type_id, &expr.text), Precedence::Primary)
            }
            // `++`/`--` is rewritten by `rewrite_unsupported_operations`; the remaining unary ops
            // below are translated in subsequent commits.
            UnaryOpCode::PrefixIncrement
            | UnaryOpCode::PostfixIncrement
            | UnaryOpCode::PrefixDecrement
            | UnaryOpCode::PostfixDecrement
            | UnaryOpCode::ArrayLength
            | UnaryOpCode::InterpolateAtCentroid
            | UnaryOpCode::AtomicCounter
            | UnaryOpCode::AtomicCounterIncrement
            | UnaryOpCode::AtomicCounterDecrement
            | UnaryOpCode::ImageSize
            | UnaryOpCode::PixelLocalLoadANGLE => {
                (format!("UNIMPLEMENTED_OP({})", expr.text), Precedence::Primary)
            }
            _ => {
                let builtin = Self::unary_builtin_str(unary_op).unwrap_or_else(|| {
                    unreachable!("Internal error: Unhandled unary operator in WGSL codegen")
                });
                (format!("{builtin}({})", expr.text), Precedence::Primary)
            }
        };
        if has_side_effect_with_unused_result {
            writeln!(block, "{res_expr};").unwrap();
        }
        self.expressions.insert(result, ExprInfo { text: res_expr, precedence });
    }

    fn binary(
        &mut self,
        block: &mut String,
        result: RegisterId,
        binary_op: BinaryOpCode,
        lhs: TypedId,
        rhs: TypedId,
        has_side_effect_with_unused_result: bool,
    ) {
        let l = self.get_expr(lhs);
        let r = self.get_expr(rhs);
        let info = match binary_op {
            BinaryOpCode::Add => Some(BinaryOpInfo::new("+", Precedence::Additive)),
            BinaryOpCode::Sub => Some(BinaryOpInfo::new("-", Precedence::Additive)),
            BinaryOpCode::Mul
            | BinaryOpCode::VectorTimesScalar
            | BinaryOpCode::MatrixTimesScalar
            | BinaryOpCode::VectorTimesMatrix
            | BinaryOpCode::MatrixTimesVector
            | BinaryOpCode::MatrixTimesMatrix => {
                Some(BinaryOpInfo::new("*", Precedence::Multiplicative))
            }
            BinaryOpCode::Div => Some(BinaryOpInfo::new("/", Precedence::Multiplicative)),
            BinaryOpCode::IMod => Some(BinaryOpInfo::new("%", Precedence::Multiplicative)),
            BinaryOpCode::BitShiftLeft => Some(BinaryOpInfo::new("<<", Precedence::Shift)),
            BinaryOpCode::BitShiftRight => Some(BinaryOpInfo::new(">>", Precedence::Shift)),
            BinaryOpCode::LessThan | BinaryOpCode::LessThanVec => {
                Some(BinaryOpInfo::new("<", Precedence::Relational))
            }
            BinaryOpCode::GreaterThan | BinaryOpCode::GreaterThanVec => {
                Some(BinaryOpInfo::new(">", Precedence::Relational))
            }
            BinaryOpCode::LessThanEqual | BinaryOpCode::LessThanEqualVec => {
                Some(BinaryOpInfo::new("<=", Precedence::Relational))
            }
            BinaryOpCode::GreaterThanEqual | BinaryOpCode::GreaterThanEqualVec => {
                Some(BinaryOpInfo::new(">=", Precedence::Relational))
            }
            // Non-scalar `==` and `!=` are rewritten by `rewrite_unsupported_operations`.
            BinaryOpCode::Equal | BinaryOpCode::EqualVec => {
                Some(BinaryOpInfo::new("==", Precedence::Relational))
            }
            BinaryOpCode::NotEqual | BinaryOpCode::NotEqualVec | BinaryOpCode::LogicalXor => {
                Some(BinaryOpInfo::new("!=", Precedence::Relational))
            }
            BinaryOpCode::BitwiseOr => Some(BinaryOpInfo::new("|", Precedence::BitwiseOr)),
            BinaryOpCode::BitwiseXor => Some(BinaryOpInfo::new("^", Precedence::BitwiseXor)),
            BinaryOpCode::BitwiseAnd => Some(BinaryOpInfo::new("&", Precedence::BitwiseAnd)),
            _ => None,
        };

        let (res_expr, precedence) = if let Some(info) = info {
            info.format_expr(&l.text, l.precedence, &r.text, r.precedence)
        } else if let Some(fn_name) = Self::binary_builtin_str(binary_op) {
            (format!("{fn_name}({}, {})", l.text, r.text), Precedence::Primary)
        } else {
            match binary_op {
                BinaryOpCode::Dot => {
                    if lhs.type_id.is_vector() {
                        (format!("dot({}, {})", l.text, r.text), Precedence::Primary)
                    } else {
                        BinaryOpInfo::new("*", Precedence::Multiplicative).format_expr(
                            &l.text,
                            l.precedence,
                            &r.text,
                            r.precedence,
                        )
                    }
                }
                BinaryOpCode::Reflect => {
                    if lhs.type_id.is_vector() {
                        (format!("reflect({}, {})", l.text, r.text), Precedence::Primary)
                    } else {
                        (self.prelude.scalar_reflect_call(&l.text, &r.text), Precedence::Primary)
                    }
                }
                BinaryOpCode::Modf
                | BinaryOpCode::Frexp
                | BinaryOpCode::InterpolateAtSample
                | BinaryOpCode::InterpolateAtOffset
                | BinaryOpCode::AtomicAdd
                | BinaryOpCode::AtomicMin
                | BinaryOpCode::AtomicMax
                | BinaryOpCode::AtomicAnd
                | BinaryOpCode::AtomicOr
                | BinaryOpCode::AtomicXor
                | BinaryOpCode::AtomicExchange => {
                    // Placeholder for unsupported or unimplemented binary operations that are
                    // translated in subsequent commits.
                    (format!("UNIMPLEMENTED_OP({}, {})", l.text, r.text), Precedence::Primary)
                }
                _ => {
                    unreachable!(
                        "Internal error: Binary operators are handled by BinaryOpInfo above"
                    )
                }
            }
        };
        if has_side_effect_with_unused_result {
            writeln!(block, "{res_expr};").unwrap();
        } else {
            self.expressions.insert(result, ExprInfo { text: res_expr, precedence });
        }
    }

    fn built_in(
        &mut self,
        ir_meta: &IRMeta,
        block: &mut String,
        result: Option<RegisterId>,
        built_in_op: BuiltInOpCode,
        args: &[TypedId],
        has_side_effect_with_unused_result: bool,
    ) {
        let args_str = self.get_expressions(args);
        let res_expr = match built_in_op {
            BuiltInOpCode::ConvertFromUniformLayout => {
                let to_type_id = ir_meta.get_instruction(result.unwrap()).result.type_id;
                self.convert_from_uniform_layout(ir_meta, args_str, args[0].type_id, to_type_id)
            }
            BuiltInOpCode::Clamp => format!("clamp({args_str})"),
            BuiltInOpCode::Mix => {
                if args[2].type_id.get_scalar_type() == Some(TYPE_ID_BOOL) {
                    let x_str = self.get_expr(args[0]).text;
                    let y_str = self.get_expr(args[1]).text;
                    let a_str = self.get_expr(args[2]).text;
                    format!("select({x_str}, {y_str}, {a_str})")
                } else {
                    format!("mix({args_str})")
                }
            }
            BuiltInOpCode::BitfieldExtract => {
                let val_str = self.get_expr(args[0]).text;
                let off_str = self.get_expr(args[1]).text;
                let cnt_str = self.get_expr(args[2]).text;
                format!("extractBits({val_str}, u32({off_str}), u32({cnt_str}))")
            }
            BuiltInOpCode::BitfieldInsert => {
                let base_str = self.get_expr(args[0]).text;
                let ins_str = self.get_expr(args[1]).text;
                let off_str = self.get_expr(args[2]).text;
                let cnt_str = self.get_expr(args[3]).text;
                format!("insertBits({base_str}, {ins_str}, u32({off_str}), u32({cnt_str}))")
            }
            BuiltInOpCode::Smoothstep => format!("smoothstep({args_str})"),
            BuiltInOpCode::Fma => format!("fma({args_str})"),
            BuiltInOpCode::Faceforward => {
                if !args[0].type_id.is_vector() {
                    let n_str = self.get_expr(args[0]).text;
                    let i_str = self.get_expr(args[1]).text;
                    let nref_str = self.get_expr(args[2]).text;
                    self.prelude.scalar_faceforward_call(&n_str, &i_str, &nref_str)
                } else {
                    format!("faceForward({args_str})")
                }
            }
            BuiltInOpCode::Refract => {
                if !args[0].type_id.is_vector() {
                    let i_str = self.get_expr(args[0]).text;
                    let n_str = self.get_expr(args[1]).text;
                    let eta_str = self.get_expr(args[2]).text;
                    self.prelude.scalar_refract_call(&i_str, &n_str, &eta_str)
                } else {
                    format!("refract({args_str})")
                }
            }
            BuiltInOpCode::ModfFract => format!("modf({args_str}).fract"),
            BuiltInOpCode::ModfWhole => format!("modf({args_str}).whole"),
            BuiltInOpCode::FrexpFract => format!("frexp({args_str}).fract"),
            BuiltInOpCode::FrexpExp => format!("frexp({args_str}).exp"),
            _ => format!("/* UNIMPLEMENTED */({args_str})"),
        };

        if let Some(res) = result {
            if has_side_effect_with_unused_result {
                writeln!(block, "{res_expr};").unwrap();
            } else {
                self.expressions
                    .insert(res, ExprInfo { text: res_expr, precedence: Precedence::Primary });
            }
        } else {
            writeln!(block, "{res_expr};").unwrap();
        }
    }

    fn texture(
        &mut self,
        ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        sampler: TypedId,
        coord: TypedId,
        is_proj: bool,
        offset: Option<TypedId>,
    ) {
        // TODO(http://anglebug.com/575560156): Integer textures cannot use `textureSample*` and
        // need `textureLoad`.
        if self.shader_type == ShaderType::Fragment {
            self.emit_texture_sample_call(
                ir_meta,
                result,
                sampler,
                coord,
                is_proj,
                "textureSample",
                &[],
                &[],
                offset,
            );
        } else {
            // `textureSample` is fragment-only. Other stages sample the base level, as ESSL
            // specifies.
            self.emit_texture_sample_call(
                ir_meta,
                result,
                sampler,
                coord,
                is_proj,
                "textureSampleLevel",
                &[],
                &["0.0"],
                offset,
            );
        }
    }

    fn texture_compare(
        &mut self,
        _ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        _sampler: TypedId,
        _coord: TypedId,
        _compare: TypedId,
    ) {
        // Placeholder: texture lookup codegen is implemented in a later commit.
        self.expressions.insert(
            result,
            ExprInfo { text: "/* UNIMPLEMENTED */".to_string(), precedence: Precedence::Primary },
        );
    }

    fn texture_lod(
        &mut self,
        ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        sampler: TypedId,
        coord: TypedId,
        is_proj: bool,
        lod: TypedId,
        offset: Option<TypedId>,
    ) {
        let lod_expr = self.get_expression(lod);
        self.emit_texture_sample_call(
            ir_meta,
            result,
            sampler,
            coord,
            is_proj,
            "textureSampleLevel",
            &[],
            &[&lod_expr],
            offset,
        );
    }

    fn texture_compare_lod(
        &mut self,
        _ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        _sampler: TypedId,
        _coord: TypedId,
        _compare: TypedId,
        _lod: TypedId,
    ) {
        // Placeholder: texture lookup codegen is implemented in a later commit.
        self.expressions.insert(
            result,
            ExprInfo { text: "/* UNIMPLEMENTED */".to_string(), precedence: Precedence::Primary },
        );
    }

    fn texture_bias(
        &mut self,
        ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        sampler: TypedId,
        coord: TypedId,
        is_proj: bool,
        bias: TypedId,
        offset: Option<TypedId>,
    ) {
        let bias_expr = self.get_expression(bias);
        self.emit_texture_sample_call(
            ir_meta,
            result,
            sampler,
            coord,
            is_proj,
            "textureSampleBias",
            &[],
            &[&bias_expr],
            offset,
        );
    }

    fn texture_compare_bias(
        &mut self,
        _ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        _sampler: TypedId,
        _coord: TypedId,
        _compare: TypedId,
        _bias: TypedId,
    ) {
        // Placeholder: texture lookup codegen is implemented in a later commit.
        self.expressions.insert(
            result,
            ExprInfo { text: "/* UNIMPLEMENTED */".to_string(), precedence: Precedence::Primary },
        );
    }

    fn texture_grad(
        &mut self,
        ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        sampler: TypedId,
        coord: TypedId,
        is_proj: bool,
        dx: TypedId,
        dy: TypedId,
        offset: Option<TypedId>,
    ) {
        let dx_expr = self.get_expression(dx);
        let dy_expr = self.get_expression(dy);
        self.emit_texture_sample_call(
            ir_meta,
            result,
            sampler,
            coord,
            is_proj,
            "textureSampleGrad",
            &[],
            &[&dx_expr, &dy_expr],
            offset,
        );
    }

    fn texture_gather(
        &mut self,
        ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        sampler: TypedId,
        coord: TypedId,
        offset: Option<TypedId>,
    ) {
        // GLSL gathers component 0 by default; WGSL takes it explicitly.
        self.emit_texture_sample_call(
            ir_meta,
            result,
            sampler,
            coord,
            false,
            "textureGather",
            &["0"],
            &[],
            offset,
        );
    }

    fn texture_gather_component(
        &mut self,
        ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        sampler: TypedId,
        coord: TypedId,
        component: TypedId,
        offset: Option<TypedId>,
    ) {
        let component = self.get_expression(component);
        self.emit_texture_sample_call(
            ir_meta,
            result,
            sampler,
            coord,
            false,
            "textureGather",
            &[&component],
            &[],
            offset,
        );
    }

    fn texture_gather_ref(
        &mut self,
        _ir_meta: &IRMeta,
        _block: &mut String,
        result: RegisterId,
        _sampler: TypedId,
        _coord: TypedId,
        _refz: TypedId,
        _offset: Option<TypedId>,
    ) {
        // Placeholder: texture lookup codegen is implemented in a later commit.
        self.expressions.insert(
            result,
            ExprInfo { text: "/* UNIMPLEMENTED */".to_string(), precedence: Precedence::Primary },
        );
    }

    fn branch_discard(&mut self, block: &mut String) {
        writeln!(block, "discard;").unwrap();
    }

    fn branch_return(&mut self, block: &mut String, value: Option<TypedId>) {
        if let Some(val) = value {
            let expr = self.get_expression(val);
            writeln!(block, "return {expr};").unwrap();
        } else {
            writeln!(block, "return;").unwrap();
        }
    }

    fn branch_break(&mut self, block: &mut String) {
        writeln!(block, "break;").unwrap();
    }

    fn branch_continue(&mut self, block: &mut String) {
        writeln!(block, "continue;").unwrap();
    }

    fn branch_if(
        &mut self,
        block: &mut String,
        condition: TypedId,
        true_block: Option<String>,
        false_block: Option<String>,
    ) {
        let cond = self.get_expression(condition);
        writeln!(block, "if ({cond}) {{").unwrap();
        if let Some(tb) = true_block {
            block.push_str(&Self::indent_block(tb, 1));
        }
        if let Some(fb) = false_block
            && !fb.is_empty()
        {
            writeln!(block, "}} else {{").unwrap();
            block.push_str(&Self::indent_block(fb, 1));
        }
        writeln!(block, "}}").unwrap();
    }

    /// Emits a WGSL structured `loop { ... }` construct.
    ///
    /// In WGSL, `loop` is the canonical structured loop statement. It repeatedly executes its
    /// body until an explicit `break` (or `return`/`discard`) is encountered.
    /// For general loops (`OpCode::Loop`), `loop_condition_block` is placed at the head of the
    /// loop body and terminates with `branch_loop_if`, which evaluates the continuation condition
    /// and breaks out when false (`if (!cond) { break; }`).
    fn branch_loop(
        &mut self,
        block: &mut String,
        loop_condition_block: Option<String>,
        body_block: Option<String>,
    ) {
        writeln!(block, "loop {{").unwrap();
        if let Some(lcb) = loop_condition_block {
            block.push_str(&Self::indent_block(lcb, 1));
        }
        if let Some(bb) = body_block {
            block.push_str(&Self::indent_block(bb, 1));
        }
        writeln!(block, "}}").unwrap();
    }

    /// Emits a WGSL `loop { ... }` construct for a do-while loop.
    ///
    /// The body executes first, and the loop continuation condition (translated into
    /// a conditional break at the bottom of the body) breaks out of the loop when false.
    fn branch_do_loop(&mut self, block: &mut String, body_block: Option<String>) {
        writeln!(block, "loop {{").unwrap();
        if let Some(bb) = body_block {
            block.push_str(&Self::indent_block(bb, 1));
        }
        writeln!(block, "}}").unwrap();
    }

    fn branch_for_loop(
        &mut self,
        block: &mut String,
        info: &util::TrivialLoopInfo,
        body_block: Option<String>,
    ) {
        let var_name = &self.variables[&info.loop_variable].name;
        let init = &self.constants[&info.variable_initializer].text;
        let cond_op = match info.condition_op {
            BinaryOpCode::LessThan => "<",
            BinaryOpCode::LessThanEqual => "<=",
            BinaryOpCode::GreaterThan => ">",
            BinaryOpCode::GreaterThanEqual => ">=",
            BinaryOpCode::NotEqual => "!=",
            BinaryOpCode::Equal => "==",
            _ => unreachable!("Internal error: Unexpected condition operator in trivial for loop"),
        };
        let limit = &self.constants[&info.condition_comparator].text;
        let step_str = if let Some(step_id) = info.increment_step {
            let step = &self.constants[&step_id].text;
            if info.ascending {
                format!("{var_name} += {step}")
            } else {
                format!("{var_name} -= {step}")
            }
        } else if info.ascending {
            format!("{var_name} += 1")
        } else {
            format!("{var_name} -= 1")
        };

        writeln!(
            block,
            "for (var {var_name} = {init}; {var_name} {cond_op} {limit}; {step_str}) {{"
        )
        .unwrap();
        if let Some(bb) = body_block {
            block.push_str(&Self::indent_block(bb, 1));
        }
        writeln!(block, "}}").unwrap();
    }

    /// Emits a loop exit condition check (`if (!({cond})) { break; }`).
    ///
    /// This terminates a loop condition block, causing execution to break out of the
    /// enclosing WGSL `loop { ... }` whenever the loop continuation condition evaluates to false.
    fn branch_loop_if(&mut self, block: &mut String, condition: TypedId) {
        let cond = self.get_expression(condition);
        writeln!(block, "if (!({cond})) {{ break; }}").unwrap();
    }

    fn branch_switch(
        &mut self,
        block: &mut String,
        value: TypedId,
        case_ids: &[Option<ConstantId>],
        case_blocks: Vec<String>,
    ) {
        let val = self.get_expression(value);
        writeln!(block, "switch ({val}) {{").unwrap();

        // After transform::remove_switch_fall_through, only empty cases fall through.  They
        // are merged into the selectors of the next case.  Other cases always end in a branch, so
        // they are never empty.
        let mut selectors = Vec::new();
        let mut has_default = false;
        for (i, (case_body, &case_id)) in case_blocks.into_iter().zip(case_ids).enumerate() {
            if let Some(cid) = case_id {
                selectors.push(self.constants[&cid].text.clone());
            } else {
                has_default = true;
                selectors.push("default".to_string());
            }
            if case_body.is_empty() && i + 1 < case_ids.len() {
                continue;
            }

            if selectors.len() == 1 && case_id.is_none() {
                writeln!(block, "    default: {{").unwrap();
            } else {
                writeln!(block, "    case {}: {{", selectors.join(", ")).unwrap();
            }
            selectors.clear();
            block.push_str(&Self::indent_block(case_body, 2));
            writeln!(block, "    }}").unwrap();
        }

        if !has_default {
            writeln!(block, "    default: {{}}").unwrap();
        }

        writeln!(block, "}}").unwrap();
    }

    fn end_function(&mut self, block: String, id: FunctionId) {
        let func = &self.functions[&id];
        let decl = &func.declaration_text;
        let mut func_text = format!(
            "{decl}
{{
"
        );
        func_text.push_str(&Self::indent_block(block, 1));
        func_text.push_str(
            "}

",
        );
        self.function_declarations.push_str(&func_text);
    }
}

pub fn generate(ir: &mut IR, _options: &compile::Options) {
    let driver_uniforms = {
        let transform_options = transform::add_driver_uniforms::Options {
            // Only needed for SPIR-V
            add_transform_xy: false,
            add_xfb_emulation: false,
            // Only needed for MSL
            declare_as_struct: false,
            add_coverage_mask: false,
            add_opaque_zero: false,
        };
        transform::run!(add_driver_uniforms, ir, &transform_options)
    };

    {
        // Monomorphize functions accepting samplers, sampler arrays, or structs containing
        // samplers so every texture lookup references its concrete global sampler or array
        // variable directly (which also satisfies `rewrite_struct_samplers`,
        // `rewrite_array_of_array_of_opaque_uniforms`, and `wgsl::rewrite_sampler_arrays`).
        let transform_options = transform::monomorphize_unsupported_functions::Options {
            struct_containing_samplers: true,
            image: false,
            atomic_counter: false,
            array_of_array_of_sampler_or_image: false,
            pixel_local_storage: false,
            sampler: true,
        };
        transform::run!(monomorphize_unsupported_functions, ir, &transform_options);
    }

    let stats = util::gather_interface_variable_statistics(&ir.meta);

    // Must run after `monomorphize_unsupported_functions` (so sampler-in-struct parameters are
    // gone) and before `gather_default_uniforms` (which assumes no structs contain samplers).
    if stats.has_struct_uniform {
        transform::run!(
            rewrite_struct_samplers,
            ir,
            &transform::rewrite_struct_samplers::Options { name_by_path: false }
        );

        // Flatten multi-dimensional opaque uniform arrays (including arrays produced by
        // `rewrite_struct_samplers` for GLES2/3 arrays of structs containing sampler arrays) to 1D.
        transform::run!(rewrite_array_of_array_of_opaque_uniforms, ir);
    }

    // Split 1D sampler arrays into individual scalar globals.
    transform::run!(wgsl::rewrite_sampler_arrays, ir);

    // WGSL does not allow non-opaque variables in the `uniform` address space to be individual
    // globals; gather all non-opaque default uniforms into a single interface block.  The block
    // uses the std430 layout, which `ProgramWgpu` uses for the default uniforms of IR shaders.
    if stats.has_default_uniform {
        transform::run!(
            gather_default_uniforms,
            ir,
            &transform::gather_default_uniforms::Options {
                struct_name: DEFAULT_UNIFORM_BLOCK_STRUCT_NAME,
                instance_name: DEFAULT_UNIFORM_BLOCK_INSTANCE_NAME,
                block_storage: BlockStorage::Std430,
            }
        );
    }
    transform::run!(move_non_finite_global_initializers_to_main, ir);
    transform::run!(wgsl::rewrite_unsupported_operations, ir);
    // emulate_mutable_function_parameters has to run after rewrite_struct_samplers. Otherwise if
    // a struct-with-a-sampler is passed as a parameter, it's not legal to make a copy.
    transform::run!(wgsl::emulate_mutable_function_parameters, ir);
    // WGSL functions take `out` and `inout` parameters as `ptr<function, T>`.  This has to run
    // after emulate_mutable_function_parameters, so a written `in` parameter passed to an
    // `out`/`inout` parameter is already a local variable, and before flatten_shader_io, so shader
    // outputs passed to `out`/`inout` parameters are staged before they are flattened.
    transform::run!(stage_call_out_arguments, ir);
    transform::run!(remove_switch_fall_through, ir);
    transform::run!(wgsl::rewrite_uniform_layouts, ir);
    transform::run!(wgsl::apply_driver_uniforms, ir, &driver_uniforms);
    // WGSL only allows scalars and vectors as entry point inputs and outputs.
    transform::run!(wgsl::flatten_shader_io, ir);
}
