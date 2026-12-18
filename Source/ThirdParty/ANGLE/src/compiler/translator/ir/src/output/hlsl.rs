// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

use crate::ir::*;
use crate::*;

pub fn generate(ir: &mut IR, options: &compile::Options) {
    {
        let transform_options = transform::monomorphize_unsupported_functions::Options {
            struct_containing_samplers: true,
            // ESSL 310+ are not supported.
            image: false,
            atomic_counter: false,
            array_of_array_of_sampler_or_image: false,
            // Already done by common code.
            pixel_local_storage: false,
            sampler: false,
        };
        transform::run!(monomorphize_unsupported_functions, ir, &transform_options);
    }

    transform::run!(
        rewrite_struct_samplers,
        ir,
        &transform::rewrite_struct_samplers::Options { name_by_path: false }
    );

    if options.rewrite_texel_fetch_offset {
        let transform_options = transform::hlsl::pass1::Options {
            rewrite_texel_fetch_offset: options.rewrite_texel_fetch_offset,
        };
        transform::run!(hlsl::pass1, ir, &transform_options);
    }
}
