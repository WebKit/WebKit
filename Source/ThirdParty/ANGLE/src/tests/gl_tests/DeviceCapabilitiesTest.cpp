//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// DeviceCapabilitiesTest.cpp:
//   Tests that the backends expose the same GL limits and extensions on the same GPU, and that
//   the maximum sizes and counts they advertise can be used.

#include "common/span.h"
#include "common/string_utils.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"
#include "util/EGLWindow.h"

#if defined(ANGLE_ENABLE_WGPU)
#    include <dawn/native/DawnNative.h>
#    include <webgpu/webgpu.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace angle;

namespace
{

enum class LimitType
{
    Integer,
    Float,
};

struct LimitInfo
{
    GLenum pname;
    const char *name;
    // The lowest client major version that has the limit.
    int clientMajorVersion;
    // The number of values that glGet*() returns.
    int count;
    LimitType type;
};

#define ANGLE_LIMIT(pname, clientMajorVersion, count, type) \
    {pname, #pname, clientMajorVersion, count, LimitType::type}

// The limits that the backends must agree on.
constexpr LimitInfo kLimits[] = {
    ANGLE_LIMIT(GL_MAX_TEXTURE_SIZE, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_CUBE_MAP_TEXTURE_SIZE, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_RENDERBUFFER_SIZE, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VIEWPORT_DIMS, 2, 2, Integer),
    ANGLE_LIMIT(GL_ALIASED_POINT_SIZE_RANGE, 2, 2, Float),
    ANGLE_LIMIT(GL_ALIASED_LINE_WIDTH_RANGE, 2, 2, Float),
    ANGLE_LIMIT(GL_MAX_VERTEX_ATTRIBS, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VERTEX_UNIFORM_VECTORS, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VARYING_VECTORS, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_FRAGMENT_UNIFORM_VECTORS, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_TEXTURE_IMAGE_UNITS, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, 2, 1, Integer),
    ANGLE_LIMIT(GL_MAX_3D_TEXTURE_SIZE, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_ARRAY_TEXTURE_LAYERS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_TEXTURE_LOD_BIAS, 3, 1, Float),
    ANGLE_LIMIT(GL_MAX_DRAW_BUFFERS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_COLOR_ATTACHMENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_SAMPLES, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_ELEMENTS_INDICES, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_ELEMENTS_VERTICES, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_ELEMENT_INDEX, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VERTEX_UNIFORM_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VERTEX_UNIFORM_BLOCKS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VERTEX_OUTPUT_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_FRAGMENT_UNIFORM_BLOCKS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_FRAGMENT_INPUT_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MIN_PROGRAM_TEXEL_OFFSET, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_PROGRAM_TEXEL_OFFSET, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_UNIFORM_BUFFER_BINDINGS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_UNIFORM_BLOCK_SIZE, 3, 1, Integer),
    ANGLE_LIMIT(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_COMBINED_UNIFORM_BLOCKS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_COMBINED_VERTEX_UNIFORM_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_COMBINED_FRAGMENT_UNIFORM_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_VARYING_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS, 3, 1, Integer),
    ANGLE_LIMIT(GL_MAX_SERVER_WAIT_TIMEOUT, 3, 1, Integer),
};

#undef ANGLE_LIMIT

struct LimitValue
{
    GLenum pname;
    double values[2];
};

// Extensions that only one backend can have, such as GL_ANGLE_variable_rasterization_rate_metal.
// They are left out when comparing the backends' extensions.
bool IsBackendSpecificExtension(const std::string &extension)
{
    return EndsWith(extension, "_metal") || EndsWith(extension, "_webgpu");
}

// GL limits and extensions of GPUs. An entry applies to every GPU whose name, as the Metal device
// and the WebGPU adapter report it, begins with gpuNamePrefix, so an entry can describe what a
// family of GPUs has in common. The limits of an entry with a longer prefix replace the ones of
// an entry with a shorter prefix, and the extensions are the ones of all the entries that apply.
// A GPU is known if an entry has its whole name. Every backend on a known GPU must expose exactly
// the limits and the extensions of the entries that apply to it.
struct DeviceCapabilities
{
    const char *gpuNamePrefix;
    Span<const LimitValue> limits;
    Span<const char *const> es2Extensions;
    Span<const char *const> es3Extensions;
};

constexpr LimitValue kAppleGPULimits[] = {
    {GL_MAX_TEXTURE_SIZE, {16384}},
    {GL_MAX_CUBE_MAP_TEXTURE_SIZE, {16384}},
    {GL_MAX_RENDERBUFFER_SIZE, {16384}},
    {GL_MAX_VIEWPORT_DIMS, {16384, 16384}},
    {GL_ALIASED_POINT_SIZE_RANGE, {1.0, 511.0}},
    {GL_ALIASED_LINE_WIDTH_RANGE, {1.0, 1.0}},
    {GL_MAX_VERTEX_ATTRIBS, {16}},
    {GL_MAX_VERTEX_UNIFORM_VECTORS, {1024}},
    {GL_MAX_FRAGMENT_UNIFORM_VECTORS, {1024}},
    {GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, {16}},
    {GL_MAX_TEXTURE_IMAGE_UNITS, {16}},
    {GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, {32}},
    {GL_MAX_3D_TEXTURE_SIZE, {2048}},
    {GL_MAX_ARRAY_TEXTURE_LAYERS, {2048}},
    {GL_MAX_TEXTURE_LOD_BIAS, {15.0}},
    {GL_MAX_DRAW_BUFFERS, {8}},
    {GL_MAX_COLOR_ATTACHMENTS, {8}},
    {GL_MAX_SAMPLES, {4}},
    {GL_MAX_ELEMENTS_INDICES, {2147483647}},
    {GL_MAX_ELEMENTS_VERTICES, {2147483647}},
    {GL_MAX_ELEMENT_INDEX, {4294967294}},
    {GL_MAX_VERTEX_UNIFORM_COMPONENTS, {4096}},
    {GL_MAX_VERTEX_UNIFORM_BLOCKS, {16}},
    {GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, {4096}},
    {GL_MAX_FRAGMENT_UNIFORM_BLOCKS, {16}},
    {GL_MIN_PROGRAM_TEXEL_OFFSET, {-8}},
    {GL_MAX_PROGRAM_TEXEL_OFFSET, {7}},
    {GL_MAX_UNIFORM_BUFFER_BINDINGS, {32}},
    {GL_MAX_UNIFORM_BLOCK_SIZE, {16384}},
    {GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, {16}},
    {GL_MAX_COMBINED_UNIFORM_BLOCKS, {32}},
    {GL_MAX_COMBINED_VERTEX_UNIFORM_COMPONENTS, {69632}},
    {GL_MAX_COMBINED_FRAGMENT_UNIFORM_COMPONENTS, {69632}},
    {GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS, {128}},
    {GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, {4}},
    {GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS, {4}},
    {GL_MAX_SERVER_WAIT_TIMEOUT, {0}},
};

constexpr const char *kAppleGPUES2Extensions[] = {
    "GL_AMD_performance_monitor",
    "GL_ANGLE_base_vertex_base_instance_shader_builtin",
    "GL_ANGLE_blob_cache",
    "GL_ANGLE_client_arrays",
    "GL_ANGLE_compressed_texture_etc",
    "GL_ANGLE_depth_texture",
    "GL_ANGLE_framebuffer_blit",
    "GL_ANGLE_framebuffer_multisample",
    "GL_ANGLE_get_serialized_context_string",
    "GL_ANGLE_get_tex_level_parameter",
    "GL_ANGLE_instanced_arrays",
    "GL_ANGLE_memory_size",
    "GL_ANGLE_pack_reverse_row_order",
    "GL_ANGLE_polygon_mode",
    "GL_ANGLE_program_binary_readiness_query",
    "GL_ANGLE_program_cache_control",
    "GL_ANGLE_provoking_vertex",
    "GL_ANGLE_request_extension",
    "GL_ANGLE_rgbx_internal_format",
    "GL_ANGLE_robust_client_memory",
    "GL_ANGLE_translated_shader_source",
    "GL_ANGLE_trim_memory",
    "GL_APPLE_clip_distance",
    "GL_ARM_rgba8",
    "GL_CHROMIUM_bind_generates_resource",
    "GL_CHROMIUM_bind_uniform_location",
    "GL_CHROMIUM_color_buffer_float_rgb",
    "GL_CHROMIUM_color_buffer_float_rgba",
    "GL_CHROMIUM_copy_texture",
    "GL_CHROMIUM_lose_context",
    "GL_EXT_base_instance",
    "GL_EXT_blend_func_extended",
    "GL_EXT_blend_minmax",
    "GL_EXT_clip_control",
    "GL_EXT_color_buffer_half_float",
    "GL_EXT_compressed_ETC1_RGB8_sub_texture",
    "GL_EXT_debug_label",
    "GL_EXT_debug_marker",
    "GL_EXT_depth_clamp",
    "GL_EXT_discard_framebuffer",
    "GL_EXT_disjoint_timer_query",
    "GL_EXT_draw_buffers",
    "GL_EXT_draw_elements_base_vertex",
    "GL_EXT_frag_depth",
    "GL_EXT_instanced_arrays",
    "GL_EXT_map_buffer_range",
    "GL_EXT_multisampled_render_to_texture",
    "GL_EXT_occlusion_query_boolean",
    "GL_EXT_polygon_offset_clamp",
    "GL_EXT_pvrtc_sRGB",
    "GL_EXT_read_format_bgra",
    "GL_EXT_robustness",
    "GL_EXT_sRGB",
    "GL_EXT_shader_texture_lod",
    "GL_EXT_texture_filter_anisotropic",
    "GL_EXT_texture_format_BGRA8888",
    "GL_EXT_texture_mirror_clamp_to_edge",
    "GL_EXT_texture_rg",
    "GL_EXT_texture_storage",
    "GL_IMG_texture_compression_pvrtc",
    "GL_KHR_debug",
    "GL_KHR_parallel_shader_compile",
    "GL_KHR_robustness",
    "GL_KHR_texture_compression_astc_ldr",
    "GL_KHR_texture_compression_astc_sliced_3d",
    "GL_MESA_framebuffer_flip_y",
    "GL_NV_fence",
    "GL_NV_framebuffer_blit",
    "GL_NV_pixel_buffer_object",
    "GL_OES_EGL_image",
    "GL_OES_EGL_sync",
    "GL_OES_compressed_ETC1_RGB8_texture",
    "GL_OES_depth24",
    "GL_OES_depth32",
    "GL_OES_depth_texture",
    "GL_OES_draw_elements_base_vertex",
    "GL_OES_element_index_uint",
    "GL_OES_fbo_render_mipmap",
    "GL_OES_get_program_binary",
    "GL_OES_mapbuffer",
    "GL_OES_packed_depth_stencil",
    "GL_OES_required_internalformat",
    "GL_OES_rgb8_rgba8",
    "GL_OES_standard_derivatives",
    "GL_OES_surfaceless_context",
    "GL_OES_texture_3D",
    "GL_OES_texture_float",
    "GL_OES_texture_half_float",
    "GL_OES_texture_half_float_linear",
    "GL_OES_texture_npot",
    "GL_OES_vertex_array_object",
};

constexpr const char *kAppleGPUES3Extensions[] = {
    "GL_AMD_performance_monitor",
    "GL_ANGLE_base_vertex_base_instance_shader_builtin",
    "GL_ANGLE_blob_cache",
    "GL_ANGLE_client_arrays",
    "GL_ANGLE_clip_cull_distance",
    "GL_ANGLE_compressed_texture_etc",
    "GL_ANGLE_depth_texture",
    "GL_ANGLE_framebuffer_blit",
    "GL_ANGLE_framebuffer_multisample",
    "GL_ANGLE_get_serialized_context_string",
    "GL_ANGLE_get_tex_level_parameter",
    "GL_ANGLE_instanced_arrays",
    "GL_ANGLE_memory_size",
    "GL_ANGLE_pack_reverse_row_order",
    "GL_ANGLE_polygon_mode",
    "GL_ANGLE_program_binary_readiness_query",
    "GL_ANGLE_program_cache_control",
    "GL_ANGLE_provoking_vertex",
    "GL_ANGLE_renderability_validation",
    "GL_ANGLE_request_extension",
    "GL_ANGLE_rgbx_internal_format",
    "GL_ANGLE_robust_client_memory",
    "GL_ANGLE_shader_pixel_local_storage",
    "GL_ANGLE_shader_pixel_local_storage_coherent",
    "GL_ANGLE_stencil_texturing",
    "GL_ANGLE_translated_shader_source",
    "GL_ANGLE_trim_memory",
    "GL_APPLE_clip_distance",
    "GL_ARM_rgba8",
    "GL_CHROMIUM_bind_generates_resource",
    "GL_CHROMIUM_bind_uniform_location",
    "GL_CHROMIUM_copy_texture",
    "GL_CHROMIUM_lose_context",
    "GL_EXT_base_instance",
    "GL_EXT_blend_func_extended",
    "GL_EXT_blend_minmax",
    "GL_EXT_clip_control",
    "GL_EXT_color_buffer_float",
    "GL_EXT_color_buffer_half_float",
    "GL_EXT_compressed_ETC1_RGB8_sub_texture",
    "GL_EXT_conservative_depth",
    "GL_EXT_debug_label",
    "GL_EXT_debug_marker",
    "GL_EXT_depth_clamp",
    "GL_EXT_discard_framebuffer",
    "GL_EXT_disjoint_timer_query",
    "GL_EXT_draw_buffers",
    "GL_EXT_draw_buffers_indexed",
    "GL_EXT_draw_elements_base_vertex",
    "GL_EXT_frag_depth",
    "GL_EXT_instanced_arrays",
    "GL_EXT_map_buffer_range",
    "GL_EXT_multisampled_render_to_texture",
    "GL_EXT_occlusion_query_boolean",
    "GL_EXT_polygon_offset_clamp",
    "GL_EXT_pvrtc_sRGB",
    "GL_EXT_read_format_bgra",
    "GL_EXT_render_snorm",
    "GL_EXT_robustness",
    "GL_EXT_sRGB",
    "GL_EXT_shader_texture_lod",
    "GL_EXT_texture_filter_anisotropic",
    "GL_EXT_texture_format_BGRA8888",
    "GL_EXT_texture_mirror_clamp_to_edge",
    "GL_EXT_texture_norm16",
    "GL_EXT_texture_rg",
    "GL_EXT_texture_sRGB_R8",
    "GL_EXT_texture_sRGB_RG8",
    "GL_EXT_texture_shadow_lod",
    "GL_EXT_texture_storage",
    "GL_IMG_texture_compression_pvrtc",
    "GL_KHR_debug",
    "GL_KHR_parallel_shader_compile",
    "GL_KHR_robustness",
    "GL_KHR_texture_compression_astc_ldr",
    "GL_KHR_texture_compression_astc_sliced_3d",
    "GL_MESA_framebuffer_flip_y",
    "GL_NV_fence",
    "GL_NV_framebuffer_blit",
    "GL_NV_pixel_buffer_object",
    "GL_NV_shader_noperspective_interpolation",
    "GL_OES_EGL_image",
    "GL_OES_EGL_sync",
    "GL_OES_compressed_ETC1_RGB8_texture",
    "GL_OES_depth24",
    "GL_OES_depth32",
    "GL_OES_depth_texture",
    "GL_OES_draw_buffers_indexed",
    "GL_OES_draw_elements_base_vertex",
    "GL_OES_element_index_uint",
    "GL_OES_fbo_render_mipmap",
    "GL_OES_get_program_binary",
    "GL_OES_mapbuffer",
    "GL_OES_packed_depth_stencil",
    "GL_OES_required_internalformat",
    "GL_OES_rgb8_rgba8",
    "GL_OES_sample_variables",
    "GL_OES_shader_multisample_interpolation",
    "GL_OES_standard_derivatives",
    "GL_OES_surfaceless_context",
    "GL_OES_texture_3D",
    "GL_OES_texture_float",
    "GL_OES_texture_half_float",
    "GL_OES_texture_half_float_linear",
    "GL_OES_texture_npot",
    "GL_OES_texture_stencil8",
    "GL_OES_vertex_array_object",
    "GL_QCOM_render_shared_exponent",
};

constexpr LimitValue kAppleA12ZGPULimits[] = {
    {GL_MAX_VARYING_VECTORS, {31}},
    {GL_MAX_VERTEX_OUTPUT_COMPONENTS, {124}},
    {GL_MAX_FRAGMENT_INPUT_COMPONENTS, {124}},
    {GL_MAX_VARYING_COMPONENTS, {124}},
};

constexpr LimitValue kAppleM4MaxLimits[] = {
    {GL_MAX_VARYING_VECTORS, {30}},
    {GL_MAX_VERTEX_OUTPUT_COMPONENTS, {120}},
    {GL_MAX_FRAGMENT_INPUT_COMPONENTS, {120}},
    {GL_MAX_VARYING_COMPONENTS, {120}},
};

constexpr const char *kAppleM4MaxES2Extensions[] = {
    "GL_ANGLE_texture_compression_dxt3",
    "GL_ANGLE_texture_compression_dxt5",
    "GL_EXT_float_blend",
    "GL_EXT_texture_compression_bptc",
    "GL_EXT_texture_compression_dxt1",
    "GL_EXT_texture_compression_rgtc",
    "GL_EXT_texture_compression_s3tc_srgb",
    "GL_KHR_texture_compression_astc_hdr",
    "GL_OES_texture_float_linear",
};

constexpr const char *kAppleM4MaxES3Extensions[] = {
    "GL_ANGLE_texture_compression_dxt3",
    "GL_ANGLE_texture_compression_dxt5",
    "GL_EXT_float_blend",
    "GL_EXT_texture_compression_bptc",
    "GL_EXT_texture_compression_dxt1",
    "GL_EXT_texture_compression_rgtc",
    "GL_EXT_texture_compression_s3tc_srgb",
    "GL_KHR_texture_compression_astc_hdr",
    "GL_OES_texture_float_linear",
};

constexpr DeviceCapabilities kKnownDeviceCapabilities[] = {
    {"Apple", kAppleGPULimits, kAppleGPUES2Extensions, kAppleGPUES3Extensions},
    {"Apple A12Z GPU", kAppleA12ZGPULimits, {}, {}},
    {"Apple M4 Max", kAppleM4MaxLimits, kAppleM4MaxES2Extensions, kAppleM4MaxES3Extensions},
};

bool IsKnownGPU(const std::string &gpuName)
{
    return std::any_of(std::begin(kKnownDeviceCapabilities), std::end(kKnownDeviceCapabilities),
                       [&](const DeviceCapabilities &capabilities) {
                           return gpuName == capabilities.gpuNamePrefix;
                       });
}

struct ExpectedCapabilities
{
    std::map<GLenum, const LimitValue *> limits;
    std::set<std::string> extensions;
};

// The limits and the extensions of the entries of kKnownDeviceCapabilities that apply to the GPU.
// If includeWholeName is false, leaves out the entry that has the whole name of the GPU.
ExpectedCapabilities GetExpectedCapabilities(const std::string &gpuName,
                                             int clientMajorVersion,
                                             bool includeWholeName)
{
    std::vector<const DeviceCapabilities *> applicable;
    for (const DeviceCapabilities &capabilities : kKnownDeviceCapabilities)
    {
        if (BeginsWith(gpuName, capabilities.gpuNamePrefix) &&
            (includeWholeName || gpuName != capabilities.gpuNamePrefix))
        {
            applicable.push_back(&capabilities);
        }
    }
    std::stable_sort(applicable.begin(), applicable.end(),
                     [](const DeviceCapabilities *a, const DeviceCapabilities *b) {
                         return strlen(a->gpuNamePrefix) < strlen(b->gpuNamePrefix);
                     });

    ExpectedCapabilities expected;
    for (const DeviceCapabilities *capabilities : applicable)
    {
        for (const LimitValue &limit : capabilities->limits)
        {
            expected.limits[limit.pname] = &limit;
        }
        for (const char *extension :
             clientMajorVersion >= 3 ? capabilities->es3Extensions : capabilities->es2Extensions)
        {
            expected.extensions.insert(extension);
        }
    }
    return expected;
}

bool LimitEquals(const LimitValue &expected, const std::vector<double> &actual)
{
    for (size_t i = 0; i < actual.size(); ++i)
    {
        if (expected.values[i] != actual[i])
        {
            return false;
        }
    }
    return true;
}

class DeviceCapabilitiesTest : public ANGLETest<>
{
  protected:
    DeviceCapabilitiesTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    // The name of the GPU that the backend runs on, as the Metal device and the WebGPU adapter
    // report it.
    std::string getGPUName()
    {
#if defined(ANGLE_ENABLE_WGPU)
        if (IsWebGPU())
        {
            return getWebGPUAdapterDeviceName();
        }
#endif
        // "ANGLE (Apple, ANGLE Metal Renderer: Apple M1, Version 26.0)"
        const std::string renderer      = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        constexpr char kMetalRenderer[] = "ANGLE Metal Renderer: ";
        const size_t begin              = renderer.find(kMetalRenderer);
        if (begin == std::string::npos)
        {
            return renderer;
        }
        const size_t nameBegin = begin + sizeof(kMetalRenderer) - 1;
        const size_t nameEnd   = renderer.find(',', nameBegin);
        return renderer.substr(
            nameBegin, nameEnd == std::string::npos ? std::string::npos : nameEnd - nameBegin);
    }

    std::vector<double> getLimit(const LimitInfo &limit)
    {
        std::vector<double> values;
        if (limit.type == LimitType::Float)
        {
            GLfloat floatValues[2] = {};
            glGetFloatv(limit.pname, floatValues);
            values.assign(floatValues, floatValues + limit.count);
        }
        else if (getClientMajorVersion() >= 3)
        {
            GLint64 integerValues[2] = {};
            glGetInteger64v(limit.pname, integerValues);
            values.assign(integerValues, integerValues + limit.count);
        }
        else
        {
            GLint integerValues[2] = {};
            glGetIntegerv(limit.pname, integerValues);
            values.assign(integerValues, integerValues + limit.count);
        }
        EXPECT_GL_NO_ERROR() << limit.name;
        return values;
    }

    // The enabled extensions, without the backend specific ones.
    std::set<std::string> getExtensions()
    {
        std::set<std::string> extensions;
        for (const std::string &extension :
             SplitString(reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS)), " ",
                         TRIM_WHITESPACE, SPLIT_WANT_NONEMPTY))
        {
            if (!IsBackendSpecificExtension(extension))
            {
                extensions.insert(extension);
            }
        }
        return extensions;
    }

