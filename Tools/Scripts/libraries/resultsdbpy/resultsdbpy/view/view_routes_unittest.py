# Copyright (C) 2019-2021 Apple Inc. All rights reserved.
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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS" AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import re
import time
import unittest

from fakeredis import FakeStrictRedis
from jinja2 import Environment, PackageLoader, select_autoescape
from redis import StrictRedis
from resultsdbpy.controller.api_routes import APIRoutes
from resultsdbpy.flask_support.flask_testcase import FlaskTestCase
from resultsdbpy.model.cassandra_context import CassandraContext
from resultsdbpy.model.mock_cassandra_context import MockCassandraContext
from resultsdbpy.model.mock_model_factory import MockModelFactory
from resultsdbpy.model.model import Model
from resultsdbpy.model.repository import StashRepository, WebKitRepository
from resultsdbpy.model.upload_context import UploadContext
from resultsdbpy.model.wait_for_docker_test_case import WaitForDockerTestCase
from resultsdbpy.view.view_routes import ViewRoutes
from unittest import mock


class WebSiteTestCase(FlaskTestCase, WaitForDockerTestCase):
    KEYSPACE = 'web_site_testcase_keyspace'

    def toggle_drawer(self, driver, assert_displayed=None):
        sidebar = driver.find_element_by_class_name('sidebar')
        sidebar.find_elements_by_tag_name('button')[0].click()
        time.sleep(.5)
        if assert_displayed:
            self.assertNotIn('hidden', sidebar.get_attribute('class'))
        elif assert_displayed is False:
            self.assertIn('hidden', sidebar.get_attribute('class'))

    def find_input_with_name(self, driver, name):
        control = [label.parent for label in driver.find_element_by_class_name('sidebar').find_elements_by_tag_name('div') if label.find_element_by_tag_name('label').text == name][0]
        self.assertIsNotNone(control)
        return control

    @classmethod
    def setup_webserver(cls, app, dashboard_queries=None, redis=StrictRedis, cassandra=CassandraContext):
        with MockModelFactory.safari(), MockModelFactory.webkit():
            cassandra.drop_keyspace(keyspace=cls.KEYSPACE)
            redis_instance = redis()
            ttl_seconds = MockModelFactory.ttl_seconds()

            model = Model(
                redis=redis_instance, cassandra=cassandra(keyspace=cls.KEYSPACE, create_keyspace=True),
                repositories=[
                    WebKitRepository(),
                    StashRepository('https://bitbucket.example.com/projects/SAFARI/repos/safari'),
                ],
                default_ttl_seconds=ttl_seconds,
                archive_ttl_seconds=ttl_seconds,
            )
            api_routes = APIRoutes(model=model, import_name=__name__)
            view_routes = ViewRoutes(
                model=model, controller=api_routes, import_name=__name__,
                suite_types=dict(XcodeCloud=['Build']),
                dashboard_queries=dashboard_queries,
            )

            app.register_blueprint(api_routes)
            app.register_blueprint(view_routes)

    @classmethod
    def decorator(cls):
        return FlaskTestCase.run_with_selenium()


