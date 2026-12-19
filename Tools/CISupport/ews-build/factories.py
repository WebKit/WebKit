# Copyright (C) 2018-2026 Apple Inc. All rights reserved.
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


from buildbot.process import factory
from buildbot.steps import trigger

from . import relevance
from .steps import *
from Shared.steps import *

LINUX_PLATFORMS = frozenset({'gtk', 'wpe', 'jsc-only'})


class Factory(factory.BuildFactory):
    findModifiedLayoutTests = False
    skipBuildIfNoResult = True
    branches = None
    excluded_branches = [r'webkitglib/\d+\.\d+']
    excludeFeatureBranches = True
    requiresUserValidation = False
    changeRelevance = None
    # A build.webkit.org builder whose last built revision becomes the base for pull requests, see SetBaseRevisionFromPostCommitBuilder.
    baseRevisionBuilder = None

    def __init__(self, platform, configuration=None, architectures=None, buildOnly=True, triggers=None, triggered_by=None, remotes=None, additionalArguments=None, rebuild_without_change_on_builder=False, deployment_target=None, **kwargs):
        factory.BuildFactory.__init__(self)
        self.addStep(ConfigureBuild(platform=platform, configuration=configuration, architectures=architectures, buildOnly=buildOnly, triggers=triggers, triggered_by=triggered_by, remotes=remotes, additionalArguments=additionalArguments, rebuild_without_change_on_builder=rebuild_without_change_on_builder, deployment_target=deployment_target))
        changeRelevance = self.changeRelevance
        if changeRelevance and changeRelevance.include and platform in LINUX_PLATFORMS:
            changeRelevance = changeRelevance.including(relevance.LINUX_SDK)
        self.changeRelevance = relevance.narrowed_to_platform(changeRelevance, platform)
        if self.changeRelevance:
            self.addStep(CheckChangeRelevance(self.changeRelevance))
        self.addStep(CheckEquivalentBuild())
        excluded = [] if platform in LINUX_PLATFORMS else self.excluded_branches
        self.addStep(ValidateChange(branches=self.branches, excluded_branches=excluded, excludeFeatureBranches=self.excludeFeatureBranches))
        self.addStep(PrintConfiguration())
        self.addStep(CleanGitRepo())
        self.addStep(CleanWebKitBuildIfBaseChanged())
        if platform.startswith('mac'):
            self.addStep(PruneCoreSymbolicationdCacheIfTooLarge())
        self.addStep(SetCredentialHelper())
        self.addStep(CheckOutSource())
        self.addStep(FetchBranches())
        # CheckOutSource step pulls the latest revision, since we use alwaysUseLatest=True.
        # Therefore we add CheckOutSpecificRevision step to checkout required revision.
        if self.baseRevisionBuilder:
            self.addStep(SetBaseRevisionFromPostCommitBuilder(builder=self.baseRevisionBuilder))
        self.addStep(CheckOutSpecificRevision())
        if self.findModifiedLayoutTests:
            self.addStep(GetTestExpectationsBaseline())
        self.addStep(ShowIdentifier())
        self.addStep(ShowWebKitVersion())
        self.addStep(CheckOutPullRequest())
        self.addStep(ValidateChangeContent())
        if self.requiresUserValidation:
            self.addStep(ValidateUserForQueue())
        if self.findModifiedLayoutTests:
            self.addStep(GetUpdatedTestExpectations())
            self.addStep(FindModifiedLayoutTests(skipBuildIfNoResult=self.skipBuildIfNoResult))


