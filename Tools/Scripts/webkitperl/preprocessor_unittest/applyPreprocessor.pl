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

# Unit tests for applyPreprocessor() in Source/WebCore/bindings/scripts/preprocessor.pm.

use strict;
use warnings;

use File::Spec;
use File::Temp qw(tempfile);
use FindBin;
use Test::More;

use lib File::Spec->catdir($FindBin::Bin, "..", "..", "..", "..", "Source", "WebCore", "bindings", "scripts");
require preprocessor;

sub preprocess
{
    my ($content, $defines) = @_;
    my ($fh, $fileName) = tempfile(SUFFIX => ".idl", UNLINK => 1);
    print $fh $content;
    close($fh);
    return join("", applyPreprocessor($fileName, $defines));
}

my $sarGuard = "#ifdef RC_REMOVE_SEC_ACCEL_5\nold\n#else\nnew\n#endif // RC_REMOVE_SEC_ACCEL_5\n";
is(preprocess($sarGuard, "RC_REMOVE_SEC_ACCEL_5"), "old\n", "#ifdef keeps its block when the macro is defined");
is(preprocess($sarGuard, ""), "new\n", "#ifdef takes #else when the macro is undefined");

my $ifndef = "#ifndef RC_REMOVE_SEC_ACCEL_5\nnew\n#endif\n";
is(preprocess($ifndef, ""), "new\n", "#ifndef keeps its block when the macro is undefined");
is(preprocess($ifndef, "RC_REMOVE_SEC_ACCEL_5"), "", "#ifndef drops its block when the macro is defined");

my $ifdefElif = "#ifdef A\na\n#elif defined(B)\nb\n#else\nc\n#endif\n";
is(preprocess($ifdefElif, "B"), "b\n", "#elif follows a false #ifdef");
is(preprocess($ifdefElif, "A B"), "a\n", "#elif is skipped after a true #ifdef");

is(preprocess("#if defined(X) && X\n#ifdef Y\ninner\n#endif\n#endif\nafter\n", "Y"), "after\n",
    "#ifdef nested in a false #if stays dropped");

my $notDefined = "#if !defined(RC_REMOVE_SEC_ACCEL_5)\nnew\n#else\nold\n#endif\n";
is(preprocess($notDefined, "RC_REMOVE_SEC_ACCEL_5"), "old\n", "!defined(X) is false when X is defined");
is(preprocess($notDefined, ""), "new\n", "!defined(X) is true when X is undefined");
is(preprocess("#if !X\nnew\n#endif\n", "X"), "", "!X is false when X is defined");
is(preprocess("#if defined(A) && !defined(B)\nab\n#endif\n", "A B"), "", "!defined(X) combines with other terms");
is(preprocess("#if defined(A) && !defined(B)\nab\n#endif\n", "A"), "ab\n", "!defined(X) in a conjunction is true when X is undefined");
is(preprocess("#if !defined(RC_REMOVE_SEC_ACCEL_5) // fixed\nnew\n#else\nold\n#endif\n", "RC_REMOVE_SEC_ACCEL_5"), "old\n",
    "a trailing comment does not change a condition");
is(preprocess("#if defined(X) && X\nx\n#elif !defined(RC_REMOVE_SEC_ACCEL_5) // fixed\nnew\n#endif\n", ""), "new\n",
    "a trailing comment does not change an #elif condition");

my $marker = "RELEASE_SECURITY_UPDATE_IS_MACRO_FUNCTION";
sub level { my $current = shift; return "$marker RELEASE_SECURITY_UPDATE_CURRENT_$current"; }
my $invalid = "$marker RELEASE_SECURITY_UPDATE_CURRENT_INVALID";
my $rsu6 = "#if RELEASE_SECURITY_UPDATE(6)\nnew\n#else\nold\n#endif // RELEASE_SECURITY_UPDATE(6)\n";
is(preprocess($rsu6, level(6)), "new\n", "RELEASE_SECURITY_UPDATE(6) is true at level 6");
is(preprocess($rsu6, level(7)), "new\n", "RELEASE_SECURITY_UPDATE(6) is true at level 7");
is(preprocess($rsu6, level(5)), "old\n", "RELEASE_SECURITY_UPDATE(6) is false at level 5");
is(preprocess("#if !RELEASE_SECURITY_UPDATE(6)\nold\n#endif\n", level(6)), "",
    "!RELEASE_SECURITY_UPDATE(6) is false at level 6");
is(preprocess("#if !RELEASE_SECURITY_UPDATE(6)\nold\n#endif\n", level(5)), "old\n",
    "!RELEASE_SECURITY_UPDATE(6) is true at level 5");