class WebSiteUnittest(WebSiteTestCase):
    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @WebSiteTestCase.decorator()
    def test_title(self, driver, **kwargs):
        driver.get(self.URL)
        self.assertEqual(driver.title, 'Results Database')
        title = driver.find_element_by_class_name('title').find_element_by_tag_name('div')
        self.assertEqual(title.text.lstrip().rstrip(), 'Results Database')

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @WebSiteTestCase.decorator()
    def test_main(self, driver, **kwargs):
        driver.get(self.URL)
        content = driver.find_element_by_id('app').find_element_by_class_name('content')
        self.assertIsNotNone(content)

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver()
    def test_main_with_condensed_view(self, client, **kwargs):
        response = client.get(f'{self.URL}/?suite=layout-tests&test=fast/css/acid2.html&condensed=true')
        self.assertEqual(response.status_code, 200)

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @WebSiteTestCase.decorator()
    def test_commit_link(self, driver, **kwargs):
        driver.get(self.URL)
        actions = driver.find_element_by_class_name('actions')
        links = actions.find_elements_by_tag_name('a')

        commit_link = None
        for link in links:
            if 'Commits' in link.text:
                commit_link = link
                break
        self.assertIsNotNone(commit_link)

        commit_link.click()
        time.sleep(.1)
        self.assertEqual(driver.title, 'Results Database: Commits')

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver()
    def test_constants(self, client, **kwargs):
        response = client.get(f'{self.URL}/assets/js/constants.js')
        self.assertEqual(response.status_code, 200)
        self.assertEqual(
            response.text,
            '''// Copyright (C) 2023 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

const XCODE_CLOUD_SUITES = ["Build"];
const DEFAULT_ARCHITECTURE = null;
const TESTS_LIMITS = {"default": 5000, "max": 50000};
const SUITES_LIMITS = {"default": 1000, "max": 10000};
const COMMITS_LIMITS = {"default": 1000, "max": 10000};
const DASHBOARD_QUERY = [];

export {XCODE_CLOUD_SUITES, DEFAULT_ARCHITECTURE, TESTS_LIMITS, SUITES_LIMITS, COMMITS_LIMITS, DASHBOARD_QUERY}''',
        )

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver(dashboard_queries=[dict(title='Main Build', suite='Build')])
    def test_dashboard_query(self, client, **kwargs):
        response = client.get(f'{self.URL}/assets/js/constants.js')
        self.assertEqual(response.status_code, 200)
        self.assertEqual(
            response.text,
            '''// Copyright (C) 2023 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

const XCODE_CLOUD_SUITES = ["Build"];
const DEFAULT_ARCHITECTURE = null;
const TESTS_LIMITS = {"default": 5000, "max": 50000};
const SUITES_LIMITS = {"default": 1000, "max": 10000};
const COMMITS_LIMITS = {"default": 1000, "max": 10000};
const DASHBOARD_QUERY = [{"suite": "Build", "title": "Main Build"}];

export {XCODE_CLOUD_SUITES, DEFAULT_ARCHITECTURE, TESTS_LIMITS, SUITES_LIMITS, COMMITS_LIMITS, DASHBOARD_QUERY}''',
        )

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver(dashboard_queries=[dict(title='Main Build', suite='Build'), dict(title='$branch Build', branch=[re.compile('safari-.+')], suite='Build')])
    def test_dashboard_query_with_branch(self, client, **kwargs):
        for repo_id in ['safari', 'webkit']:
            self.assertEqual(200, client.post(self.URL + '/api/commits/register', data=dict(
                repository_id=repo_id,
                id='1234567890abcdef',
                branch='safari-7624-branch',
                timestamp=int(time.time()),
                order=0,
                committer='example@webkit.org',
                message='Branch commit',
            )).status_code)

        response = client.get(f'{self.URL}/assets/js/constants.js')
        self.assertEqual(response.status_code, 200)
        self.assertEqual(
            response.text,
            '''// Copyright (C) 2023 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

const XCODE_CLOUD_SUITES = ["Build"];
const DEFAULT_ARCHITECTURE = null;
const TESTS_LIMITS = {"default": 5000, "max": 50000};
const SUITES_LIMITS = {"default": 1000, "max": 10000};
const COMMITS_LIMITS = {"default": 1000, "max": 10000};
const DASHBOARD_QUERY = [{"suite": "Build", "title": "Main Build"}, {"branch": ["safari-7624-branch"], "suite": "Build", "title": "safari-7624-branch Build"}];

export {XCODE_CLOUD_SUITES, DEFAULT_ARCHITECTURE, TESTS_LIMITS, SUITES_LIMITS, COMMITS_LIMITS, DASHBOARD_QUERY}''',
        )

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver()
    def test_suites_sub_suite(self, client, **kwargs):
        self.assertEqual(client.get(f'{self.URL}/suites?suite=api-tests&sub_suite=api-tests/TestWebKitAPI').status_code, 200)
        self.assertEqual(client.get(f'{self.URL}/suites?suite=api-tests&sub_suites=api-tests/TestWebKitAPI').status_code, 400)
        self.assertEqual(client.get(f'{self.URL}/investigate?suite=api-tests&sub_suite=api-tests/TestWebKitAPI').status_code, 200)
        self.assertEqual(client.get(f'{self.URL}/investigate?suite=api-tests&sub_suites=api-tests/TestWebKitAPI').status_code, 400)


class SuitesPageUnittest(FlaskTestCase, WaitForDockerTestCase):
    KEYSPACE = 'suites_page_unittest_keyspace'

    @classmethod
    def setup_webserver(cls, app, redis=StrictRedis, cassandra=CassandraContext):
        with MockModelFactory.safari(), MockModelFactory.webkit():
            cassandra.drop_keyspace(keyspace=cls.KEYSPACE)
            model = MockModelFactory.create(redis=redis(), cassandra=cassandra(keyspace=cls.KEYSPACE, create_keyspace=True))
            MockModelFactory.add_mock_results(model)
            MockModelFactory.add_mock_results(model, suite='api-tests')
            api_routes = APIRoutes(model=model, import_name=__name__)
            app.register_blueprint(api_routes)
            app.register_blueprint(ViewRoutes(model=model, controller=api_routes, import_name=__name__))

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver()
    def test_suites_lists_every_suite(self, client, **kwargs):
        for query in ['', '?suite=api-tests', '?suite=']:
            response = client.get(f'{self.URL}/suites{query}')
            self.assertEqual(response.status_code, 200)
            self.assertIn('''const SUITES = ["api-tests", "layout-tests"];''', response.text)


