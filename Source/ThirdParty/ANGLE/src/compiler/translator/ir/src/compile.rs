// Copyright 2025 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// The compile process, including IR transformations and output generation.

use crate::ir::*;
use crate::*;

#[cxx::bridge(namespace = "sh::ir::ffi")]
mod ffi {
    // Matching ShShaderSpec
    #[derive(Copy, Clone)]
    #[repr(u32)]
    enum ShaderSpec {
        GLES2,
        WEBGL,
        GLES3,
        WEBGL2,
        GLES3_1,
        GLES3_2,
    }

    // Matching ShShaderOutput
    #[derive(Copy, Clone)]
    #[repr(u32)]
    enum OutputLanguage {
        Null,
        Essl300,
        Essl310,
        Essl320,
        Glsl150Core,
        Glsl330Core,
        Glsl400Core,
        Glsl410Core,
        Glsl420Core,
        Glsl430Core,
        Glsl440Core,
        Glsl450Core,
        Hlsl41,
        Spirv,
        Msl,
        Wgsl,
    }

    // List of enabled extensions
    struct ExtensionsEnabled {
        ANDROID_extension_pack_es31a: bool,
        ANGLE_base_vertex_base_instance_shader_builtin: bool,
        ANGLE_clip_cull_distance: bool,
        ANGLE_multi_draw: bool,
        ANGLE_shader_pixel_local_storage: bool,
        ANGLE_texture_multisample: bool,
        APPLE_clip_distance: bool,
        ARB_fragment_shader_interlock: bool,
        ARB_texture_rectangle: bool,
        ARM_shader_framebuffer_fetch: bool,
        ARM_shader_framebuffer_fetch_depth_stencil: bool,
        EXT_YUV_target: bool,
        EXT_blend_func_extended: bool,
        EXT_clip_cull_distance: bool,
        EXT_conservative_depth: bool,
        EXT_draw_buffers: bool,
        EXT_frag_depth: bool,
        EXT_fragment_shading_rate: bool,
        EXT_fragment_shading_rate_primitive: bool,
        EXT_geometry_shader: bool,
        EXT_gpu_shader5: bool,
        EXT_primitive_bounding_box: bool,
        EXT_separate_shader_objects: bool,
        EXT_shader_framebuffer_fetch: bool,
        EXT_shader_framebuffer_fetch_non_coherent: bool,
        EXT_shader_io_blocks: bool,
        EXT_shader_non_constant_global_initializers: bool,
        EXT_shader_texture_lod: bool,
        EXT_shadow_samplers: bool,
        EXT_tessellation_shader: bool,
        EXT_texture_buffer: bool,
        EXT_texture_cube_map_array: bool,
        EXT_texture_query_lod: bool,
        EXT_texture_shadow_lod: bool,
        INTEL_fragment_shader_ordering: bool,
        KHR_blend_equation_advanced: bool,
        NV_EGL_stream_consumer_external: bool,
        NV_fragment_shader_interlock: bool,
        NV_shader_noperspective_interpolation: bool,
        OES_EGL_image_external: bool,
        OES_EGL_image_external_essl3: bool,
        OES_geometry_shader: bool,
        OES_gpu_shader5: bool,
        OES_primitive_bounding_box: bool,
        OES_sample_variables: bool,
        OES_shader_image_atomic: bool,
        OES_shader_io_blocks: bool,
        OES_shader_multisample_interpolation: bool,
        OES_standard_derivatives: bool,
        OES_tessellation_shader: bool,
        OES_texture_3D: bool,
        OES_texture_buffer: bool,
        OES_texture_cube_map_array: bool,
        OES_texture_storage_multisample_2d_array: bool,
        OVR_multiview: bool,
        OVR_multiview2: bool,
    }

    // Limits corresponding to ShBuiltInResources
    struct Limits {
        max_draw_buffers: u32,
        max_dual_source_draw_buffers: u32,
        max_combined_draw_buffers_and_pixel_local_storage_planes: u32,
        min_point_size: f32,
        max_point_size: f32,
        max_expression_complexity: u32,
    }

    #[derive(Copy, Clone)]
    #[repr(u32)]
    enum PixelLocalStorageImpl {
        NotSupported,
        ImageLoadStore,
        FramebufferFetch,
    }

    #[derive(Copy, Clone, PartialEq)]
    #[repr(u32)]
    enum PixelLocalStorageSync {
        // Fragments cannot be ordered or synchronized.
        NotSupported,

