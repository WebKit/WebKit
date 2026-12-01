// Copyright (C) 2020 Apple Inc. All rights reserved.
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

import {ArchiveRouter} from '/assets/js/archiveRouter.js';
import {DOM, REF} from '/library/js/Ref.js';
import {CommitBank} from '/assets/js/commit.js';
import {deepCompare, escapeEndpoint, escapeHTML, queryToParams, paramsToQuery, QueryModifier, percentage, elapsedTime} from '/assets/js/common.js';
import {Configuration} from '/assets/js/configuration.js'
import {Expectations} from '/assets/js/expectations.js';
import {Failures} from '/assets/js/failures.js';
import {TypeForSuite} from '/assets/js/suites.js';

function commitsForUuid(uuid) {
    const branch = queryToParams(document.URL.split('?')[1]).branch;
    return `Commits: ${CommitBank.commitsDuring(uuid).map((commit) => {
            const params = {
                branch: commit.branch ? [commit.branch] : branch,
                uuid: [commit.uuid],
            }
            if (!params.branch)
                delete params.branch;
            const query = paramsToQuery(params);
            return `<a href="/commit/info?${query}" target="_blank">${escapeHTML(commit.label())}</a>`;
        }).join(', ')}`
}

function parametersForInstance(suite, data)
{
    const branch = queryToParams(document.URL.split('?')[1]).branch;
    const buildParams = data.configuration.toParams();
    buildParams['suite'] = [suite];
    buildParams['uuid'] = [data.uuid];
    buildParams['after_time'] = [data.start_time];
    buildParams['before_time'] = [data.start_time];
    if (branch)
        buildParams['branch'] = branch;
    return paramsToQuery(buildParams);
}

function parametersForLog(data)
{
    const branch = queryToParams(document.URL.split('?')[1]).branch;
    const logParams = data.configuration.toParams();
    logParams['uuid'] = [data.uuid];
    if (branch)
        logParams['branch'] = branch;
    return paramsToQuery(logParams);
}

// Keep fetched links and requests here, by query, not on the run: each click copies the runs, and their fields come from the upload
const linksForRun = new Map();
const linksRequestForRun = new Map();
const logForRun = new Map();

function logKey(suite, test, data)
{
    return `${test}?${parametersForInstance(suite, data)}`;
}

function logInAnswer(logsByConfiguration, data)
{
    const loggedRun = logsByConfiguration.flatMap(pair => pair.results).find(logged => logged.uuid === data.uuid && logged.start_time === data.start_time);
    return loggedRun ? loggedRun.log : '';
}

// Suite runs have it in their details, test runs as a key of their own
function numberOfLinks(run)
{
    return (run.details && run.details.number_of_links) || run.number_of_links;
}

function linksAllRowsAgreeOn(urlsByConfiguration)
{
    const linksPerRow = urlsByConfiguration.flatMap(pair => pair.urls).map(row => row.links).filter(links => links);
    if (!linksPerRow.length || !linksPerRow.every(links => deepCompare(links, linksPerRow[0])))
        return [];
    return linksPerRow[0];
}

// One request per run for the drawer and the timeline's tooltip; returned only while it's on its way
function requestLinks(suite, run)
{
    if (!run.start_time || !numberOfLinks(run))
        return null;
    const query = parametersForInstance(suite, run);
    if (!linksForRun.has(query)) {
        linksForRun.set(query, null);
        linksRequestForRun.set(query, fetch(`api/urls?${query}`)
            .then(response => response.json())
            .then(linksAllRowsAgreeOn)
            .then(links => linksForRun.set(query, links), () => linksForRun.delete(query))
            .finally(() => linksRequestForRun.delete(query)));
    }
    return linksRequestForRun.get(query) || null;
}

function anchorFor([name, url])
{
    return `<a href="${escapeHTML(url)}" target="_blank">${escapeHTML(name)}</a>`;
}

function testRunLink(suite, data)
{
    if (!data.start_time)
        return '';
    const startTime = new Date(data.start_time * 1000).toLocaleString();
    const query = parametersForInstance(suite, data);
    const links = linksForRun.get(query);
    const [firstLink, ...otherLinks] = links || [];
    if (firstLink)
        return [`${anchorFor(firstLink)} @ ${startTime}`, ...otherLinks.map(anchorFor)].join('<br>');
    const typ = TypeForSuite(suite);
    const runLine = `<a href="/urls/build?${query}" target="_blank">${typ.runDescription}</a> @ ${startTime}`;
    if (links === null && numberOfLinks(data) > 1)
        return `${runLine}<br><div class="spinner tiny" style="vertical-align: text-top"></div>`;
    return runLine;
}