class StyleFactory(factory.BuildFactory):
    def __init__(self, platform, configuration=None, architectures=None, triggers=None, remotes=None, additionalArguments=None, **kwargs):
        factory.BuildFactory.__init__(self)
        self.addStep(ConfigureBuild(platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggers=triggers, remotes=remotes, additionalArguments=additionalArguments))
        # Comments are style checked too, so only carry over results when just the commit message changed.
        self.addStep(CheckEquivalentBuild(change_kinds=(CheckEquivalentBuild.MESSAGE_ONLY,)))
        self.addStep(ValidateChange(excludeFeatureBranches=False))
        self.addStep(PrintConfiguration())
        self.addStep(CleanGitRepo())
        self.addStep(SetCredentialHelper())
        self.addStep(CheckOutSource())
        self.addStep(FetchBranches())
        self.addStep(UpdateWorkingDirectory())
        self.addStep(ShowIdentifier())
        self.addStep(ShowWebKitVersion())
        self.addStep(CheckOutPullRequest())
        self.addStep(ValidateChangeContent())
        self.addStep(CheckStyle())


class SaferCPPStaticAnalyzerFactory(factory.BuildFactory):
    findModifiedLayoutTests = False
    excluded_branches = [r'webkitglib/\d+\.\d+']
    changeRelevance = relevance.SAFER_CPP

    def __init__(self, platform, configuration=None, architectures=None, buildOnly=True, triggers=None, triggered_by=None, remotes=None, additionalArguments=None, **kwargs):
        factory.BuildFactory.__init__(self)
        self.addStep(ConfigureBuild(platform=platform, configuration=configuration, architectures=architectures, buildOnly=buildOnly, triggers=triggers, triggered_by=triggered_by, remotes=remotes, additionalArguments=additionalArguments))
        self.changeRelevance = relevance.narrowed_to_platform(self.changeRelevance, platform)
        self.addStep(CheckChangeRelevance(self.changeRelevance))
        self.addStep(CheckEquivalentBuild())
        excluded = [] if platform in LINUX_PLATFORMS else self.excluded_branches
        self.addStep(ValidateChange(excluded_branches=excluded))
        self.addStep(PrintConfiguration())
        self.addStep(CleanGitRepo())
        self.addStep(SetCredentialHelper())
        self.addStep(CheckOutSource())
        self.addStep(FetchBranches())
        self.addStep(ShowIdentifier())
        self.addStep(ShowWebKitVersion())
        self.addStep(CheckOutPullRequest())
        self.addStep(ValidateChangeContent())
        self.addStep(KillOldProcesses())
        self.addStep(ValidateChange(addURLs=False))
        self.addStep(InstallCMake())
        self.addStep(InstallNinja())
        self.addStep(GetSwiftTagName())
        self.addStep(PrintSwiftVersion())
        self.addStep(CheckOutSwiftProject())
        self.addStep(UpdateSwiftCheckouts())
        self.addStep(BuildSwift())
        self.addStep(InstallMetalToolchain())
        self.addStep(FindModifiedSaferCPPExpectations())
        self.addStep(ScanBuild())


class BindingsFactory(Factory):
    excluded_branches = []
    excludeFeatureBranches = False
    changeRelevance = relevance.BINDINGS_TESTS

    def __init__(self, platform, configuration=None, architectures=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, additionalArguments=additionalArguments)
        self.addStep(ValidateChange(addURLs=False, excludeFeatureBranches=self.excludeFeatureBranches))
        self.addStep(RunBindingsTests())


class WebKitPerlFactory(Factory):
    excluded_branches = []
    excludeFeatureBranches = False
    changeRelevance = relevance.WEBKITPERL_TESTS

    def __init__(self, platform, configuration=None, architectures=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, additionalArguments=additionalArguments)
        self.addStep(ValidateChange(addURLs=False, excludeFeatureBranches=self.excludeFeatureBranches))
        self.addStep(RunWebKitPerlTests())


class WebKitPyFactory(Factory):
    excluded_branches = []
    excludeFeatureBranches = False
    changeRelevance = relevance.WEBKITPY_TESTS

    def __init__(self, platform, configuration=None, architectures=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, additionalArgument=additionalArguments)
        self.addStep(ValidateChange(addURLs=False, excludeFeatureBranches=self.excludeFeatureBranches))
        self.addStep(RunWebKitPyTests())
        self.addStep(SetBuildSummary())


