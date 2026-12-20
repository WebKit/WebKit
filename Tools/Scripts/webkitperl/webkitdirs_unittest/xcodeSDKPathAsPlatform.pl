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

# Unit tests for webkitdirs::isXcodeSDKPath($) and webkitdirs::xcodeSDKNameFromSDKPath($): the SDK path xcrun exports as SDKROOT.

use strict;
use warnings;

use Test::More;
use webkitdirs;

plan(tests => 9);

my $macSDKs = "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs";
ok(webkitdirs::isXcodeSDKPath("$macSDKs/MacOSX.sdk"), "an SDK path is a path");
ok(!webkitdirs::isXcodeSDKPath("macosx"), "a platform name is not a path");
ok(!webkitdirs::isXcodeSDKPath("macosx26.2.internal"), "a versioned SDK name is not a path");
is(webkitdirs::xcodeSDKNameFromSDKPath("$macSDKs/MacOSX.sdk"), "macosx", "MacOSX.sdk, the path a buildbot worker inherits from xcrun");
is(webkitdirs::xcodeSDKNameFromSDKPath("$macSDKs/MacOSX26.sdk"), "macosx", "MacOSX26.sdk");
is(webkitdirs::xcodeSDKNameFromSDKPath("$macSDKs/MacOSX26.2.sdk/"), "macosx", "MacOSX26.2.sdk with a trailing slash");
is(webkitdirs::xcodeSDKNameFromSDKPath("$macSDKs/MacOSX26.2.Internal.sdk"), "macosx.internal", "an internal SDK keeps .internal");
is(webkitdirs::xcodeSDKNameFromSDKPath("/Applications/Xcode.app/Contents/Developer/Platforms/iPhoneSimulator.platform/Developer/SDKs/iPhoneSimulator26.2.sdk"),
    "iphonesimulator", "iPhoneSimulator26.2.sdk");
ok(!webkitdirs::isValidXcodeSDKPlatformName(webkitdirs::xcodeSDKNameFromSDKPath("/tmp/Unknown1.0.sdk")), "an unknown SDK still names no platform");