function archiveLink(suite, data)
{
    if (!data.start_time || !ArchiveRouter.hasArchive(suite))
        return '';
    return `<a href="/archive/${ArchiveRouter.pathFor(suite)}?${parametersForInstance(suite, data)}" target="_blank">${ArchiveRouter.labelFor(suite)}</a>`;
}

function elapsed(data)
{
    if (data.time)
        return `Took ${elapsedTime(0, data.time / 1000)}`;
    if (data.stats && data.stats.start_time && data.stats.end_time)
        return `Suite took ${elapsedTime(data.stats.start_time, data.stats.end_time)}`;
    return '';
}

function prioritizedFailures(failures, max = 0, willFilterExpected = false)
{
    if (failures === undefined)
        return '';

    if (failures === null)
        return `<div class="loader">
                <div class="spinner"></div>
            </div>`;
    let failuresToDisplay = [];
    Expectations.failureTypes.forEach(type => {
        for (let testName in failures[type]) {
            failuresToDisplay.push({
                failure: type,
                test: testName,
                count: failures.aggregating,
                failureCount: failures[type][testName],
            });
        }
    });
    failuresToDisplay.sort(function(a, b) {
        const typeCompare = Expectations.stringToStateId(Expectations.failureTypeMap[a.failure]) - Expectations.stringToStateId(Expectations.failureTypeMap[b.failure]);
        if (typeCompare)
            return typeCompare;
        if (a.failureCount - b.failureCount)
            return a.failureCount - b.failureCount;
        return (a.test).localeCompare(b.test);
    });

    if (max && failuresToDisplay.length > max) {
        failuresToDisplay = failuresToDisplay.splice(0, max);
        failuresToDisplay[max - 1] = null;
    }

    return `<div>${failuresToDisplay.map(failure => {
        if (failure === null) {
            const params = failures.toParams();
            params.unexpected = [willFilterExpected];
            if (InvestigateDrawer.subSuite)
                params.sub_suite = [`${failures.suite}/${InvestigateDrawer.subSuite}`];
            return `<a style="margin-left: calc(var(--mediumSize) + 16px)" target="_blank" href="/investigate?${paramsToQuery(params)}">More...</a>`;
        }
        return `<div>
                <div class="dot ${failure.failure} small">
                    <div class="tiny text" style="font-weight: normal;margin-top: 0px">${Expectations.symbolMap[failure.failure]}</div>
                </div>
                <a class="text block" style="width: calc(100% - var(--mediumSize) - 16px); overflow: hidden; white-space: nowrap; text-overflow: ellipsis;" href="/?${paramsToQuery({suite: [failures.suite], test: [failure.test]})}">${escapeHTML(failure.test)}</a>
            </div>`;
    }).join('')}</div>`;
}