        // Fragments are automatically raster-ordered and synchronized.
        Automatic,

        // Various shader interlock GLSL vendor extensions.
        FragmentShaderInterlockNV_GL,
        FragmentShaderOrderingINTEL_GL,
        // The ARB enum is used to include usage of SPV_EXT_fragment_shader_interlock in SPIR-V
        // generator.
        FragmentShaderInterlockARB_GL,

        // D3D shader interlock.
        RasterizerOrderViews_D3D,

        // Metal shader interlock.
        RasterOrderGroups_Metal,
    }

    #[derive(Copy, Clone)]
    struct PixelLocalStorageOptions {
        implementation: PixelLocalStorageImpl,
        // For ANGLE_shader_pixel_local_storage_coherent.
        fragment_sync: PixelLocalStorageSync,
        // Apple Silicon doesn't support image memory barriers, and many GL devices don't support
        // noncoherent framebuffer fetch. On these platforms, we simply ignore the "noncoherent"
        // PLS qualifier.
        supports_noncoherent: bool,
        // PixelLocalStorageImpl::ImageLoadStore only: Can we use rgba8/rgba8i/rgba8ui image
        // formats, or do we need to manually pack and unpack from r32i/r32ui?
        supports_native_rgba8_image_formats: bool,
    }

    struct CompileOptions {
        // Input shader and device properties:

        // The API version in which the shader is being compiled
        shader_spec: ShaderSpec,
        // The version of the input version
        shader_version: i32,
        // Extensions that were enabled, mostly useful for the GLSL/ESSL output to replicate them.
        extensions: ExtensionsEnabled,
        // Limits set by the API.
        limits: Limits,

        // Flags controlling the output:

        // What is the output of the compiler (SPIR-V, GLSL, WGSL, etc).
        output: OutputLanguage,
        // Whether this is an ES1 shader.  This is used while the output is AST.  Currently, the
        // ESSL output always matches the input shader version.  Once the ESSL output is made
        // independent (for example outputting ESSL 300 even if the input is ESSL 100), then the
        // _output_ version should be used by the generator.
        is_es1: bool,

        // Whether uninitialized local and global variables should be zero-initialized.
        initialize_uninitialized_variables: bool,
        // Whether loops can be used when zero-initializing variables.
        loops_allowed_when_initializing_variables: bool,
        // Whether non-const variables in global scope can have an initializer
        initializer_allowed_on_non_constant_global_variables: bool,
        // Work around driver bug where pack/unpack built-ins cannot consume/produce mediump vec4
        // without also truncating the uint.
        // Note: This is currently not a generalized workaround, just applied to Pixel Local
        // Storage emulation, but in theory it should be.
        pass_highp_to_pack_unorm_snorm_built_ins: bool,
        // Whether gl_ViewID_OVR and gl_InstanceID variables need to be emulated for multiview.
        emulate_instanced_multiview: bool,
        // Select viewport layer/index if ARB_shader_viewport_layer_array/NV_viewport_array2 is
        // used to implement multiview.  Requires emulate_instanced_multiview.
        select_viewport_layer_in_emulated_multiview: bool,
        // Whether gl_DrawID need to be emulated.
        emulate_draw_id: bool,
        // Whether gl_BaseVertex and gl_BaseInstance need to be emulated.
        emulate_base_vertex_instance: bool,
        // Whether gl_BaseVertex should be added to gl_VertexID as a driver bug workaround.  Only
        // effective if `emulate_base_vertex_instance`.
        add_base_vertex_to_vertex_id: bool,
        // If the flag is enabled, gl_PointSize is clamped to the maximum point size specified in
        // ShBuiltInResources in vertex shaders.
        clamp_point_size: bool,
        // Clamp gl_FragDepth to the range [0.0, 1.0].
        clamp_frag_depth: bool,
        // Whether lowp and mediump float uniforms should be translated as fp16.
        transform_float_uniform_to_fp16: bool,
        // Whether inactive variables should be removed, and of those, whether inactive fragments
        // outputs in particular should be removed too.
        remove_inactive_interface_variables: bool,
        retain_inactive_fragment_outputs: bool,
        // Whether vec and mat constructor args should be broken down into scalars.
        scalarize_vec_and_mat_constructor_args: bool,
        // Clamp non-constant indices to the bounds of the entity being indexed for robustness.
        clamp_indirect_indices: bool,
        // Whether ESSL300 fragment outputs should be expanded to vec4s.
        expand_fragment_outputs_to_vec4: bool,
        // Generate support code for emulating transform feedback in Vulkan transform feedback.
        add_vulkan_xfb_emulation_support_code: bool,
        // Add texelFetchOffset offsets to coordinates before fetching.
        rewrite_texel_fetch_offset: bool,
        // Emulate imageAtomicExchange on r32f images using r32ui images and bit casts.
        emulate_r32f_image_atomic_exchange: bool,

