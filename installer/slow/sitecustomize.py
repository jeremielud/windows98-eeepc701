# SPDX-License-Identifier: GPL-2.0-or-later
"""The time limits of Neo98's direct_setup are for a PC of 2020. On a Celeron M they are WIN98_SLOW times as long, in
setup98.py and in every Python program it starts (this folder is in their PYTHONPATH)."""
import os, subprocess
_factor, _run = int(os.environ.get('WIN98_SLOW', '1')), subprocess.run

def run(command, *rest, **options):
    if _factor > 1:
        if options.get('timeout'): options['timeout'] *= _factor
        if isinstance(command, (list, tuple)) and '--time-limit' in command:
            command = list(command); at = command.index('--time-limit') + 1
            command[at] = str(int(command[at]) * _factor)
    return _run(command, *rest, **options)
subprocess.run = run