class BuildFactory(Factory):
    skipUpload = False
    changeRelevance = relevance.BUILD
    installSwiftOrgToolchain = False

    def __init__(self, platform, configuration=None, architectures=None, triggers=None, additionalArguments=None, rebuild_without_change_on_builder=False, deployment_target=None, **kwargs):
        if not triggers and self.changeRelevance in (relevance.BUILD, relevance.API_TESTS_BUILD, relevance.GLIB_API_TESTS_BUILD):
            # Nothing runs after this build, so changes that only touch tests can't affect it.
            self.changeRelevance = relevance.BUILD_ONLY
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggers=triggers, additionalArguments=additionalArguments, rebuild_without_change_on_builder=rebuild_without_change_on_builder, deployment_target=deployment_target)
        self.addStep(KillOldProcesses())
        if platform == 'gtk':
            self.addStep(InstallGtkDependencies())
        elif platform == 'wpe':
            self.addStep(InstallWpeDependencies())
        if '--cmake' in (additionalArguments or []):
            self.addStep(InstallCMake())
            self.addStep(InstallNinja())
        self.addStep(ValidateChange(addURLs=False, excludeFeatureBranches=self.excludeFeatureBranches))
        if self.installSwiftOrgToolchain and '--cmake' in (additionalArguments or []):
            self.addStep(InstallSwiftOrgToolchain())
        if platform in ['gtk', 'wpe']:
            self.addStep(CleanDerivedSources())
        self.addStep(CompileWebKit(skipUpload=self.skipUpload))


class TestFactory(Factory):
    LayoutTestClass = None
    APITestClass = None
    willTriggerCrashLogSubmission = False
    skipBuildIfNoResult = False
    changeRelevance = relevance.BUILD

    def getProduct(self):
        self.addStep(DownloadBuiltProduct())
        self.addStep(ExtractBuiltProduct())

    def __init__(self, platform, configuration=None, architectures=None, triggered_by=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggered_by=triggered_by, additionalArguments=additionalArguments)
        if platform == 'gtk':
            self.addStep(InstallGtkDependencies())
        elif platform == 'wpe':
            self.addStep(InstallWpeDependencies())
        self.addStep(KillOldProcesses())
        self.getProduct()
        if self.willTriggerCrashLogSubmission:
            self.addStep(WaitForCrashCollection())
        if self.LayoutTestClass:
            self.addStep(RunWebKitTestsInStressMode(num_iterations=10, layout_test_class=self.LayoutTestClass))
            self.addStep(self.LayoutTestClass())
        if self.APITestClass:
            if platform in ['gtk', 'wpe']:
                self.addStep(FindChangedAPITests())
                self.addStep(RunAPITestsInStressMode())
            self.addStep(self.APITestClass())
        if self.willTriggerCrashLogSubmission:
            self.addStep(TriggerCrashLogSubmission())
        if self.LayoutTestClass or self.APITestClass:
            self.addStep(SetBuildSummary())


class StressTestFactory(TestFactory):
    findModifiedLayoutTests = True
    skipBuildIfNoResult = True
    changeRelevance = relevance.LAYOUT_TESTS

    def __init__(self, platform, configuration=None, architectures=None, triggered_by=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggered_by=triggered_by, additionalArguments=additionalArguments)
        self.addStep(KillOldProcesses())
        self.getProduct()
        self.addStep(WaitForCrashCollection())
        self.addStep(RunWebKitTestsInStressMode())
        self.addStep(RunWebKitTestsInSiteIsolationMode())
        self.addStep(TriggerCrashLogSubmission())
        self.addStep(SetBuildSummary())