        // Whether the ANGLE_pixel_local_storage extension has been used and there are PLS uniforms
        // to rewrite.
        rewrite_pixel_local_storage: bool,
        pls_options: PixelLocalStorageOptions,

        // MSL: Ensure all loops execute side-effects or terminate.
        ensure_loop_forward_progress: bool,

        // ESSL workaround options:

        // Whether fragment outputs with implicit location should explicitly emit `location = 0`.
        always_specify_frag_out_location: bool,
        // Whether vertex shaders should scale `gl_Position.y` by `angle_ClipOrigin`.
        emulate_clip_origin: bool,
        // Whether 2-argument `atan(y, x)` calls should use an emulated helper function.
        emulate_atan2_float_function: bool,
    }

    // Matching sh::InterpolationType
    #[derive(Copy, Clone)]
    #[repr(u32)]
    enum Interpolation {
        Smooth,
        Flat,
        NoPerspective,
        Centroid,
        Sample,
        NoPerspectiveCentroid,
        NoPerspectiveSample,
    }

    // Matching sh::BlockLayoutType
    #[derive(Copy, Clone)]
    #[repr(u32)]
    enum BlockLayout {
        Std140,
        Std430,
        Packed,
        Shared,
    }

    // Matching sh::BlockType
    #[derive(Copy, Clone)]
    #[repr(u32)]
    enum BlockType {
        Uniform,
        Buffer,
    }

    // Corresponding to sh::ShaderVariable
    struct ShaderVariable {
        gl_type: u32,
        gl_precision: u32,
        name: Vec<u8>,
        mapped_name: Vec<u8>,

        // Used by varyings of struct type, or I/O blocks.
        struct_or_block_name: Vec<u8>,
        mapped_struct_or_block_name: Vec<u8>,
        fields: Vec<ShaderVariable>,

        // Outermost array size is stored at the end of the vector.
        array_sizes: Vec<u32>,

        static_use: bool,
        active: bool,

        // Only applies to I/O block fields:
        is_row_major: bool,

        // Varyings and fragment outputs:
        location: i32,
        // Distinguish between shader-specified location and implicitly-derived location
        is_location_implicit: bool,

        // Varyings:
        interpolation: Interpolation,
        is_invariant: bool,
        is_io_block: bool,
        is_patch: bool,

        // Uniforms:
        binding: i32,
        gl_image_unit_format: u32,
        offset: i32,
        raster_ordered: bool,
        readonly: bool,
        writeonly: bool,
        // If the variable is a sampler that has ever been statically used with texelFetch:
        texel_fetch_static_use: bool,
        // If the default uniform is given an fp16 type:
        is_float16: bool,

        // EXT_shader_framebuffer_fetch / KHR_blend_equation_advanced:
        is_fragment_inout: bool,

        // EXT_blend_func_extended:
        index: i32,

        // EXT_YUV_target:
        yuv: bool,

        // SPIR-V ID:
        id: u32,
    }

    // Corresponding to sh::InterfaceBlock
    struct InterfaceBlock {
        name: Vec<u8>,
        mapped_name: Vec<u8>,
        instance_name: Vec<u8>,

        fields: Vec<ShaderVariable>,

        static_use: bool,
        active: bool,

        array_size: u32,
        block_type: BlockType,
        block_layout: BlockLayout,
        binding: i32,

        // UBOs and SSBOs, used for linking only:
        is_row_major: bool,

        // SSBOs:
        readonly: bool,

        // SPIR-V ID:
        id: u32,
    }

    struct Output {
        // CXX does not support Rust enums with data payloads (tagged unions) across the FFI
        // boundary, so AST and text outputs are represented as separate fields. When generating
        // text source directly from IR (e.g. WGSL), `ast` is null and `output_source` is
        // populated; otherwise `ast` is non-null and `output_source` is empty.
        ast: *mut TIntermBlock,
        output_source: Vec<u8>,

