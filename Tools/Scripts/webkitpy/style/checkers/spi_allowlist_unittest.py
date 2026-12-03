
import unittest

from webkitpy.style.checkers.spi_allowlist import SPIAllowlistChecker


class SPIAllowlistCheckerStyleTestCase(unittest.TestCase):

    test_file_content = '''\
[networking."rdar://OOPS!"]
symbols = ["_allowed_symbol"]
classes = ["NSOopsShouldBeAllowed"]

[graphics]
"https://webkit.org/b/OOPS" = { selectors = ["initWithOops:andOOPS:"] }
'''

    expected_errors = {
        (1, 'build/spi-allowlist/bug-url', 5, 'Allowlist bug URL contains "OOPS"'),
        (6, 'build/spi-allowlist/bug-url', 5, 'Allowlist bug URL contains "OOPS"'),
    }

    def test_checker(self):
        errors = set()
        checker = SPIAllowlistChecker('AllowedSPI-test.toml', lambda *args: errors.add(args))

        checker.check(self.test_file_content.splitlines())
        self.assertEqual(self.expected_errors, errors)


class SPIAllowlistLegacyCheckerTestCase(unittest.TestCase):

    test_file_content = '''\
# NEVER add to this list, only remove!

[[legacy]]
classes = [
    "CAFilter",
]

[[not-web-essential]]
request = "rdar://157790803"
classes = ["NSExtension"]

[[legacy]]
symbols = [
    "CGDataProviderSetProperty",
]
'''

    def _check(self, line_numbers):
        errors = set()
        checker = SPIAllowlistChecker('AllowedSPI-legacy.toml', lambda *args: errors.add(args))
        checker.check(self.test_file_content.splitlines(), line_numbers=line_numbers)
        return set(error[0] for error in errors if error[1] == 'build/spi-allowlist/legacy')

    def test_new_legacy_entries(self):
        self.assertEqual({3, 5, 14}, self._check([1, 2, 3, 5, 10, 14]))

    def test_new_categorized_entries(self):
        self.assertEqual(set(), self._check([8, 9, 10]))

    def test_whole_file(self):
        self.assertEqual(set(), self._check(None))
