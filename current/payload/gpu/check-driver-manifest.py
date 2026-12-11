#!/usr/bin/env python3
"""Prevent a new board module being shipped without a truthful capability record."""
import ast
import json
from pathlib import Path
import re

p = Path(__file__).resolve().parents[1]
manifest = json.loads((p / 'gpu/drivers.json').read_text())
assert manifest['schema'] == 1
rows = manifest['drivers']
records = {row['module']: row for row in rows}
assert len(records) == len(rows), 'duplicate module records'
states = {'partial', 'probe_only', 'diagnostic_only', 'implemented', 'conditional'}
for name, row in records.items():
    assert row['state'] in states, name
    assert row['scope'] and row['missing'] and row['check'], name
    if 'source' in row:
        path = Path(row['source'])
        assert not path.is_absolute() and '..' not in path.parts, name
        assert (p / path).is_file(), name
    else:
        assert row['origin'], name

compiled = set(re.findall(r'^obj-m\s*\+=\s*([\w-]+)\.o\s*$',
                         (p / 'module/Makefile').read_text(), re.M))
assert compiled and compiled <= records.keys(), sorted(compiled - records.keys())
# Parse literal inventory arrays without importing/executing the builder.
plan = ast.parse((p / 'prepare.py').read_text())
packaged = set()
for node in plan.body:
    if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id in ('names', 'extra') for t in node.targets):
        packaged.update(ast.literal_eval(node.value))
assert packaged and packaged <= records.keys(), sorted(packaged - records.keys())
assert records['pd10-mt6620-hif']['state'] == 'diagnostic_only'
assert records['pd10-camera-id']['state'] == 'probe_only'
assert records['pd10-audio-diag']['state'] == 'diagnostic_only'
assert not {'pvrsrvkm', 'pd10-sgx-v29', 'pd10-m4u-v29'} & compiled
print(f'PASS: {len(compiled)} current Kbuild modules and {len(packaged)} base/extra runtime modules have explicit capability records')