        // Reflection info
        inputs: Vec<ShaderVariable>,
        outputs: Vec<ShaderVariable>,
        uniforms: Vec<ShaderVariable>,
        shared: Vec<ShaderVariable>,
        uniform_blocks: Vec<InterfaceBlock>,
        storage_blocks: Vec<InterfaceBlock>,
    }

    unsafe extern "C++" {
        include!("compiler/translator/ir/src/output/legacy.h");

        #[namespace = "sh"]
        type TCompiler = crate::output::legacy::ffi::TCompiler;

        #[namespace = "sh"]
        type TIntermBlock = crate::output::legacy::ffi::TIntermBlock;

        // Work around an issue similar to http://crbug.com/418073233 where the translator is
        // statically linked to both libGLESv2.so and angle_end2end_tests, and crossing the
        // C++->Rust boundary somehow jumps between the two copies, messing up global variables.
        #[namespace = "angle"]
        type PoolAllocator;

        include!("compiler/translator/ir/src/builder.rs.h");
        type IR = crate::ir::IR;

        include!("compiler/translator/ir/src/pool_alloc.h");
        fn initialize_global_pool_index(caller_id: usize) -> bool;
        fn free_global_pool_index(caller_id: usize);
        // SAFETY: Pointer must be obtained from C++ and passed back unmodified.
        unsafe fn set_global_pool_allocator(allocator: *mut PoolAllocator);
    }
    extern "Rust" {
        // SAFETY: Pointers must be obtained from C++ and passed back unmodified.
        unsafe fn generate_ast(
            mut ir: Box<IR>,
            compiler: *mut TCompiler,
            allocator: *mut PoolAllocator,
            options: &CompileOptions,
        ) -> Output;

        fn initialize_global_pool_index_workaround(caller_id: usize) -> bool;
        fn free_global_pool_index_workaround(caller_id: usize);
    }
}

pub use ffi::BlockLayout;
pub use ffi::BlockType;
pub use ffi::CompileOptions as Options;
pub use ffi::InterfaceBlock;
pub use ffi::Interpolation;
pub use ffi::OutputLanguage;
pub use ffi::PixelLocalStorageImpl;
pub use ffi::PixelLocalStorageOptions;
pub use ffi::PixelLocalStorageSync;
pub use ffi::ShaderSpec;
pub use ffi::ShaderVariable;

unsafe fn generate_ast(
    ir: Box<IR>,
    compiler: *mut ffi::TCompiler,
    allocator: *mut ffi::PoolAllocator,
    options: &Options,
) -> ffi::Output {
    // SAFETY: Pointer is obtained from C++ and passed back to it.
    unsafe { ffi::set_global_pool_allocator(allocator) };

    // Generator-specific transformations and codegen. WGSL generates source code directly from IR,
    // while other backends currently run IR transformations and use the common IR->AST generator.
    match options.output {
        OutputLanguage::Null => generate_null(ir, compiler, options),
        OutputLanguage::Essl300 | OutputLanguage::Essl310 | OutputLanguage::Essl320 => {
            #[cfg(angle_enable_essl)]
            {
                generate_essl(ir, compiler, options)
            }
            #[cfg(not(angle_enable_essl))]
            panic!("Internal error: ESSL generator is not built");
        }
        OutputLanguage::Glsl150Core
        | OutputLanguage::Glsl330Core
        | OutputLanguage::Glsl400Core
        | OutputLanguage::Glsl410Core
        | OutputLanguage::Glsl420Core
        | OutputLanguage::Glsl430Core
        | OutputLanguage::Glsl440Core
        | OutputLanguage::Glsl450Core => {
            #[cfg(angle_enable_glsl)]
            {
                generate_glsl(ir, compiler, options)
            }
            #[cfg(not(angle_enable_glsl))]
            panic!("Internal error: GLSL generator is not built");
        }
        OutputLanguage::Hlsl41 => {
            #[cfg(angle_enable_hlsl)]
            {
                generate_hlsl(ir, compiler, options)
            }
            #[cfg(not(angle_enable_hlsl))]
            panic!("Internal error: HLSL generator is not built");
        }
        OutputLanguage::Spirv => {
            #[cfg(angle_enable_spirv)]
            {
                generate_spirv(ir, compiler, options)
            }
            #[cfg(not(angle_enable_spirv))]
            panic!("Internal error: SPIR-V generator is not built");
        }
        OutputLanguage::Msl => {
            #[cfg(angle_enable_msl)]
            {
                generate_msl(ir, compiler, options)
            }
            #[cfg(not(angle_enable_msl))]
            panic!("Internal error: MSL generator is not built");
        }
        OutputLanguage::Wgsl => {
            #[cfg(angle_enable_wgsl)]
            {
                generate_wgsl(ir, options)
            }
            #[cfg(not(angle_enable_wgsl))]
            panic!("Internal error: WGSL generator is not built");
        }
        _ => panic!("Internal error: Invalid generator"),
    }
}

