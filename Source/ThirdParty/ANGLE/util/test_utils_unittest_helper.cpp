//
// Copyright 2019 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// system_utils_unittest_helper.cpp: Helper to the SystemUtils.RunApp unittest

#include "test_utils_unittest_helper.h"
#include "common/unsafe_buffers.h"

#include "../src/tests/test_utils/runner/TestSuite.h"
#include "common/span.h"
#include "common/system_utils.h"

#include <iostream>
#include <string_view>

// This variable is also defined in angle_unittest_main.
bool gVerbose = false;

int main(int argc, char **argv)
{
    // SAFETY: The C++ standard guarantees that `argc` is non-negative and
    // main()'s `argv` points to `argc` pointers to null-terminated strings.
    angle::Span<char *> args = ANGLE_UNSAFE_BUFFERS(angle::Span(argv, static_cast<size_t>(argc)));

    bool runTestSuite = false;

    if (!args.empty())
    {
        for (const char *arg : args.subspan(1))
        {
            if (std::string_view(arg) == kRunTestSuite)
            {
                runTestSuite = true;
            }
        }
    }

    if (runTestSuite)
    {
        angle::TestSuite testSuite(&argc, argv);
        return testSuite.run();
    }

    if (args.size() != 3 || std::string_view(args[1]) != kRunAppTestArg1 ||
        std::string_view(args[2]) != kRunAppTestArg2)
    {
        const char *programName = args.empty() ? "test_utils_unittest_helper" : args[0];
        std::cerr << "Expected command line:\n"
                  << programName << " " << kRunAppTestArg1 << " " << kRunAppTestArg2 << "\n";
        return EXIT_FAILURE;
    }

    std::string env = angle::GetEnvironmentVar(kRunAppTestEnvVarName);
    if (env == "")
    {
        std::cout << kRunAppTestStdout << std::flush;
        std::cerr << kRunAppTestStderr;
    }
    else
    {
        std::cerr << env;
    }

    return EXIT_SUCCESS;
}