class JSCBuildFactory(Factory):
    changeRelevance = relevance.JSC

    def __init__(self, platform, configuration='release', architectures=None, triggers=None, remotes=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggers=triggers, remotes=remotes, additionalArguments=additionalArguments)
        self.addStep(KillOldProcesses())
        self.addStep(ValidateChange(addURLs=False))
        self.addStep(CompileJSC())


class JSCBuildAndTestsFactory(Factory):
    changeRelevance = relevance.JSC

    def __init__(self, platform, configuration='release', architectures=None, remotes=None, additionalArguments=None, runTests='true', **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, remotes=remotes, additionalArguments=additionalArguments)
        self.addStep(KillOldProcesses())
        self.addStep(ValidateChange(addURLs=False))
        self.addStep(CompileJSC(skipUpload=True))
        if runTests.lower() == 'true':
            self.addStep(RunJavaScriptCoreTests())


class JSCBuildO3AndTestsFactory(Factory):
    changeRelevance = relevance.JSC

    def __init__(self, platform, configuration='debug', architectures=None, remotes=None, additionalArguments=None, runTests='true', **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, remotes=remotes, additionalArguments=additionalArguments)
        self.addStep(KillOldProcesses())
        if '--cmake' in (additionalArguments or []):
            self.addStep(InstallCMake())
            self.addStep(InstallNinja())
        self.addStep(ValidateChange(addURLs=False))
        self.addStep(SetO3OptimizationLevel())
        self.addStep(CompileJSC(skipUpload=True))
        self.addStep(RunJavaScriptCoreTests())


class JSCTestsFactory(Factory):
    changeRelevance = relevance.JSC

    def __init__(self, platform, configuration='release', architectures=None, remotes=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, remotes=remotes, additionalArguments=additionalArguments)
        self.addStep(KillOldProcesses())
        self.addStep(DownloadBuiltProduct())
        self.addStep(ExtractBuiltProduct())
        self.addStep(RunJavaScriptCoreTests())


class APITestsFactory(TestFactory):
    APITestClass = RunAPITests
    changeRelevance = relevance.API_TESTS

    def __init__(self, platform, **kwargs):
        if platform in ('gtk', 'wpe'):
            self.changeRelevance = relevance.GLIB_API_TESTS
        super().__init__(platform, **kwargs)


class WebDriverTestsFactory(TestFactory):
    changeRelevance = relevance.WEBDRIVER_TESTS

    def __init__(self, platform, configuration=None, architectures=None, triggered_by=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggered_by=triggered_by, additionalArguments=additionalArguments)
        self.addStep(KillOldProcesses())
        self.getProduct()
        self.addStep(RunWebDriverTests())
        self.addStep(SetBuildSummary())


class iOSBuildFactory(BuildFactory):
    changeRelevance = relevance.API_TESTS_BUILD


class iOSEmbeddedBuildFactory(BuildFactory):
    skipUpload = True


class iOSTestsFactory(TestFactory):
    LayoutTestClass = RunWebKitTests
    findModifiedLayoutTests = True
    willTriggerCrashLogSubmission = True
    changeRelevance = relevance.LAYOUT_TESTS

    def __init__(self, platform, configuration=None, architectures=None, triggered_by=None, additionalArguments=None, **kwargs):
        arguments = additionalArguments or []
        if 'imported/w3c/web-platform-tests' in arguments and '--exclude-tests' not in arguments:
            self.changeRelevance = relevance.WPT_TESTS
        super().__init__(platform=platform, configuration=configuration, architectures=architectures, triggered_by=triggered_by, additionalArguments=additionalArguments, **kwargs)


class visionOSBuildFactory(BuildFactory):
    pass


class visionOSEmbeddedBuildFactory(BuildFactory):
    skipUpload = True


class visionOSTestsFactory(TestFactory):
    LayoutTestClass = RunWebKitTests
    findModifiedLayoutTests = True
    willTriggerCrashLogSubmission = True
    changeRelevance = relevance.LAYOUT_TESTS


