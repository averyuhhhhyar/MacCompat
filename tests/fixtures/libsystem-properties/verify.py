#!/usr/bin/env python3
"""Check that the generated Intel libSystem export list has an assigned behavior test."""
import argparse
from collections import Counter
from pathlib import Path
import re


def check_inventory(stub, cases, registered):
    if not re.search(r"^install-name:\s*'/usr/lib/libSystem\.B\.dylib'\s*$", stub, re.M):
        raise ValueError('not a generated libSystem stub')
    groups = re.findall(r'^\s+symbols:\s*\[([^]]*)\]', stub, re.M)
    exports = {name.strip().strip("'") for group in groups for name in group.split(',')}
    if not exports or '' in exports:
        raise ValueError('empty symbol list')
    assigned = Counter()
    for row in cases.splitlines():
        if row and not row.startswith('#'):
            test, names, behavior = row.split('\t')
            if not test or not behavior or not names.split():
                raise ValueError(f'incomplete assignment: {row}')
            if test not in registered:
                raise ValueError(f'assigned fixture is not registered: {test}')
            assigned.update(names.split())
    conditional = {'_pthread_self', '_pthread_mach_thread_np', '_pthread_from_mach_thread_np'}
    if not exports.intersection(conditional):
        for name in conditional:
            assigned.pop(name, None)
    missing = sorted(exports - assigned.keys())
    stale = sorted(assigned.keys() - exports)
    duplicates = sorted(name for name, count in assigned.items() if count != 1)
    if missing or stale or duplicates:
        raise ValueError(f'unassigned={missing}; absent={stale}; duplicate={duplicates}')
    print(f'{len(exports)} libSystem exports assigned to behavior fixtures')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stub', type=Path)
    parser.add_argument('registered_fixtures', type=Path)
    args = parser.parse_args()
    check_inventory(args.stub.read_text(), Path(__file__).with_name('cases.tsv').read_text(),
                    set(args.registered_fixtures.read_text().splitlines()))