class SuitesPageEscapingUnittest(FlaskTestCase, WaitForDockerTestCase):
    KEYSPACE = 'suites_page_escaping_unittest_keyspace'
    SUITES = ['x</script><script>window.injected=1</script>', "x'y", 'x\\y']

    @classmethod
    def setup_webserver(cls, app, redis=StrictRedis, cassandra=CassandraContext):
        with MockModelFactory.safari(), MockModelFactory.webkit():
            cassandra.drop_keyspace(keyspace=cls.KEYSPACE)
            model = MockModelFactory.create(redis=redis(), cassandra=cassandra(keyspace=cls.KEYSPACE, create_keyspace=True))
            with mock.patch.object(UploadContext, 'assert_valid_suite'):
                for suite in cls.SUITES:
                    MockModelFactory.add_mock_results(model, suite=suite)
            api_routes = APIRoutes(model=model, import_name=__name__)
            app.register_blueprint(api_routes)
            app.register_blueprint(ViewRoutes(model=model, controller=api_routes, import_name=__name__))

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver()
    def test_stored_suite_names_are_escaped(self, client, **kwargs):
        for page in ['', 'suites', 'investigate']:
            response = client.get(f'{self.URL}/{page}')
            self.assertEqual(response.status_code, 200)
            self.assertNotIn('</script><script>window.injected', response.text)
            self.assertIn(
                '''const SUITES = ["x\\u0027y", "x\\u003c/script\\u003e\\u003cscript\\u003ewindow.injected=1\\u003c/script\\u003e", "x\\\\y"];''',
                response.text,
            )


class ArchiveListEscapingUnittest(unittest.TestCase):
    def render(self, path, values):
        environment = Environment(
            loader=PackageLoader(package_name='resultsdbpy.view', package_path='templates'),
            autoescape=select_autoescape(['html', 'xml']),
        )
        return environment.get_template('archive_list.html').render(path=path, values=values, query='', site_title='?', site_menu={})

    def test_archive_entry_names_are_escaped(self):
        rendered = self.render('', ['a"><img src=x onerror=alert(1)>.txt'])
        self.assertNotIn('<img src=x', rendered)
        self.assertIn('const ROOT = "";', rendered)
        self.assertIn('const paths = ["a\\"\\u003e\\u003cimg src=x onerror=alert(1)\\u003e.txt"];', rendered)
        self.assertIn('${escapeHTML(path.slice(root.length))}', rendered)

    def test_archive_path_is_escaped(self):
        rendered = self.render('${window.injected=1}/', ['file.txt'])
        self.assertIn('const ROOT = "${window.injected=1}/";', rendered)
        self.assertNotIn('/archive/${window.injected=1}/', rendered)


class ConstantsEscapingUnittest(FlaskTestCase, WaitForDockerTestCase):
    KEYSPACE = 'constants_escaping_unittest_keyspace'

    @classmethod
    def setup_webserver(cls, app, redis=StrictRedis, cassandra=CassandraContext):
        with MockModelFactory.safari(), MockModelFactory.webkit():
            cassandra.drop_keyspace(keyspace=cls.KEYSPACE)
            model = MockModelFactory.create(redis=redis(), cassandra=cassandra(keyspace=cls.KEYSPACE, create_keyspace=True))
            api_routes = APIRoutes(model=model, import_name=__name__)
            app.register_blueprint(api_routes)
            app.register_blueprint(ViewRoutes(
                model=model, controller=api_routes, import_name=__name__,
                default_architecture='arm64</script>',
            ))

    @WaitForDockerTestCase.mock_if_no_docker(mock_redis=FakeStrictRedis, mock_cassandra=MockCassandraContext)
    @FlaskTestCase.run_with_webserver()
    def test_default_architecture_is_escaped(self, client, **kwargs):
        response = client.get(f'{self.URL}/assets/js/constants.js')
        self.assertEqual(response.status_code, 200)
        self.assertIn('const DEFAULT_ARCHITECTURE = "arm64\\u003c/script\\u003e";', response.text)