is(preprocess("#if defined(X) && X\nx\n#elif RELEASE_SECURITY_UPDATE(6)\nnew\n#endif\n", level(6)), "new\n",
    "#elif evaluates a macro function");
my $mixed = "#if defined(ENABLE_FOO) && ENABLE_FOO && RELEASE_SECURITY_UPDATE(6)\nnew\n#else\nold\n#endif\n";
is(preprocess($mixed, level(6) . " ENABLE_FOO"), "new\n", "a macro function combines with other defines");
is(preprocess($mixed, level(6)), "old\n", "an undefined define keeps a combined condition false");
is(preprocess("#if RELEASE_SECURITY_UPDATE(12)\nnew\n#else\nold\n#endif\n", level(12)), "new\n", "a multi-digit argument compares as a number");
is(preprocess("#if RELEASE_SECURITY_UPDATE(12)\nnew\n#else\nold\n#endif\n", level(9)), "old\n", "a multi-digit argument above the level is false");
is(preprocess("#if RELEASE_SECURITY_UPDATE(33)\nnew\n#else\nold\n#endif\n", level(40)), "new\n", "a level has no upper bound");
is(preprocess("#if defined(ENABLE_FOO) && ENABLE_FOO\nfoo\n#endif\n", "ENABLE_FOO"), "foo\n",
    "a condition without a macro function needs no probe");
is(preprocess("#if RELEASE_SECURITY_UPDATE(6) // fixed\nnew\n#else\nold\n#endif\n", level(5)), "old\n",
    "a trailing comment does not change a macro function condition");

eval { preprocess("#if RELEASE_SECURITY_UPDATE(0)\nnew\n#endif\n", level(6)) };
like($@, qr/RELEASE_SECURITY_UPDATE\(0\).*from 1/, "an argument below 1 stops preprocessing");

is(preprocess("#if ! RELEASE_SECURITY_UPDATE ( 6 )\nold\n#endif\n", level(5)), "old\n",
    "spaces around ! and the argument do not change a macro function condition");
is(preprocess("#if !(RELEASE_SECURITY_UPDATE(6))\nold\n#endif\n", level(6)), "",
    "!(RELEASE_SECURITY_UPDATE(6)) is false at level 6");

my $existingForms = <<'END';
#if defined(ENABLE_FOO) && ENABLE_FOO
foo
#endif
#if defined(ENABLE_BAR) && ENABLE_BAR
bar
#else
notBar
#endif
#if !(defined(ENABLE_FOO) && ENABLE_FOO)
notFoo
#endif
#ifdef RC_REMOVE_SEC_ACCEL_5
original
#else
fixed
#endif // RC_REMOVE_SEC_ACCEL_5
#ifndef RC_REMOVE_SEC_ACCEL_5
added
#endif
#if defined(RC_REMOVE_SEC_ACCEL_5) && RC_REMOVE_SEC_ACCEL_5
originalToo
#endif
END
for my $build ("", $marker, level(6), $invalid) {
    is(preprocess($existingForms, "$build ENABLE_FOO"), "foo\nnotBar\nfixed\nadded\n",
        "existing directive forms without RC_REMOVE_SEC_ACCEL_5, with defines '$build'");
    is(preprocess($existingForms, "$build ENABLE_FOO RC_REMOVE_SEC_ACCEL_5"), "foo\nnotBar\noriginal\noriginalToo\n",
        "existing directive forms with RC_REMOVE_SEC_ACCEL_5, with defines '$build'");
}

my $bothGuards = "#ifdef RC_REMOVE_SEC_ACCEL_5\nsar5Original\n#else\nsar5Fixed\n#endif\n$rsu6";
is(preprocess($bothGuards, level(5) . " RC_REMOVE_SEC_ACCEL_5"), "sar5Original\nold\n",
    "RC_REMOVE_SEC_ACCEL_5 and RELEASE_SECURITY_UPDATE(6) in one file keep both original branches");
is(preprocess($bothGuards, level(6)), "sar5Fixed\nnew\n",
    "RC_REMOVE_SEC_ACCEL_5 and RELEASE_SECURITY_UPDATE(6) in one file take both fixed branches");

eval { preprocess($rsu6, "RELEASE_SECURITY_UPDATE_CURRENT_6") };
like($@, qr/RELEASE_SECURITY_UPDATE\(6\).*not probed/, "a macro function the build did not probe stops preprocessing");

eval { preprocess($rsu6, $invalid) };
like($@, qr/RELEASE_SECURITY_UPDATE\(6\).*RELEASE_SECURITY_UPDATE_CURRENT is not a positive number/,
    "a macro function stops preprocessing when the header gives no level");
is(preprocess("#if defined(ENABLE_FOO) && ENABLE_FOO\nfoo\n#endif\n", "$invalid ENABLE_FOO"), "foo\n",
    "a header that gives no level does not stop a file that does not use the macro function");
