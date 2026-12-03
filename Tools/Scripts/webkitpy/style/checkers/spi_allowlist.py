
import re

re_table = re.compile(r'^\s*\[\s*(\w+|"[^"]+")(?:\.(\w+|"[^"]+"))*\s*\]\s*$')
re_array_table = re.compile(r'^\s*\[\[\s*([\w-]+|"[^"]+")\s*\]\]\s*$')
re_inline_table = re.compile(r'(\w+|"[^"]+")\s*=\s*{')
re_url = re.compile(r'(http|https|radar|rdar)://.+')


class SPIAllowlistChecker(object):

    """Processes AllowedSPI*.toml files to enforce SPI allowlisting
    conventions."""

    categories = set([
        'build/spi-allowlist/bug-url',
        'build/spi-allowlist/legacy',
    ])

    def __init__(self, file_path, handle_style_error):
        self.file_path = file_path
        self.handle_style_error = handle_style_error

    def check(self, lines, line_numbers=None):
        self._check_oops_in_bug_url(lines)
        if line_numbers is not None:
            self._check_new_legacy_entries(lines, set(line_numbers))

    def _check_oops_in_bug_url(self, lines):
        for line_number, line in enumerate(lines):
            match = re_table.match(line) or re_inline_table.search(line)
            if not match:
                continue
            for key in match.groups(''):
                key = key.strip('"')
                if re_url.match(key) and 'oops' in key.lower():
                    self.handle_style_error(line_number + 1,
                                            'build/spi-allowlist/bug-url', 5,
                                            'Allowlist bug URL contains "OOPS"')

    def _check_new_legacy_entries(self, lines, line_numbers):
        in_legacy_table = False
        for line_number, line in enumerate(lines, start=1):
            match = re_array_table.match(line)
            if match:
                in_legacy_table = match.group(1).strip('"') == 'legacy'
            elif re_table.match(line):
                in_legacy_table = False
            if not in_legacy_table or line_number not in line_numbers:
                continue
            stripped = line.strip()
            if not stripped or stripped.startswith('#'):
                continue
            self.handle_style_error(line_number,
                                    'build/spi-allowlist/legacy', 5,
                                    'Do not add new [[legacy]] SPI entries. Categorize new SPI use instead. '
                                    'See https://github.com/WebKit/WebKit/wiki/Using-SPI-on-Apple-platforms')
