// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

use crate::ir::*;
use crate::*;

pub fn generate(ir: &mut IR, options: &compile::Options) {
    if options.ensure_loop_forward_progress {
        let transform_options = transform::ensure_loop_forward_progress::Options {
            // ESSL does not support BuiltInOpCode::LoopForwardProgress
            supports_loop_forward_progress_built_in: false,
        };
        transform::run!(ensure_loop_forward_progress, ir, &transform_options);
    }

    {
        let transform_options = transform::monomorphize_unsupported_functions::Options {
            struct_containing_samplers: true,
            image: options.shader_version >= 310,
            // rewrite_array_of_array_of_opaque_uniforms requires that arrays of arrays of opaque
            // uniforms are not passed to functions.
            atomic_counter: true,
            array_of_array_of_sampler_or_image: true,
            // Already done by common code.
            pixel_local_storage: false,
            sampler: false,
        };
        transform::run!(monomorphize_unsupported_functions, ir, &transform_options);
    }

    // Extract samplers out of structs to avoid driver bugs with samplers in structs.  The extracted
    // samplers are named after a hash of their path, so that the same uniform has the same name in
    // every shader stage.
    transform::run!(
        rewrite_struct_samplers,
        ir,
        &transform::rewrite_struct_samplers::Options { name_by_path: true }
    );
    // Flatten the arrays of arrays of opaque uniforms, which may have been produced by
    // rewrite_struct_samplers for samplers in arrays of structs and are not supported by ESSL 1.00
    // and 3.00.
    transform::run!(rewrite_array_of_array_of_opaque_uniforms, ir);
}
