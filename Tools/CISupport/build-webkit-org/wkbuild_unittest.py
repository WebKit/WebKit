# Copyright (C) 2010, 2015, 2026 Apple Inc. All rights reserved.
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

import os
import unittest

from webkitcorepy import Config

from . import wkbuild

MAC_PLATFORMS = ["mac-yosemite", "mac-elcapitan", "mac-sierra", "mac-highsierra", "mac-mojave", "mac-catalina", "mac-monterey", "mac-ventura", "mac-sonoma", "mac-sequoia", "mac-tahoe", "mac-golden-gate"]
IOS_PLATFORMS = ["ios-26", "ios-27", "ios-simulator-27"]
VISIONOS_PLATFORMS = ["visionos-27", "visionos-simulator-27"]
TVOS_PLATFORMS = ["tvos-27", "tvos-simulator-27"]
WATCHOS_PLATFORMS = ["watchos-27", "watchos-simulator-27"]
EMBEDDED_PLATFORMS = IOS_PLATFORMS + VISIONOS_PLATFORMS + TVOS_PLATFORMS + WATCHOS_PLATFORMS
ALL_PLATFORMS = MAC_PLATFORMS + EMBEDDED_PLATFORMS


def macs_through(platform):
    """The macOS platforms that read the baselines of the given macOS version
    in their default search path: that version and every older one."""
    return MAC_PLATFORMS[:MAC_PLATFORMS.index(platform) + 1]