    bool hasLimit(const LimitInfo &limit) const
    {
        return getClientMajorVersion() >= limit.clientMajorVersion;
    }

    // Prints the limits and the extensions of the GPU that the entries for its family do not
    // have, in the format of kKnownDeviceCapabilities. The family entries are the entries of
    // kKnownDeviceCapabilities that apply to the GPU, other than the one with its whole name.
    void printDeviceCapabilities(const std::string &gpuName)
    {
        std::string identifier;
        for (char c : gpuName)
        {
            if (isalnum(static_cast<unsigned char>(c)))
            {
                identifier += c;
            }
        }
        const ExpectedCapabilities family =
            GetExpectedCapabilities(gpuName, getClientMajorVersion(), false);

        std::ostringstream out;
        out << "Capabilities of \"" << gpuName << "\" with " << GetParam()
            << " that the entries for its family do not have:\n";
        out << "    {\"" << gpuName << "\", k" << identifier << "Limits, k" << identifier
            << "ES2Extensions, k" << identifier << "ES3Extensions},\n";
        out << "constexpr LimitValue k" << identifier << "Limits[] = {\n";
        for (const LimitInfo &limit : kLimits)
        {
            if (!hasLimit(limit))
            {
                continue;
            }
            const std::vector<double> values = getLimit(limit);
            auto familyLimit                 = family.limits.find(limit.pname);
            if (familyLimit != family.limits.end() && LimitEquals(*familyLimit->second, values))
            {
                continue;
            }
            out << "    {" << limit.name << ", {";
            for (size_t i = 0; i < values.size(); ++i)
            {
                out << (i ? ", " : "") << std::fixed;
                out.precision(limit.type == LimitType::Float ? 1 : 0);
                out << values[i];
            }
            out << "}},\n";
        }
        out << "};\n";
        const std::set<std::string> extensions = getExtensions();
        out << "constexpr const char *k" << identifier << "ES" << getClientMajorVersion()
            << "Extensions[] = {\n";
        for (const std::string &extension : extensions)
        {
            if (family.extensions.count(extension) == 0)
            {
                out << "    \"" << extension << "\",\n";
            }
        }
        out << "};\n";
        for (const std::string &extension : family.extensions)
        {
            if (extensions.count(extension) == 0)
            {
                out << "The GPU does not have " << extension
                    << ", so the entries for its family must not list it.\n";
            }
        }
        std::cout << out.str();
    }

#if defined(ANGLE_ENABLE_WGPU)
    const DawnProcTable &wgpu() const { return dawn::native::GetProcs(); }