function resultsForData(data, willFilterExpected = false)
{
    const result = [];
    let testsRan = 1;
    let totalTests = 1;
    if (data.stats && data.stats.tests_run) {
        testsRan = data.stats.tests_run;
        totalTests = data.stats.tests_run + (data.stats.tests_skipped ? data.stats.tests_skipped : 0);
    }
    let dotsDisplayed = 0;
    result.push(`<div>Ran ${testsRan.toLocaleString()} of ${totalTests.toLocaleString()} tests`);
    if (data.actual) {
        const type = Expectations.typeForId(data.actual);
        ++dotsDisplayed;
        result.push(`Actual: ${data.actual}
            <div class="dot ${type} small">
                <div class="tiny text" style="font-weight: normal;margin-top: 0px">${Expectations.symbolMap[type]}</div>
            </div>`);
    }
    if (data.expected) {
        const type = Expectations.typeForId(data.expected);
        ++dotsDisplayed;
        result.push(`Expected: ${data.expected}
            <div class="dot ${type} small">
                <div class="tiny text" style="font-weight: normal;margin-top: 0px">${Expectations.symbolMap[type]}</div>
            </div>`);
    }
    if (data.stats && data.stats.tests_run) {
        const succeeded = data.stats.tests_run - data.stats[`tests${willFilterExpected ? '_unexpected_' : '_'}failed`];
        if (succeeded) {
            ++dotsDisplayed;
            result.push(`<div class="dot success small">
                    <div class="tiny text" style="font-weight: normal;margin-top: 0px">${Expectations.symbolMap.success}</div>
                </div>
                ${data.start_time ? succeeded.toLocaleString() : percentage(succeeded, data.stats.tests_run)} passed`);
        }
    }
    for (let i = 0; i < Expectations.failureTypes.length; i++) {
        if (!data.stats)
            continue;
        const type = Expectations.failureTypes[i];
        let value = data.stats[`tests${willFilterExpected ? '_unexpected_' : '_'}${type}`];
        if (i < Expectations.failureTypes.length - 1)
            value -= data.stats[`tests${willFilterExpected ? '_unexpected_' : '_'}${Expectations.failureTypes[i + 1]}`];
        if (!value)
            continue;
        ++dotsDisplayed;
        result.push(`<div class="dot ${type} small">
                <div class="tiny text" style="font-weight: normal;margin-top: 0px">${Expectations.symbolMap[type]}</div>
            </div>
            ${data.start_time ? value.toLocaleString() : percentage(value, data.stats.tests_run)} ${type}`);
    }
    result.push('</div>');
    result.push(prioritizedFailures(data.failures, Math.max(6 - dotsDisplayed, 1), willFilterExpected));
    return result;
}

function resultLine(data)
{
    return `<div style="display: flex; flex-wrap: wrap; column-gap: 1em">
            ${[['Actual', data.actual], ['Expected', data.expected]].filter(([, result]) => result).map(([label, result]) => {
                const type = Expectations.typeForId(result);
                return `<div>${label}: ${result}
                        <div class="dot ${type} small">
                            <div class="tiny text" style="font-weight: normal;margin-top: 0px">${Expectations.symbolMap[type]}</div>
                        </div>
                    </div>`;
            }).join('')}
        </div>`;
}

function renderInvestigateDrawer(arrays, logMarkup = '')
{
    if (logMarkup) {
        const [details, results] = arrays.map(array => array.map(element => `<div class="item">${element}</div>`).join(''));
        return `<div class="row" style="height: 100%">
                <div class="col-s-4 list" style="min-width: 200px">${details}</div>
                <div class="divider mobile-control"></div>
                <div class="col-s-8 list" style="display: flex; flex-direction: column; flex-grow: 1; max-height: 100%">
                    ${results}
                    <div class="item" style="flex: 1; min-height: 0">${logMarkup}</div>
                </div>
            </div>`;
    }
    return `<div class="row">
            ${arrays.map(array => {
                return `<div class="col-s-6 list">
                        ${array.map(element => {
                            return `<div class="item">${element}</div>`;
                        }).join('')}
                    </div>`;
            }).join('<div class="divider mobile-control"></div>')}
        </div>`
}

function contentForAgregateData(suite, agregateData, data, willFilterExpected = false)
{
    const metaData = [
        `${data.length} reports for ${agregateData.configuration}`,
        commitsForUuid(agregateData.uuid),
    ];
    let count = 0;
    data.forEach(node => {
        const myCount = count;
        let dotType = 'success';
        if (node.stats) {
            Expectations.failureTypes.forEach(type => {
                if (node.stats[`tests${willFilterExpected ? '_unexpected_' : '_'}${type}`] > 0)
                    dotType = type;
            });
        } else {
            let resultId = Expectations.stringToStateId(node.actual);
            if (willFilterExpected)
                resultId = Expectations.stringToStateId(Expectations.unexpectedResults(node.actual, node.expected));
            Expectations.failureTypes.forEach(type => {
                if (Expectations.stringToStateId(Expectations.failureTypeMap[type]) >= resultId)
                    dotType = type;
            });
        }
        metaData.push(`<div>
                <div class="dot ${dotType} small">
                    <div class="tiny text" style="font-weight: normal;margin-top: 0px">${Expectations.symbolMap[dotType]}</div>
                </div>
                <a class="link-button" ref="${REF.createRef({
                    onElementMount: (element) => {
                        element.onclick = () => InvestigateDrawer.select(myCount + 1);
                    },
                })}">
                    ${node.configuration}
                </a>
            </div>`);
        ++count;
    });
    return renderInvestigateDrawer([metaData, resultsForData(agregateData, willFilterExpected)]);
}

