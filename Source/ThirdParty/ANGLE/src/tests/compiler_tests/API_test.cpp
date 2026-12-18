//
// Copyright 2014 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// API_test.cpp:
//   Some tests for the compiler API.
//

#include <locale>
#include <string>

#include "GLSLANG/ShaderLang.h"
#include "angle_gl.h"
#include "common/unsafe_buffers.h"
#include "gtest/gtest.h"

TEST(APITest, CompareShBuiltInResources)
{
    ShBuiltInResources a_resources;
    memset(&a_resources, 88, sizeof(a_resources));
    sh::InitBuiltInResources(&a_resources);

    ShBuiltInResources b_resources;
    memset(&b_resources, 77, sizeof(b_resources));
    sh::InitBuiltInResources(&b_resources);

    ANGLE_UNSAFE_TODO(EXPECT_TRUE(memcmp(&a_resources, &b_resources, sizeof(a_resources)) == 0));
}

// Test that the samplers extracted from structs in GLSL and ESSL output are named after a hash of
// the path to the sampler.  The IR implements the same naming, and must produce the same hashes.
TEST(ExtractedSamplerNameTest, HashesPath)
{
    EXPECT_EQ("extractedSampler_4d879e193ed3170b", sh::GetExtractedSamplerNameFromPath("u.s"));
    EXPECT_EQ("extractedSampler_1ed9707ff9ab1f0d",
              sh::GetExtractedSamplerNameFromPath("u.inner.s"));
}

// Test that paths that differ only in where they are split into elements get different names.
TEST(ExtractedSamplerNameTest, PathsWithSameCharacters)
{
    EXPECT_NE(sh::GetExtractedSamplerNameFromPath("ab.c"),
              sh::GetExtractedSamplerNameFromPath("a.bc"));
}

// Test that the names of long paths are as short as those of other paths.
TEST(ExtractedSamplerNameTest, LongPath)
{
    const std::string field(1009, 'a');
    EXPECT_EQ("extractedSampler_a5cc13130532e951",
              sh::GetExtractedSamplerNameFromPath("u." + field));
    EXPECT_EQ("extractedSampler_c7fa01d01f4ffebc",
              sh::GetExtractedSamplerNameFromPath("v." + field));
}

// Test that the names do not depend on the global locale, which (as with en_US) could otherwise
// insert thousands separators in the hash.
TEST(ExtractedSamplerNameTest, IndependentOfGlobalLocale)
{
    // Groups digits by three with ',' as the separator, like en_US.
    class ThousandsSeparator : public std::numpunct<char>
    {
      protected:
        char do_thousands_sep() const override { return ','; }
        std::string do_grouping() const override { return "\3"; }
    };

    const std::locale previousLocale =
        std::locale::global(std::locale(std::locale::classic(), new ThousandsSeparator));
    const std::string name = sh::GetExtractedSamplerNameFromPath("u.s");
    std::locale::global(previousLocale);

    EXPECT_EQ("extractedSampler_4d879e193ed3170b", name);
}