    EGLAttrib queryWebGPUDeviceAttrib(EGLint attribute)
    {
        EXPECT_TRUE(IsEGLClientExtensionEnabled("EGL_EXT_device_query"));
        EGLAttrib eglDevice = 0;
        EXPECT_EGL_TRUE(
            eglQueryDisplayAttribEXT(getEGLWindow()->getDisplay(), EGL_DEVICE_EXT, &eglDevice));
        EXPECT_TRUE(IsEGLDeviceExtensionEnabled(reinterpret_cast<EGLDeviceEXT>(eglDevice),
                                                "EGL_ANGLE_device_webgpu"));
        EGLAttrib value = 0;
        EXPECT_EGL_TRUE(
            eglQueryDeviceAttribEXT(reinterpret_cast<EGLDeviceEXT>(eglDevice), attribute, &value));
        return value;
    }

    std::string getWebGPUAdapterDeviceName()
    {
        WGPUAdapter adapter =
            reinterpret_cast<WGPUAdapter>(queryWebGPUDeviceAttrib(EGL_WEBGPU_ADAPTER_ANGLE));
        if (!adapter)
        {
            return std::string();
        }
        WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
        EXPECT_EQ(WGPUStatus_Success, wgpu().adapterGetInfo(adapter, &info));
        std::string name;
        if (info.device.data)
        {
            name = info.device.length == WGPU_STRLEN
                       ? std::string(info.device.data)
                       : std::string(info.device.data, info.device.length);
        }
        wgpu().adapterInfoFreeMembers(info);
        wgpu().adapterRelease(adapter);
        return name;
    }

