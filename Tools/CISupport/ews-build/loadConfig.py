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


import json
import os
import re

from webkitcorepy import Config

from buildbot.scheduler import AnyBranchScheduler, Periodic, Dependent, Triggerable, Nightly
from buildbot.schedulers.forcesched import ChoiceStringParameter, CodebaseParameter, FixedParameter, ForceScheduler, StringParameter
from buildbot.worker import Worker
from buildbot.util import identifiers as buildbot_identifiers
from buildbot.changes.filter import ChangeFilter
from datetime import datetime, timezone
from twisted.internet import defer

from Shared.utils import getWorkerPassword

from .factories import (APITestsFactory, BindingsFactory, BuildFactory, Factory, GTKBuildFactory,
                        GTKTestsFactory, JSCBuildFactory, JSCBuildAndTestsFactory, JSCBuildO3AndTestsFactory, JSCTestsFactory, MergeQueueFactory, SafeMergeQueueFactory, StressTestFactory,
                        StyleFactory, TestFactory, tvOSBuildFactory, WPEBuildFactory, GTK3GCCBuildFactory, WPETestsFactory, WebKitPerlFactory, WebKitPyFactory, PlayStationBuildFactory,
                        WinBuildFactory, WinTestsFactory, iOSBuildFactory, iOSEmbeddedBuildFactory, iOSTestsFactory,  visionOSBuildFactory, visionOSEmbeddedBuildFactory, visionOSTestsFactory, macOSBuildFactory, macOSBuildOnlyFactory,
                        macOSWK1Factory, macOSWK2Factory, macOSSiteIsolationFactory, ServicesFactory, SaferCPPStaticAnalyzerFactory, UnsafeMergeQueueFactory, watchOSBuildFactory, WebDriverTestsFactory)
from .steps import CheckChangeRelevance, FAST_SKIP_SCHEDULER_RELEVANCE, FAST_SKIP_SCHEDULER_SUFFIX

from .utils import get_custom_suffix

custom_suffix = get_custom_suffix()


BUILDER_NAME_LENGTH_LIMIT = 70
STEP_NAME_LENGTH_LIMIT = 50

# Build requests default to priority 0, and a builder starts its highest priority request first.
FAST_SKIP_SCHEDULER_PRIORITY = 1

# Where a worker runs, if it is managed: on EC2, or in Air-Cloud.
WORKER_FLEETS = ('aws', 'air-cloud')


def render_config(template=None, output=None):
    template = template or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'config-template.yaml')
    output = output or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'config.json')

    with open(template) as i_file:
        config = Config.load(i_file)

    with open(output, 'w') as o_file:
        config.dump(o_file, mode=Config.Mode.JSON)
    os.chmod(output, 0o644)

    return config


