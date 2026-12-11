#!/usr/bin/env python3

import random
import sys

sys.stdout.write('Content-Type: text/javascript\r\nCache-Control: max-age=3600\r\n\r\n')
sys.stdout.write('var randomNumber = "{}";'.format(random.randrange(1 << 52)))
