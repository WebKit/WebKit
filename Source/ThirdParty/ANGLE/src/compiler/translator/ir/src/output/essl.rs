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
            atomic_counter: false,
            array_of_array_of_sampler_or_image: false,
            // Already done by common code.
            pixel_local_storage: false,
            sampler: false,
        };
        transform::run!(monomorphize_unsupported_functions, ir, &transform_options);
    }
}
