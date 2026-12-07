#!/usr/bin/env perl
#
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

# Unit test for webkitdirs::determineIsCMakeBuild with neither an argument nor a
# BuildSystem marker: Cocoa defaults to Xcode, even though a CMake tree is
# present in the build directory. The function caches its answer in a
# script-global, so each scenario lives in its own .pl file (test-webkitperl runs
# each in a fresh process).
use strict;
use warnings;
use File::Path qw(make_path);
use File::Spec;
use File::Temp qw(tempdir);
use Test::More;
use webkitdirs;

plan(tests => 2);

# isCMakeBuild() short-circuits to true on non-Cocoa ports, and productDir()
# depends on the port, so force the Cocoa port to keep the assertions
# platform-independent (webkitperl runs on non-Cocoa bots too).
no warnings qw(redefine prototype);
*webkitdirs::portName = sub { webkitdirs::Cocoa() };
use warnings qw(redefine prototype);

my $configuration = "Debug";
my $base = tempdir(CLEANUP => 1);

# A configured CMake tree no longer selects itself; only the marker does.
my $cmakeBuild = File::Spec->catdir($base, "cmake-mac", $configuration);
make_path($cmakeBuild);
open(my $fh, ">", File::Spec->catfile($cmakeBuild, "CMakeCache.txt")) or die "Could not create CMakeCache.txt: $!";
close($fh);

setBaseProductDir($base);
setConfiguration($configuration);

@ARGV = ();
webkitdirs::determineIsCMakeBuild();

ok(!isCMakeBuild(), "no BuildSystem marker defaults to Xcode");
is(productDir(), File::Spec->catdir($base, $configuration), "productDir() names the Xcode tree");
