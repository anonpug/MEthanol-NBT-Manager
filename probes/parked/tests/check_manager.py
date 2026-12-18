# SPDX-License-Identifier: MPL-2.0
"""Verify the declaration offline with the user's own Manager v0.42.0 checkout."""
from pathlib import Path
import sys
repo=Path(sys.argv[1]).resolve()
if (repo/'sdk.ref').read_text().strip()!='b22a11d80fc6f38dd98489c7e6d9f0a29490578e':
    raise SystemExit('Unexpected Manager SDK reference; use the verified v0.42.0 checkout.')
sys.path.insert(0,str(repo/'tools'))
import bridge
p=Path(__file__).resolve().parents[1]/'package.args'
a=[s for s in p.read_text().splitlines() if s and not s.startswith('#')]
d=dict(zip(a[::2],a[1::2]))
assert d['--app']=='meparkprobe'
decl=bridge.requirement(d['--bridge'],d['--bridge-uses'],'',cds=d['--bridge-cds'])
assert decl=='bridge=1.7\nbridge-uses=show,controller,runner,car-data\nbridge-optional=\nbridge-cds=driving.gear,driving.speedActual\n'
print('Manager declaration accepted; no signer, key or car involved.')