is(preprocess("#if defined(X) && X\n#if RELEASE_SECURITY_UPDATE(6)\nnew\n#endif\n#endif\nafter\n", $invalid), "after\n",
    "a header that gives no level does not stop a use inside an excluded block");
eval { preprocess($rsu6, level(0)) };
like($@, qr/RELEASE_SECURITY_UPDATE\(6\).*not a positive number/, "a level of 0 stops preprocessing");
eval { preprocess($rsu6, level(5) . " RELEASE_SECURITY_UPDATE_CURRENT_7") };
like($@, qr/RELEASE_SECURITY_UPDATE\(6\).*more than one level \(5, 7\)/, "two levels stop preprocessing");
eval { preprocess($rsu6, "$marker RELEASE_SECURITY_UPDATE_CURRENT_SAR_RELEASE") };
like($@, qr/RELEASE_SECURITY_UPDATE\(6\).*not probed/, "a level that is not a number stops preprocessing");

eval { preprocess($rsu6, $marker) };
like($@, qr/RELEASE_SECURITY_UPDATE\(6\).*not probed/, "a macro function stops preprocessing on a build that only marks it");

eval { preprocess("#if UNKNOWN_MACRO_FUNCTION(1)\nnew\n#endif\n", level(6)) };
like($@, qr/UNKNOWN_MACRO_FUNCTION\(1\).*not probed/, "an unknown macro function stops preprocessing");

for my $condition ("defined(A) || defined(B)", "ENABLE(FOO)", "VERSION >= 2", "defined A") {
    eval { preprocess("#if $condition\nnew\n#endif\n", "A B ENABLE_FOO VERSION") };
    like($@, qr/cannot evaluate .*\Q$condition\E/, "an unrecognized condition stops preprocessing: $condition");
}
eval { preprocess("#if defined(A) && A\na\n#elif defined(B) || defined(C)\nb\n#endif\n", "") };
like($@, qr/cannot evaluate .*\Qdefined(B) || defined(C)\E/, "an unrecognized #elif condition stops preprocessing when the #elif is reached");
eval { preprocess("#if defined(A) && A && defined(B) || defined(C)\nnew\n#endif\n", "") };
like($@, qr/cannot evaluate .*\Qdefined(B) || defined(C)\E/, "an unrecognized term after a false term stops preprocessing");

is(preprocess("#if defined(A) && A\na\n#elif defined(B) || defined(C)\nb\n#endif\n", "A"), "a\n",
    "an #elif after a taken branch is not evaluated");
is(preprocess("#if defined(X) && X\n#if RELEASE_SECURITY_UPDATE(6)\nnew\n#endif\n#endif\nafter\n", ""), "after\n",
    "a macro function inside an excluded block is not evaluated");
is(preprocess("#if defined(X) && X\n#if defined(A) || defined(B)\na\n#elif VERSION >= 2\nb\n#else\nc\n#endif\n#endif\nafter\n", "A"), "after\n",
    "unrecognized conditions inside an excluded block are not evaluated");

for my $directive ("#ifdef RELEASE_SECURITY_UPDATE", "#ifndef RELEASE_SECURITY_UPDATE", "#if defined(RELEASE_SECURITY_UPDATE)",
    "#if RELEASE_SECURITY_UPDATE", "#if RELEASE_SECURITY_UPDATE_CURRENT", "#if defined(ENABLE_FOO) && RELEASE_SECURITY_UPDATE_CURRENT",
    "#ifdef RELEASE_SECURITY_UPDATE_CURRENT_6", "#ifdef RELEASE_SECURITY_UPDATE_CURRENT_INVALID", "#if !defined($marker)") {
    for my $defines (level(6) . " ENABLE_FOO", $marker) {
        eval { preprocess("$directive\nnew\n#endif\n", $defines) };
        like($@, qr/RELEASE_SECURITY_UPDATE\(n\)/, "'$directive' stops preprocessing with defines '$defines'");
    }
}
eval { preprocess("#ifdef FOO_BAR\nnew\n#endif\n", "FOO_IS_MACRO_FUNCTION") };
like($@, qr/FOO\(n\)/, "a probe name of any marked macro function stops preprocessing");
is(preprocess("#ifdef RELEASE_SECURITY_UPDATE\nnew\n#else\nold\n#endif\n", ""), "old\n",
    "an unmarked name is an ordinary define");
is(preprocess("#if defined(X) && X\n#ifdef RELEASE_SECURITY_UPDATE\nnew\n#endif\n#endif\nafter\n", level(6)), "after\n",
    "a macro function name inside an excluded block is not evaluated");

done_testing();