fn generate_null(mut ir: Box<IR>, compiler: *mut ffi::TCompiler, options: &Options) -> ffi::Output {
    pre_codegen_transforms(&mut ir, options);
    output::null::generate(&mut ir, options);
    generate_legacy_ast(ir, compiler, options)
}

#[cfg(angle_enable_essl)]
fn generate_essl(mut ir: Box<IR>, compiler: *mut ffi::TCompiler, options: &Options) -> ffi::Output {
    pre_codegen_transforms(&mut ir, options);
    output::essl::generate(&mut ir, options);
    generate_legacy_ast(ir, compiler, options)
}

#[cfg(angle_enable_glsl)]
fn generate_glsl(mut ir: Box<IR>, compiler: *mut ffi::TCompiler, options: &Options) -> ffi::Output {
    pre_codegen_transforms(&mut ir, options);
    output::glsl::generate(&mut ir, options);
    generate_legacy_ast(ir, compiler, options)
}

#[cfg(angle_enable_hlsl)]
fn generate_hlsl(mut ir: Box<IR>, compiler: *mut ffi::TCompiler, options: &Options) -> ffi::Output {
    pre_codegen_transforms(&mut ir, options);
    output::hlsl::generate(&mut ir, options);
    generate_legacy_ast(ir, compiler, options)
}

#[cfg(angle_enable_spirv)]
fn generate_spirv(
    mut ir: Box<IR>,
    compiler: *mut ffi::TCompiler,
    options: &Options,
) -> ffi::Output {
    pre_codegen_transforms(&mut ir, options);
    output::spirv::generate(&mut ir, options);
    generate_legacy_ast(ir, compiler, options)
}

#[cfg(angle_enable_msl)]
fn generate_msl(mut ir: Box<IR>, compiler: *mut ffi::TCompiler, options: &Options) -> ffi::Output {
    pre_codegen_transforms(&mut ir, options);
    output::msl::generate(&mut ir, options);
    generate_legacy_ast(ir, compiler, options)
}

#[cfg(angle_enable_wgsl)]
fn generate_wgsl(mut ir: Box<IR>, options: &Options) -> ffi::Output {
    pre_codegen_transforms(&mut ir, options);
    output::wgsl::generate(&mut ir, options);

    let mut wgsl_gen = output::wgsl::Generator::new();
    let (output_source, reflection_info) = generate_from_ast_target(ir, options, &mut wgsl_gen);
    build_output(reflection_info, std::ptr::null_mut(), output_source.into_bytes())
}

fn pre_codegen_transforms(ir: &mut IR, options: &Options) {
    // Apply transforms shared by multiple generators:
    common_pre_variable_collection_transforms(ir, options);
    collect_reflection_info(ir, options);
    common_post_variable_collection_transforms(ir, options);
}

fn generate_from_ast_target<T: ast::Target>(
    mut ir: Box<IR>,
    options: &Options,
    target: &mut T,
) -> (T::BlockResult, reflection::Info) {
    // Run dead-code elimination again before generating output, so that any stray instructions the
    // transformations might have left around are removed.
    transform::run!(dead_code_eliminate, &mut ir);

    let reflection_info = ir.meta.take_reflection_info();

    // Passes required before AST can be generated:
    transform::run!(dealias, &mut ir);
    let astify_options = transform::astify::Options {
        max_expression_complexity: options.limits.max_expression_complexity,
    };
    let uncached_registers_with_side_effect = transform::run!(astify, &mut ir, &astify_options);

    let mut generator = ast::Generator::new(*ir, uncached_registers_with_side_effect);
    (generator.generate(target), reflection_info)
}