    // The limits of the adapter that the backend created its device from.
    WGPULimits getWebGPUAdapterLimits()
    {
        WGPUAdapter adapter =
            reinterpret_cast<WGPUAdapter>(queryWebGPUDeviceAttrib(EGL_WEBGPU_ADAPTER_ANGLE));
        WGPULimits limits = WGPU_LIMITS_INIT;
        if (adapter)
        {
            EXPECT_EQ(WGPUStatus_Success, wgpu().adapterGetLimits(adapter, &limits));
            wgpu().adapterRelease(adapter);
        }
        return limits;
    }

    // The limits of the backend's device.
    WGPULimits getWebGPUDeviceLimits()
    {
        WGPUDevice device =
            reinterpret_cast<WGPUDevice>(queryWebGPUDeviceAttrib(EGL_WEBGPU_DEVICE_ANGLE));
        WGPULimits limits = WGPU_LIMITS_INIT;
        if (device)
        {
            EXPECT_EQ(WGPUStatus_Success, wgpu().deviceGetLimits(device, &limits));
            wgpu().deviceRelease(device);
        }
        return limits;
    }
#endif

    // Renders red to the last texel and green to the others of a width x height RGBA8 texture,
    // and checks the result by reading it back and by sampling it.
    void testRenderToAndSampleTexture(GLsizei width, GLsizei height)
    {
        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        ASSERT_GL_NO_ERROR();

        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        constexpr char kMarkLastTexelFS[] = R"(precision highp float;
uniform vec2 lastTexel;
void main()
{
    gl_FragColor = all(equal(floor(gl_FragCoord.xy), lastTexel)) ? vec4(1, 0, 0, 1)
                                                                 : vec4(0, 1, 0, 1);
})";
        ANGLE_GL_PROGRAM(markLastTexel, essl1_shaders::vs::Simple(), kMarkLastTexelFS);
        glUseProgram(markLastTexel);
        glUniform2f(glGetUniformLocation(markLastTexel, "lastTexel"), static_cast<float>(width - 1),
                    static_cast<float>(height - 1));
        glViewport(0, 0, width, height);
        drawQuad(markLastTexel, essl1_shaders::PositionAttrib(), 0.5f);
        ASSERT_GL_NO_ERROR();

        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
        EXPECT_PIXEL_COLOR_EQ(width - 1, height - 1, GLColor::red);
        if (width > 1)
        {
            EXPECT_PIXEL_COLOR_EQ(width - 2, height - 1, GLColor::green);
        }
        if (height > 1)
        {
            EXPECT_PIXEL_COLOR_EQ(width - 1, height - 2, GLColor::green);
        }

        constexpr char kSampleTexelFS[] = R"(precision highp float;
uniform sampler2D tex;
uniform vec2 texel;
uniform vec2 size;
void main()
{
    gl_FragColor = texture2D(tex, (texel + 0.5) / size);
})";
        ANGLE_GL_PROGRAM(sampleTexel, essl1_shaders::vs::Simple(), kSampleTexelFS);
        glUseProgram(sampleTexel);
        glUniform1i(glGetUniformLocation(sampleTexel, "tex"), 0);
        glUniform2f(glGetUniformLocation(sampleTexel, "size"), static_cast<float>(width),
                    static_cast<float>(height));
        GLint texelLocation = glGetUniformLocation(sampleTexel, "texel");

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, getWindowWidth(), getWindowHeight());

        glUniform2f(texelLocation, static_cast<float>(width - 1), static_cast<float>(height - 1));
        drawQuad(sampleTexel, essl1_shaders::PositionAttrib(), 0.5f);
        EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::red);

        glUniform2f(texelLocation, 0.0f, 0.0f);
        drawQuad(sampleTexel, essl1_shaders::PositionAttrib(), 0.5f);
        EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
        ASSERT_GL_NO_ERROR();
    }
};

class DeviceCapabilitiesTestES3 : public DeviceCapabilitiesTest
{};

class DeviceCapabilitiesTestWebGPU : public DeviceCapabilitiesTest
{};

class DeviceCapabilitiesTestWebGPUES3 : public DeviceCapabilitiesTest
{
  protected:
    // Draws a quad with the given color to the current framebuffer, which is width x height.
    void drawUniformColor(const GLfloat color[4], GLsizei width, GLsizei height)
    {
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
        glUseProgram(program);
        glUniform4fv(glGetUniformLocation(program, essl1_shaders::ColorUniform()), 1, color);
        glViewport(0, 0, width, height);
        drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
    }

    // Draws the red channel of the given texture, sampled at texture coordinate (s, 0.5), to the
    // whole default framebuffer.
    void drawTextureRed(GLuint texture, GLfloat s)
    {
        constexpr char kFS[] = R"(#version 300 es
precision highp float;
uniform highp sampler2D tex;
uniform float s;
out vec4 color;
void main()
{
    float red = texture(tex, vec2(s, 0.5)).r;
    color = vec4(red, red, red, 1.0);
})";
        ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), kFS);
        glUseProgram(program);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glUniform1i(glGetUniformLocation(program, "tex"), 0);
        glUniform1f(glGetUniformLocation(program, "s"), s);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, getWindowWidth(), getWindowHeight());
        drawQuad(program, essl3_shaders::PositionAttrib(), 0.5f);
    }
};

// Tests that the backend exposes the limits of the known GPU that it runs on. On an unknown GPU,
// prints the limits and the extensions in the format of kKnownDeviceCapabilities.
TEST_P(DeviceCapabilitiesTest, LimitsOfKnownDevice)
{
    const std::string gpuName = getGPUName();
    if (!IsKnownGPU(gpuName))
    {
        printDeviceCapabilities(gpuName);
        GTEST_SKIP() << "No known capabilities for GPU \"" << gpuName << "\".";
    }
    const ExpectedCapabilities expected =
        GetExpectedCapabilities(gpuName, getClientMajorVersion(), true);

    bool matches = true;
    for (const LimitInfo &limit : kLimits)
    {
        if (!hasLimit(limit))
        {
            continue;
        }
        const std::vector<double> actual = getLimit(limit);
        auto expectedLimit               = expected.limits.find(limit.pname);
        if (expectedLimit == expected.limits.end())
        {
            ADD_FAILURE() << limit.name << " has no known value for " << gpuName << ".";
            matches = false;
            continue;
        }
        for (size_t i = 0; i < actual.size(); ++i)
        {
            EXPECT_EQ(expectedLimit->second->values[i], actual[i]) << limit.name << "[" << i << "]";
        }
        matches = matches && LimitEquals(*expectedLimit->second, actual);
    }
    if (!matches)
    {
        printDeviceCapabilities(gpuName);
    }
}

// Tests that the backend exposes the extensions of the known GPU that it runs on, other than the
// backend specific extensions.
TEST_P(DeviceCapabilitiesTest, ExtensionsOfKnownDevice)
{
    const std::string gpuName = getGPUName();
    if (!IsKnownGPU(gpuName))
    {
        printDeviceCapabilities(gpuName);
        GTEST_SKIP() << "No known capabilities for GPU \"" << gpuName << "\".";
    }
    const std::set<std::string> expected =
        GetExpectedCapabilities(gpuName, getClientMajorVersion(), true).extensions;
    const std::set<std::string> actual = getExtensions();

    std::vector<std::string> missing;
    std::set_difference(expected.begin(), expected.end(), actual.begin(), actual.end(),
                        std::back_inserter(missing));
    std::vector<std::string> unexpected;
    std::set_difference(actual.begin(), actual.end(), expected.begin(), expected.end(),
                        std::back_inserter(unexpected));
    for (const std::string &extension : missing)
    {
        ADD_FAILURE() << "Missing extension " << extension;
    }
    for (const std::string &extension : unexpected)
    {
        ADD_FAILURE() << "Unexpected extension " << extension;
    }
    if (!missing.empty() || !unexpected.empty())
    {
        printDeviceCapabilities(gpuName);
    }
}