class macOSBuildFactory(BuildFactory):
    changeRelevance = relevance.API_TESTS_BUILD


class macOSBuildOnlyFactory(BuildFactory):
    skipUpload = True
    changeRelevance = relevance.API_TESTS_BUILD


class watchOSBuildFactory(BuildFactory):
    skipUpload = True


class tvOSBuildFactory(BuildFactory):
    skipUpload = True


class macOSWK1Factory(TestFactory):
    LayoutTestClass = RunWebKit1Tests
    findModifiedLayoutTests = True
    willTriggerCrashLogSubmission = True
    changeRelevance = relevance.WK1_TESTS


class macOSWK2Factory(TestFactory):
    LayoutTestClass = RunWebKitTests
    findModifiedLayoutTests = True
    willTriggerCrashLogSubmission = True
    changeRelevance = relevance.LAYOUT_TESTS


class macOSSwiftExperimentsBuildFactory(macOSBuildOnlyFactory):
    branches = [r'^swift-adoption-experiments$']
    excludeFeatureBranches = False
    installSwiftOrgToolchain = True


class macOSSwiftExperimentsWK2Factory(macOSWK2Factory):
    branches = [r'^swift-adoption-experiments$']
    excludeFeatureBranches = False


class macOSSiteIsolationFactory(TestFactory):
    findModifiedLayoutTests = True
    willTriggerCrashLogSubmission = True
    changeRelevance = relevance.WPT_TESTS

    def __init__(self, platform, configuration=None, architectures=None, triggered_by=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggered_by=triggered_by, additionalArguments=additionalArguments)
        self.addStep(KillOldProcesses())
        self.getProduct()
        self.addStep(WaitForCrashCollection())
        self.addStep(RunWebKitTestsEWSSiteIsolation())
        self.addStep(TriggerCrashLogSubmission())
        self.addStep(SetBuildSummary())


class PlayStationBuildFactory(BuildFactory):
    branches = [r'main']
    requiresUserValidation = True
    skipUpload = True


class WinBuildFactory(BuildFactory):
    branches = [r'main']
    baseRevisionBuilder = 'Windows-64-bit-Release-Build'


class WinTestsFactory(TestFactory):
    LayoutTestClass = RunWebKitTests
    changeRelevance = relevance.LAYOUT_TESTS


class GTKBuildFactory(BuildFactory):
    branches = [r'main', r'webkit.+']
    changeRelevance = relevance.GLIB_API_TESTS_BUILD


class GTKTestsFactory(TestFactory):
    LayoutTestClass = RunWebKitTestsRedTree
    findModifiedLayoutTests = True
    changeRelevance = relevance.LAYOUT_TESTS


class WPEBuildFactory(BuildFactory):
    branches = [r'main', r'webkit.+']
    changeRelevance = relevance.GLIB_API_TESTS_BUILD


class GTK3GCCBuildFactory(GTKBuildFactory):
    skipUpload = True
    changeRelevance = relevance.BUILD


class WPETestsFactory(TestFactory):
    LayoutTestClass = RunWebKitTestsRedTree
    findModifiedLayoutTests = True
    changeRelevance = relevance.LAYOUT_TESTS


class ServicesFactory(Factory):
    changeRelevance = relevance.SERVICES

    def __init__(self, platform, configuration=None, architectures=None, additionalArguments=None, **kwargs):
        Factory.__init__(self, platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, additionalArguments=additionalArguments)
        self.addStep(ValidateChange(verifyPRClosed=False, addURLs=False))
        self.addStep(RunBuildWebKitOrgUnitTests())
        self.addStep(RunBuildbotCheckConfigForBuildWebKit())
        self.addStep(RunEWSUnitTests())
        self.addStep(RunBuildbotCheckConfigForEWS())
        self.addStep(RunSharedUnitTests())
        self.addStep(RunBuiltProductArchiveUnitTests())
        self.addStep(RunResultsdbpyTests())