def loadBuilderConfig(c, is_test_mode_enabled=False, setup_main_schedulers=True, setup_force_schedulers=True, master_prefix_path=os.path.dirname(os.path.abspath(__file__))):
    config = render_config(
        template=os.path.join(master_prefix_path, 'config-template.yaml'),
        output=os.path.join(master_prefix_path, 'config.json'),
    )

    if is_test_mode_enabled:
        passwords = {}
    else:
        passwords = json.load(open(os.path.join(master_prefix_path, 'passwords.json')))
    results_server_api_key = passwords.get('results-server-api-key')
    if results_server_api_key:
        os.environ['RESULTS_SERVER_API_KEY'] = results_server_api_key

    checkWorkersAndBuildersForConsistency(config, config['workers'], config['builders'])
    checkValidSchedulers(config, config['schedulers'])

    c['workers'] = [Worker(worker['name'], getWorkerPassword(worker['name'], passwords, is_test_mode_enabled), max_builds=worker.get('max_builds', 1)) for worker in config['workers']]
    if is_test_mode_enabled:
        c['workers'].append(Worker('local-worker', 'password', max_builds=1))

    builder_triggers_map = {
        builder['name']: list(builder.get('triggers') or [])
        for builder in config['builders']
    }
    triggered_schedulers = {trigger for triggers in builder_triggers_map.values() for trigger in triggers}
    builder_relevance = {}

    c['builders'] = []
    for builder in config['builders']:
        builder['tags'] = getTagsForBuilder(builder)
        factory = globals()[builder['factory']]
        builder['description'] = builder.pop('shortname')
        if 'icon' in builder:
            del builder['icon']
        factorykwargs = {}
        for key in ['platform', 'configuration', 'architectures', 'triggers', 'remotes', 'additionalArguments', 'runTests', 'triggered_by', 'rebuild_without_change_on_builder', 'deployment_target']:
            value = builder.pop(key, None)
            if value:
                factorykwargs[key] = value

        builder['factory'] = factory(**factorykwargs)
        builder_relevance[builder['name']] = getChangeRelevance(builder['factory'])

        if is_test_mode_enabled:
            builder['workernames'].append('local-worker')

        c['builders'].append(builder)

    c['prioritizeBuilders'] = prioritizeBuilders
    c['schedulers'] = []
    fast_skip_scheduler_relevance = {}
    for scheduler in config['schedulers']:
        schedulerClassName = scheduler.pop('type')
        schedulerName = scheduler.get('name')
        schedulerClass = globals()[schedulerClassName]

        def filter_fn(change, schedulerName=schedulerName):
            return change.properties.getProperty('event') == schedulerName

        if custom_suffix != '' and schedulerName == 'safe-merge-queue' and schedulerClassName == 'Periodic':
            print(f'Testing instance, reducing safe-merge-queue scheduler frequency to avoid accumulating too many pending build-requests.')
            scheduler['periodicBuildTimer'] = 24 * 60 * 60
        if schedulerClassName == 'AnyBranchScheduler' and schedulerName:
            scheduler['change_filter'] = ChangeFilter(filter_fn=filter_fn)
        if setup_main_schedulers is True:
            c['schedulers'].append(schedulerClass(**scheduler))

            builderNames = scheduler.get('builderNames') or []
            rule = builder_relevance.get(builderNames[0]) if len(builderNames) == 1 else None
            if schedulerClassName == 'Triggerable' and schedulerName in triggered_schedulers and rule:
                c['schedulers'].append(Triggerable(**dict(scheduler, name=schedulerName + FAST_SKIP_SCHEDULER_SUFFIX, priority=FAST_SKIP_SCHEDULER_PRIORITY)))
                fast_skip_scheduler_relevance[schedulerName] = rule

    # CompileWebKit reads this to trigger testers that will skip a change through their '-fast' scheduler.
    FAST_SKIP_SCHEDULER_RELEVANCE.clear()
    FAST_SKIP_SCHEDULER_RELEVANCE.update(fast_skip_scheduler_relevance)

    forceScheduler = ForceScheduler(
        name='try_build',
        buttonName='Try Build',
        reason=StringParameter(name='reason', default='Trying pull request', size=20),
        builderNames=[str(builder['name']) for builder in config['builders'] if not builder_triggers_map.get(builder['name'])],
        # Disable default enabled input fields: branch, repository, project, additional properties
        codebases=[CodebaseParameter('',
                   revision=FixedParameter(name='revision', default=''),
                   repository=FixedParameter(name='repository', default=''),
                   project=FixedParameter(name='project', default=''),
                   branch=FixedParameter(name='branch', default=''))],
        # Add custom properties needed
        properties=[StringParameter(name='pr_number', label='Pull Request number (not bug number)', regex=r'^[0-9]{5,6}$', required=True, maxsize=6),
                    StringParameter(name='ews_revision', label='WebKit git hash to checkout before trying change (optional)', required=False, maxsize=40)],
    )
    if setup_force_schedulers is True:
        c['schedulers'].append(forceScheduler)

    if setup_force_schedulers is True:
        for builder_name, builder_triggers in builder_triggers_map.items():
            if not builder_triggers:
                continue
            c['schedulers'].append(ForceScheduler(
                name=f'force-retry-{builder_name}',
                buttonName='Try Build',
                reason=StringParameter(name='reason', default='Selective retry', size=40),
                builderNames=[builder_name],
                codebases=[CodebaseParameter('',
                           revision=FixedParameter(name='revision', default=''),
                           repository=FixedParameter(name='repository', default=''),
                           project=FixedParameter(name='project', default=''),
                           branch=FixedParameter(name='branch', default=''))],
                properties=[
                    StringParameter(name='pr_number', label='Pull Request number (not bug number)', regex=r'^[0-9]{5,6}$', required=True, maxsize=6),
                    StringParameter(name='ews_revision', label='WebKit git hash to checkout before retrying (optional)', required=False, maxsize=40),
                    ChoiceStringParameter(
                        name='triggers',
                        label='Downstream testers to trigger:',
                        choices=builder_triggers,
                        multiple=True,
                        strict=True,
                        default=builder_triggers,
                        required=True,
                    ),
                ],
            ))


# Copied from https://github.com/buildbot/buildbot/blob/master/master/buildbot/util/async_sort.py
@defer.inlineCallbacks
def async_sort(l, key, max_parallel=10):
    sem = defer.DeferredSemaphore(max_parallel)
    try:
        keys = yield defer.gatherResults([sem.run(key, i) for i in l])
    except defer.FirstError as e:
        raise e.subFailure.value

    keys = {id(l[i]): v for i, v in enumerate(keys)}
    l.sort(key=lambda x: keys[id(x)])


def prioritizeBuilders(buildmaster, builders):
    # Prioritize builder queues over tester queues.
    # Otherwise, prioritize older requests.
    # Inspired by https://docs.buildbot.net/latest/manual/customization.html#builder-priority-functions
    @defer.inlineCallbacks
    def key(b):
        request_time = yield b.getOldestRequestTime()
        return (
            'build' not in b.name.lower() and 'unsafe' not in b.name.lower(),
            bool(b.building) or bool(b.old_building),
            request_time or datetime.now(timezone.utc),
        )

    async_sort(builders, key)
    return builders