class ShouldBuildTest(unittest.TestCase):
    _should_build_tests = [
        (["ChangeLog", "Source/WebCore/ChangeLog", "Source/WebKit/ChangeLog-2011-02-11"], []),
        (["Websites/bugs.webkit.org/foo", "Source/WebCore/bar"], ["*"]),
        (["Websites/bugs.webkit.org/foo"], []),
        (["Source/JavaScriptCore/JavaScriptCore.xcodeproj/foo"], MAC_PLATFORMS + EMBEDDED_PLATFORMS),
        (["Source/JavaScriptCore/Configurations/Base.xcconfig"], MAC_PLATFORMS + EMBEDDED_PLATFORMS),
        (["LayoutTests/platform/mac/foo", "Source/WebCore/bar"], ["*"]),
        (["LayoutTests/foo"], ["*"]),
        (["LayoutTests/canvas/philip/tests/size.attributes.parse.exp-expected.txt", "LayoutTests/canvas/philip/tests/size.attributes.parse.exp.html"], ["*"]),
        (["LayoutTests/platform/mac-yosemite/foo"], macs_through("mac-yosemite")),
        (["LayoutTests/platform/mac-elcapitan/foo"], macs_through("mac-elcapitan")),
        (["LayoutTests/platform/mac-sierra/foo"], macs_through("mac-sierra")),
        (["LayoutTests/platform/mac-highsierra/foo"], macs_through("mac-highsierra")),
        (["LayoutTests/platform/mac-mojave/foo"], macs_through("mac-mojave")),
        (["LayoutTests/platform/mac-catalina/foo"], macs_through("mac-catalina")),
        (["LayoutTests/platform/mac-monterey/foo"], macs_through("mac-monterey")),
        (["LayoutTests/platform/mac-ventura/foo"], macs_through("mac-ventura")),
        (["LayoutTests/platform/mac-sonoma/foo"], macs_through("mac-sonoma")),
        (["LayoutTests/platform/mac-sequoia/foo"], macs_through("mac-sequoia")),
        (["LayoutTests/platform/mac-tahoe/foo"], macs_through("mac-tahoe")),
        (["LayoutTests/platform/mac-golden-gate/foo"], ["mac-golden-gate"]),
        (["LayoutTests/platform/ios-simulator/foo"], IOS_PLATFORMS),
        (["LayoutTests/platform/ios-simulator-wk1/foo"], IOS_PLATFORMS),
        (["LayoutTests/platform/ios-simulator-wk2/foo"], IOS_PLATFORMS),
        (["LayoutTests/platform/visionos-simulator/foo"], VISIONOS_PLATFORMS),
        (["LayoutTests/platform/visionos-simulator-wk1/foo"], VISIONOS_PLATFORMS),
        (["LayoutTests/platform/visionos-simulator-wk2/foo"], VISIONOS_PLATFORMS),
        (["LayoutTests/platform/wk2/Skipped"], MAC_PLATFORMS + IOS_PLATFORMS + VISIONOS_PLATFORMS),
        (["LayoutTests/platform/mac-wk2/Skipped"], MAC_PLATFORMS),
        (["LayoutTests/platform/mac-wk1/compositing/tiling/transform-origin-tiled-expected.txt"], MAC_PLATFORMS),
        (["LayoutTests/platform/mac/foo"], MAC_PLATFORMS),
        (["LayoutTests/platform/mac-wk2/platform/mac/editing/spelling/autocorrection-contraction-expected.txt"], MAC_PLATFORMS),
        (["LayoutTests/platform/spi/cocoa/foo"], MAC_PLATFORMS + EMBEDDED_PLATFORMS),
        (["LayoutTests/platform/spi/cf/foo"], MAC_PLATFORMS + EMBEDDED_PLATFORMS),
        (["Source/WebKitLegacy/mac/WebKit.mac.exp"], MAC_PLATFORMS),
        (["Source/WebKitLegacy/ios/WebKit.iOS.exp"], EMBEDDED_PLATFORMS),
        (["Source/Dummy/foo.exp"], MAC_PLATFORMS + EMBEDDED_PLATFORMS),
        (["Source/WebCore/ios/foo"], EMBEDDED_PLATFORMS),
        (["Source/WebCore/mac/foo"], MAC_PLATFORMS),
        (["Source/WebCore/bridge/objc/objc_class.mm"], MAC_PLATFORMS + EMBEDDED_PLATFORMS),
        (["Source/WebCore/platform/wx/wxcode/win/foo"], []),
        (["Source/WebCore/accessibility/ios/AXObjectCacheIOS.mm"], EMBEDDED_PLATFORMS),
        (["Source/WebCore/rendering/mac/RenderThemeMac.mm", "Source/WebCore/rendering/mac/RenderThemeMac.h"], MAC_PLATFORMS),
        (["Source/WebCore/rendering/ios/RenderThemeIOS.mm", "Source/WebCore/rendering/ios/RenderThemeIOS.h"], EMBEDDED_PLATFORMS),
        (["Tools/CISupport/build-webkit-org/public_html/LeaksViewer/LeaksViewer.js"], []),
    ]

    def assert_platforms_to_build(self, files, platforms):
        expected = [platform for platform in ALL_PLATFORMS if platform in platforms or "*" in platforms]
        actual = [platform for platform in ALL_PLATFORMS if wkbuild.should_build(platform, files)]
        self.assertEqual(actual, expected, "Wrong platforms built for files: %s" % str(files))

    def test_should_build(self):
        for files, platforms in self._should_build_tests:
            for platform in ALL_PLATFORMS:
                should_build = platform in platforms or "*" in platforms
                self.assertEqual(wkbuild.should_build(platform, files), should_build, "%s should%s have built but did%s (files: %s)" % (platform, "" if should_build else "n't", "n't" if should_build else "", str(files)))

    def test_platform_lists_are_consistent(self):
        # The macOS platforms have to be in the order of their releases for
        # the version baseline directories to be mapped correctly.
        self.assertEqual(wkbuild._MAC_PLATFORMS, MAC_PLATFORMS)
        for platform in ALL_PLATFORMS:
            self.assertFalse(wkbuild.should_build(platform, []))
            self.assertTrue(wkbuild.should_build(platform, ["Source/WebCore/dom/Node.cpp"]))
        with self.assertRaises(AssertionError):
            wkbuild.should_build("mac-unknown", ["Source/WebCore/dom/Node.cpp"])

    def test_scheduled_platforms_are_tested(self):
        config_template = os.path.join(os.path.dirname(os.path.abspath(__file__)), "config-template.yaml")
        with open(config_template) as config_file:
            config = Config.load(config_file)
        scheduled_platforms = [scheduler["platform"] for scheduler in config["schedulers"] if scheduler["type"] == "PlatformSpecificScheduler"]
        self.assertTrue(scheduled_platforms)
        for platform in scheduled_platforms:
            self.assertIn(platform, ALL_PLATFORMS)

    def test_cmake_files(self):
        # The Apple builders that pass --cmake and the Cocoa sources need these.
        for file in [
            "Source/CMakeLists.txt",
            "Source/WTF/wtf/CMakeLists.txt",
            "Source/JavaScriptCore/CMakeLists.txt",
            "Source/WebCore/CMakeLists.txt",
            "Source/WebKit/CMakeLists.txt",
            "Tools/TestWebKitAPI/CMakeLists.txt",
            "Source/WebKit/Shared/AuxiliaryProcessExtensions/CMakeExtensionBridge.h",
            "Source/cmake/OptionsCocoa.cmake",
            "Source/cmake/OptionsCommon.cmake",
            "Source/cmake/WebKitCommon.cmake",
            "Source/WebCore/PlatformCocoa.cmake",
            "Source/WebCore/SourcesCMakeCocoa.txt",
            "CMakePresets.json",
        ]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], MAC_PLATFORMS + EMBEDDED_PLATFORMS)
        # The build system files that are only for the other ports don't.
        for file in [
            "Source/cmake/OptionsGTK.cmake",
            "Source/cmake/OptionsWPE.cmake",
            "Source/cmake/OptionsWin.cmake",
            "Source/cmake/OptionsPlayStation.cmake",
            "Source/cmake/OptionsJSCOnly.cmake",
            "Source/WebCore/PlatformGTK.cmake",
            "Source/WebCore/PlatformWPE.cmake",
            "Source/WebCore/PlatformWin.cmake",
            "Source/WebCore/PlatformPlayStation.cmake",
            "Source/JavaScriptCore/PlatformJSCOnly.cmake",
            "Source/WebCore/SourcesGTK.txt",
            "Source/WebCore/SourcesWPE.txt",
            "Source/WebCore/SourcesWin.txt",
            "PlatformGTK.cmake",
        ]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], [])

    def test_arm64_files(self):
        # These are compiled on every Apple platform that has a bot.
        for file in [
            "Source/JavaScriptCore/assembler/ARM64Assembler.h",
            "Source/JavaScriptCore/assembler/ARM64EAssembler.h",
            "Source/JavaScriptCore/assembler/ARM64Registers.h",
            "Source/JavaScriptCore/disassembler/ARM64Disassembler.cpp",
            "Source/JavaScriptCore/disassembler/ARM64/A64DOpcode.cpp",
            "Source/JavaScriptCore/disassembler/ARM64/A64DOpcode.h",
        ]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], MAC_PLATFORMS + EMBEDDED_PLATFORMS)
        # ARMv7 isn't an architecture of any of the bots.
        self.assert_platforms_to_build(["Source/JavaScriptCore/assembler/MacroAssemblerARMv7.h", "Source/JavaScriptCore/assembler/MacroAssemblerARM.h"], [])

    def test_makefiles(self):
        # Configurations/Makefile generates DeploymentTargets.xcconfig, and
        # the other makefiles are the entry points of the Xcode builds.
        for file in ["Makefile", "Configurations/Makefile", "Source/Makefile", "Source/WebCore/Makefile", "Source/WebKit/Makefile", "Tools/Makefile"]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], MAC_PLATFORMS + EMBEDDED_PLATFORMS)
        self.assert_platforms_to_build(["PerformanceTests/MediaTime/Makefile"], ["mac-golden-gate"])
        self.assert_platforms_to_build(["Websites/bugs.webkit.org/docs/en/Makefile"], [])

    def test_opentype_and_opengl(self):
        for file in [
            "Source/WebCore/platform/graphics/opentype/OpenTypeCG.cpp",
            "Source/WebCore/platform/graphics/opentype/OpenTypeMathData.cpp",
            "Source/ThirdParty/libwebrtc/Source/webrtc/webkit_sdk/objc/components/renderer/opengl/RTCEAGLVideoView.mm",
            "LayoutTests/mathml/opentype/horizontal.html",
            "LayoutTests/mathml/opentype/stretchy.woff",
            "LayoutTests/webgl/resources/webgl_test_files/deqp/framework/opengl/gluDefs.js",
        ]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], ["*"])

    def test_performance_tests(self):
        # The Golden Gate release build triggers the perf bot.
        for file in ["PerformanceTests/Speedometer/index.html", "PerformanceTests/JetStream2/JetStream.js", "PerformanceTests/Skipped"]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], ["mac-golden-gate"])
        self.assert_platforms_to_build(["PerformanceTests/Speedometer/index.html", "Source/WebCore/dom/Node.cpp"], ["*"])

    def test_dashboard(self):
        # The dashboard tests run on the bots that run layout tests.
        dashboard_platforms = MAC_PLATFORMS + ["ios-simulator-27", "visionos-simulator-27"]
        for file in [
            "Tools/CISupport/build-webkit-org/public_html/dashboard/Scripts/Dashboard.js",
            "Tools/CISupport/build-webkit-org/public_html/dashboard/Scripts/tests/dashboard-test.html",
            "Tools/CISupport/build-webkit-org/public_html/dashboard/Styles/Main.css",
        ]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], dashboard_platforms)
        for file in [
            "Tools/CISupport/build-webkit-org/public_html/LeaksViewer/LeaksViewer.js",
            "Tools/CISupport/build-webkit-org/public_html/TestFailures/index.html",
            "Tools/CISupport/build-webkit-org/public_html/robots.txt",
        ]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], [])

    def test_ios_and_visionos_baselines(self):
        for directory in ["ipad", "iphone", "iphone-simulator", "ios-18", "ios-26", "ios-simulator-18", "ios-site-isolation", "ios-wk2"]:
            with self.subTest(directory=directory):
                self.assert_platforms_to_build(["LayoutTests/platform/%s/fast/foo-expected.txt" % directory], IOS_PLATFORMS)
        for directory in ["visionos", "visionos-2", "visionos-26", "visionos-simulator"]:
            with self.subTest(directory=directory):
                self.assert_platforms_to_build(["LayoutTests/platform/%s/fast/foo-expected.txt" % directory], VISIONOS_PLATFORMS)
        self.assert_platforms_to_build(["LayoutTests/platform/ios/fast/foo-expected.txt"], EMBEDDED_PLATFORMS)

    def test_mac_baselines_fall_back_to_newer_versions(self):
        # MacPort.default_baseline_search_path() reads mac-<version> for the
        # version of the bot and for every newer version except the newest,
        # so mac-sequoia is read by Sequoia and older, mac-tahoe is read by
        # Tahoe and older, and the newest version only reads the generic
        # mac-wk1, mac-wk2 and mac directories.
        for directory in ["mac-sequoia", "mac-sequoia-wk1", "mac-sequoia-wk2"]:
            with self.subTest(directory=directory):
                file = "LayoutTests/platform/%s/fast/foo-expected.txt" % directory
                self.assertTrue(wkbuild.should_build("mac-sequoia", [file]))
                self.assertFalse(wkbuild.should_build("mac-tahoe", [file]))
                self.assertFalse(wkbuild.should_build("mac-golden-gate", [file]))
                self.assert_platforms_to_build([file], macs_through("mac-sequoia"))
        for directory in ["mac-tahoe", "mac-tahoe-wk1", "mac-tahoe-wk2"]:
            with self.subTest(directory=directory):
                file = "LayoutTests/platform/%s/fast/foo-expected.txt" % directory
                self.assertTrue(wkbuild.should_build("mac-sequoia", [file]))
                self.assertTrue(wkbuild.should_build("mac-tahoe", [file]))
                self.assertFalse(wkbuild.should_build("mac-golden-gate", [file]))
                self.assert_platforms_to_build([file], macs_through("mac-tahoe"))
        for directory in ["mac-golden-gate", "mac-goldengate", "mac-goldengate-wk2-pixel", "mac-goldengate-wk2-lbse-text"]:
            with self.subTest(directory=directory):
                file = "LayoutTests/platform/%s/svg/foo-expected.txt" % directory
                self.assertFalse(wkbuild.should_build("mac-sequoia", [file]))
                self.assertFalse(wkbuild.should_build("mac-tahoe", [file]))
                self.assertTrue(wkbuild.should_build("mac-golden-gate", [file]))
                self.assert_platforms_to_build([file], ["mac-golden-gate"])
        # The directories that are added for specific test runs are only read
        # on the version that runs them.
        self.assert_platforms_to_build(["LayoutTests/platform/mac-tahoe-wk2-pixel/svg/foo-expected.txt"], ["mac-tahoe"])
        self.assert_platforms_to_build(["LayoutTests/platform/mac-sequoia-wk2-lbse-text/svg/foo-expected.txt"], ["mac-sequoia"])

    def test_mac_site_isolation_baselines(self):
        for file in ["LayoutTests/platform/mac-site-isolation/http/tests/site-isolation/foo-expected.txt", "LayoutTests/platform/mac-site-isolation/TestExpectations"]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], MAC_PLATFORMS)

    def test_other_ports_baselines(self):
        for directory in ["glib", "gtk", "gtk-wayland", "gtk-wk2", "gtk3", "win", "wpe", "wpe-legacy-api"]:
            with self.subTest(directory=directory):
                self.assert_platforms_to_build(["LayoutTests/platform/%s/fast/foo-expected.txt" % directory], [])

    def test_non_build_paths(self):
        for file in [
            ".github/CODEOWNERS",
            ".github/pull_request_template.md",
            ".claude/settings.json",
            ".claude/plugins/build-webkit/skills/xcode/scripts/build.sh",
            ".claude/plugins/git-webkit/skills/classify/tests/basic.yaml",
            ".codex/config.toml",
            ".gemini/config.yaml",
            "metadata/commit_classes.json",
            "metadata/contributors.json",
            "Tools/CISupport/ews-build/steps.py",
            "Tools/CISupport/ews-build/factories.py",
            "Tools/CISupport/ews-app/ews/models/build.py",
            "Tools/CISupport/ews-build-webserver/app.py",
            "Tools/CISupport/build-webkit-org-webserver/app.py",
            "ReadMe.md",
            "JSTests/AGENTS.md",
            "Tools/Scripts/libraries/webkitscmpy/README.md",
            "LayoutTests/imported/w3c/web-platform-tests/README.md",
        ]:
            with self.subTest(file=file):
                self.assert_platforms_to_build([file], [])
        # The directory names inside of them must not trigger builds either.
        self.assert_platforms_to_build([".claude/plugins/foo/mac/cocoa/ios/foo.py"], [])
        # A change that also touches a source file still builds.
        self.assert_platforms_to_build([".github/CODEOWNERS", "Source/WebCore/dom/Node.cpp"], ["*"])

    def test_non_build_paths_are_anchored(self):
        # Only the metadata directory at the root of the repository is exempt.
        self.assert_platforms_to_build(["LayoutTests/fast/mediasession/metadata/artworkdownload.html"], ["*"])
        # Markdown files inside of Source are still built.
        self.assert_platforms_to_build(["Source/WebCore/Modules/foo/README.md"], ["*"])
        # The other build.webkit.org and CISupport files are still built.
        self.assert_platforms_to_build(["Tools/CISupport/build-webkit-org/steps.py", "Tools/CISupport/Shared/foo.py"], ["*"])


# FIXME: We should run this file as part of test-webkitpy.
if __name__ == '__main__':
    unittest.main()