// Tests rendering to and sampling a texture as wide and as high as the backend supports.
TEST_P(DeviceCapabilitiesTest, RenderToAndSampleTextureOfMaxSize)
{
    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    GLint maxRenderbufferSize = 0;
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &maxRenderbufferSize);
    GLint maxViewportDims[2] = {};
    glGetIntegerv(GL_MAX_VIEWPORT_DIMS, maxViewportDims);
    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(maxTextureSize, maxRenderbufferSize);
    EXPECT_EQ(maxTextureSize, maxViewportDims[0]);
    EXPECT_EQ(maxTextureSize, maxViewportDims[1]);

    testRenderToAndSampleTexture(maxTextureSize, 1);
    testRenderToAndSampleTexture(1, maxTextureSize);
}

// Tests a program that uses as many vec4 varyings as the backend supports.
TEST_P(DeviceCapabilitiesTest, MaxVaryings)
{
    GLint maxVaryingVectors = 0;
    glGetIntegerv(GL_MAX_VARYING_VECTORS, &maxVaryingVectors);
    ASSERT_GL_NO_ERROR();

    std::stringstream varyings;
    std::stringstream vsBody;
    std::stringstream fsBody;
    for (GLint i = 0; i < maxVaryingVectors; ++i)
    {
        varyings << "varying vec4 v" << i << ";\n";
        vsBody << "    v" << i << " = vec4(" << i + 1 << ".0, " << i + 2 << ".0, " << i + 3
               << ".0, " << i + 4 << ".0);\n";
        fsBody << "    ok = ok && all(lessThan(abs(v" << i << " - vec4(" << i + 1 << ".0, " << i + 2
               << ".0, " << i + 3 << ".0, " << i + 4 << ".0)), vec4(0.01)));\n";
    }

    const std::string vs = "attribute vec4 a_position;\n" + varyings.str() +
                           "void main()\n{\n    gl_Position = a_position;\n" + vsBody.str() + "}\n";
    const std::string fs = "precision highp float;\n" + varyings.str() +
                           "void main()\n{\n    bool ok = true;\n" + fsBody.str() +
                           "    gl_FragColor = ok ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);\n}\n";

    ANGLE_GL_PROGRAM(program, vs.c_str(), fs.c_str());
    drawQuad(program, "a_position", 0.5f);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
}

// Tests rendering to and sampling the last layer of a 2D array texture with as many layers as the
// backend supports.
TEST_P(DeviceCapabilitiesTestES3, RenderToAndSampleLastLayerOfMaxArrayTexture)
{
    GLint layerCount = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &layerCount);
    ASSERT_GL_NO_ERROR();

    constexpr GLsizei kSize = 4;
    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, kSize, kSize, layerCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    ANGLE_GL_PROGRAM(drawColor, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(drawColor);
    GLint colorLocation = glGetUniformLocation(drawColor, essl1_shaders::ColorUniform());

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, kSize, kSize);
    const std::pair<GLint, GLColor> layerColors[] = {{0, GLColor::green},
                                                     {layerCount - 1, GLColor::red}};
    for (const auto &[layer, color] : layerColors)
    {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, layer);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        glUniform4fv(colorLocation, 1, color.toNormalizedVector().data());
        drawQuad(drawColor, essl1_shaders::PositionAttrib(), 0.5f);
        ASSERT_GL_NO_ERROR();
    }
    for (const auto &[layer, color] : layerColors)
    {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, layer);
        EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, color);
    }

    constexpr char kSampleLayerFS[] = R"(#version 300 es
precision highp float;
uniform highp sampler2DArray tex;
uniform float layer;
out vec4 fragColor;
void main()
{
    fragColor = texture(tex, vec3(0.5, 0.5, layer));
})";
    ANGLE_GL_PROGRAM(sampleLayer, essl3_shaders::vs::Simple(), kSampleLayerFS);
    glUseProgram(sampleLayer);
    glUniform1i(glGetUniformLocation(sampleLayer, "tex"), 0);
    GLint layerLocation = glGetUniformLocation(sampleLayer, "layer");

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, getWindowWidth(), getWindowHeight());
    for (const auto &[layer, color] : layerColors)
    {
        glUniform1f(layerLocation, static_cast<float>(layer));
        drawQuad(sampleLayer, essl3_shaders::PositionAttrib(), 0.5f);
        EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), color);
    }
    ASSERT_GL_NO_ERROR();
}

// Tests that GL_SAMPLES returns the sample counts of the required renderbuffer formats in
// descending order and only positive ones, and that GL_NUM_SAMPLE_COUNTS is their number, as OpenGL
// ES 3.0 section 6.1.15 requires: the largest sample count of the formats other than the integer
// formats is at least GL_MAX_SAMPLES, and the integer formats have none, unless
// GL_ANGLE_texture_multisample lets them be multisampled.
TEST_P(DeviceCapabilitiesTestES3, InternalFormatSampleCounts)
{
    GLint maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    ASSERT_GL_NO_ERROR();

    constexpr GLenum kFormats[] = {
        GL_R8,
        GL_RG8,
        GL_RGB8,
        GL_RGB565,
        GL_RGBA4,
        GL_RGB5_A1,
        GL_RGBA8,
        GL_RGB10_A2,
        GL_SRGB8_ALPHA8,
        GL_DEPTH_COMPONENT16,
        GL_DEPTH_COMPONENT24,
        GL_DEPTH_COMPONENT32F,
        GL_DEPTH24_STENCIL8,
        GL_DEPTH32F_STENCIL8,
        GL_STENCIL_INDEX8,
    };
    for (GLenum format : kFormats)
    {
        SCOPED_TRACE(testing::Message() << "format=0x" << std::hex << format);
        GLint sampleCountCount = 0;
        glGetInternalformativ(GL_RENDERBUFFER, format, GL_NUM_SAMPLE_COUNTS, 1, &sampleCountCount);
        ASSERT_GL_NO_ERROR();
        ASSERT_GE(sampleCountCount, 1);

        // One more element than the count, which must stay untouched.
        std::vector<GLint> sampleCounts(sampleCountCount + 1, -1);
        glGetInternalformativ(GL_RENDERBUFFER, format, GL_SAMPLES,
                              static_cast<GLsizei>(sampleCounts.size()), sampleCounts.data());
        ASSERT_GL_NO_ERROR();
        EXPECT_EQ(-1, sampleCounts.back());
        EXPECT_GE(sampleCounts[0], maxSamples);
        for (GLint i = 0; i < sampleCountCount; ++i)
        {
            EXPECT_GT(sampleCounts[i], 0);
            if (i > 0)
            {
                EXPECT_LT(sampleCounts[i], sampleCounts[i - 1]);
            }
        }
    }

    if (IsGLExtensionEnabled("GL_ANGLE_texture_multisample"))
    {
        return;
    }

    constexpr GLenum kIntegerFormats[] = {
        GL_R8I,     GL_R8UI,     GL_R16I,    GL_R16UI,    GL_R32I,       GL_R32UI,  GL_RG8I,
        GL_RG8UI,   GL_RG16I,    GL_RG16UI,  GL_RG32I,    GL_RG32UI,     GL_RGBA8I, GL_RGBA8UI,
        GL_RGBA16I, GL_RGBA16UI, GL_RGBA32I, GL_RGBA32UI, GL_RGB10_A2UI,
    };
    for (GLenum format : kIntegerFormats)
    {
        SCOPED_TRACE(testing::Message() << "format=0x" << std::hex << format);
        GLint sampleCountCount = -1;
        glGetInternalformativ(GL_RENDERBUFFER, format, GL_NUM_SAMPLE_COUNTS, 1, &sampleCountCount);
        ASSERT_GL_NO_ERROR();
        EXPECT_EQ(0, sampleCountCount);
    }
}

#if defined(ANGLE_ENABLE_WGPU)
// The GL extensions that the backend enables only when the device has an optional WebGPU feature.
struct FeatureGatedExtension
{
    const char *extension;
    std::vector<WGPUFeatureName> features;
};
const FeatureGatedExtension kFeatureGatedExtensions[] = {
    {"GL_OES_texture_float_linear", {WGPUFeatureName_Float32Filterable}},
    {"GL_EXT_color_buffer_float", {WGPUFeatureName_RG11B10UfloatRenderable}},
    {"GL_EXT_float_blend",
     {WGPUFeatureName_Float32Blendable, WGPUFeatureName_RG11B10UfloatRenderable}},
    {"GL_EXT_texture_norm16", {WGPUFeatureName_TextureFormatsTier1}},
    {"GL_EXT_render_snorm", {WGPUFeatureName_TextureFormatsTier1}},
};

