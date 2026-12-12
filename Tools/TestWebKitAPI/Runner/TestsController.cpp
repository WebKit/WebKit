/*
 * Copyright (C) 2010, 2020 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "TestsController.h"

#include <wtf/MainThread.h>
#include <wtf/ProcessPrivilege.h>
#include <wtf/Threading.h>
#include <wtf/Vector.h>
#include <wtf/text/AtomString.h>

namespace TestWebKitAPI {

class Printer : public ::testing::EmptyTestEventListener {
    virtual void OnTestPartResult(const ::testing::TestPartResult& test_part_result)
    {
        if (!test_part_result.failed())
            return;

        std::stringstream stream;
        stream << "\n";
        if (test_part_result.file_name())
            stream << test_part_result.file_name() << ":" << test_part_result.line_number();
        else
            stream << "File name unavailable";
        stream << "\n" << test_part_result.summary() << "\n\n";
        failures += stream.str();
    }

    virtual void OnTestEnd(const ::testing::TestInfo& test_info)
    {
        if (test_info.result()->Passed())
            std::cout << "**PASS** " << test_info.test_case_name() << "." << test_info.name() << "\n" << std::flush;
        else
            std::cout << "**FAIL** " << test_info.test_case_name() << "." << test_info.name() << "\n" << failures << "**END**\n" << std::flush;

        failures = std::string();
    }

    std::string failures;
};

TestsController& TestsController::singleton()
{
    static NeverDestroyed<TestsController> shared;
    return shared;
}

TestsController::TestsController()
{
    // FIXME: We currently initialize threading here to avoid assertion failures from
    // the ThreadRestrictionVerifier - https://bugs.webkit.org/show_bug.cgi?id=66112
    // We should make sure that all objects tested either initialize threading or inherit from
    // ThreadSafeRefCounted so that we don't have to initialize threading at all here.
    WTF::initializeMainThread();
    WTF::setProcessPrivileges(allPrivileges());
}

// Translates the runner-agnostic arguments that run-api-tests passes (see Runner/TestRunner.swift)
// into GoogleTest flags. Ports using the Swift runner have already done this; everything else,
// including GoogleTest's own flags, is passed through unchanged.
// FIXME: Remove this once every port runs the tests through the Swift entry point.
static Vector<std::string> googleTestArguments(int argc, char** argv)
{
    Vector<std::string> result;
    std::string filter;
    std::string skip;

    for (int i = 0; i < argc; ++i) {
        std::string_view argument = argv[i];
        bool hasValue = i + 1 < argc;
        if (!i)
            result.append(std::string { argument });
        else if (argument == "--list-tests")
            result.append("--gtest_list_tests");
        else if (argument == "--pretty")
            result.append("--gtest_brief=0");
        else if (argument == "--force")
            result.append("--gtest_also_run_disabled_tests");
        else if (argument == "--filter" && hasValue)
            filter += (filter.empty() ? "" : ":") + std::string { argv[++i] };
        else if (argument == "--skip" && hasValue)
            skip += (skip.empty() ? "" : ":") + std::string { argv[++i] };
        else if (argument == "--repetitions" && hasValue)
            result.append("--gtest_repeat=" + std::string { argv[++i] });
        else
            result.append(std::string { argument });
    }

    if (!skip.empty())
        filter += "-" + skip;
    if (!filter.empty())
        result.append("--gtest_filter=" + filter);

    return result;
}

bool TestsController::run(int originalArgc, char** originalArgv, bool* didRunAnyTest)
{
    auto arguments = googleTestArguments(originalArgc, originalArgv);
    Vector<char*> argvStorage;
    argvStorage.reserveInitialCapacity(arguments.size() + 1);
    for (auto& argument : arguments)
        argvStorage.append(argument.data());
    // GoogleTest reads argv[argc] when removing the flags it recognizes.
    argvStorage.append(nullptr);
    int argc = arguments.size();
    char** argv = argvStorage.mutableSpan().data();

    bool useDefaultPrinter = false;
    for (int i = 1; i < argc; ++i) {
        if (String::fromUTF8(argv[i]) == "--gtest_brief=0"_s)
            useDefaultPrinter = true;
    }

    ::testing::InitGoogleTest(&argc, argv);

    if (!useDefaultPrinter) {
        ::testing::TestEventListeners& listeners = ::testing::UnitTest::GetInstance()->listeners();
        delete listeners.Release(listeners.default_result_printer());
        listeners.Append(new Printer);
    }

    bool status = !RUN_ALL_TESTS();

    // A run only actually executes tests when we are not merely listing them and the
    // filter selected at least one test to run.
    auto& unitTest = *::testing::UnitTest::GetInstance();
    bool outDidRunAnyTest = !GTEST_FLAG_GET(list_tests) && unitTest.test_to_run_count() > 0;

    if (didRunAnyTest)
        *didRunAnyTest = outDidRunAnyTest;

    return status;
}

} // namespace TestWebKitAPI
