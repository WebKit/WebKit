# webkitexpectationspy

A pluggable test expectations management system for WebKit.

## Overview

`webkitexpectationspy` provides a unified system for parsing, querying, and linting test expectation files across WebKit's test infrastructure. It supports:

- **API tests** (TestWebKitAPI, TestIPC, TestWGSL, TestWTF)
- **Layout tests** (LayoutTests) with ImageOnlyFailure, Text, Audio, Leak expectations
- **Custom formats** via plugins

## Features

- **Unified format**: One consistent syntax across all test types
- **Version specifiers**: `Sonoma+`, `Ventura-`, `Monterey-Sonoma`
- **Configuration categories**: Platform, Version, Style, Hardware, Architecture, Flavor
- **Smart linting**: Category ordering, alphabetical ordering, combination collapse detection
- **Auto-fix**: Automatic correction of common issues
- **Plugin architecture**: Extend for custom test formats

## Installation

```bash
pip install webkitexpectationspy
```

Or for development:

```bash
cd Tools/Scripts/libraries/webkitexpectationspy
pip install -e .
```

## Quick Start

```python
from webkitexpectationspy import ExpectationsManager
from webkitexpectationspy.plugins import APITestPlugin

# Create manager with API test plugin
manager = ExpectationsManager(plugin=APITestPlugin())

# Load expectations file
manager.load_file('TestExpectations')

# Query expectations
exp = manager.get_expectation('TestWebKitAPI.WTF.StringTest')
if exp and exp.is_skip():
    print('Test is skipped')

# Get skipped tests for current configuration
skipped = manager.get_skipped_tests(
    all_tests,
    current_config={'mac', 'debug', 'arm64'}
)
```

### Layout Tests Example

```python
from webkitexpectationspy import ExpectationsManager
from webkitexpectationspy.plugins import LayoutTestPlugin

# Create manager with layout test plugin
manager = ExpectationsManager(plugin=LayoutTestPlugin())

# Load expectations file
manager.load_file('LayoutTests/TestExpectations')

# Query expectations - supports directory wildcards
exp = manager.get_expectation('fast/css/border-radius.html')

# Layout test-specific expectations
# ImageOnlyFailure, Text, Audio, Leak
```

## Expectation File Format

```
# Basic format
[bug-ids] [configurations] test-pattern [expectations]

# Examples
TestWebKitAPI.WTF.StringTest [ Pass ]
webkit.org/b/12345 [ mac Sonoma+ ] TestWebKitAPI.WebKit.Bug [ Fail ]
rdar://98765 [ ios simulator ] TestWebKitAPI.iOS.Test [ Skip ]
[ debug arm64 ] TestWebKitAPI.WTF.* [ Slow:120s ]
webkit.org/b/12345 [ mac debug ] TestWebKitAPI.WebKit.Load [ Flaky:Failure:5% Flaky:Timeout:5% ]
```

### Configuration Categories (ordered)

1. **Platform**: mac, ios, linux, win, gtk, wpe
2. **Version**: Sonoma, iOS18, with `+`/`-`/range modifiers
3. **Style**: debug, release, asan, guardmalloc
4. **Hardware**: simulator, device, iphone, ipad
5. **Architecture**: arm64, x86_64, x86, arm64_32, armv7k
6. **Flavor**: wk1, wk2, siteisolation, etc. (freeform unless the suite declares its flavors)

Tokens in the same category match any of them; every category must match. `[ mac gtk Debug Release ]` applies to Debug and Release on both mac and gtk.

### Precedence

When several lines match a test, a later file wins over an earlier one. Within a file, the longest test pattern wins, then the earlier line, as in webkitpy. Lines in one file for the same pattern whose configurations overlap are reported as warnings.

### Version Specifiers

| Syntax | Meaning |
|--------|---------|
| `Sonoma` | Exact version only |
| `Sonoma+` | This version and later |
| `Sonoma-` | This version and earlier |
| `Ventura-Sequoia` | Inclusive range |

Versions are compared using the caller's `version_order` or the suite's `version_name_map`. Without either, lines with a version don't match.

### Flake Budgets

`Flaky:<Result>:<N>%` declares that a test may produce `<Result>` in up to N% of runs. About 10% is the guideline, not a limit: N can be any number above 0 and up to 100.

A line can declare several budgets, one for each result, such as `[ Flaky:Failure:5% Flaky:Timeout:5% ]`. API tests can budget Failure, Crash and Timeout. Layout tests can also budget ImageOnlyFailure, Text, Audio and Leak, and `Flaky:Failure` covers Text, ImagePlusText and Audio unless they have their own budget. Pass, Skip and Missing can't have one.

Budgets are kept apart from a line's expected results, so `is_flaky()` is false for a line with only budgets and `--skip-failing-tests` still runs its test. A runner that honors budgets reads them with `Expectation.flake_budget(result)`.

With `--retry-failures`, as on EWS, run-api-tests retries a budgeted result once, serially, like any other failure, and a pass makes the test flaky. Without a retry, as on post-commit bots or with `--test-parallel-safety`, it counts as expected, and `--report` still uploads the failure and its log to results.webkit.org. A test that failed unexpectedly on every attempt of a run that ran it more than once, or that `--test-parallel-safety` checks, is an unexpected failure despite its budgets.

### Bug Identifiers

- `webkit.org/b/12345` - WebKit bug tracker
- `rdar://12345` - Apple Radar
- `Bug(identifier)` - Other trackers

## Linting

```python
# Lint expectations
warnings = manager.lint(all_tests=test_list)
for w in warnings:
    print(w)
```

The linter checks for:
- Configuration token ordering
- Alphabetical ordering within categories
- Collapsible duplicate entries
- Universal skip detection
- Flake budgets on a line with no `webkit.org/b/` or `rdar://` bug, with the same plain result, or with Skip
- Stale expectations

## Editing

```python
from webkitexpectationspy import remove_expectations, set_expectation_results
from webkitexpectationspy.suites import LayoutTestSuite

# Delete entries; a comment header left with no entries goes too
content = remove_expectations(content, [expectation])

# Replace an entry's results, keeping its bugs, configurations, modifiers and comment
content = set_expectation_results(content, expectation, ['Pass'], suite=LayoutTestSuite())
```

Both edit only the lines they target, and raise `ValueError` if an expectation's line no longer holds its test.

## Creating Plugins

```python
from webkitexpectationspy.plugins import FormatPlugin

class MyTestPlugin(FormatPlugin):
    @property
    def name(self):
        return 'my-tests'

    @property
    def expectation_map(self):
        return {
            'pass': 0,
            'fail': 1,
            'skip': 4,
            # Add custom expectations
        }

    @property
    def version_tokens(self):
        return {'v1', 'v2', 'v3'}

    @property
    def version_order(self):
        return ['v1', 'v2', 'v3']
```

## License

Modified BSD License. See LICENSE file.
