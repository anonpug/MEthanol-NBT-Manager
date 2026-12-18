# SPDX-License-Identifier: MPL-2.0
"""Fail if the probe gains another entitlement, object, stream or app action."""
from pathlib import Path
import re
d=Path(__file__).resolve().parents[1]
arg=[s for s in (d/'package.args').read_text().splitlines() if s and not s.startswith('#')]
assert arg[:-2]==['--app','meparkprobe','--compat','nbt_6.5_armv7','--bridge','1.7','--bridge-uses',
                 'show,controller,runner,car-data','--bridge-cds','driving.gear,driving.speedActual']
assert arg[-2]=='--text'
prod=(d/'main.cpp').read_text()+(d/'probe.hpp').read_text()
assert set(re.findall(r'"(driving\.[^"]*)"',prod))=={'driving.gear','driving.speedActual'}
for api in ('log_info','log_debug','socket(', 'system(', 'fopen(', 'write(', 'send(', 'me_calculate', 'openat(', 'popen('):
    assert api not in prod,api
assert len(list(d.glob('*.cpp')))==1
assert prod.index('if (check) { if (!rest(true))')<prod.index('if (cds.init())')<prod.index('probe.step(now, cds)')
print("scope: separate app; two exact properties; no control/diagnostic/network/storage permissions passed")