class MergeQueueFactoryBase(factory.BuildFactory):
    excludeFeatureBranches = True

    def __init__(self, platform, configuration=None, architectures=None, additionalArguments=None, deployment_target=None, **kwargs):
        super(MergeQueueFactoryBase, self).__init__()
        self.addStep(ConfigureBuild(platform=platform, configuration=configuration, architectures=architectures, buildOnly=False, triggers=None, remotes=None, additionalArguments=additionalArguments, deployment_target=deployment_target))
        self.addStep(ValidateChange(verifyMergeQueue=True, verifyNoDraftForMergeQueue=True, enableSkipEWSLabel=False, excludeFeatureBranches=self.excludeFeatureBranches))
        self.addStep(DetermineLabelOwner())
        self.addStep(ValidateCommitterAndReviewer())
        self.addStep(PrintConfiguration())
        self.addStep(CleanGitRepo())
        self.addStep(CleanWebKitBuildIfBaseChanged())
        self.addStep(SetCredentialHelper())
        self.addStep(CheckOutSource())
        self.addStep(FetchBranches())
        self.addStep(MapBranchAlias())
        self.addStep(UpdateWorkingDirectory())
        self.addStep(ShowIdentifier())
        self.addStep(ShowWebKitVersion())
        self.addStep(InstallHooks())
        self.addStep(CheckOutPullRequest())
        self.addStep(ValidateChangeContent(block_pr_on_failure=True))
        self.addStep(ValidateRemote())
        self.addStep(ValidateSquashed())
        self.addStep(AddReviewerToCommitMessage())
        self.addStep(ValidateCommitMessage())


class MergeQueueFactory(MergeQueueFactoryBase):
    def __init__(self, platform, **kwargs):
        super(MergeQueueFactory, self).__init__(platform, **kwargs)

        self.addStep(DetermineChangeRelevance(relevance.narrowed_to_platform(relevance.XCODE_BUILD, platform)))
        self.addStep(KillOldProcesses())
        self.addStep(CompileWebKit(skipUpload=True))
        self.addStep(KillOldProcesses())

        self.addStep(ValidateChange(verifyMergeQueue=True, verifyNoDraftForMergeQueue=True, enableSkipEWSLabel=False))
        self.addStep(CheckStatusOnEWSQueues())
        self.addStep(RunWebKitTests())

        self.addStep(AcquireLandingLock())
        self.addStep(ValidateChange(verifyMergeQueue=True, verifyNoDraftForMergeQueue=True, enableSkipEWSLabel=False))
        self.addStep(Canonicalize())
        self.addStep(PushPullRequestBranch())
        self.addStep(UpdatePullRequest())
        self.addStep(PushCommitToWebKitRepo())
        self.addStep(SetBuildSummary())


class UnsafeMergeQueueFactory(MergeQueueFactoryBase):
    excludeFeatureBranches = False

    def __init__(self, platform, **kwargs):
        super(UnsafeMergeQueueFactory, self).__init__(platform, **kwargs)

        self.addStep(AcquireLandingLock())
        self.addStep(Canonicalize())
        self.addStep(ValidateChange(verifyMergeQueue=True, verifyNoDraftForMergeQueue=True, enableSkipEWSLabel=False, excludeFeatureBranches=self.excludeFeatureBranches))
        self.addStep(PushPullRequestBranch())
        self.addStep(UpdatePullRequest())
        self.addStep(PushCommitToWebKitRepo())
        self.addStep(SetBuildSummary())


class SafeMergeQueueFactory(factory.BuildFactory):
    def __init__(self, platform, configuration=None, architectures=None, additionalArguments=None, **kwargs):
        super().__init__()
        for project in GITHUB_PROJECTS:
            self.addStep(RetrievePRDataFromLabel(project, label=GitHub.SAFE_MERGE_QUEUE_LABEL))
