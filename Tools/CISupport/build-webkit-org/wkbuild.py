# Copyright (C) 2010, 2026 Apple Inc. All rights reserved.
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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Functions relating to building WebKit"""

import re

# The macOS bot platforms, oldest first. A bot reads the versioned
# LayoutTests/platform/mac-<version> directories for its own version and for
# every newer version, except for the newest version, which has no versioned
# directory in its default search path. This mirrors
# MacPort.default_baseline_search_path() in webkitpy.
_MAC_PLATFORMS = [
    "mac-yosemite",
    "mac-elcapitan",
    "mac-sierra",
    "mac-highsierra",
    "mac-mojave",
    "mac-catalina",
    "mac-monterey",
    "mac-ventura",
    "mac-sonoma",
    "mac-sequoia",
    "mac-tahoe",
    "mac-golden-gate",
]


def _mac_version_directories():
    entries = []
    for index, platform in enumerate(_MAC_PLATFORMS):
        version = platform[len("mac-"):].replace("-", "-?")
        if platform == _MAC_PLATFORMS[-1]:
            platforms = [platform]
        else:
            platforms = _MAC_PLATFORMS[:index + 1]
        entries.append((r"LayoutTests/platform/mac-%s(?:-wk[12])?" % version, platforms))
        # Any other directory of a version, such as mac-goldengate-wk2-pixel,
        # is only added explicitly for specific test runs on that version.
        entries.append((r"LayoutTests/platform/mac-%s-[^/]+" % version, [platform]))
    return entries


def _should_file_trigger_build(target_platform, file):
    # The directories and patterns lists below map directory names or
    # regexp patterns to the bot platforms for which they should trigger a
    # build. Mapping to the empty list means that no builds should be
    # triggered on any platforms. Earlier directories/patterns take
    # precendence over later ones.

    # FIXME: The patterns below have only been verified to be correct on
    # the platforms listed below. We should implement this for other platforms
    # and start using it for their bots. Someone familiar with each platform
    # will have to figure out what the right set of directories/patterns is for
    # that platform.
    assert target_platform in (
        "mac-yosemite",
        "mac-elcapitan",
        "mac-sierra",
        "mac-highsierra",
        "mac-mojave",
        "mac-catalina",
        "mac-monterey",
        "mac-ventura",
        "mac-sonoma",
        "mac-sequoia",
        "mac-tahoe",
        "mac-golden-gate",
        "ios-26",
        "ios-27",
        "ios-simulator-27",
        "visionos-27",
        "visionos-simulator-27",
        "tvos-27",
        "tvos-simulator-27",
        "watchos-27",
        "watchos-simulator-27",
    )

    # Paths relative to the root of the repository that never affect a build
    # on any bots. These are checked before everything else, so that a
    # directory name inside them (for example "mac") can't trigger a build.
    non_build_patterns = [
        r"(?:^|/)\.(?:claude|codex|gemini|github)/",
        r"^metadata/",
        r"^Tools/CISupport/(?:ews-app|ews-build|ews-build-webserver|build-webkit-org-webserver)/",
        r"^(?!Source/).*\.md$",
    ]

    directories = [
        # Directories that should trigger builds on only some bots. These
        # must come before the directories below that shouldn't trigger
        # builds, because the dashboard is inside of public_html. The perf
        # bot is triggered by the Golden Gate release build, and the
        # dashboard tests run on every bot that runs layout tests.
        ("PerformanceTests", ["mac-golden-gate"]),
        ("Tools/CISupport/build-webkit-org/public_html/dashboard", ["mac", "ios-simulator-27", "visionos-simulator-27"]),

        # Directories that shouldn't trigger builds on any bots.
        ("Examples", []),
        ("ManualTests", []),
        ("Tools/CISupport/build-webkit-org/public_html", []),
        ("Websites", []),
        ("openvg", []),
        ("wx", []),
        (r"LayoutTests/platform/(?:glib|gtk|win|wpe)[^/]*", []),

        # Directories that should trigger builds on only some bots.
        (r"LayoutTests/platform/(?:ios-|ipad|iphone)[^/]*", ["ios"]),
        (r"LayoutTests/platform/visionos[^/]*", ["visionos"]),
        *_mac_version_directories(),
        # The other mac directories, such as mac-wk1, mac-wk2 and
        # mac-site-isolation, are read by every version of macOS.
        (r"LayoutTests/platform/mac-[^/]*", ["mac"]),
        ("LayoutTests/platform/mac", ["mac"]),
        ("LayoutTests/platform/wk2", ["mac", "ios", "visionos"]),
        ("cairo", ["win"]),
        ("cf", ["mac", "ios", "visionos", "tvos", "watchos"]),
        ("cocoa", ["mac", "ios", "visionos", "tvos", "watchos"]),
        ("curl", ["win"]),
        ("gobject", ["gtk"]),
        ("gstreamer", ["gtk"]),
        ("gtk", ["gtk"]),
        ("ios", ["ios", "visionos", "tvos", "watchos"]),
        ("mac", ["mac"]),
        ("objc", ["mac", "ios", "visionos", "tvos", "watchos"]),
        ("soup", ["gtk"]),
    ]
    patterns = [
        # Patterns that shouldn't trigger builds on any bots.
        (r"(?:^|/)ChangeLog.*$", []),
        (r"/LICENSE[^/]+$", []),
        (r"ARM(?:v7)?\.(?:cpp|h)$", []),
        (r"\.(?:bkl|mk)$", []),
        # Build system files for the ports that none of these bots build.
        (r"(?:^|/)(?:Platform|Options)(?:GTK|WPE|Win|PlayStation|JSCOnly)\.cmake$", []),
        (r"(?:^|/)Sources(?:GTK|WPE|Win)\.txt$", []),

        # Patterns that should trigger builds on only some bots.
        (r"Mac\.(?:cpp|h|mm)$", ["mac"]),
        (r"IOS\.(?:cpp|h|mm)$", ["ios", "visionos", "tvos", "watchos"]),
        (r"\.exp(?:\.in)?$", ["mac", "ios", "visionos", "tvos", "watchos"]),
        (r"\.order$", ["mac", "ios", "visionos", "tvos", "watchos"]),
        (r"\.xcconfig$", ["mac", "ios", "visionos", "tvos", "watchos"]),
        (r"\.xcodeproj/", ["mac", "ios", "visionos", "tvos", "watchos"]),
    ]

    base_platform = target_platform.split("-")[0]

    # See if the file can never affect a build.
    for pattern in non_build_patterns:
        if re.search(pattern, file):
            return False

    # See if the file is in one of the known directories.
    for directory, platforms in directories:
        if re.search(r"(?:^|/)%s/" % directory, file):
            return target_platform in platforms or base_platform in platforms

    # See if the file matches a known pattern.
    for pattern, platforms in patterns:
        if re.search(pattern, file):
            return target_platform in platforms or base_platform in platforms

    # See if the file is a platform-specific test result.
    match = re.match("LayoutTests/platform/(?P<platform>[^/]+)/", file)
    if match:
        # See if the file is a test result for this platform, our base
        # platform, or one of our sub-platforms.
        return match.group("platform") in (target_platform, base_platform) or match.group("platform").startswith("%s-" % target_platform)

    # The file isn't one we know about specifically, so we should assume we
    # have to build.
    return True


def should_build(target_platform, changed_files):
    """Returns true if the changed files affect the given platform, and
    thus a build should be performed. target_platform should be one of the
    platforms used in the build.webkit.org master's config.json file."""
    return any(_should_file_trigger_build(target_platform, file) for file in changed_files)