fn generate_legacy_ast(
    ir: Box<IR>,
    compiler: *mut ffi::TCompiler,
    options: &Options,
) -> ffi::Output {
    let mut ast_gen = output::legacy::Generator::new(compiler, options);
    let (ast, reflection_info) = generate_from_ast_target(ir, options, &mut ast_gen);
    build_output(reflection_info, ast, IrString::new())
}

fn build_output(
    reflection_info: reflection::Info,
    ast: *mut ffi::TIntermBlock,
    output_source: IrString,
) -> ffi::Output {
    ffi::Output {
        ast,
        output_source,
        inputs: reflection_info.inputs,
        outputs: reflection_info.outputs,
        uniforms: reflection_info.uniforms,
        shared: reflection_info.shared,
        uniform_blocks: reflection_info.uniform_blocks,
        storage_blocks: reflection_info.storage_blocks,
    }
}

fn common_pre_variable_collection_transforms(ir: &mut IR, options: &Options) {
    // Turn |inout| variables that are never read from into |out| before collecting variables and
    // before PLS uses them.
    if ir.meta.get_shader_type() == ShaderType::Fragment
        && options.shader_version >= 300
        && (options.extensions.EXT_shader_framebuffer_fetch
            || options.extensions.EXT_shader_framebuffer_fetch_non_coherent)
    {
        transform::run!(remove_unused_framebuffer_fetch, ir);
    }

    // For now, rewrite pixel local storage before collecting variables or any operations on images.
    //
    // TODO(anglebug.com/40096838):
    //   Should this actually run after collecting variables?
    //   Do we need more introspection?
    //   Do we want to hide rewritten shader image uniforms from glGetActiveUniform?
    if options.rewrite_pixel_local_storage {
        // Remove PLS uniforms as function parameters to simplify transformations.  The rest of the
        // problematic args are handled later per output type.
        let transform_options = transform::monomorphize_unsupported_functions::Options {
            struct_containing_samplers: false,
            image: false,
            atomic_counter: false,
            array_of_array_of_sampler_or_image: false,
            pixel_local_storage: true,
            sampler: false,
        };
        transform::run!(monomorphize_unsupported_functions, ir, &transform_options);

        let transform_options = transform::rewrite_pixel_local_storage::Options {
            pls: options.pls_options,
            // PLS attachments are bound in reverse order from the rear.
            max_framebuffer_fetch_location: options
                .limits
                .max_combined_draw_buffers_and_pixel_local_storage_planes
                - 1,
            pass_highp_to_pack_unorm_snorm_built_ins: options
                .pass_highp_to_pack_unorm_snorm_built_ins,
        };
        transform::run!(rewrite_pixel_local_storage, ir, &transform_options);
    }

    if options.emulate_instanced_multiview
        && (options.extensions.OVR_multiview || options.extensions.OVR_multiview2)
    {
        let transform_options = transform::emulate_instanced_multiview::Options {
            shader_type: ir.meta.get_shader_type(),
            select_viewport_layer: options.select_viewport_layer_in_emulated_multiview,
        };
        transform::run!(emulate_instanced_multiview, ir, &transform_options);
    }

    let emulate_draw_id = options.emulate_draw_id && options.extensions.ANGLE_multi_draw;
    let emulate_base_vertex_instance = options.emulate_base_vertex_instance
        && options.extensions.ANGLE_base_vertex_base_instance_shader_builtin;
    if emulate_draw_id || emulate_base_vertex_instance {
        let transform_options = transform::emulate_multi_draw::Options {
            emulate_draw_id,
            emulate_base_vertex_instance,
            add_base_vertex_to_vertex_id: options.add_base_vertex_to_vertex_id,
        };
        transform::run!(emulate_multi_draw, ir, &transform_options);
    }

    if ir.meta.get_shader_type() == ShaderType::Fragment
        && options.shader_version == 100
        && options.extensions.EXT_draw_buffers
        && options.limits.max_draw_buffers > 1
    {
        // In WebGL2, gl_FragData has only one element.  But in WebGL2, EXT_draw_buffers is not a
        // supported extension.
        debug_assert!(options.shader_spec != ShaderSpec::WEBGL2);
        let transform_options = transform::broadcast_fragcolor::Options {
            max_draw_buffers: options.limits.max_draw_buffers,
            max_dual_source_draw_buffers: options.limits.max_dual_source_draw_buffers,
        };
        transform::run!(broadcast_fragcolor, ir, &transform_options);
    }

    // Sort uniforms based on their precisions and data types for better packing.
    transform::run!(sort_uniforms, ir);
}

