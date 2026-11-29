#!/usr/bin/env python3
#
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
import unittest

from datetime import datetime, timedelta, timezone
from twisted.internet import defer

from . import loadConfig, relevance


class ConfigDotJSONTest(unittest.TestCase):
    DUPLICATED_TRIGGERS = ['pull_request']

    def get_builder_from_config(self, config, builder_name):
        for builder in config['builders']:
            if builder_name == builder.get('name'):
                return builder

    def test_configuration(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        loadConfig.loadBuilderConfig({}, is_test_mode_enabled=True, master_prefix_path=cwd)

    def test_force_retry_schedulers(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        c = {}
        loadConfig.loadBuilderConfig(c, is_test_mode_enabled=True, master_prefix_path=cwd)

        config = loadConfig.render_config()
        builders_with_triggers = [b for b in config['builders'] if b.get('triggers')]
        self.assertTrue(builders_with_triggers,
                        'config.json has no builders with triggers; the force-retry registration is no longer exercised')

        scheduler_by_name = {s.name: s for s in c['schedulers']}

        for builder in builders_with_triggers:
            scheduler_name = f'force-retry-{builder["name"]}'
            self.assertIn(scheduler_name, scheduler_by_name,
                          f'expected force-retry scheduler {scheduler_name!r} for builder with triggers')
            scheduler = scheduler_by_name[scheduler_name]
            self.assertEqual(scheduler.builderNames, [builder['name']])

            triggers_param = next((p for p in scheduler._config_kwargs.get('properties', []) if p.name == 'triggers'), None)
            self.assertIsNotNone(triggers_param, f'{scheduler_name} missing triggers parameter')
            self.assertEqual(sorted(triggers_param.choices), sorted(builder['triggers']),
                             f'{scheduler_name} choices drifted from config.json triggers')
            self.assertEqual(sorted(triggers_param.default), sorted(builder['triggers']),
                             f'{scheduler_name} default should be the full fan-out')
            self.assertTrue(triggers_param.multiple)
            self.assertTrue(triggers_param.required)
            self.assertTrue(triggers_param.strict)

        for builder in config['builders']:
            if builder.get('triggers'):
                continue
            scheduler_name = f'force-retry-{builder["name"]}'
            self.assertNotIn(scheduler_name, scheduler_by_name,
                             f'unexpected force-retry scheduler for builder without triggers: {builder["name"]}')

    def test_tab_character(self):
        cwd = os.path.dirname(os.path.abspath(__file__))
        with open(os.path.join(cwd, 'config-template.yaml'), 'r') as config:
            self.assertTrue('\t' not in config.read(), 'Tab character found in config.json, please use spaces instead of tabs.')

    def test_builder_keys(self):
        config = loadConfig.render_config()
        valid_builder_keys = ['additionalArguments', 'architectures', 'builddir', 'configuration', 'description',
                              'defaultProperties', 'deployment_target', 'env', 'factory', 'icon', 'locks', 'name',
                              'platform', 'properties', 'rebuild_without_change_on_builder', 'remotes', 'runTests',
                              'shortname', 'tags', 'triggers', 'triggered_by', 'workernames', 'workerbuilddir']
        for builder in config.get('builders', []):
            for key in builder:
                self.assertTrue(key in valid_builder_keys, 'Unexpected key "{}" for builder {}'.format(key, builder.get('name')))

    def test_multiple_scheduers_for_builder(self):
        config = loadConfig.render_config()
        builder_to_schduler_map = {}
        triggered_by_schedulers = []
        for builder in config['builders']:
            triggered_by = builder.get('triggered_by')
            if triggered_by:
                triggered_by_schedulers.extend(triggered_by)

        for scheduler in config.get('schedulers'):
            if scheduler['name'] in triggered_by_schedulers:
                continue
            for buildername in scheduler.get('builderNames'):
                if scheduler.get('name') in self.DUPLICATED_TRIGGERS and builder_to_schduler_map.get(buildername):
                    self.assertTrue(builder_to_schduler_map[buildername] in self.DUPLICATED_TRIGGERS)
                else:
                    self.assertTrue(buildername not in builder_to_schduler_map, 'builder {} appears multiple times in schedulers.'.format(buildername))
                builder_to_schduler_map[buildername] = scheduler.get('name')

    def test_schduler_contains_valid_builder_name(self):
        config = loadConfig.render_config()
        builder_name_list = [builder['name'] for builder in config['builders']]
        for scheduler in config.get('schedulers'):
            for buildername in scheduler.get('builderNames'):
                self.assertTrue(buildername in builder_name_list, 'builder "{}" in scheduler "{}" is invalid.'.format(buildername, scheduler['name']))

    def test_single_builder_for_triggerable_scheduler(self):
        config = loadConfig.render_config()
        for scheduler in config['schedulers']:
            if scheduler.get('type') == 'Triggerable':
                self.assertTrue(len(scheduler.get('builderNames')) == 1, 'scheduler "{}" triggers multiple builders.'.format(scheduler['name']))

    def test_incorrect_triggered_by(self):
        config = loadConfig.render_config()
        schedulers_to_buildername_map = {}
        for scheduler in config['schedulers']:
            schedulers_to_buildername_map[scheduler['name']] = scheduler['builderNames']

        for builder in config['builders']:
            for key, value in builder.items():
                if key == 'triggered_by':
                    self.assertTrue(len(value) == 1, 'triggered_by "{}" is invalid, it should contain a single trigger.'.format(value))
                    self.assertTrue(value[0] in list(schedulers_to_buildername_map.keys()),
                                    'triggered_by "{}" for builder "{}" is not listed in schedulers section.'.format(value[0], builder['name']))

                    # Ensure that the triggered_by is correct, verify by matching that the builder for the triggered_by scheduler actually triggers current builder
                    triggered_by = value[0]
                    triggering_builder_name = schedulers_to_buildername_map.get(triggered_by)[0]
                    triggering_builder = self.get_builder_from_config(config, triggering_builder_name)
                    self.assertTrue(triggering_builder, 'builder "{}" in scheduler "{}" is invalid.'.format(triggering_builder_name, triggered_by))
                    triggering_builder_triggers = triggering_builder.get('triggers')
                    triggering_builder_triggers_buildernames = [schedulers_to_buildername_map[scheduler][0] for scheduler in triggering_builder_triggers]
                    self.assertTrue(builder['name'] in triggering_builder_triggers_buildernames,
                                    'Incorrect triggered_by "{}" in builder "{}", this builder is not in corresponding builder triggers "{}".'
                                    .format(triggered_by, builder['name'], triggering_builder_triggers_buildernames))

    def test_rebuild_without_change_only_on_builder_queues(self):
        config = loadConfig.render_config()
        for builder in config['builders']:
            if builder.get('rebuild_without_change_on_builder'):
                self.assertTrue(builder.get('triggers'), f'rebuild_without_change_on_builder should only be set on builders with triggers, but found on: {builder["name"]}')

    def test_deployment_target_on_intended_queues(self):
        config = loadConfig.render_config()
        for builder in config['builders']:
            if builder.get('deployment_target'):
                self.assertTrue(builder.get('factory') == 'macOSBuildFactory',
                                f'custom deployment target only implemented for macOS builders, but found on "{builder["name"]}" with factory "{builder["factory"]}"')


class FastSkipSchedulersTest(unittest.TestCase):
    SUFFIX = loadConfig.FAST_SKIP_SCHEDULER_SUFFIX

    def setUp(self):
        self.cwd = os.path.dirname(os.path.abspath(__file__))
        self.c = {}
        loadConfig.loadBuilderConfig(self.c, is_test_mode_enabled=True, master_prefix_path=self.cwd)
        self.triggerables = {scheduler.name: scheduler for scheduler in self.c['schedulers'] if isinstance(scheduler, loadConfig.Triggerable)}
        self.config = loadConfig.render_config()

    def fast_skip_schedulers(self):
        return {name: scheduler for name, scheduler in self.triggerables.items() if name.endswith(self.SUFFIX)}

    def test_priority(self):
        self.assertTrue(self.fast_skip_schedulers())
        for name, scheduler in self.triggerables.items():
            expected = loadConfig.FAST_SKIP_SCHEDULER_PRIORITY if name.endswith(self.SUFFIX) else None
            self.assertEqual(scheduler._config_kwargs.get('priority'), expected, name)
        self.assertGreater(loadConfig.FAST_SKIP_SCHEDULER_PRIORITY, 0)

    def test_fast_skip_scheduler_starts_the_same_builder(self):
        for name, scheduler in self.fast_skip_schedulers().items():
            original = self.triggerables[name[:-len(self.SUFFIX)]]
            self.assertEqual(scheduler._config_kwargs['builderNames'], original._config_kwargs['builderNames'], name)

    def test_only_testers_with_a_relevance_rule(self):
        rules = {}
        for builder in self.c['builders']:
            rule = loadConfig.getChangeRelevance(builder['factory'])
            if rule:
                rules[builder['name']] = rule
        triggered = {trigger for builder in self.config['builders'] for trigger in builder.get('triggers') or []}

        expected = {}
        for scheduler in self.config['schedulers']:
            if scheduler['type'] == 'Triggerable' and scheduler['name'] in triggered and scheduler['builderNames'][0] in rules:
                expected[scheduler['name']] = rules[scheduler['builderNames'][0]]

        self.assertEqual(sorted(name[:-len(self.SUFFIX)] for name in self.fast_skip_schedulers()), sorted(expected))
        self.assertEqual(loadConfig.FAST_SKIP_SCHEDULER_RELEVANCE, expected)

    def test_rules(self):
        rules = loadConfig.FAST_SKIP_SCHEDULER_RELEVANCE
        self.assertIs(rules['jsc-tests-x86-64-ews'], relevance.JSC)
        self.assertIs(rules['jsc-tests-wpe-ews'], relevance.JSC)
        self.assertIs(rules['macos-golden-gate-debug-webdriver-tests-ews'], relevance.WEBDRIVER_TESTS)
        self.assertIs(rules['macos-sequoia-release-wk2-tests-ews'], relevance.LAYOUT_TESTS)
        self.assertIs(rules['ios-27-sim-wpt-wk2-tests-ews'], relevance.WPT_TESTS)

    def test_no_fast_skip_scheduler_for_testers_without_a_relevance_rule(self):
        for name in ['api-tests-mac-ews', 'api-tests-ios-sim-ews', 'macos-golden-gate-debug-api-tests-ews']:
            self.assertIn(name, self.triggerables)
            self.assertNotIn(name + self.SUFFIX, self.triggerables)
            self.assertNotIn(name, loadConfig.FAST_SKIP_SCHEDULER_RELEVANCE)

    def test_no_fast_skip_scheduler_for_builders(self):
        # Testers trigger their builder again to retry; builders don't skip ahead of other builds.
        for name in ['macos-sequoia-release-build-ews', 'ios-27-sim-build-ews', 'wpe-build-ews']:
            self.assertIn(name, self.triggerables)
            self.assertNotIn(name + self.SUFFIX, self.triggerables)

    def test_config_json_does_not_list_fast_skip_schedulers(self):
        # ews-app reads the schedulers from config.json to find which builder triggers each tester.
        with open(os.path.join(self.cwd, 'config.json')) as config_json:
            schedulers = json.load(config_json)['schedulers']
        self.assertEqual([scheduler['name'] for scheduler in schedulers], [scheduler['name'] for scheduler in self.config['schedulers']])
        for scheduler in schedulers:
            self.assertFalse(scheduler['name'].endswith(self.SUFFIX), scheduler['name'])

    def test_no_main_schedulers(self):
        c = {}
        loadConfig.loadBuilderConfig(c, is_test_mode_enabled=True, setup_main_schedulers=False, master_prefix_path=self.cwd)
        self.assertEqual([scheduler.name for scheduler in c['schedulers'] if scheduler.name.endswith(self.SUFFIX)], [])
        self.assertEqual(loadConfig.FAST_SKIP_SCHEDULER_RELEVANCE, {})

    def test_reserved_suffix(self):
        config = {
            'builders': [{'name': 'Tests-EWS', 'triggers': ['tests-ews-fast']}],
            'schedulers': [{'type': 'Triggerable', 'name': 'tests-ews-fast', 'builderNames': ['Tests-EWS']}],
        }
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidSchedulers(config, config['schedulers'])
        self.assertEqual(context.exception.args, ('Scheduler: tests-ews-fast ends with -fast, which is reserved for the schedulers of testers that will skip a change.',))


class TagsForBuilderTest(unittest.TestCase):
    def verifyTags(self, builderName, expectedTags):
        tags = loadConfig.getTagsForBuilder({'name': builderName})
        self.assertEqual(sorted(tags), sorted(expectedTags))

    def test_getTagsForBuilder(self):
        self.verifyTags('EWS', [])
        self.verifyTags('TryBot-10-EWS', [])
        self.verifyTags('11-EWS', [])
        self.verifyTags('32-EWS', ['32'])
        self.verifyTags('iOS-11-EWS', ['iOS'])
        self.verifyTags('iOS(11),(test)-EWS', ['iOS', 'test'])
        self.verifyTags('iOS-EWS', ['iOS'])
        self.verifyTags('iOS_iOS', ['iOS'])
        self.verifyTags('GTK-Build-EWS', ['GTK', 'Build'])
        self.verifyTags('GTK-WK2-Tests-EWS', ['GTK', 'WK2', 'Tests'])
        self.verifyTags('macOS-Sierra-Release-WK1-EWS', ['Sierra', 'Release', 'macOS', 'WK1'])
        self.verifyTags('macOS-High-Sierra-Release-32bit-WK2-EWS', ['macOS', 'High', 'Sierra', 'Release', 'WK2', '32bit'])

    def test_tags_type(self):
        tags = loadConfig.getTagsForBuilder({'name': 'iOS-11-EWS'})
        self.assertEqual(tags, ['iOS'])
        self.assertEqual(type(tags[0]), str)

    def test_getInvalidTags(self):
        invalidTags = loadConfig.getInvalidTags()
        expectedTags = ['0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '10',
                        '11', '12', '13', '14', '15', '16', '17', '18', '19', 'EWS', 'TryBot']
        self.assertEqual(invalidTags, expectedTags)


class TestcheckValidWorker(unittest.TestCase):
    def test_invalid_worker(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidWorker({})
        self.assertEqual(context.exception.args, ('Worker is None or Empty.',))

    def test_worker_with_missing_name(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidWorker({'platform': 'mac-sierra'})
        self.assertEqual(context.exception.args, ('Worker "{\'platform\': \'mac-sierra\'}" does not have name defined.',))

    def test_worker_with_missing_platName(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidWorker({'name': 'ews101'})
        self.assertEqual(context.exception.args, ('Worker ews101 does not have platform defined.',))

    def test_valid_worker(self):
        loadConfig.checkValidWorker({'name': 'ews101', 'platform': 'mac-sierra'})

    def test_valid_worker_with_machine_and_no_fleet(self):
        loadConfig.checkValidWorker({'name': 'ews2000', 'platform': 'ios-26', 'os': 'macOS Tahoe 26.6-25G72', 'device': 'Mac16', 'xcode': 'Xcode 26.5-17F42'})

    def test_worker_with_machine_and_invalid_fleet(self):
        for fleet in ['AWS', 'aircloud', '']:
            with self.assertRaises(Exception) as context:
                loadConfig.checkValidWorker({'name': 'bot10000', 'platform': 'mac-tahoe', 'os': 'macOS Tahoe 26.5-25F71', 'fleet': fleet})
            self.assertEqual(context.exception.args, ('Worker bot10000 has fleet "{}", which must be one of aws, air-cloud.'.format(fleet),))

    def test_valid_worker_with_machine_and_fleet(self):
        for fleet in ['aws', 'air-cloud']:
            loadConfig.checkValidWorker({'name': 'bot10000', 'platform': 'mac-tahoe', 'os': 'macOS Tahoe 26.5-25F71', 'device': 'Mac16,11', 'xcode': 'Xcode 26.5-17F42', 'fleet': fleet})


class TestcheckValidBuilder(unittest.TestCase):
    def test_invalid_builder(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {})
        self.assertEqual(context.exception.args, ('Builder is None or Empty.',))

    def test_builder_with_missing_name(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'platform': 'mac-sierra'})
        self.assertEqual(context.exception.args, ('Builder "{\'platform\': \'mac-sierra\'}" does not have name defined.',))

    def test_builder_with_missing_shortname(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'platform': 'mac-sierra', 'name': 'mac-wk2(test)'})
        self.assertEqual(context.exception.args, ('Builder "mac-wk2(test)" does not have short name defined. This name is needed for EWS status bubbles.',))

    def test_builder_with_invalid_identifier(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'name': 'mac-wk2(test)', 'shortname': 'mac-wk2'})
        self.assertEqual(context.exception.args, ('Builder name mac-wk2(test) is not a valid buildbot identifier.',))

    def test_builder_with_extra_long_name(self):
        longName = 'a' * 71
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'name': longName, 'shortname': 'a'})
        self.assertEqual(context.exception.args, ('Builder name {} is longer than maximum allowed by Buildbot (70 characters).'.format(longName),))

    def test_builder_with_invalid_configuration(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'name': 'mac-wk2', 'shortname': 'mac-wk2', 'configuration': 'asan'})
        self.assertEqual(context.exception.args, ('Invalid configuration: asan for builder: mac-wk2',))

    def test_builder_with_missing_factory(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'name': 'mac-wk2', 'shortname': 'mac-wk2', 'configuration': 'release'})
        self.assertEqual(context.exception.args, ('Builder mac-wk2 does not have factory defined.',))

    def test_builder_with_missing_scheduler(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'name': 'mac-wk2', 'shortname': 'mac-wk2', 'configuration': 'release', 'factory': 'WK2Factory', 'platform': 'mac-sierra', 'triggers': ['api-tests-mac-ews']})
        self.assertEqual(context.exception.args, ('Trigger: api-tests-mac-ews in builder mac-wk2 does not exist in list of Trigerrable schedulers.',))

    def test_builder_with_missing_platform(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'name': 'mac-wk2', 'shortname': 'mac-wk2', 'configuration': 'release', 'factory': 'WK2Factory'})
        self.assertEqual(context.exception.args, ('Builder mac-wk2 does not have platform defined.',))

    def test_valid_builder(self):
        loadConfig.checkValidBuilder({}, {'name': 'macOS-High-Sierra-WK2-EWS', 'shortname': 'mac-wk2', 'configuration': 'release', 'factory': 'WK2Factory', 'platform': 'mac-sierra'})

    def test_rebuild_without_change_on_builder_only_on_builders(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkValidBuilder({}, {'name': 'macOS-Tests-EWS', 'shortname': 'mac-tests', 'configuration': 'release', 'factory': 'TestFactory', 'platform': 'mac-sierra', 'rebuild_without_change_on_builder': True})
        self.assertEqual(context.exception.args, ('rebuild_without_change_on_builder can only be set on builders with triggers. Builder: macOS-Tests-EWS',))

    def test_rebuild_without_change_on_builder_valid(self):
        config = {'schedulers': [{'name': 'some-trigger', 'type': 'Triggerable'}]}
        loadConfig.checkValidBuilder(config, {'name': 'macOS-Build-EWS', 'shortname': 'mac', 'configuration': 'release', 'factory': 'BuildFactory', 'platform': 'mac-sierra', 'rebuild_without_change_on_builder': True, 'triggers': ['some-trigger']})


class TestcheckWorkersAndBuildersForConsistency(unittest.TestCase):
    def __init__(self, *args, **kwargs):
        self.WK2Builder = {'name': 'macOS-High-Sierra-WK2-EWS', 'shortname': 'mac-wk2', 'factory': 'WK2Factory', 'platform': 'mac-sierra', 'workernames': ['ews101', 'ews102']}
        self.ews101 = {'name': 'ews101', 'platform': 'mac-sierra'}
        self.ews102 = {'name': 'ews102', 'platform': 'ios-11'}
        super().__init__(*args, **kwargs)

    def test_checkWorkersAndBuildersForConsistency(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkWorkersAndBuildersForConsistency({}, [], [self.WK2Builder])
        self.assertEqual(context.exception.args, ('Builder macOS-High-Sierra-WK2-EWS has worker ews101, which is not defined in workers list!',))

    def test_checkWorkersAndBuildersForConsistency1(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkWorkersAndBuildersForConsistency({}, [self.ews101, self.ews102], [self.WK2Builder])
        self.assertEqual(context.exception.args, ('Builder "macOS-High-Sierra-WK2-EWS" is for platform "mac-sierra", but has worker "ews102" for platform "ios-11"!',))

    def test_duplicate_worker(self):
        with self.assertRaises(Exception) as context:
            loadConfig.checkWorkersAndBuildersForConsistency({}, [self.ews101, self.ews101], [self.WK2Builder])
        self.assertEqual(context.exception.args, ('Duplicate worker entry found for ews101.',))

    def test_success(self):
        loadConfig.checkWorkersAndBuildersForConsistency({}, [self.ews101, {'name': 'ews102', 'platform': 'mac-sierra'}], [self.WK2Builder])


class TestPrioritizeBuilders(unittest.TestCase):
    class MockBuilder(object):
        def __init__(self, name, building=False, oldestRequestTime=None):
            self.name = name
            self.building = building
            self.old_building = False
            self._oldestRequestTime = oldestRequestTime or datetime.now(timezone.utc)

        def getOldestRequestTime(self):
            return self._oldestRequestTime

    def test_builders_over_testers(self):
        builders = [
            self.MockBuilder('macOS-BigSur-Debug-Build-EWS'),
            self.MockBuilder('macOS-BigSur-Debug-WK1-Tests-EWS'),
            self.MockBuilder('macOS-BigSur-Release-Build-EWS'),
        ]
        sorted_builders = loadConfig.prioritizeBuilders(None, builders)
        self.assertEqual(
            ['macOS-BigSur-Debug-Build-EWS', 'macOS-BigSur-Release-Build-EWS', 'macOS-BigSur-Debug-WK1-Tests-EWS'],
            [builder.name for builder in sorted_builders],
        )

    def test_starvation(self):
        builders = [
            self.MockBuilder('Merge-Queue', oldestRequestTime=datetime.now(timezone.utc) - timedelta(seconds=10)),
            self.MockBuilder('Unsafe-Merge-Queue', oldestRequestTime=datetime.now(timezone.utc) - timedelta(seconds=60)),
        ]
        sorted_builders = loadConfig.prioritizeBuilders(None, builders)
        self.assertEqual(
            ['Unsafe-Merge-Queue', 'Merge-Queue'],
            [builder.name for builder in sorted_builders],
        )


if __name__ == '__main__':
    unittest.main()