// The ES 3.0 ETC2 and EAC formats, which need texture-compression-etc2.
constexpr GLenum kETC2Formats[] = {
    GL_COMPRESSED_R11_EAC,
    GL_COMPRESSED_SIGNED_R11_EAC,
    GL_COMPRESSED_RG11_EAC,
    GL_COMPRESSED_SIGNED_RG11_EAC,
    GL_COMPRESSED_RGB8_ETC2,
    GL_COMPRESSED_SRGB8_ETC2,
    GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,
    GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,
    GL_COMPRESSED_RGBA8_ETC2_EAC,
    GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,
};

// The features of the adapter that a WebGPU display created with HidingFeaturesProcs() does not
// see, so that its device is created without them.
std::vector<WGPUFeatureName> gHiddenAdapterFeatures;
WGPUProcAdapterHasFeature gAdapterHasFeature = nullptr;

WGPUBool AdapterHasFeatureHidingFeatures(WGPUAdapter adapter, WGPUFeatureName feature)
{
    if (std::find(gHiddenAdapterFeatures.begin(), gHiddenAdapterFeatures.end(), feature) !=
        gHiddenAdapterFeatures.end())
    {
        return false;
    }
    return gAdapterHasFeature(adapter, feature);
}

const DawnProcTable &HidingFeaturesProcs()
{
    static DawnProcTable procs = [] {
        DawnProcTable result     = dawn::native::GetProcs();
        gAdapterHasFeature       = result.adapterHasFeature;
        result.adapterHasFeature = AdapterHasFeatureHidingFeatures;
        return result;
    }();
    return procs;
}

// Creates a WebGPU EGL display from the given attributes and makes an ES 3 context of it current
// without a surface. The test's own context must be made current again afterwards.
class ScopedWebGPUDisplay final
{
  public:
    explicit ScopedWebGPUDisplay(std::vector<EGLAttrib> displayAttribs)
    {
        displayAttribs.insert(displayAttribs.begin(), {EGL_PLATFORM_ANGLE_TYPE_ANGLE,
                                                       EGL_PLATFORM_ANGLE_TYPE_WEBGPU_ANGLE});
        displayAttribs.push_back(EGL_NONE);
        mDisplay = eglGetPlatformDisplay(EGL_PLATFORM_ANGLE_ANGLE,
                                         reinterpret_cast<void *>(EGL_DEFAULT_DISPLAY),
                                         displayAttribs.data());
        EXPECT_NE(mDisplay, EGL_NO_DISPLAY);
        EXPECT_EGL_TRUE(eglInitialize(mDisplay, nullptr, nullptr));

        constexpr EGLint kContextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3,
                                              EGL_CONTEXT_OPENGL_BACKWARDS_COMPATIBLE_ANGLE,
                                              EGL_FALSE, EGL_NONE};
        mContext = eglCreateContext(mDisplay, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, kContextAttribs);
        EXPECT_NE(mContext, EGL_NO_CONTEXT);
        EXPECT_EGL_TRUE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, mContext));
    }

    ~ScopedWebGPUDisplay()
    {
        eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(mDisplay, mContext);
        eglTerminate(mDisplay);
    }

    bool deviceHasFeature(WGPUFeatureName feature) const
    {
        EGLAttrib eglDevice = 0;
        EXPECT_EGL_TRUE(eglQueryDisplayAttribEXT(mDisplay, EGL_DEVICE_EXT, &eglDevice));
        EGLAttrib device = 0;
        EXPECT_EGL_TRUE(eglQueryDeviceAttribEXT(reinterpret_cast<EGLDeviceEXT>(eglDevice),
                                                EGL_WEBGPU_DEVICE_ANGLE, &device));
        const DawnProcTable &wgpu = dawn::native::GetProcs();
        bool hasFeature = wgpu.deviceHasFeature(reinterpret_cast<WGPUDevice>(device), feature);
        wgpu.deviceRelease(reinterpret_cast<WGPUDevice>(device));
        return hasFeature;
    }

  private:
    EGLDisplay mDisplay = EGL_NO_DISPLAY;
    EGLContext mContext = EGL_NO_CONTEXT;
};

std::vector<GLenum> GetCompressedTextureFormats()
{
    GLint count = 0;
    glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &count);
    std::vector<GLint> formats(count);
    if (count > 0)
    {
        glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, formats.data());
    }
    return std::vector<GLenum>(formats.begin(), formats.end());
}

bool HasAll(const std::vector<GLenum> &formats, const std::vector<GLenum> &expected)
{
    return std::all_of(expected.begin(), expected.end(), [&](GLenum format) {
        return std::find(formats.begin(), formats.end(), format) != formats.end();
    });
}

bool HasNone(const std::vector<GLenum> &formats, const std::vector<GLenum> &unexpected)
{
    return std::none_of(unexpected.begin(), unexpected.end(), [&](GLenum format) {
        return std::find(formats.begin(), formats.end(), format) != formats.end();
    });
}

// Tests that the backend creates its WebGPU device with the limits of the adapter rather than
// with the WebGPU default limits.
TEST_P(DeviceCapabilitiesTestWebGPU, DeviceHasAdapterLimits)
{
    const WGPULimits adapterLimits = getWebGPUAdapterLimits();
    const WGPULimits deviceLimits  = getWebGPUDeviceLimits();

    EXPECT_EQ(adapterLimits.maxTextureDimension1D, deviceLimits.maxTextureDimension1D);
    EXPECT_EQ(adapterLimits.maxTextureDimension2D, deviceLimits.maxTextureDimension2D);
    EXPECT_EQ(adapterLimits.maxTextureDimension3D, deviceLimits.maxTextureDimension3D);
    EXPECT_EQ(adapterLimits.maxTextureArrayLayers, deviceLimits.maxTextureArrayLayers);
    EXPECT_EQ(adapterLimits.maxBindGroups, deviceLimits.maxBindGroups);
    EXPECT_EQ(adapterLimits.maxBindingsPerBindGroup, deviceLimits.maxBindingsPerBindGroup);
    EXPECT_EQ(adapterLimits.maxSampledTexturesPerShaderStage,
              deviceLimits.maxSampledTexturesPerShaderStage);
    EXPECT_EQ(adapterLimits.maxSamplersPerShaderStage, deviceLimits.maxSamplersPerShaderStage);
    EXPECT_EQ(adapterLimits.maxUniformBuffersPerShaderStage,
              deviceLimits.maxUniformBuffersPerShaderStage);
    EXPECT_EQ(adapterLimits.maxUniformBufferBindingSize, deviceLimits.maxUniformBufferBindingSize);
    EXPECT_EQ(adapterLimits.maxStorageBufferBindingSize, deviceLimits.maxStorageBufferBindingSize);
    EXPECT_EQ(adapterLimits.maxBufferSize, deviceLimits.maxBufferSize);
    EXPECT_EQ(adapterLimits.maxVertexBuffers, deviceLimits.maxVertexBuffers);
    EXPECT_EQ(adapterLimits.maxVertexAttributes, deviceLimits.maxVertexAttributes);
    EXPECT_EQ(adapterLimits.maxVertexBufferArrayStride, deviceLimits.maxVertexBufferArrayStride);
    EXPECT_EQ(adapterLimits.maxInterStageShaderVariables,
              deviceLimits.maxInterStageShaderVariables);
    EXPECT_EQ(adapterLimits.maxColorAttachments, deviceLimits.maxColorAttachments);
    EXPECT_EQ(adapterLimits.maxColorAttachmentBytesPerSample,
              deviceLimits.maxColorAttachmentBytesPerSample);
}