function contentForData(suite, data, willFilterExpected = false, test = null)
{
    const metaData = [
        data.configuration,
        commitsForUuid(data.uuid),
        testRunLink(suite, data),
        archiveLink(suite, data),
        elapsed(data),
    ];
    const log = test && data.has_log ? logForRun.get(logKey(suite, test, data)) : undefined;
    let logMarkup = '';
    if (log)
        logMarkup = `<pre style="box-sizing: border-box; height: 100%; white-space: pre-wrap; overflow-wrap: anywhere">${escapeHTML(log)}</pre>`;
    else if (log === null)
        logMarkup = '<div class="spinner tiny" style="vertical-align: text-top"></div>';

    return renderInvestigateDrawer([metaData, logMarkup ? [resultLine(data)] : resultsForData(data, willFilterExpected)], logMarkup);
}

class _InvestigateDrawer {
    constructor() {
        this.ref = null;
        this.content = null;
        this.close = null;
        this.previous = null;
        this.next = null;

        this.selected = 0;
        this.suite = null;
        this.test = null;
        this.agregate = null;
        this.data = [];
        this.subSuite = null;

        this.willFilterExpected = false;

        this.closeOnEscape = (event) => {
            if (event.key !== 'Escape' || event.defaultPrevented)
                return;
            event.preventDefault();
            this.collapse();
        };
    }
    isRendered() {
        let result = true;
        ['ref', 'content', 'close', 'previous', 'next'].forEach(element => {
            if (!result)
                return;
            result = this[element] && this[element].element;
        });
        if (!result)
            console.error('Investigation drawer not rendered');
        return result;
    }
    toString() {
        const self = this;
        this.ref = REF.createRef();
        this.content = REF.createRef({
            state: '',
            onStateUpdate: (element, state) => {
                DOM.inject(element, state);
            },
        });
        this.close = REF.createRef({
            onElementMount: (element) => {
                element.onclick = () => self.collapse();
            },
        });

        this.previous = REF.createRef({
            onElementMount: (element) => {
                element.onclick = () => self.select(self.selected - 1);
            },
        });
        this.next = REF.createRef({
            onElementMount: (element) => {
                element.onclick = () => self.select(self.selected + 1);
            },
        });

        return `<div class="drawer main right-sidebar" ref="${this.ref}" style="z-index: 20; display: flex; flex-direction: column">
                <div class="content unselectable" style="display: flex; justify-content: space-between; flex-direction: row; padding: 10px;">
                    <div style="width: 150px; text-align: left">
                        <a class="button" style="cursor: pointer" ref="${this.previous}">◀ Previous</a>
                    </div>
                    <div>
                        <a class="button" style="cursor: pointer" ref="${this.close}">Close</a>
                    </div>
                    <div style="width: 150px; text-align: right">
                        <a class="button" style="cursor: pointer" ref="${this.next}">Next ▶</a>
                    </div>
                </div>
                <div class="content" ref="${this.content}" style="flex: 1; min-height: 0">
                </div>
            </div>`;
    }
    setDisplayed(isDisplayed) {
        this.ref.element.classList.toggle('display', isDisplayed);
        document.body.style.paddingBottom = isDisplayed ? 'var(--drawerHeight)' : '';
        if (isDisplayed)
            window.addEventListener('keydown', this.closeOnEscape);
        else {
            window.removeEventListener('keydown', this.closeOnEscape);
            document.documentElement.style.removeProperty('--drawerHeight');
        }
    }
    expand(suite, agregateData, allData, test, subSuite) {
        if (!this.isRendered())
            return;
        this.setDisplayed(true);
        this.suite = suite;
        this.test = test;
        this.subSuite = subSuite;
        this.agregate = agregateData;
        this.data = allData;
        this.dispatch();
        this.select(0);
    }
    dispatch() {
        if (!this.data.length)
            return;
        for (let i = 0; i < this.data.length; i++) {
            if (!this.data[i].stats)
                return;
        }

        this.data.forEach(datum => {
            datum.failures = null;
        });
        this.agregate.failures = null;

        const branch = queryToParams(document.URL.split('?')[1]).branch;
        const params = {
            unexpected: [this.willFilterExpected],
            uuid: [this.agregate.uuid],
        }
        const startTimes = this.data.map(datum => datum.start_time).filter(startTime => startTime);
        if (startTimes.length) {
            params.after_time = [Math.min(...startTimes)];
            params.before_time = [Math.max(...startTimes)];
        }
        if (branch)
            params.branch = [branch];
        if (this.subSuite)
            params.sub_suite = [this.subSuite];

        // Leave members that differ between the aggregated runs unset so every matching run is returned
        const queryConfiguration = Configuration.combine(...this.data.map(datum => datum.configuration));

        Failures.fromEndpoint(
            this.suite,
            queryConfiguration,
            params,
        ).then(failures => {
            this.agregate.failures = failures.length ? Failures.combine(...failures) : new Failures(this.suite, this.agregate.configuration);
            this.data.forEach(datum => {
                datum.failures = new Failures(this.suite, datum.configuration);
                failures.forEach(failure => {
                    if (
                        datum.configuration.compare(failure.configuration) === 0 &&
                        failure.uuid_range[0] <= datum.uuid && datum.uuid <= failure.uuid_range[1] &&
                        failure.start_time_range[0] <= datum.start_time && datum.start_time <= failure.start_time_range[1]
                    )
                        datum.failures = Failures.combine(datum.failures, failure);
                });
            });
            this.select(this.selected);
        }).catch(() => {
            this.agregate.failures = new Failures(this.suite, this.agregate.configuration);
            this.data.forEach(datum => {
                datum.failures = new Failures(this.suite, datum.configuration);
            });
            this.select(this.selected);
        });
    }
    fetchLinks(run) {
        const request = requestLinks(this.suite, run);
        if (!request)
            return;
        const query = parametersForInstance(this.suite, run);
        request.then(() => {
            const selectedRun = this.selectedRun();
            if (selectedRun && parametersForInstance(this.suite, selectedRun) === query)
                this.content.setState(contentForData(this.suite, selectedRun, this.willFilterExpected, this.test));
        });
    }
    fetchLog(run) {
        if (!this.test || !run.start_time || !run.has_log)
            return;
        const key = logKey(this.suite, this.test, run);
        if (logForRun.has(key))
            return;
        logForRun.set(key, null);
        fetch(`api/logs/${escapeEndpoint(this.suite)}/${escapeEndpoint(this.test)}?${parametersForLog(run)}`)
            .then(response => response.json())
            .then(logsByConfiguration => logInAnswer(logsByConfiguration, run))
            .then(log => logForRun.set(key, log), () => logForRun.delete(key))
            .then(() => {
                const selectedRun = this.selectedRun();
                if (selectedRun && logKey(this.suite, this.test, selectedRun) === key)
                    this.content.setState(contentForData(this.suite, selectedRun, this.willFilterExpected, this.test));
            });
    }
    collapse() {
        if (!this.isRendered())
            return;
        this.setDisplayed(false);

        this.agregate = null;
        this.data = [];
        this.select(0);
    }
    selectedRun() {
        return this.data[this.agregate && this.data.length > 1 ? this.selected - 1 : this.selected];
    }
    select(index) {
        if (!this.ref)
            return;

        let candidates = this.data.length;
        if (this.agregate && this.data.length > 1)
            candidates += 1;
        if (!candidates) {
            this.setDisplayed(false);
            return;
        }

        // Force selection in bounds
        if (index < 0)
            index = 0;
        if (index >= candidates)
            index = candidates - 1;
        this.selected = index;

        // Display next/previous buttons
        if (index)
            this.previous.element.style.display = null;
        else
            this.previous.element.style.display = 'none';
        if (index === candidates - 1)
            this.next.element.style.display = 'none';
        else
            this.next.element.style.display = null;

        if (this.agregate && this.data.length > 1 && !this.selected) {
            document.documentElement.style.removeProperty('--drawerHeight');
            this.content.setState(contentForAgregateData(this.suite, this.agregate, this.data, this.willFilterExpected));
        } else {
            const selectedRun = this.selectedRun();
            if (this.test && selectedRun.has_log)
                document.documentElement.style.setProperty('--drawerHeight', 'var(--drawerHeightWithLog)');
            else
                document.documentElement.style.removeProperty('--drawerHeight');
            this.fetchLinks(selectedRun);
            this.fetchLog(selectedRun);
            this.content.setState(contentForData(this.suite, selectedRun, this.willFilterExpected, this.test));
        }
    }
}

const InvestigateDrawer = new _InvestigateDrawer();

export {InvestigateDrawer, requestLinks, testRunLink};
