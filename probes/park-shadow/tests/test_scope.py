# SPDX-License-Identifier: MPL-2.0
"""Check the unsigned local declaration; nothing here invokes a signer."""
from pathlib import Path
import re
d = Path(__file__).resolve().parents[1]
args = [s for s in (d/'package.args').read_text().splitlines() if s and not s.startswith('#')]
assert args[:-2] == ['--app','meparkshadow','--compat','nbt_6.5_armv7','--bridge','1.7','--bridge-uses',
                    'show,controller,runner,car-data','--bridge-cds','driving.gear']
assert args[-2] == '--text'
main=(d/'main.cpp').read_text()
code=main+(d/'shadow.hpp').read_text()
assert set(re.findall(r'"(driving\.[^"]*)"',code)) == {'driving.gear'}
assert 'Editing disabled' in main
assert main.index('if (check) { if (!rest(true))') < main.index('if (cds.init())') < main.index('shadow.step(now,cds)')
for bit in ('log_info','log_debug','socket(','system(','fopen(','write(','send(','me_calculate','openat(','popen('):
    assert bit not in code,bit
print('scope: separate ID, one gear subscription, no planner/edit action or other permission')