// Tests that the backend creates its WebGPU device with the optional features that the adapter
// supports and that the backend can use.
TEST_P(DeviceCapabilitiesTestWebGPU, DeviceHasAdapterOptionalFeatures)
{
    constexpr std::pair<WGPUFeatureName, const char *> kFeatures[] = {
        {WGPUFeatureName_CoreFeaturesAndLimits, "core-features-and-limits"},
        {WGPUFeatureName_DepthClipControl, "depth-clip-control"},
        {WGPUFeatureName_Depth32FloatStencil8, "depth32float-stencil8"},
        {WGPUFeatureName_TextureCompressionBC, "texture-compression-bc"},
        {WGPUFeatureName_TextureCompressionBCSliced3D, "texture-compression-bc-sliced-3d"},
        {WGPUFeatureName_TextureCompressionETC2, "texture-compression-etc2"},
        {WGPUFeatureName_TextureCompressionASTC, "texture-compression-astc"},
        {WGPUFeatureName_TextureCompressionASTCSliced3D, "texture-compression-astc-sliced-3d"},
        {WGPUFeatureName_TimestampQuery, "timestamp-query"},
        {WGPUFeatureName_IndirectFirstInstance, "indirect-first-instance"},
        {WGPUFeatureName_ShaderF16, "shader-f16"},
        {WGPUFeatureName_RG11B10UfloatRenderable, "rg11b10ufloat-renderable"},
        {WGPUFeatureName_Float32Filterable, "float32-filterable"},
        {WGPUFeatureName_Float32Blendable, "float32-blendable"},
        {WGPUFeatureName_ClipDistances, "clip-distances"},
        {WGPUFeatureName_DualSourceBlending, "dual-source-blending"},
        {WGPUFeatureName_TextureFormatsTier1, "texture-formats-tier1"},
        {WGPUFeatureName_TextureComponentSwizzle, "texture-component-swizzle"},
    };

    WGPUAdapter adapter =
        reinterpret_cast<WGPUAdapter>(queryWebGPUDeviceAttrib(EGL_WEBGPU_ADAPTER_ANGLE));
    WGPUDevice device =
        reinterpret_cast<WGPUDevice>(queryWebGPUDeviceAttrib(EGL_WEBGPU_DEVICE_ANGLE));
    ASSERT_NE(adapter, nullptr);
    ASSERT_NE(device, nullptr);

    for (const auto &[feature, name] : kFeatures)
    {
        EXPECT_EQ(wgpu().adapterHasFeature(adapter, feature),
                  wgpu().deviceHasFeature(device, feature))
            << name;
    }

    wgpu().deviceRelease(device);
    wgpu().adapterRelease(adapter);
}

// Tests linear filtering of the 32-bit float formats, which GL_OES_texture_float_linear enables
// with float32-filterable.
TEST_P(DeviceCapabilitiesTestWebGPUES3, TextureFloatLinear)
{
    ASSERT_TRUE(IsGLExtensionEnabled("GL_OES_texture_float_linear"));

    // Two texels, 0 and 1 in every channel.
    constexpr GLfloat kData[] = {0, 0, 0, 0, 1, 1, 1, 1};
    struct Format
    {
        GLenum internalFormat;
        GLenum format;
        size_t componentCount;
    };
    constexpr Format kFormats[] = {{GL_R32F, GL_RED, 1},
                                   {GL_RG32F, GL_RG, 2},
                                   {GL_RGB32F, GL_RGB, 3},
                                   {GL_RGBA32F, GL_RGBA, 4}};
    for (const auto &[internalFormat, format, componentCount] : kFormats)
    {
        SCOPED_TRACE(testing::Message() << "internalFormat 0x" << std::hex << internalFormat);
        std::vector<GLfloat> data;
        for (size_t texel = 0; texel < 2; ++texel)
        {
            data.insert(data.end(), &kData[texel * 4], &kData[texel * 4 + componentCount]);
        }

        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, 2, 1, 0, format, GL_FLOAT, data.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        ASSERT_GL_NO_ERROR();

        // Halfway between the texel centers.
        drawTextureRed(texture, 0.5f);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_NEAR(0, 0, GLColor(128, 128, 128, 255), 2);
    }
}

// Tests rendering to the float formats that GL_EXT_color_buffer_float makes renderable, including
// R11F_G11F_B10F, which needs rg11b10ufloat-renderable.
TEST_P(DeviceCapabilitiesTestWebGPUES3, ColorBufferFloat)
{
    ASSERT_TRUE(IsGLExtensionEnabled("GL_EXT_color_buffer_float"));

    constexpr GLfloat kColor[]                         = {2.0f, 3.0f, 4.0f, 5.0f};
    constexpr std::pair<GLenum, GLColor32F> kFormats[] = {
        {GL_R16F, GLColor32F(2, 0, 0, 1)},           {GL_RG16F, GLColor32F(2, 3, 0, 1)},
        {GL_RGBA16F, GLColor32F(2, 3, 4, 5)},        {GL_R32F, GLColor32F(2, 0, 0, 1)},
        {GL_RG32F, GLColor32F(2, 3, 0, 1)},          {GL_RGBA32F, GLColor32F(2, 3, 4, 5)},
        {GL_R11F_G11F_B10F, GLColor32F(2, 3, 4, 1)},
    };
    for (const auto &[internalFormat, expected] : kFormats)
    {
        SCOPED_TRACE(testing::Message() << "internalFormat 0x" << std::hex << internalFormat);
        GLRenderbuffer renderbuffer;
        glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, internalFormat, 4, 4);
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                  renderbuffer);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        drawUniformColor(kColor, 4, 4);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR32F_NEAR(0, 0, expected, 0.01f);
    }
}

// Tests blending of a 32-bit float color buffer, which GL_EXT_float_blend enables with
// float32-blendable.
TEST_P(DeviceCapabilitiesTestWebGPUES3, FloatBlend)
{
    ASSERT_TRUE(IsGLExtensionEnabled("GL_EXT_float_blend"));

    GLRenderbuffer renderbuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA32F, 4, 4);
    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearColor(1.0f, 2.0f, 3.0f, 4.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    constexpr GLfloat kColor[] = {2.0f, 3.0f, 4.0f, 5.0f};
    drawUniformColor(kColor, 4, 4);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR32F_NEAR(0, 0, GLColor32F(3, 5, 7, 9), 0.01f);
}

// Tests sampling of and rendering to the 16-bit normalized formats of GL_EXT_texture_norm16, which
// need texture-formats-tier1.
TEST_P(DeviceCapabilitiesTestWebGPUES3, TextureNorm16)
{
    ASSERT_TRUE(IsGLExtensionEnabled("GL_EXT_texture_norm16"));

    constexpr GLushort kUnormData[] = {0x8000, 0x4000, 0x2000, 0xFFFF};
    constexpr GLshort kSnormData[]  = {0x4000, -0x2000, 0x1000, 0x7FFF};
    struct Format
    {
        GLenum internalFormat;
        GLenum format;
        GLenum type;
        const void *data;
        GLColor expectedRed;
    };
    const Format kFormats[] = {
        {GL_R16_EXT, GL_RED, GL_UNSIGNED_SHORT, kUnormData, GLColor(128, 128, 128, 255)},
        {GL_RG16_EXT, GL_RG, GL_UNSIGNED_SHORT, kUnormData, GLColor(128, 128, 128, 255)},
        {GL_RGB16_EXT, GL_RGB, GL_UNSIGNED_SHORT, kUnormData, GLColor(128, 128, 128, 255)},
        {GL_RGBA16_EXT, GL_RGBA, GL_UNSIGNED_SHORT, kUnormData, GLColor(128, 128, 128, 255)},
        {GL_R16_SNORM_EXT, GL_RED, GL_SHORT, kSnormData, GLColor(128, 128, 128, 255)},
        {GL_RG16_SNORM_EXT, GL_RG, GL_SHORT, kSnormData, GLColor(128, 128, 128, 255)},
        {GL_RGB16_SNORM_EXT, GL_RGB, GL_SHORT, kSnormData, GLColor(128, 128, 128, 255)},
        {GL_RGBA16_SNORM_EXT, GL_RGBA, GL_SHORT, kSnormData, GLColor(128, 128, 128, 255)},
    };
    for (const Format &format : kFormats)
    {
        SCOPED_TRACE(testing::Message()
                     << "internalFormat 0x" << std::hex << format.internalFormat);
        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, format.internalFormat, 1, 1, 0, format.format, format.type,
                     format.data);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        ASSERT_GL_NO_ERROR();

        drawTextureRed(texture, 0.5f);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_NEAR(0, 0, format.expectedRed, 1);
    }

    GLTexture renderTexture;
    glBindTexture(GL_TEXTURE_2D, renderTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16_EXT, 4, 4);
    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, renderTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    constexpr GLfloat kColor[] = {0.5f, 0.25f, 0.125f, 1.0f};
    drawUniformColor(kColor, 4, 4);
    ASSERT_GL_NO_ERROR();
    GLushort pixel[4] = {};
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_SHORT, pixel);
    ASSERT_GL_NO_ERROR();
    EXPECT_NEAR(pixel[0], 0x8000, 1);
    EXPECT_NEAR(pixel[1], 0x4000, 1);
    EXPECT_NEAR(pixel[2], 0x2000, 1);
    EXPECT_EQ(pixel[3], 0xFFFF);
}