fn collect_reflection_info(ir: &mut IR, options: &Options) {
    // Basic dead-code-elimination to avoid outputting variables, constants and types that are not
    // used by the shader.
    //
    // This is done before collecting reflection info so that as many interface
    // variables can be detected as inactive.  However, reflection info for inactive variables must
    // also be collected, so the transformation reports the set of active interface variables
    // without removing inactive ones.
    ir.meta.cache_built_in_static_use_before_dce();
    let active_interface_variables = transform::run!(dead_code_eliminate, ir);

    {
        let reflection_options = reflection::Options {
            is_es1: options.shader_version == 100,
            transform_float_uniform_to_fp16: options.transform_float_uniform_to_fp16,
        };
        ir.collect_reflection_info(&reflection_options, &active_interface_variables);
    }

    // Now that reflection info is collected, inactive interface variables can be pruned.
    //
    // Note that inactive outputs must be retained.  Imagine a situation where the VS doesn't write
    // to a varying but the FS reads from it.  This is allowed, though the value of the varying is
    // undefined.  If the varying is removed here, the situation is changed to VS not declaring the
    // varying, but the FS reading from it, which is not allowed.  That's why inactive shader
    // outputs are not removed.  Inactive fragment shader outputs can be removed though.
    //
    let shader_type = ir.meta.get_shader_type();
    let retain_inactive_outputs = !options.remove_inactive_interface_variables
        || options.retain_inactive_fragment_outputs
        || shader_type != ShaderType::Fragment;

    ir.meta.prune_global_variables(|variable_id, variable| {
        // Keep the variable if:
        //
        // * Not an interface variable, or
        // * Is active, or
        // * Is output and should be kept, or
        // * Is not built-in and options.remove_inactive_interface_variables is not set.
        //   * Inactive built-ins are always removed.
        //   * gl_Position is exceptionally retained so it can be zero-initialized.
        //   * gl_ClipDistance and gl_CullDistance are retained, as various AST transformations
        //     don't expect them to be pruned.
        !variable.is_interface_variable()
            || active_interface_variables.contains(&variable_id)
            || (retain_inactive_outputs && variable.decorations.has(Decoration::Output))
            || (!options.remove_inactive_interface_variables && !variable.is_built_in())
            || matches!(
                variable.built_in,
                Some(BuiltIn::Position) | Some(BuiltIn::ClipDistance) | Some(BuiltIn::CullDistance)
            )
    });
}

fn common_post_variable_collection_transforms(ir: &mut IR, options: &Options) {
    // Run after unused variables are removed, initialize local and output variables if necessary.
    if options.initialize_uninitialized_variables {
        let transform_options = transform::initialize_uninitialized_variables::Options {
            loops_allowed_when_initializing_variables: options
                .loops_allowed_when_initializing_variables,
            initializer_allowed_on_non_constant_global_variables: options
                .initializer_allowed_on_non_constant_global_variables,
        };
        transform::run!(initialize_uninitialized_variables, ir, &transform_options);
    }

    if options.clamp_point_size {
        transform::run!(
            clamp_point_size,
            ir,
            options.limits.min_point_size,
            options.limits.max_point_size,
        );
    }

    if options.clamp_frag_depth {
        transform::run!(clamp_frag_depth, ir);
    }

    if options.scalarize_vec_and_mat_constructor_args {
        transform::run!(scalarize_vec_and_mat_constructor_args, ir);
    }

    if options.clamp_indirect_indices {
        let transform_options = transform::localized_workarounds::Options {
            clamp_indirect_indices: options.clamp_indirect_indices,
            max_dual_source_draw_buffers: options.limits.max_dual_source_draw_buffers,
        };
        transform::run!(localized_workarounds, ir, &transform_options);
    }

    if options.expand_fragment_outputs_to_vec4 && options.shader_version >= 300 {
        debug_assert!(ir.meta.get_shader_type() == ShaderType::Fragment);
        transform::run!(expand_fragment_outputs_to_vec4, ir);
    }
}

fn initialize_global_pool_index_workaround(caller_id: usize) -> bool {
    ffi::initialize_global_pool_index(caller_id)
}
fn free_global_pool_index_workaround(caller_id: usize) {
    ffi::free_global_pool_index(caller_id);
}