def checkValidWorker(worker):
    if not worker:
        raise Exception('Worker is None or Empty.')

    if not worker.get('name'):
        raise Exception('Worker "{}" does not have name defined.'.format(worker))

    if not worker.get('platform'):
        raise Exception('Worker {} does not have platform defined.'.format(worker['name']))

    if 'fleet' in worker and worker['fleet'] not in WORKER_FLEETS:
        raise Exception('Worker {} has fleet "{}", which must be one of {}.'.format(worker['name'], worker['fleet'], ', '.join(WORKER_FLEETS)))


def checkValidBuilder(config, builder):
    if not builder:
        raise Exception('Builder is None or Empty.')

    if not builder.get('name'):
        raise Exception('Builder "{}" does not have name defined.'.format(builder))

    if not builder.get('shortname'):
        raise Exception('Builder "{}" does not have short name defined. This name is needed for EWS status bubbles.'.format(builder.get('name')))

    if not buildbot_identifiers.ident_re.match(builder['name']):
        raise Exception('Builder name {} is not a valid buildbot identifier.'.format(builder['name']))

    if len(builder['name']) > BUILDER_NAME_LENGTH_LIMIT:
        raise Exception('Builder name {} is longer than maximum allowed by Buildbot ({} characters).'.format(builder['name'], BUILDER_NAME_LENGTH_LIMIT))

    if 'configuration' in builder and builder['configuration'] not in ['debug', 'production', 'release']:
        raise Exception('Invalid configuration: {} for builder: {}'.format(builder.get('configuration'), builder.get('name')))

    if not builder.get('factory'):
        raise Exception('Builder {} does not have factory defined.'.format(builder['name']))

    if not builder.get('platform'):
        raise Exception('Builder {} does not have platform defined.'.format(builder['name']))

    for trigger in builder.get('triggers') or []:
        if not doesTriggerExist(config, trigger):
            raise Exception('Trigger: {} in builder {} does not exist in list of Trigerrable schedulers.'.format(trigger, builder['name']))

    if builder.get('rebuild_without_change_on_builder') and not builder.get('triggers'):
        raise Exception(f'rebuild_without_change_on_builder can only be set on builders with triggers. Builder: {builder["name"]}')


def checkValidSchedulers(config, schedulers):
    for scheduler in config.get('schedulers') or []:
        if scheduler['name'].endswith(FAST_SKIP_SCHEDULER_SUFFIX):
            raise Exception('Scheduler: {} ends with {}, which is reserved for the schedulers of testers that will skip a change.'.format(scheduler['name'], FAST_SKIP_SCHEDULER_SUFFIX))
        if scheduler.get('type') == 'Triggerable':
            if not isTriggerUsedByAnyBuilder(config, scheduler['name']) and 'build' not in scheduler['name'].lower():
                raise Exception('Trigger: {} is not used by any builder in config.json'.format(scheduler['name']))


def getChangeRelevance(factory):
    for step in factory.steps:
        if issubclass(step.step_class, CheckChangeRelevance):
            return step.kwargs.get('relevance', step.args[0] if step.args else None)
    return None


def doesTriggerExist(config, trigger):
    for scheduler in config.get('schedulers') or []:
        if scheduler['name'] == trigger:
            return True
    return False


def isTriggerUsedByAnyBuilder(config, trigger):
    for builder in config.get('builders'):
        if trigger in (builder.get('triggers') or []):
            return True
    return False


def checkWorkersAndBuildersForConsistency(config, workers, builders):
    def _find_worker_with_name(workers, worker_name):
        result = None
        for worker in workers:
            if worker['name'] == worker_name:
                if not result:
                    result = worker
                else:
                    raise Exception('Duplicate worker entry found for {}.'.format(worker['name']))
        return result

    for worker in workers:
        checkValidWorker(worker)

    for builder in builders:
        checkValidBuilder(config, builder)
        for worker_name in builder['workernames']:
            worker = _find_worker_with_name(workers, worker_name)
            if worker is None:
                raise Exception('Builder {} has worker {}, which is not defined in workers list!'.format(builder['name'], worker_name))

            if worker['platform'] != builder['platform'] and worker['platform'] != '*' and builder['platform'] != '*':
                raise Exception('Builder "{0}" is for platform "{1}", but has worker "{2}" for platform "{3}"!'.format(
                    builder['name'], builder['platform'], worker['name'], worker['platform']))


def getInvalidTags():
    """
    We maintain a list of words which we do not want to display as tag in buildbot.
    We generate a list of tags by splitting the builder name. We do not want certain words as tag.
    For e.g. we don't want '11'as tag for builder iOS-11-Simulator-EWS
    """
    invalid_tags = [str(i) for i in range(0, 20)]
    invalid_tags.extend(['EWS', 'TryBot'])
    return invalid_tags


def getValidTags(tags):
    return list(set(tags) - set(getInvalidTags()))


def getTagsForBuilder(builder):
    keywords = re.split(r'[, \-_:()]+', str(builder['name']))
    return getValidTags(keywords)