// Tests rendering to the signed normalized formats, which GL_EXT_render_snorm enables with
// texture-formats-tier1.
TEST_P(DeviceCapabilitiesTestWebGPUES3, RenderSnorm)
{
    ASSERT_TRUE(IsGLExtensionEnabled("GL_EXT_render_snorm"));

    constexpr GLfloat kColor[]                                    = {-0.5f, 0.5f, -1.0f, 1.0f};
    constexpr std::pair<GLenum, std::array<GLbyte, 4>> kFormats[] = {
        {GL_R8_SNORM, {-64, 0, 0, 127}},
        {GL_RG8_SNORM, {-64, 64, 0, 127}},
        {GL_RGBA8_SNORM, {-64, 64, -127, 127}},
    };
    for (const auto &[internalFormat, expected] : kFormats)
    {
        SCOPED_TRACE(testing::Message() << "internalFormat 0x" << std::hex << internalFormat);
        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, internalFormat, 4, 4);
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        drawUniformColor(kColor, 4, 4);
        ASSERT_GL_NO_ERROR();
        GLbyte pixel[4] = {};
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_BYTE, pixel);
        ASSERT_GL_NO_ERROR();
        for (size_t channel = 0; channel < 4; ++channel)
        {
            EXPECT_NEAR(pixel[channel], expected[channel], 1) << "channel " << channel;
        }
    }
}

// Checks the GL extensions and the ETC2 formats that need an optional WebGPU feature against the
// features of the device of the current context. The ETC2 formats are checked in the format queries
// only, because ES 3.0 accepts ETC2 uploads whether or not the formats are in the caps.
void ExpectFeatureGatedExtensions(const std::function<bool(WGPUFeatureName)> &deviceHasFeature)
{
    for (const FeatureGatedExtension &gated : kFeatureGatedExtensions)
    {
        const bool deviceHasFeatures =
            std::all_of(gated.features.begin(), gated.features.end(), deviceHasFeature);
        EXPECT_EQ(IsGLExtensionEnabled(gated.extension), deviceHasFeatures) << gated.extension;
    }

    const std::vector<GLenum> etc2Formats(std::begin(kETC2Formats), std::end(kETC2Formats));
    const std::vector<GLenum> compressedFormats = GetCompressedTextureFormats();
    EXPECT_GL_NO_ERROR();
    if (deviceHasFeature(WGPUFeatureName_TextureCompressionETC2))
    {
        EXPECT_TRUE(HasAll(compressedFormats, etc2Formats));
    }
    else
    {
        EXPECT_TRUE(HasNone(compressedFormats, etc2Formats));
    }
}

// Tests that the GL extensions and the ES 3.0 formats that need an optional WebGPU feature are
// exposed exactly when the device has the feature.
TEST_P(DeviceCapabilitiesTestWebGPUES3, FeatureGatedExtensionsFollowDeviceFeatures)
{
    WGPUDevice device =
        reinterpret_cast<WGPUDevice>(queryWebGPUDeviceAttrib(EGL_WEBGPU_DEVICE_ANGLE));
    ASSERT_NE(device, nullptr);
    ExpectFeatureGatedExtensions(
        [&](WGPUFeatureName feature) { return wgpu().deviceHasFeature(device, feature); });
    wgpu().deviceRelease(device);
}

// Tests that the GL extensions and the ES 3.0 formats that need an optional WebGPU feature are not
// exposed when the device lacks the feature, one feature at a time. The device lacks the feature
// because the backend's adapter doesn't report it.
TEST_P(DeviceCapabilitiesTestWebGPUES3, FeatureGatedExtensionsWithoutTheirFeature)
{
    std::vector<WGPUFeatureName> features = {WGPUFeatureName_TextureCompressionETC2};
    for (const FeatureGatedExtension &gated : kFeatureGatedExtensions)
    {
        for (WGPUFeatureName feature : gated.features)
        {
            if (std::find(features.begin(), features.end(), feature) == features.end())
            {
                features.push_back(feature);
            }
        }
    }

    for (WGPUFeatureName hiddenFeature : features)
    {
        gHiddenAdapterFeatures = {hiddenFeature};
        {
            ScopedWebGPUDisplay display({EGL_PLATFORM_ANGLE_DAWN_PROC_TABLE_ANGLE,
                                         reinterpret_cast<EGLAttrib>(&HidingFeaturesProcs())});
            SCOPED_TRACE(testing::Message() << "Hidden feature " << hiddenFeature);
            EXPECT_FALSE(display.deviceHasFeature(hiddenFeature));
            ExpectFeatureGatedExtensions(
                [&](WGPUFeatureName feature) { return display.deviceHasFeature(feature); });
        }
        gHiddenAdapterFeatures.clear();
        ASSERT_TRUE(getEGLWindow()->makeCurrent());
    }
}

// Tests that the GL extensions and the ES 3.0 formats that need an optional WebGPU feature are not
// exposed for a device that the embedder creates without optional features.
TEST_P(DeviceCapabilitiesTestWebGPUES3, FeatureGatedExtensionsWithEmbedderDeviceWithoutFeatures)
{
    // The backend's adapter has already created its device, so create the device from another
    // adapter of the same instance.
    WGPUAdapter backendAdapter =
        reinterpret_cast<WGPUAdapter>(queryWebGPUDeviceAttrib(EGL_WEBGPU_ADAPTER_ANGLE));
    ASSERT_NE(backendAdapter, nullptr);
    WGPUInstance instance = wgpu().adapterGetInstance(backendAdapter);
    wgpu().adapterRelease(backendAdapter);

    WGPUAdapter adapter                            = nullptr;
    WGPURequestAdapterCallbackInfo adapterCallback = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    adapterCallback.mode                           = WGPUCallbackMode_WaitAnyOnly;
    adapterCallback.callback = [](WGPURequestAdapterStatus status, WGPUAdapter result,
                                  WGPUStringView, void *userdata1, void *) {
        if (status == WGPURequestAdapterStatus_Success)
        {
            *static_cast<WGPUAdapter *>(userdata1) = result;
        }
    };
    adapterCallback.userdata1                = &adapter;
    WGPURequestAdapterOptions adapterOptions = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    WGPUFutureWaitInfo futureWaitInfo        = {};
    futureWaitInfo.future =
        wgpu().instanceRequestAdapter(instance, &adapterOptions, adapterCallback);
    wgpu().instanceWaitAny(instance, 1, &futureWaitInfo, UINT64_MAX);
    ASSERT_NE(adapter, nullptr);

    WGPUDevice device                            = nullptr;
    WGPURequestDeviceCallbackInfo deviceCallback = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    deviceCallback.mode                          = WGPUCallbackMode_WaitAnyOnly;
    deviceCallback.callback = [](WGPURequestDeviceStatus status, WGPUDevice result, WGPUStringView,
                                 void *userdata1, void *) {
        if (status == WGPURequestDeviceStatus_Success)
        {
            *static_cast<WGPUDevice *>(userdata1) = result;
        }
    };
    deviceCallback.userdata1        = &device;
    WGPUDeviceDescriptor deviceDesc = WGPU_DEVICE_DESCRIPTOR_INIT;
    futureWaitInfo.future = wgpu().adapterRequestDevice(adapter, &deviceDesc, deviceCallback);
    wgpu().instanceWaitAny(instance, 1, &futureWaitInfo, UINT64_MAX);
    wgpu().adapterRelease(adapter);
    wgpu().instanceRelease(instance);
    ASSERT_NE(device, nullptr);

    {
        ScopedWebGPUDisplay display(
            {EGL_PLATFORM_ANGLE_WEBGPU_DEVICE_ANGLE, reinterpret_cast<EGLAttrib>(device)});
        EXPECT_FALSE(display.deviceHasFeature(WGPUFeatureName_TextureCompressionETC2));
        for (const FeatureGatedExtension &gated : kFeatureGatedExtensions)
        {
            for (WGPUFeatureName feature : gated.features)
            {
                EXPECT_FALSE(display.deviceHasFeature(feature)) << gated.extension;
            }
        }
        ExpectFeatureGatedExtensions([](WGPUFeatureName) { return false; });
    }
    wgpu().deviceRelease(device);
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}
#endif

}  // anonymous namespace

ANGLE_INSTANTIATE_TEST(DeviceCapabilitiesTest,
                       ES2_METAL(),
                       ES3_METAL(),
                       ES2_WEBGPU(),
                       ES3_WEBGPU());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(DeviceCapabilitiesTestES3);
ANGLE_INSTANTIATE_TEST(DeviceCapabilitiesTestES3, ES3_METAL(), ES3_WEBGPU());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(DeviceCapabilitiesTestWebGPU);
ANGLE_INSTANTIATE_TEST(DeviceCapabilitiesTestWebGPU, ES2_WEBGPU(), ES3_WEBGPU());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(DeviceCapabilitiesTestWebGPUES3);
ANGLE_INSTANTIATE_TEST(DeviceCapabilitiesTestWebGPUES3, ES3_WEBGPU());
