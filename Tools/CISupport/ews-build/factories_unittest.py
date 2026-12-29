# Copyright (C) 2020-2026 Apple Inc. All rights reserved.
# Copyright (C) 2021 Igalia S.L.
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

from buildbot.config.master import MasterConfig

from . import loadConfig, relevance
from .factories import BuildFactory, LINUX_PLATFORMS, macOSBuildOnlyFactory
from .steps import CheckChangeRelevance, CheckEquivalentBuild, CheckStatusOnEWSQueues, CompileWebKit, ConfigureBuild, DetermineChangeRelevance, ResultsDatabase, ResultsDBReportMixin, RunAPITests, RunJavaScriptCoreTests, RunWebKitTests, ValidateChange, partition_triggers_by_relevance
import os
import unittest


class TestExpectedBuildSteps(unittest.TestCase):

    generic_branch_queues = ['Bindings-Tests-EWS', 'Style-EWS', 'Unsafe-Merge-Queue', 'WebKitPerl-Tests-EWS', 'WebKitPy-Tests-EWS']
    # These only test the feature branch they are restricted to.
    feature_branch_queues = [
        'macOS-Golden-Gate-Debug-SwiftExperiments-Build-EWS',
        'macOS-Golden-Gate-Debug-SwiftExperiments-WK2-Tests-EWS',
    ]

    expected_steps = {
        'Style-EWS': [
            'configure-build',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'update-working-directory',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'check-webkit-style'
        ],
        'GTK-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'jhbuild',
            'validate-change',
            'clean-derived-sources',
            'compile-webkit'
        ],
        'GTK-WK2-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'jhbuild',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'set-build-summary'
        ],
        'iOS-26-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'iOS-27-Simulator-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'install-cmake',
            'install-ninja',
            'validate-change',
            'compile-webkit'
        ],
        'iOS-27-Simulator-WK2-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'iOS-27-Simulator-WPT-WK2-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'macOS-Golden-Gate-Debug-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'install-cmake',
            'install-ninja',
            'validate-change',
            'compile-webkit'
        ],
        'macOS-Golden-Gate-Debug-API-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'run-api-tests',
            'set-build-summary'
        ],
        'macOS-Golden-Gate-Debug-WebDriver-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'webdriver-tests',
            'set-build-summary'
        ],
        'macOS-Golden-Gate-Debug-WK2-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'macOS-Sequoia-Release-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'macOS-Sequoia-Release-WK2-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'macOS-Sequoia-Release-Site-Isolation-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'layout-tests-site-isolation',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'macOS-Sequoia-Release-WK2-Intel-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'macOS-Safer-CPP-Checks-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'install-cmake',
            'install-ninja',
            'get-swift-tag-name',
            'print-swift-version',
            'checkout-swift-project',
            'update-swift-checkouts',
            'build-swift',
            'install-metal-toolchain',
            'find-modified-safer-cpp-expectations',
            'scan-build'
        ],
        'Apple-iOS-27-Safer-CPP-Checks-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'install-cmake',
            'install-ninja',
            'get-swift-tag-name',
            'print-swift-version',
            'checkout-swift-project',
            'update-swift-checkouts',
            'build-swift',
            'install-metal-toolchain',
            'find-modified-safer-cpp-expectations',
            'scan-build'
        ],
        'macOS-Release-WK2-Stress-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'run-layout-tests-in-stress-mode',
            'run-layout-tests-in-site-isolation',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'visionOS-27-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'visionOS-27-Simulator-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'visionOS-27-Simulator-WK2-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'wait-for-crash-collection',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'trigger-crash-log-submission',
            'set-build-summary'
        ],
        'watchOS-27-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'watchOS-27-Simulator-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'tvOS-27-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'PlayStation-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'validate-user-for-queue',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'Win-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'set-base-revision-from-post-commit-builder',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'validate-change',
            'compile-webkit'
        ],
        'Win-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'set-build-summary'
        ],
        'WPE-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'jhbuild',
            'validate-change',
            'clean-derived-sources',
            'compile-webkit'
        ],
        'GTK-GTK3-GCC-Build-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'jhbuild',
            'validate-change',
            'clean-derived-sources',
            'compile-webkit'
        ],
        'WPE-WK2-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'get-test-expectations-baseline',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'get-updated-test-expectations',
            'find-modified-layout-tests',
            'jhbuild',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'run-layout-tests-in-stress-mode',
            'layout-tests',
            'set-build-summary'
        ],
        'JSC-Tests-O3-Debug-arm64-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'install-cmake',
            'install-ninja',
            'validate-change',
            'set-o3-optimization-level',
            'compile-jsc',
            'jscore-test'
        ],
        'JSC-Tests-x86-64-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'jscore-test'
        ],
        'JSC-Tests-WPE-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'jscore-test'
        ],
        'Bindings-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'validate-change',
            'bindings-tests'
        ],
        'WebKitPy-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'validate-change',
            'webkitpy-tests',
            'set-build-summary'
        ],
        'WebKitPerl-Tests-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'validate-change',
            'webkitperl-tests'
        ],
        'API-Tests-iOS-Simulator-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'run-api-tests',
            'set-build-summary'
        ],
        'API-Tests-macOS-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'prune-coresymbolicationd-cache-if-too-large',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'run-api-tests',
            'set-build-summary'
        ],
        'API-Tests-GTK-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'jhbuild',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'find-changed-api-tests',
            'run-api-tests-in-stress-mode',
            'run-api-tests',
            'set-build-summary'
        ],
        'API-Tests-WPE-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'jhbuild',
            'kill-old-processes',
            'download-built-product',
            'extract-built-product',
            'find-changed-api-tests',
            'run-api-tests-in-stress-mode',
            'run-api-tests',
            'set-build-summary'
        ],
        'Services-EWS': [
            'configure-build',
            'check-change-relevance',
            'check-equivalent-build',
            'validate-change',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'checkout-specific-revision',
            'show-identifier',
            'show-webkit-version',
            'checkout-pull-request',
            'validate-change-content',
            'validate-change',
            'build-webkit-org-unit-tests',
            'buildbot-check-config-for-build-webkit',
            'ews-unit-tests',
            'buildbot-check-config-for-ews',
            'shared-unit-tests',
            'built-product-archive-unit-tests',
            'resultsdbpy-unit-tests'
        ],
        'Merge-Queue': [
            'configure-build',
            'validate-change',
            'determine-label-owner',
            'validate-committer-and-reviewer',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'map-branch-alias',
            'update-working-directory',
            'show-identifier',
            'show-webkit-version',
            'install-hooks',
            'checkout-pull-request',
            'validate-change-content',
            'validate-remote',
            'validate-squashed',
            'add-reviewer-to-commit-message',
            'validate-commit-message',
            'determine-change-relevance',
            'kill-old-processes',
            'compile-webkit',
            'kill-old-processes',
            'validate-change',
            'check-status-on-other-ewses',
            'layout-tests',
            'acquire-landing-lock',
            'validate-change',
            'canonicalize-commit',
            'push-pull-request-branch',
            'update-pull-request',
            'push-commit-to-webkit-repo',
            'set-build-summary'
        ],
        'Unsafe-Merge-Queue': [
            'configure-build',
            'validate-change',
            'determine-label-owner',
            'validate-committer-and-reviewer',
            'configuration',
            'clean-up-git-repo',
            'clean-webkitbuild-if-base-changed',
            'set-credential-helper',
            'checkout-source',
            'fetch-branch-references',
            'map-branch-alias',
            'update-working-directory',
            'show-identifier',
            'show-webkit-version',
            'install-hooks',
            'checkout-pull-request',
            'validate-change-content',
            'validate-remote',
            'validate-squashed',
            'add-reviewer-to-commit-message',
            'validate-commit-message',
            'acquire-landing-lock',
            'canonicalize-commit',
            'validate-change',
            'push-pull-request-branch',
            'update-pull-request',
            'push-commit-to-webkit-repo',
            'set-build-summary'
        ],
        'Safe-Merge-Queue': [
            'retrieve-pr-data-from-label',
            'retrieve-pr-data-from-label',
            'retrieve-pr-data-from-label',
        ],
    }
    # Swift experiments queues are copies of the mac-cmake-debug and mac-cmake-debug-wk2 queues
    expected_steps['macOS-Golden-Gate-Debug-SwiftExperiments-Build-EWS'] = [
        *expected_steps['macOS-Golden-Gate-Debug-Build-EWS'][:-1],
        'install-swift-org-toolchain',
        *expected_steps['macOS-Golden-Gate-Debug-Build-EWS'][-1:],
    ]
    expected_steps['macOS-Golden-Gate-Debug-SwiftExperiments-WK2-Tests-EWS'] = expected_steps['macOS-Golden-Gate-Debug-WK2-Tests-EWS']

    def setUp(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        self.config = {}
        loadConfig.loadBuilderConfig(self.config, is_test_mode_enabled=True, master_prefix_path=cwd)

    def test_all_expected_steps(self):
        self.maxDiff = None
        for builder in self.config['builders']:
            buildSteps = []
            for step in builder['factory'].steps:
                step_name = step.kwargs.get('name', step.step_class.name)
                buildSteps.append(step_name)
            self.assertTrue(builder['name'] in self.expected_steps, 'Missing expected steps for builder: %s\n Actual result is %s' % (builder['name'], buildSteps))
            self.assertListEqual(self.expected_steps[builder['name']], buildSteps, msg="Expected steps don't match for builder %s" % builder['name'])

    def test_steps_that_report_declare_the_suite_they_run(self):
        for builder in self.config['builders']:
            for step in builder['factory'].steps:
                step_class = step.step_class
                if not issubclass(step_class, ResultsDBReportMixin) or not step_class.reports_to_results_db:
                    continue

                if issubclass(step_class, RunJavaScriptCoreTests):
                    expected_suite = 'javascriptcore-tests'
                elif issubclass(step_class, RunAPITests):
                    expected_suite = 'api-tests'
                else:
                    expected_suite = 'layout-tests'
                self.assertIn(step_class.suite, ResultsDatabase.SUITES, msg='%s reports %s to the unknown suite %r' % (
                    builder['name'], step_class.__name__, step_class.suite,
                ))
                self.assertEqual(step_class.suite, expected_suite, msg='%s reports %s to the %r suite' % (
                    builder['name'], step_class.__name__, step_class.suite,
                ))

    def test_every_platform_has_a_port(self):
        platforms = {step.kwargs.get('platform') for builder in self.config['builders'] for step in builder['factory'].steps if step.step_class.name == 'configure-build'}
        self.assertIn('gtk', platforms)
        for platform in platforms - {'*'}:
            self.assertIsNotNone(relevance.port_for_platform(platform), f'{platform} has no port in relevance.PLATFORM_PORTS')

    def test_platform_specific_changes_skip_other_ports(self):
        rules = {}
        for builder in self.config['builders']:
            for step in builder['factory'].steps:
                if step.step_class.name == 'check-change-relevance':
                    rules[builder['name']] = step.kwargs.get('relevance', step.args[0] if step.args else None)

        def queues_running(*files):
            changed_files = '\n'.join(f'+++ {path}' for path in files).encode()
            return {name for name in ('GTK-Build-EWS', 'WPE-Build-EWS', 'Win-Build-EWS', 'PlayStation-Build-EWS', 'macOS-Sequoia-Release-Build-EWS',
                                      'macOS-Golden-Gate-Debug-Build-EWS', 'iOS-27-Simulator-Build-EWS', 'visionOS-27-Build-EWS', 'macOS-Safer-CPP-Checks-EWS',
                                      'Bindings-Tests-EWS') if rules[name].is_relevant(changed_files)}

        mac = {'macOS-Sequoia-Release-Build-EWS', 'macOS-Golden-Gate-Debug-Build-EWS'}
        ios = {'iOS-27-Simulator-Build-EWS', 'visionOS-27-Build-EWS'}
        apple = mac | ios
        non_apple = {'GTK-Build-EWS', 'WPE-Build-EWS', 'Win-Build-EWS', 'PlayStation-Build-EWS'}
        self.assertEqual(queues_running('Source/WebKit/UIProcess/ios/WKContentView.mm'), apple | {'macOS-Safer-CPP-Checks-EWS'})
        self.assertEqual(queues_running('Source/WebCore/platform/mac/ScrollbarThemeMac.mm'), apple | {'macOS-Safer-CPP-Checks-EWS'})
        self.assertEqual(queues_running('Source/WebCore/platform/graphics/gstreamer/GStreamerCommon.cpp'), non_apple - {'Win-Build-EWS'})
        self.assertEqual(queues_running('Source/WebCore/platform/graphics/skia/GraphicsContextSkia.cpp'), non_apple)
        # PlayStation-Build-EWS triggers no tests, so it skips changes to LayoutTests.
        self.assertEqual(queues_running('LayoutTests/platform/glib/TestExpectations'), {'GTK-Build-EWS', 'WPE-Build-EWS'})
        # visionOS-27-Build-EWS triggers no tests, so it skips changes to LayoutTests.
        ios_with_tests = ios - {'visionOS-27-Build-EWS'}
        self.assertEqual(queues_running('LayoutTests/platform/ios/TestExpectations'), ios_with_tests)
        self.assertEqual(queues_running('LayoutTests/platform/mac-wk2/TestExpectations'), mac)
        self.assertEqual(queues_running('Source/WebKit/UIProcess/win/WebView.cpp'), {'Win-Build-EWS'})
        self.assertEqual(queues_running('Source/WebKit/UIProcess/playstation/WebPageProxyPlayStation.cpp'), {'PlayStation-Build-EWS'})
        self.assertEqual(queues_running('Source/WebKit/UIProcess/gtk/WebPageProxyGtk.cpp', 'Source/WebKit/UIProcess/ios/WKContentView.mm'), apple | non_apple - {'Win-Build-EWS'} | {'macOS-Safer-CPP-Checks-EWS'})
        self.assertEqual(queues_running('Source/WebCore/dom/Node.cpp'), apple | non_apple | {'macOS-Safer-CPP-Checks-EWS'})
        self.assertEqual(queues_running('Source/WebCore/dom/Node.idl'), apple | non_apple | {'macOS-Safer-CPP-Checks-EWS', 'Bindings-Tests-EWS'})

    def test_linux_queues_run_on_sdk_changes(self):
        sdk_change = b'+++ .wkdev-sdk-version'
        relevance_by_builder = {}
        linux_builders = set()
        for builder in self.config['builders']:
            for step in builder['factory'].steps:
                if step.step_class.name == 'configure-build' and step.kwargs.get('platform') in LINUX_PLATFORMS:
                    linux_builders.add(builder['name'])
                if step.step_class.name == 'check-change-relevance':
                    relevance_by_builder[builder['name']] = step.kwargs.get('relevance', step.args[0] if step.args else None)
        self.assertIn('GTK-WK2-Tests-EWS', linux_builders)
        for name in linux_builders & set(relevance_by_builder):
            self.assertTrue(relevance_by_builder[name].is_relevant(sdk_change), name)
        self.assertTrue(relevance_by_builder['JSC-Tests-WPE-EWS'].is_relevant(sdk_change))
        self.assertFalse(relevance_by_builder['JSC-Tests-x86-64-EWS'].is_relevant(sdk_change))
        self.assertFalse(relevance_by_builder['JSC-Tests-O3-Debug-arm64-EWS'].is_relevant(sdk_change))
        self.assertFalse(relevance_by_builder['WebKitPy-Tests-EWS'].is_relevant(sdk_change))

    def test_unnecessary_expected_steps(self):
        builders = set()
        for builder in self.config['builders']:
            builders.add(builder['name'])
        for builder in self.expected_steps:
            self.assertTrue(builder in builders, "Builder %s doesn't exist, but has unnecessary expected steps" % builder)

    def test_feature_branch_queues(self):
        for builder in self.config['builders']:
            expected = builder['name'] not in self.generic_branch_queues + self.feature_branch_queues
            for step in builder['factory'].steps:
                if not issubclass(step.step_class, ValidateChange):
                    continue
                self.assertEqual(step.kwargs.get('excludeFeatureBranches', True), expected, msg='%s should %s feature branches' % (
                    builder['name'], 'skip' if expected else 'test',
                ))
            if builder['name'] in self.feature_branch_queues:
                branches = [step.kwargs.get('branches') for step in builder['factory'].steps if issubclass(step.step_class, ValidateChange)]
                self.assertIn([r'^swift-adoption-experiments$'], branches, msg=builder['name'])


def change_relevance_ignoring_port(rule):
    # Queues for a single port wrap their rule with that port's PortRelevance.
    if isinstance(rule, relevance.AllOf):
        rule, port_rule = rule.rules
        assert isinstance(port_rule, relevance.PortRelevance)
    return rule


class TestEquivalentBuildCheck(unittest.TestCase):
    def setUp(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        self.config = {}
        loadConfig.loadBuilderConfig(self.config, is_test_mode_enabled=True, master_prefix_path=cwd)

    def test_every_pull_request_queue_checks_for_an_equivalent_build(self):
        scheduler = next(scheduler for scheduler in self.config['schedulers'] if scheduler.name == 'pull_request')
        for builder in self.config['builders']:
            if builder['name'] in scheduler.builderNames:
                self.assertTrue(any(issubclass(step.step_class, CheckEquivalentBuild) for step in builder['factory'].steps), builder['name'])

    def test_checked_after_change_relevance(self):
        # Queues a change isn't relevant to skip without asking EWS for earlier results.
        for builder in self.config['builders']:
            step_classes = [step.step_class for step in builder['factory'].steps]
            if CheckChangeRelevance in step_classes:
                self.assertEqual(step_classes.index(CheckEquivalentBuild), step_classes.index(CheckChangeRelevance) + 1, builder['name'])

    def test_style_only_carries_over_commit_message_changes(self):
        both = (CheckEquivalentBuild.MESSAGE_ONLY, CheckEquivalentBuild.COMMENT_ONLY)
        for builder in self.config['builders']:
            for step in builder['factory'].steps:
                if not issubclass(step.step_class, CheckEquivalentBuild):
                    continue
                expected = (CheckEquivalentBuild.MESSAGE_ONLY,) if builder['name'] == 'Style-EWS' else both
                self.assertEqual(step.kwargs.get('change_kinds', both), expected, builder['name'])

    def test_merge_queues_do_not_check_for_an_equivalent_build(self):
        for builder in self.config['builders']:
            if builder['name'] in ('Merge-Queue', 'Unsafe-Merge-Queue', 'Safe-Merge-Queue'):
                self.assertFalse(any(issubclass(step.step_class, CheckEquivalentBuild) for step in builder['factory'].steps), builder['name'])


class TestLayoutTestQueueRelevance(unittest.TestCase):

    layout_test_queues = [
        'GTK-WK2-Tests-EWS',
        'iOS-27-Simulator-WK2-Tests-EWS',
        'macOS-Golden-Gate-Debug-WK2-Tests-EWS',
        'macOS-Sequoia-Release-WK2-Tests-EWS',
        'macOS-Sequoia-Release-WK2-Intel-Tests-EWS',
        'macOS-Release-WK2-Stress-Tests-EWS',
        'visionOS-27-Simulator-WK2-Tests-EWS',
        'Win-Tests-EWS',
        'WPE-WK2-Tests-EWS',
    ]
    wpt_queues = [
        'iOS-27-Simulator-WPT-WK2-Tests-EWS',
        'macOS-Sequoia-Release-Site-Isolation-Tests-EWS',
    ]

    def setUp(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        self.config = {}
        loadConfig.loadBuilderConfig(self.config, is_test_mode_enabled=True, master_prefix_path=cwd)
        self.rules = {}
        for builder in self.config['builders']:
            for step in builder['factory'].steps:
                if issubclass(step.step_class, CheckChangeRelevance):
                    self.rules[builder['name']] = step.args[0]

    ios_layout_test_queues = [name for name in layout_test_queues if name.startswith(('iOS-', 'visionOS-'))]
    mac_layout_test_queues = [name for name in layout_test_queues if name.startswith('macOS-')]
    ios_wpt_queues = ['iOS-27-Simulator-WPT-WK2-Tests-EWS']
    mac_wpt_queues = ['macOS-Sequoia-Release-Site-Isolation-Tests-EWS']

    def queues_that_run(self, *files):
        changed_files = '\n'.join(f'+++ {path}' for path in files)
        return {name for name in self.layout_test_queues + self.wpt_queues if self.rules[name].is_relevant(changed_files)}

    def test_rules(self):
        for name in self.layout_test_queues:
            self.assertIs(change_relevance_ignoring_port(self.rules[name]), relevance.LAYOUT_TESTS, name)
        for name in self.wpt_queues:
            self.assertIs(change_relevance_ignoring_port(self.rules[name]), relevance.WPT_TESTS, name)

    def test_every_layout_test_queue_has_a_rule(self):
        # The merge queue runs layout tests on every change it lands.
        for builder in self.config['builders']:
            if builder['name'] == 'Merge-Queue':
                continue
            if any(issubclass(step.step_class, RunWebKitTests) for step in builder['factory'].steps):
                self.assertIn(builder['name'], self.rules, '%s runs layout tests on every change' % builder['name'])

    def test_api_test_changes_skip_layout_test_queues(self):
        self.assertEqual(self.queues_that_run('Tools/TestWebKitAPI/Tests/WebKit/Foo.mm', 'Tools/TestWebKitAPI/Tests/WebKit/Foo.html'), set())
        self.assertEqual(self.queues_that_run('TestExpectations/apitests'), set())
        self.assertEqual(self.queues_that_run('JSTests/stress/foo.js', 'ManualTests/foo.html', 'WebDriverTests/TestExpectations.json'), set())

    def test_layout_test_changes_skip_wpt_queues(self):
        self.assertEqual(self.queues_that_run('LayoutTests/fast/dom/foo.html', 'LayoutTests/fast/dom/foo-expected.txt'), set(self.layout_test_queues))
        self.assertEqual(self.queues_that_run('LayoutTests/platform/ios/fast/dom/foo-expected.txt'), set(self.ios_layout_test_queues))
        self.assertEqual(self.queues_that_run('LayoutTests/platform/mac-wk2/fast/dom/foo-expected.txt'), set(self.mac_layout_test_queues))
        self.assertEqual(self.queues_that_run('LayoutTests/fast/dom/foo.html', 'Tools/TestWebKitAPI/Tests/WebKit/Foo.mm'), set(self.layout_test_queues))

    def test_wpt_changes_run_every_layout_test_queue(self):
        everything = set(self.layout_test_queues + self.wpt_queues)
        for path in [
            'LayoutTests/imported/w3c/web-platform-tests/dom/foo.html',
            'LayoutTests/imported/w3c/resources/config.json',
            'LayoutTests/imported/w3c/web-platform-tests/css/css-grid/foo.html',
            'LayoutTests/resources/testharnessreport.js',
            'LayoutTests/http/wpt/resources/foo.js',
            'LayoutTests/TestExpectations',
            'LayoutTests/tests-options.json',
        ]:
            self.assertEqual(self.queues_that_run(path), everything, path)
        # Expectations and baselines for one Apple family can't affect the other ports.
        for path in [
            'LayoutTests/platform/ios-wk2/TestExpectations',
            'LayoutTests/platform/ios/http/wpt/foo-expected.txt',
        ]:
            self.assertEqual(self.queues_that_run(path), set(self.ios_layout_test_queues + self.ios_wpt_queues), path)
        for path in [
            'LayoutTests/platform/mac-site-isolation/TestExpectations',
            'LayoutTests/platform/mac/imported/w3c/web-platform-tests/dom/foo-expected.txt',
        ]:
            self.assertEqual(self.queues_that_run(path), set(self.mac_layout_test_queues + self.mac_wpt_queues), path)
        self.assertEqual(self.queues_that_run('LayoutTests/fast/dom/foo.html', 'LayoutTests/imported/w3c/web-platform-tests/dom/foo.html'), everything)

    def test_source_and_tooling_changes_run_every_layout_test_queue(self):
        everything = set(self.layout_test_queues + self.wpt_queues)
        for path in [
            'Source/WebCore/dom/Node.cpp',
            'Tools/WebKitTestRunner/TestController.cpp',
            'Tools/Scripts/run-webkit-tests',
            'Tools/Scripts/webkitpy/layout_tests/run_webkit_tests.py',
            'Tools/Scripts/webkitpy/port/darwin.py',
            'Tools/Scripts/webkitpy/api_tests/runner.py',
            'Tools/CISupport/Shared/steps.py',
            'PerformanceTests/resources/runner.js',
        ]:
            self.assertEqual(self.queues_that_run(path), everything, path)

    def test_changes_without_build_inputs_skip_every_layout_test_queue(self):
        self.assertEqual(self.queues_that_run('docs/porting-webkit.md', 'Tools/CISupport/ews-build/steps.py'), set())


class TestQueuesRunningForChanges(unittest.TestCase):
    API_TEST_EXPECTATIONS = '+++ TestExpectations/apitests'
    GLIB_API_TEST_EXPECTATIONS = '+++ Tools/TestWebKitAPI/glib/TestExpectations.json'

    def setUp(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        self.config = {}
        loadConfig.loadBuilderConfig(self.config, is_test_mode_enabled=True, master_prefix_path=cwd)
        self.builders = {builder['name']: builder for builder in self.config['builders']}
        self.schedulers = {scheduler.name: scheduler for scheduler in self.config['schedulers']}

    def queues_running(self, *changed_files):
        # Short names of the queues a pull request runs: the ones scheduled for it, then whatever
        # the builds that find the change relevant trigger and that find it relevant too.
        changes = '\n'.join(changed_files).encode()
        pending = list(self.schedulers['pull_request'].builderNames)
        running = set()
        while pending:
            name = pending.pop()
            factory = self.builders[name]['factory']
            if not all(step.args[0].is_relevant(changes) for step in factory.steps if issubclass(step.step_class, CheckChangeRelevance)):
                continue
            running.add(name)
            for scheduler_name in factory.steps[0].kwargs.get('triggers') or []:
                pending.extend(self.schedulers[scheduler_name].builderNames)
        return sorted(self.builders[name]['description'] for name in running)

    def test_api_test_expectations(self):
        # run-api-tests reads them, and only the macOS and iOS simulator queues run it.
        expected = ['api-ios-cmake', 'api-mac', 'api-mac-cmake-debug', 'ios-sim-cmake', 'mac', 'mac-cmake-debug', 'mac-swift', 'style']
        self.assertEqual(self.queues_running(self.API_TEST_EXPECTATIONS), expected)
        self.assertEqual(self.queues_running(self.API_TEST_EXPECTATIONS, '+++ docs/porting-webkit.md'), expected)

    def test_glib_api_test_expectations(self):
        # run-gtk-tests and run-wpe-tests read them.
        expected = ['api-gtk', 'api-wpe', 'gtk', 'style', 'wpe']
        self.assertEqual(self.queues_running(self.GLIB_API_TEST_EXPECTATIONS), expected)
        self.assertEqual(self.queues_running(self.GLIB_API_TEST_EXPECTATIONS, '+++ docs/porting-webkit.md'), expected)

    def test_both_api_test_expectations(self):
        self.assertEqual(self.queues_running(self.API_TEST_EXPECTATIONS, self.GLIB_API_TEST_EXPECTATIONS), [
            'api-gtk', 'api-ios-cmake', 'api-mac', 'api-mac-cmake-debug', 'api-wpe', 'gtk', 'ios-sim-cmake',
            'mac', 'mac-cmake-debug', 'mac-swift', 'style', 'wpe',
        ])

    def test_api_test_expectations_with_other_changes(self):
        # A pull request runs the queues either change would run on its own. API test queues skip LayoutTests-only
        # changes, so the expectations bring them back.
        for changed_file in ['+++ Source/WebCore/dom/Node.cpp', '+++ LayoutTests/fast/dom/foo.html', '+++ Source/JavaScriptCore/runtime/JSObject.cpp']:
            for expectations in [self.API_TEST_EXPECTATIONS, self.GLIB_API_TEST_EXPECTATIONS]:
                expected = sorted(set(self.queues_running(changed_file)) | set(self.queues_running(expectations)))
                self.assertEqual(self.queues_running(expectations, changed_file), expected, (expectations, changed_file))

    def test_layout_tests_only_skip_api_tests(self):
        queues = self.queues_running('+++ LayoutTests/fast/dom/foo.html')
        self.assertIn('mac-wk2', queues)
        self.assertEqual([queue for queue in queues if queue.startswith('api-')], [])

    def test_other_expectations(self):
        build_only = {self.builders[name]['description'] for name in TestBuildQueueChangeRelevance.build_only_queues}
        self.assertEqual(self.queues_running('+++ LayoutTests/TestExpectations'), self.queues_running('+++ LayoutTests/imported/w3c/web-platform-tests/dom/foo.html'))
        self.assertEqual(self.queues_running('+++ TestExpectations/platform/mac/apitests'), sorted(set(self.queues_running('+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.mm')) - {'bindings'} - build_only))
        # Only TestExpectations.json is special in glib/; its other files can't affect Apple ports.
        self.assertEqual(self.queues_running('+++ Tools/TestWebKitAPI/glib/CMakeLists.txt'), self.queues_running('+++ Tools/TestWebKitAPI/glib/WebKitGLib/TestMain.cpp'))
        self.assertNotIn('mac', self.queues_running('+++ Tools/TestWebKitAPI/glib/CMakeLists.txt'))

    def test_queues_that_run_api_tests_run_for_the_expectations_they_read(self):
        api_testers = {
            builder['description'] for builder in self.config['builders']
            if any(issubclass(step.step_class, RunAPITests) for step in builder['factory'].steps)
        }
        running = set(self.queues_running(self.API_TEST_EXPECTATIONS)) | set(self.queues_running(self.GLIB_API_TEST_EXPECTATIONS))
        self.assertEqual(api_testers - running, set())


class TestBuildQueueChangeRelevance(unittest.TestCase):
    # Build queues that don't trigger any tests have nothing to do with changes that only touch tests.
    build_only_queues = [
        'iOS-26-Build-EWS',
        'watchOS-27-Build-EWS',
        'watchOS-27-Simulator-Build-EWS',
        'tvOS-27-Build-EWS',
        'visionOS-27-Build-EWS',
        'PlayStation-Build-EWS',
        'GTK-GTK3-GCC-Build-EWS',
    ]

    # These trigger test queues, so they need to run for changes to tests.
    build_queues_with_triggers = [
        'GTK-Build-EWS',
        'iOS-27-Simulator-Build-EWS',
        'macOS-Golden-Gate-Debug-Build-EWS',
        'macOS-Golden-Gate-Debug-SwiftExperiments-Build-EWS',
        'macOS-Sequoia-Release-Build-EWS',
        'visionOS-27-Simulator-Build-EWS',
        'Win-Build-EWS',
        'WPE-Build-EWS',
    ]

    test_changes = [
        '+++ LayoutTests/fast/foo.html',
        '+++ JSTests/stress/foo.js',
        '+++ WebDriverTests/TestExpectations.json',
        '+++ TestExpectations/platform/mac/apitests',
    ]

    api_test_expectations_changes = [
        '+++ TestExpectations/apitests',
        '+++ Tools/TestWebKitAPI/glib/TestExpectations.json',
    ]

    def setUp(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        config = {}
        loadConfig.loadBuilderConfig(config, is_test_mode_enabled=True, master_prefix_path=cwd)
        self.builders = {builder['name']: builder for builder in config['builders']}

    def change_relevance(self, name):
        rules = [step.args[0] for step in self.builders[name]['factory'].steps if issubclass(step.step_class, CheckChangeRelevance)]
        self.assertEqual(len(rules), 1, msg='%s should check change relevance once' % name)
        return change_relevance_ignoring_port(rules[0])

    def triggers(self, name):
        configure_build = [step for step in self.builders[name]['factory'].steps if issubclass(step.step_class, ConfigureBuild)]
        self.assertEqual(len(configure_build), 1, msg='%s should configure the build once' % name)
        return configure_build[0].kwargs.get('triggers')

    def test_build_queues_are_known(self):
        build_queues = [name for name, builder in self.builders.items() if isinstance(builder['factory'], BuildFactory)]
        self.assertEqual(
            sorted(name for name in build_queues if not self.triggers(name)),
            sorted(self.build_only_queues),
        )
        self.assertEqual(
            sorted(name for name in build_queues if self.triggers(name)),
            sorted(self.build_queues_with_triggers),
        )

    def test_build_queues_without_triggers_skip_changes_to_tests(self):
        all_test_changes = self.test_changes + self.api_test_expectations_changes
        for name in self.build_only_queues:
            rule = self.change_relevance(name)
            self.assertIs(rule, relevance.BUILD_ONLY, msg=name)
            for change in all_test_changes:
                self.assertFalse(rule.is_relevant(change), msg='%s should skip %s' % (name, change))
            self.assertFalse(rule.is_relevant('\n'.join(all_test_changes)), msg=name)
            self.assertTrue(rule.is_relevant('\n'.join(all_test_changes + ['+++ Source/WebCore/dom/Node.cpp'])), msg=name)
            self.assertTrue(rule.is_relevant('+++ Tools/TestWebKitAPI/Tests/WebKit/Foo.cpp'), msg=name)
            self.assertFalse(rule.is_relevant('+++ docs/foo.md'), msg=name)

    def test_build_queues_with_triggers_run_for_changes_to_tests(self):
        build_rules = (relevance.BUILD, relevance.API_TESTS_BUILD, relevance.GLIB_API_TESTS_BUILD)
        for name in self.build_queues_with_triggers:
            rule = self.change_relevance(name)
            self.assertIn(rule, build_rules, msg=name)
            for change in self.test_changes:
                self.assertTrue(rule.is_relevant(change), msg='%s should run for %s' % (name, change))
            self.assertFalse(rule.is_relevant('+++ docs/foo.md'), msg=name)

    def test_build_only_factory_with_triggers_runs_for_changes_to_tests(self):
        # The factory is called macOSBuildOnlyFactory, but this queue triggers test queues.
        name = 'macOS-Golden-Gate-Debug-Build-EWS'
        self.assertIsInstance(self.builders[name]['factory'], macOSBuildOnlyFactory)
        self.assertTrue(self.triggers(name))
        self.assertIs(self.change_relevance(name), relevance.API_TESTS_BUILD)


class TestMergeQueueRelevance(unittest.TestCase):

    def setUp(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        self.config = {}
        loadConfig.loadBuilderConfig(self.config, is_test_mode_enabled=True, master_prefix_path=cwd)
        self.steps = [builder['factory'].steps for builder in self.config['builders'] if builder['name'] == 'Merge-Queue'][0]

    def index_of(self, step_class):
        return [index for index, step in enumerate(self.steps) if issubclass(step.step_class, step_class)]

    def test_relevance_is_determined_from_the_changed_files_before_building(self):
        determine = self.index_of(DetermineChangeRelevance)
        self.assertEqual(len(determine), 1)
        rule = self.steps[determine[0]].args[0]
        self.assertTrue(rule.is_relevant(b'+++ Source/WebCore/platform/mac/ScrollbarThemeMac.mm'))
        self.assertFalse(rule.is_relevant(b'+++ docs/foo.md'))
        # Merge-Queue runs on macOS, so changes that can't affect Apple ports aren't built or tested either.
        self.assertFalse(rule.is_relevant(b'+++ Source/WebCore/platform/graphics/gstreamer/GStreamerCommon.cpp'))
        # Merge-Queue builds with Xcode, which doesn't read CMake files.
        self.assertFalse(rule.is_relevant(b'+++ Source/cmake/WebKitMacros.cmake\n+++ Source/WebCore/PlatformCocoa.cmake'))
        for step_class in (CompileWebKit, CheckStatusOnEWSQueues, RunWebKitTests):
            indexes = self.index_of(step_class)
            self.assertEqual(len(indexes), 1, step_class.__name__)
            self.assertLess(determine[0], indexes[0], step_class.__name__)

    def test_irrelevant_changes_do_not_finish_the_build(self):
        # The pull request still has to be landed, which happens after the build and tests.
        self.assertEqual(self.index_of(CheckChangeRelevance), [])
        self.assertFalse(DetermineChangeRelevance.flunkOnFailure)
        self.assertFalse(DetermineChangeRelevance.haltOnFailure)


class TestFastSkipTriggers(unittest.TestCase):

    def setUp(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        config = {'protocols': {'pb': {'port': 17000}}}
        loadConfig.loadBuilderConfig(config, is_test_mode_enabled=True, master_prefix_path=cwd)
        self.master_config = MasterConfig.loadFromDict(config, 'master.cfg')
        self.schedulers = self.master_config.schedulers
        self.triggers = {builder['name']: builder['triggers'] for builder in loadConfig.render_config()['builders'] if builder.get('triggers')}

    def partition(self, builder_name, *files):
        changed_files = '\n'.join(f'+++ {path}' for path in files).encode('utf-8')
        relevant_triggers, fast_skip_triggers = partition_triggers_by_relevance(self.triggers[builder_name], changed_files, self.master_config)
        for name in relevant_triggers:
            self.assertIsNone(self.schedulers[name]._config_kwargs.get('priority'), name)
        for name in fast_skip_triggers:
            scheduler = self.schedulers[name]
            self.assertEqual(scheduler._config_kwargs.get('priority'), loadConfig.FAST_SKIP_SCHEDULER_PRIORITY, name)
            self.assertEqual(scheduler.builderNames, self.schedulers[name[:-len(loadConfig.FAST_SKIP_SCHEDULER_SUFFIX)]].builderNames, name)
        return relevant_triggers, fast_skip_triggers

    def test_factory_change_relevance_matches_check_change_relevance_step(self):
        for builder in self.master_config.builders:
            step_rules = [step.args[0] for step in builder.factory.steps if issubclass(step.step_class, CheckChangeRelevance)]
            self.assertLessEqual(len(step_rules), 1, builder.name)
            expected = step_rules[0] if step_rules else None
            self.assertIs(getattr(builder.factory, 'changeRelevance', None), expected, builder.name)

    def test_webcore_change(self):
        self.assertEqual(self.partition('macOS-Sequoia-Release-Build-EWS', 'Source/WebCore/dom/Node.cpp'), (
            ['api-tests-mac-ews', 'macos-sequoia-release-wk2-tests-ews', 'macos-sequoia-release-wk2-intel-tests-ews', 'macos-release-wk2-stress-tests-ews', 'macos-sequoia-release-site-isolation-tests-ews'],
            ['jsc-tests-x86-64-ews-fast'],
        ))
        self.assertEqual(self.partition('WPE-Build-EWS', 'Source/WebCore/dom/Node.cpp'), (
            ['wpe-wk2-tests-ews', 'api-tests-wpe-ews'],
            ['jsc-tests-wpe-ews-fast'],
        ))
        self.assertEqual(self.partition('macOS-Golden-Gate-Debug-Build-EWS', 'Source/WebCore/dom/Node.cpp'), (
            ['macos-golden-gate-debug-api-tests-ews', 'macos-golden-gate-debug-wk2-tests-ews'],
            ['macos-golden-gate-debug-webdriver-tests-ews-fast'],
        ))

    def test_api_test_change(self):
        self.assertEqual(self.partition('iOS-27-Simulator-Build-EWS', 'Tools/TestWebKitAPI/Tests/WebKit/Foo.mm'), (
            ['api-tests-ios-sim-ews'],
            ['ios-27-sim-wk2-tests-ews-fast', 'ios-27-sim-wpt-wk2-tests-ews-fast'],
        ))

    def test_layout_test_change(self):
        self.assertEqual(self.partition('iOS-27-Simulator-Build-EWS', 'LayoutTests/fast/dom/foo.html'), (
            ['ios-27-sim-wk2-tests-ews'],
            ['api-tests-ios-sim-ews-fast', 'ios-27-sim-wpt-wk2-tests-ews-fast'],
        ))

    def test_linux_sdk_change_runs_jsc_wpe_normally(self):
        self.assertEqual(self.partition('WPE-Build-EWS', '.wkdev-sdk-version'), (
            ['wpe-wk2-tests-ews', 'api-tests-wpe-ews', 'jsc-tests-wpe-ews'],
            [],
        ))

    def test_source_change_relevant_to_every_tester(self):
        for builder_name, triggers in self.triggers.items():
            self.assertEqual(self.partition(builder_name, 'Source/WTF/wtf/Vector.h', 'Source/WebDriver/Session.cpp'), (triggers, []), builder_name)

    def test_no_changed_files(self):
        for builder_name, triggers in self.triggers.items():
            self.assertEqual(self.partition(builder_name), (triggers, []), builder_name)
