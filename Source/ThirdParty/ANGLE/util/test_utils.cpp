//
// Copyright 2019 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

// system_utils: Defines common utility functions

#include "util/test_utils.h"
#include "common/unsafe_buffers.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <array>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>

#include "common/span.h"

namespace angle
{

namespace
{
void DeleteArg(int *argc, char **argv, int argIndex)
{
    // Shift the remainder of the argv list left by one.  Note that argv has (*argc + 1) elements,
    // the last one always being NULL.  The following loop moves the trailing NULL element as well.
    for (int index = argIndex; index < *argc; ++index)
    {
        ANGLE_UNSAFE_TODO(argv[index]) = ANGLE_UNSAFE_TODO(argv[index + 1]);
    }
    (*argc)--;
}

const char *GetSingleArg(const char *flag,
                         int *argc,
                         char **argv,
                         int argIndex,
                         ArgHandling handling)
{
    if (ANGLE_UNSAFE_TODO(strstr(argv[argIndex], flag)) == ANGLE_UNSAFE_TODO(argv[argIndex]))
    {
        const char *ptr = ANGLE_UNSAFE_TODO(argv[argIndex] + strlen(flag));

        if (*ptr == '=')
        {
            if (handling == ArgHandling::Delete)
            {
                DeleteArg(argc, argv, argIndex);
            }
            return ANGLE_UNSAFE_TODO(ptr + 1);
        }

        if (*ptr == '\0' && argIndex < *argc - 1)
        {
            ptr = ANGLE_UNSAFE_TODO(argv[argIndex + 1]);
            if (handling == ArgHandling::Delete)
            {
                DeleteArg(argc, argv, argIndex);
                DeleteArg(argc, argv, argIndex);
            }
            return ptr;
        }
    }

    return nullptr;
}

struct DisplayTypeInfo
{
    std::string_view name;
    EGLint eglEnum;
};

constexpr std::array kDisplayTypes = {
    DisplayTypeInfo{"d3d11", EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE},
    DisplayTypeInfo{"gl", EGL_PLATFORM_ANGLE_TYPE_OPENGL_ANGLE},
    DisplayTypeInfo{"gles", EGL_PLATFORM_ANGLE_TYPE_OPENGLES_ANGLE},
    DisplayTypeInfo{"metal", EGL_PLATFORM_ANGLE_TYPE_METAL_ANGLE},
    DisplayTypeInfo{"null", EGL_PLATFORM_ANGLE_TYPE_NULL_ANGLE},
    DisplayTypeInfo{"swiftshader", EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE},
    DisplayTypeInfo{"vulkan", EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE},
    DisplayTypeInfo{"vulkan-null", EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE},
    DisplayTypeInfo{"webgpu", EGL_PLATFORM_ANGLE_TYPE_WEBGPU_ANGLE},
};
}  // anonymous namespace

bool GetFileSize(const char *filePath, uint32_t *sizeOut)
{
    std::ifstream stream(filePath);
    if (!stream)
    {
        return false;
    }

    stream.seekg(0, std::ios::end);
    *sizeOut = static_cast<uint32_t>(stream.tellg());
    return true;
}

bool ReadEntireFileToString(const char *filePath, std::string *contentsOut)
{
    std::ifstream stream(filePath);
    if (!stream)
    {
        return false;
    }

    stream.seekg(0, std::ios::end);
    contentsOut->reserve(static_cast<unsigned int>(stream.tellg()));
    stream.seekg(0, std::ios::beg);

    contentsOut->assign((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());

    return true;
}

// static
Process::~Process() = default;

ProcessHandle::ProcessHandle() : mProcess(nullptr) {}

ProcessHandle::ProcessHandle(Process *process) : mProcess(process) {}

ProcessHandle::ProcessHandle(const std::vector<const char *> &args,
                             ProcessOutputCapture captureOutput)
    : mProcess(LaunchProcess(args, captureOutput))
{}

ProcessHandle::~ProcessHandle()
{
    reset();
}

ProcessHandle::ProcessHandle(ProcessHandle &&other) : mProcess(other.mProcess)
{
    other.mProcess = nullptr;
}

ProcessHandle &ProcessHandle::operator=(ProcessHandle &&rhs)
{
    std::swap(mProcess, rhs.mProcess);
    return *this;
}

void ProcessHandle::reset()
{
    if (mProcess)
    {
        delete mProcess;
        mProcess = nullptr;
    }
}

namespace
{
bool ParseIntArgWithHandling(const char *flag,
                             int *argc,
                             char **argv,
                             int argIndex,
                             int *valueOut,
                             ArgHandling handling)
{
    const char *value = GetSingleArg(flag, argc, argv, argIndex, handling);
    if (!value)
    {
        return false;
    }

    const std::string_view valueView(value);
    const Span valueSpan(valueView);
    int intValue = 0;
    const std::from_chars_result result =
        std::from_chars(valueSpan.begin(), valueSpan.end(), intValue);

    if (result.ptr != valueSpan.end() || result.ec == std::errc::invalid_argument)
    {
        printf("Error parsing integer flag value.\n");
        exit(EXIT_FAILURE);
    }

    if (result.ec == std::errc::result_out_of_range)
    {
        printf("Overflow when parsing integer flag value.\n");
        exit(EXIT_FAILURE);
    }

    *valueOut = intValue;
    // Note: return value is always false with ArgHandling::Preserve handling
    return handling == ArgHandling::Delete;
}

bool ParseFlagWithHandling(const char *flag,
                           int *argc,
                           char **argv,
                           int argIndex,
                           bool *flagOut,
                           ArgHandling handling)
{
    if (ANGLE_UNSAFE_TODO(strcmp(flag, argv[argIndex])) == 0)
    {
        *flagOut = true;
        if (handling == ArgHandling::Delete)
        {
            DeleteArg(argc, argv, argIndex);
            return true;
        }
    }
    return false;
}

bool ParseStringArgWithHandling(const char *flag,
                                int *argc,
                                char **argv,
                                int argIndex,
                                std::string *valueOut,
                                ArgHandling handling)
{
    const char *value = GetSingleArg(flag, argc, argv, argIndex, handling);
    if (!value)
    {
        return false;
    }

    *valueOut = value;
    return handling == ArgHandling::Delete;
}

bool ParseCStringArgWithHandling(const char *flag,
                                 int *argc,
                                 char **argv,
                                 int argIndex,
                                 const char **valueOut,
                                 ArgHandling handling)
{
    const char *value = GetSingleArg(flag, argc, argv, argIndex, handling);
    if (!value)
    {
        return false;
    }

    *valueOut = value;
    // Note: return value is always false with ArgHandling::Preserve handling
    return handling == ArgHandling::Delete;
}
}  // anonymous namespace

bool ParseAndDeleteFlag(const char *flag, int *argc, char **argv, int argIndex, bool *flagOut)
{
    return ParseFlagWithHandling(flag, argc, argv, argIndex, flagOut, ArgHandling::Delete);
}

bool ParseAndDeleteIntArg(const char *flag, int *argc, char **argv, int argIndex, int *valueOut)
{
    return ParseIntArgWithHandling(flag, argc, argv, argIndex, valueOut, ArgHandling::Delete);
}

bool ParseAndDeleteStringArg(const char *flag,
                             int *argc,
                             char **argv,
                             int argIndex,
                             std::string *valueOut)
{
    return ParseStringArgWithHandling(flag, argc, argv, argIndex, valueOut, ArgHandling::Delete);
}

bool ParseAndDeleteCStringArg(const char *flag,
                              int *argc,
                              char **argv,
                              int argIndex,
                              const char **valueOut)
{
    return ParseCStringArgWithHandling(flag, argc, argv, argIndex, valueOut, ArgHandling::Delete);
}

bool ParseAndPreserveFlag(const char *flag, int *argc, char **argv, int argIndex, bool *flagOut)
{
    return ParseFlagWithHandling(flag, argc, argv, argIndex, flagOut, ArgHandling::Preserve);
}

bool ParseAndPreserveIntArg(const char *flag, int *argc, char **argv, int argIndex, int *valueOut)
{
    return ParseIntArgWithHandling(flag, argc, argv, argIndex, valueOut, ArgHandling::Preserve);
}

bool ParseAndPreserveStringArg(const char *flag,
                               int *argc,
                               char **argv,
                               int argIndex,
                               std::string *valueOut)
{
    return ParseStringArgWithHandling(flag, argc, argv, argIndex, valueOut, ArgHandling::Preserve);
}

bool ParseAndPreserveCStringArg(const char *flag,
                                int *argc,
                                char **argv,
                                int argIndex,
                                const char **valueOut)
{
    return ParseCStringArgWithHandling(flag, argc, argv, argIndex, valueOut, ArgHandling::Preserve);
}

void AddArg(int *argc, char **argv, const char *arg)
{
    // This unsafe const_cast is necessary to work around gtest limitations.
    ANGLE_UNSAFE_TODO(argv[*argc])     = const_cast<char *>(arg);
    ANGLE_UNSAFE_TODO(argv[*argc + 1]) = nullptr;
    (*argc)++;
}

uint32_t GetPlatformANGLETypeFromArg(const char *useANGLEArg, uint32_t defaultPlatformType)
{
    if (!useANGLEArg)
    {
        return defaultPlatformType;
    }

    const std::string_view useANGLEView(useANGLEArg);
    for (const DisplayTypeInfo &displayTypeInfo : kDisplayTypes)
    {
        if (displayTypeInfo.name == useANGLEView)
        {
            std::cout << "Using ANGLE back-end API: " << displayTypeInfo.name << std::endl;
            return displayTypeInfo.eglEnum;
        }
    }

    std::cout << "Unknown ANGLE back-end API: " << useANGLEArg << std::endl;
    exit(EXIT_FAILURE);
}

uint32_t GetANGLEDeviceTypeFromArg(const char *useANGLEArg, uint32_t defaultDeviceType)
{
    if (useANGLEArg)
    {
        const std::string_view useANGLEView(useANGLEArg);
        if (useANGLEView == "swiftshader")
        {
            return EGL_PLATFORM_ANGLE_DEVICE_TYPE_SWIFTSHADER_ANGLE;
        }
        if (useANGLEView.find("null") != std::string_view::npos)
        {
            return EGL_PLATFORM_ANGLE_DEVICE_TYPE_NULL_ANGLE;
        }
    }
    return defaultDeviceType;
}

bool IsStackTraceDisabled()
{
    // Allow suppressing stack backtraces in large test sweeps to avoid slow
    // symbol resolution (addr2line on POSIX, StackWalker on Windows) on each
    // test failure. Uses raw getenv() to avoid heap allocation in crash and
    // signal handling contexts.
    // Treats empty or "0" as enabled, and any other non-null value (e.g. "1")
    // as disabled.
    const char *env = getenv("ANGLE_DISABLE_STACK_TRACES");
    if (env == nullptr)
    {
        return false;
    }
    std::string_view envView(env);
    return !envView.empty() && envView != "0";
}
}  // namespace angle
