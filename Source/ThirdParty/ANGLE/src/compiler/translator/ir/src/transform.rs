// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
pub mod add_driver_uniforms;
pub mod astify;
pub mod broadcast_fragcolor;
pub mod clamp_frag_depth;
pub mod clamp_point_size;
pub mod dead_code_eliminate;
pub mod dealias;
pub mod emulate_instanced_multiview;
pub mod emulate_multi_draw;
pub mod ensure_loop_forward_progress;
pub mod expand_fragment_outputs_to_vec4;
pub mod gather_default_uniforms;
pub mod initialize_uninitialized_variables;
pub mod localized_workarounds;
pub mod monomorphize_unsupported_functions;
pub mod propagate_precision;
pub mod remove_unused_framebuffer_fetch;
pub mod rewrite_array_of_array_of_opaque_uniforms;
pub mod rewrite_pixel_local_storage;
pub mod rewrite_struct_samplers;
pub mod scalarize_vec_and_mat_constructor_args;
pub mod sort_uniforms;
pub mod stage_call_out_arguments;

#[cfg(any(angle_enable_msl, angle_enable_wgsl))]
pub mod move_non_finite_global_initializers_to_main;
#[cfg(any(angle_enable_hlsl, angle_enable_wgsl))]
pub mod remove_switch_fall_through;
#[cfg(any(angle_enable_glsl, angle_enable_hlsl))]
pub mod rewrite_texel_fetch_offset;

// Transformations that only a single code generator uses.
#[cfg(angle_enable_essl)]
pub mod essl {}
#[cfg(angle_enable_glsl)]
pub mod glsl {
    pub mod pass1;
}
#[cfg(any(angle_enable_essl, angle_enable_glsl))]
pub mod glsl_common {}
#[cfg(angle_enable_hlsl)]
pub mod hlsl {
    pub mod pass1;
}
#[cfg(angle_enable_msl)]
pub mod msl {}
#[cfg(angle_enable_spirv)]
pub mod spirv {
    pub mod rewrite_depth_range;
    pub mod rewrite_r32f_images;
    mod vertex_instance_id;
    pub mod vertex_pass1;
}
#[cfg(angle_enable_wgsl)]
pub mod wgsl {
    pub mod apply_driver_uniforms;
    pub mod emulate_mutable_function_parameters;
    pub mod flatten_shader_io;
    pub mod rewrite_sampler_arrays;
    pub mod rewrite_uniform_layouts;
    pub mod rewrite_unsupported_operations;
}

// Helper macro to run a transformation and automatically validate the IR afterwards
macro_rules! run {
    ($func:ident $(::$path:ident)*, $ir:expr $(, $params:expr)*$(,)*) => {
        {
            let result = $crate::transform::$func$(::$path)*::run($ir $(, $params)*);
            $crate::ir::validate!($ir, stringify!($func$(::$path)*));
            result
        }
    };
}
pub(crate) use run;
