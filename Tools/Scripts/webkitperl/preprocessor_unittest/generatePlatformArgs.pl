#!/usr/bin/env perl

# Copyright (C) 2026 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#     notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#     notice, this list of conditions and the following disclaimer in the
#     documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
# DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
# (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
# LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
# ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
# SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

# Unit tests for the define names Source/WTF/Scripts/generate-platform-args passes to the generators and Swift.

use strict;
use warnings;

use File::Spec;
use File::Temp qw(tempdir);
use FindBin;
use Test::More;

my $generatePlatformArgs = File::Spec->catfile($FindBin::Bin, "..", "..", "..", "..", "Source", "WTF", "Scripts", "generate-platform-args");
my $webKitMacros = File::Spec->catfile($FindBin::Bin, "..", "..", "..", "..", "Source", "cmake", "WebKitMacros.cmake");
my $platformHeaders = File::Spec->catdir($FindBin::Bin, "resources", "platform");
my $sarReleaseHeaders = File::Spec->catdir($FindBin::Bin, "resources", "security-release");
my $level5Headers = File::Spec->catdir($FindBin::Bin, "resources", "security-release-level-5");
my $level7Headers = File::Spec->catdir($FindBin::Bin, "resources", "security-release-level-7");

my $clang = `/bin/sh -c 'command -v clang' 2>/dev/null`;
chomp($clang);
my $cmake = `/bin/sh -c 'command -v cmake' 2>/dev/null`;
chomp($cmake);

my $marker = "RELEASE_SECURITY_UPDATE_IS_MACRO_FUNCTION";
my @invalid = sort($marker, "RELEASE_SECURITY_UPDATE_CURRENT_INVALID");

sub printFeatureDefines
{
    my @arguments = @_;
    my $command = join(" ", map { "'$_'" } ($generatePlatformArgs, "--print-feature-defines", @arguments));
    my @names = split(/\n/, `$command 2>/dev/null`);
    return ($? >> 8, { map { $_ => 1 } @names });
}

sub securityAccelerationNames
{
    my $names = shift;
    return [sort grep { /^(RC_REMOVE_SEC_ACCEL_|LOG_FOO|UNRELATED_NAME)/ } keys %$names];
}

sub securityReleaseNames
{
    my $names = shift;
    return [sort grep { /^RELEASE_SECURITY_UPDATE_/ } keys %$names];
}

sub level
{
    my $current = shift;
    return sort($marker, "RELEASE_SECURITY_UPDATE_CURRENT_$current");
}

