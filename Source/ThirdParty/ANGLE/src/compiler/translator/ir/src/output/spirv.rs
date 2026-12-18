// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

use crate::ir::*;
use crate::*;

// Names must match kDefaultUniformsBlockName in src/compiler/translator/spirv/TranslatorSPIRV.cpp
// until the IR port is complete.
//
// On the other hand, DEFAULT_UNIFORMS_VAR_NAME is immaterial.
pub const DEFAULT_UNIFORMS_BLOCK_NAME: &IrStr = b"defaultUniforms";
pub const DEFAULT_UNIFORMS_VAR_NAME: &IrStr = b"u";

pub fn generate(ir: &mut IR, options: &compile::Options) {
    {
        let transform_options = transform::monomorphize_unsupported_functions::Options {
            struct_containing_samplers: true,
            image: options.shader_version >= 310,
            atomic_counter: options.shader_version >= 310,
            array_of_array_of_sampler_or_image: options.shader_version >= 310,
            // Already done by common code.
            pixel_local_storage: false,
            sampler: false,
        };
        transform::run!(monomorphize_unsupported_functions, ir, &transform_options);
    }

    if options.ensure_loop_forward_progress {
        let transform_options = transform::ensure_loop_forward_progress::Options {
            // SPIR-V does not support BuiltInOpCode::LoopForwardProgress
            supports_loop_forward_progress_built_in: false,
        };
        transform::run!(ensure_loop_forward_progress, ir, &transform_options);
    }

    let stats = util::gather_interface_variable_statistics(&ir.meta);

    if stats.has_struct_uniform {
        transform::run!(
            rewrite_struct_samplers,
            ir,
            &transform::rewrite_struct_samplers::Options { name_by_path: false }
        );
    }
    transform::run!(rewrite_array_of_array_of_opaque_uniforms, ir);

    let driver_uniforms = {
        let transform_options = transform::add_driver_uniforms::Options {
            // Always declared for SPIR-V for simplicity, though used only with the
            // prefer_precomputed_vertex_transform option.
            add_transform_xy: true,
            // Only declared if transform feedback needs emulation
            add_xfb_emulation: options.add_vulkan_xfb_emulation_support_code,
            // Only needed for MSL
            declare_as_struct: false,
            add_coverage_mask: false,
            add_opaque_zero: false,
        };
        transform::run!(add_driver_uniforms, ir, &transform_options)
    };

    if stats.has_default_uniform {
        transform::run!(
            gather_default_uniforms,
            ir,
            &transform::gather_default_uniforms::Options {
                struct_name: DEFAULT_UNIFORMS_BLOCK_NAME,
                instance_name: DEFAULT_UNIFORMS_VAR_NAME,
                block_storage: BlockStorage::Std140,
            }
        );
    }

    match ir.meta.get_shader_type() {
        ShaderType::Vertex => {
            let transform_options =
                transform::spirv::vertex_pass1::Options { driver_uniforms: &driver_uniforms };
            transform::run!(spirv::vertex_pass1, ir, &transform_options);
            transform::run!(spirv::rewrite_depth_range, ir, &driver_uniforms);
        }
        ShaderType::TessellationControl
        | ShaderType::TessellationEvaluation
        | ShaderType::Geometry
        | ShaderType::Fragment => {
            transform::run!(spirv::rewrite_depth_range, ir, &driver_uniforms);
        }
        ShaderType::Compute => {}
    }

    if stats.has_r32f_image_uniform && options.emulate_r32f_image_atomic_exchange {
        transform::run!(spirv::rewrite_r32f_images, ir);
    }
}