SKIP: {
    skip "clang is not installed", 29 unless $clang;

    my @securityAccelerationFlags = ("-DRC_REMOVE_SEC_ACCEL_5", "-DLOG_FOO=1", "-DUNRELATED_NAME=1");
    my ($status, $names) = printFeatureDefines("--", $clang, "-x", "c++", "-E", "-P", "-dM", "-I", $platformHeaders, "-include", "wtf/Platform.h",
        @securityAccelerationFlags, "-");
    is($status, 0, "generate-platform-args --print-feature-defines succeeds");
    is_deeply(securityAccelerationNames($names), ["LOG_FOO", "RC_REMOVE_SEC_ACCEL_5"],
        "RC_REMOVE_SEC_ACCEL_ names reach the generators");

    ($status, $names) = printFeatureDefines("--", $clang, "-x", "c++", "-E", "-P", "-dM", "/dev/null");
    isnt($status, 0, "--print-feature-defines fails when the clang command does not read stdin");

    my @clangCommand = ($clang, "-x", "c++", "-E", "-P", "-dM", "-I", $platformHeaders, "-include", "wtf/Platform.h");
    my @internalSDKCommand = ("--", @clangCommand, "-DTEST_INTERNAL_SDK");

    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $level5Headers, "-");
    is($status, 0, "an internal SDK with the header succeeds");
    is_deeply(securityReleaseNames($names), [level(5)], "a header built at level 5 passes RELEASE_SECURITY_UPDATE_CURRENT_5 without SAR_RELEASE");
    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $level5Headers, "-DSAR_RELEASE=6", "-");
    is_deeply(securityReleaseNames($names), [level(5)], "SAR_RELEASE does not change the level of a header built at level 5, as in C++");
    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $level5Headers, @securityAccelerationFlags, "-");
    ok($status == 0 && eq_array(securityAccelerationNames($names), ["LOG_FOO", "RC_REMOVE_SEC_ACCEL_5"])
        && eq_array(securityReleaseNames($names), [level(5)]),
        "RC_REMOVE_SEC_ACCEL_ names reach the generators alongside RELEASE_SECURITY_UPDATE_CURRENT");

    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $sarReleaseHeaders, "-DSAR_RELEASE=6", "-");
    ok($status == 0 && eq_array(securityReleaseNames($names), [level(6)]), "a header that reads SAR_RELEASE=6 passes RELEASE_SECURITY_UPDATE_CURRENT_6");
    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $sarReleaseHeaders, "-DSAR_RELEASE=40", "-");
    ok($status == 0 && eq_array(securityReleaseNames($names), [level(40)]), "a level has no upper bound");
    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $sarReleaseHeaders, "-");
    ok($status == 0 && eq_array(securityReleaseNames($names), [@invalid]),
        "a header that reads an undefined SAR_RELEASE passes the invalid-level marker and succeeds");
    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $sarReleaseHeaders, "-DSAR_RELEASE=0", "-");
    ok($status == 0 && eq_array(securityReleaseNames($names), [@invalid]), "level 0 passes the invalid-level marker");

    ($status, $names) = printFeatureDefines(@internalSDKCommand, "-I", $level7Headers, "-isystem", $level5Headers, "-");
    is_deeply(securityReleaseNames($names), [level(7)], "a stand-in header in an earlier include directory sets the level");

    ($status, $names) = printFeatureDefines("--", @clangCommand, "-DTEST_INTERNAL_SDK", "-");
    is($status, 0, "an internal SDK without the header succeeds");
    is_deeply(securityReleaseNames($names), [$marker], "an internal SDK without the header passes no level");

    ($status, $names) = printFeatureDefines("--", @clangCommand, "-I", $level5Headers, "-");
    is($status, 0, "a public SDK succeeds");
    is_deeply(securityReleaseNames($names), [$marker], "a public SDK passes no level");

    my $cmakeMode = sub {
        my @flags = @_;
        my $outputDirectory = tempdir(CLEANUP => 1);
        my $cmakeconfig = File::Spec->catfile($outputDirectory, "cmakeconfig.h");
        my $response = File::Spec->catfile($outputDirectory, "platform-swift-args.resp");
        open(my $fh, ">", $cmakeconfig) or die "Cannot write $cmakeconfig";
        print $fh "#define ENABLE_CMAKE_FEATURE 1\n";
        close($fh);
        my $command = join(" ", map { "'$_'" } ($generatePlatformArgs, "--cmake", "--output", $response, "--cmakeconfig", $cmakeconfig, "--", @clangCommand, @flags));
        `$command 2>/dev/null`;
        my $status = $? >> 8;
        open($fh, "<", $response) or return ($status, {});
        my %names = map { chomp; /^-D(\w+(?:=\S+)?)$/ ? ($1 => 1) : () } <$fh>;
        close($fh);
        return ($status, \%names);
    };

    ($status, $names) = $cmakeMode->("-DTEST_INTERNAL_SDK", "-I", $level5Headers, "-");
    ok($status == 0 && $names->{ENABLE_FROM_PLATFORM_H} && eq_array(securityReleaseNames($names), []),
        "--cmake passes Swift no RELEASE_SECURITY_UPDATE_ names");
    ($status, $names) = $cmakeMode->(@securityAccelerationFlags, "-");
    ok($status == 0 && eq_array(securityAccelerationNames($names), ["LOG_FOO", "RC_REMOVE_SEC_ACCEL_5"]),
        "--cmake passes RC_REMOVE_SEC_ACCEL_ names to Swift");
    ($status, $names) = $cmakeMode->("/dev/null");
    isnt($status, 0, "--cmake fails when the clang command does not read stdin");

    my @unevaluableClangCommand = (@clangCommand,
        "-DENABLE_EXPRESSION=(ENABLE_FROM_PLATFORM_H || ENABLE_UNDEFINED)", "-DHAVE_ALIAS=UNDEFINED_NAME",
        "-DENABLE_ALIAS=ENABLE_FROM_PLATFORM_H", "-DENABLE_NEGATION=!ENABLE_FROM_PLATFORM_H", "-");
    my $command = join(" ", map { "'$_'" } ($generatePlatformArgs, "--print-feature-defines", "--", @unevaluableClangCommand));
    my $errors = `$command 2>&1 >/dev/null`;
    isnt($? >> 8, 0, "generate-platform-args fails on a macro it cannot evaluate");
    is_deeply([sort $errors =~ /^\s*#define (ENABLE_EXPRESSION|HAVE_ALIAS|ENABLE_ALIAS|ENABLE_NEGATION) /mg], ["ENABLE_EXPRESSION", "HAVE_ALIAS"],
        "generate-platform-args names expressions and aliases of undefined macros, not aliases or negations of defined ones");

    SKIP: {
        skip "cmake is not installed", 2 unless $cmake;

        my $cmakeIncludeFlags = sub {
            my ($buildType, $cxxFlags, $cxxConfigFlags) = @_;
            my $outputDirectory = tempdir(CLEANUP => 1);
            my $script = File::Spec->catfile($outputDirectory, "include-flags.cmake");
            my $output = File::Spec->catfile($outputDirectory, "include-flags.txt");
            open(my $fh, ">", $script) or die "Cannot write $script";
            print $fh "set(CMAKE_BUILD_TYPE \"$buildType\")\nset(CMAKE_CXX_FLAGS \"$cxxFlags\")\nset(CMAKE_CXX_FLAGS_RELEASE \"$cxxConfigFlags\")\n",
                "include(\"$webKitMacros\")\n_webkit_cxx_include_flags(_flags)\nlist(JOIN _flags \"\\n\" _flags)\nfile(WRITE \"$output\" \"\${_flags}\")\n";
            close($fh);
            `'$cmake' -P '$script' 2>/dev/null`;
            open($fh, "<", $output) or return ();
            my @flags = map { chomp; $_ } <$fh>;
            close($fh);
            return grep { length } @flags;
        };

        my @flags = $cmakeIncludeFlags->("Debug", "-DFOO=1 -I $level7Headers -O2", "-I /not/this/configuration");
        ($status, $names) = printFeatureDefines(@internalSDKCommand, @flags, "-isystem", $level5Headers, "-");
        is_deeply(securityReleaseNames($names), [level(7)], "a stand-in header passed as -I in CMAKE_CXX_FLAGS sets the level");
        @flags = $cmakeIncludeFlags->("Release", "-O2", "-isystem$level7Headers");
        ($status, $names) = printFeatureDefines(@internalSDKCommand, @flags, "-isystem", $level5Headers, "-");
        is_deeply(securityReleaseNames($names), [level(7)], "a stand-in header passed as -isystem in CMAKE_CXX_FLAGS_RELEASE sets the level");
    }

    SKIP: {
        skip "xcrun is not installed", 6 unless -x "/usr/bin/xcrun";

        my $runXcodeMode = sub {
            my ($definitions, $headerSearchPaths, $systemHeaderSearchPaths) = @_;
            my $outputDirectory = tempdir(CLEANUP => 1);
            local $ENV{ARCHS} = "arm64";
            local $ENV{BUILT_PRODUCTS_DIR} = $platformHeaders;
            local $ENV{HEADER_SEARCH_PATHS} = $headerSearchPaths // "";
            local $ENV{SYSTEM_HEADER_SEARCH_PATHS} = $systemHeaderSearchPaths // "";
            local $ENV{CLANG_CXX_LANGUAGE_STANDARD} = "c++2b";
            local $ENV{DERIVED_FILES_DIR} = $outputDirectory;
            local $ENV{GCC_PREPROCESSOR_DEFINITIONS} = $definitions;
            local $ENV{LLVM_TARGET_TRIPLE_OS_VERSION} = "macos14.0";
            local $ENV{LLVM_TARGET_TRIPLE_VENDOR} = "apple";
            local $ENV{SCRIPT_OUTPUT_FILE_0} = File::Spec->catfile($outputDirectory, "platform-enabled-swift-args.arm64.resp");
            `'$generatePlatformArgs' 2>/dev/null`;
            my $status = $? >> 8;
            open(my $fh, "<", $ENV{SCRIPT_OUTPUT_FILE_0}) or return ($status, {});
            my %names = map { chomp; s/^-D//r => 1 } <$fh>;
            close($fh);
            return ($status, \%names);
        };

        ($status, $names) = $runXcodeMode->("TEST_INTERNAL_SDK SAR_RELEASE=6", $sarReleaseHeaders);
        ok($status == 0 && eq_array(securityReleaseNames($names), [level(6)]),
            "an internal-SDK Xcode build reads RELEASE_SECURITY_UPDATE_CURRENT with its build settings");
        ($status, $names) = $runXcodeMode->("TEST_INTERNAL_SDK", $level7Headers, $level5Headers);
        ok($status == 0 && eq_array(securityReleaseNames($names), [level(7)]),
            "a stand-in header in HEADER_SEARCH_PATHS sets the level of an Xcode build");
        ($status, $names) = $runXcodeMode->("TEST_INTERNAL_SDK SAR_RELEASE=6");
        ok($status == 0 && eq_array(securityReleaseNames($names), [$marker]), "an internal-SDK Xcode build without the header passes no level");
        ($status, $names) = $runXcodeMode->("SAR_RELEASE=6", $level5Headers);
        ok($status == 0 && eq_array(securityReleaseNames($names), [$marker]), "a public-SDK Xcode build passes no level");
        ($status, $names) = $runXcodeMode->("RC_REMOVE_SEC_ACCEL_5 LOG_FOO=1 UNRELATED_NAME=1");
        ok($status == 0 && eq_array(securityAccelerationNames($names), ["LOG_FOO", "RC_REMOVE_SEC_ACCEL_5"]),
            "an Xcode build passes RC_REMOVE_SEC_ACCEL_ names to Swift and the generators");
        ($status, $names) = $runXcodeMode->("TEST_INTERNAL_SDK RC_REMOVE_SEC_ACCEL_5 LOG_FOO=1 UNRELATED_NAME=1", $level5Headers);
        ok($status == 0 && eq_array(securityAccelerationNames($names), ["LOG_FOO", "RC_REMOVE_SEC_ACCEL_5"])
            && eq_array(securityReleaseNames($names), [level(5)]),
            "an Xcode build passes RC_REMOVE_SEC_ACCEL_ names alongside RELEASE_SECURITY_UPDATE_CURRENT");
    }
}

done_testing();
