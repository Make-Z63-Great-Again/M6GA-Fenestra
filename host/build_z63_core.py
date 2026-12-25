"""Thin CLI compatibility wrapper forwarding Nikon Z6III builds to ``build_port_core.py``."""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from build_port_core import (
    BASE,
    CODE,
    LIMIT,
    ROOT,
    build_standard_core,
    standard_core_hooks,
)
from profile_registry import targets_for_legacy_builder

_TARGETS = targets_for_legacy_builder(Path(__file__).name, ROOT)
HOOKS = standard_core_hooks(_TARGETS[0])


def build(firmware, output, *, card_port_inputs=False, overwrite=False, timeout=60,
          application_identity=None, extra_defines=()):
    return build_standard_core(
        firmware, output, target=_TARGETS[0], allowed_targets=_TARGETS,
        card_port_inputs=card_port_inputs, overwrite=overwrite, timeout=timeout,
        application_identity=application_identity, extra_defines=extra_defines,
    )


def main(argv: list[str] | None = None) -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--firmware', required=True)
    p.add_argument('--output-dir', required=True)
    p.add_argument('--card-port-inputs', action='store_true', help='compile native inputs for a card Port')
    p.add_argument('--overwrite', action='store_true', help='replace an existing --output-dir')
    p.add_argument('--timeout', type=int, default=60, help='per-invocation compiler/linker timeout in seconds (default: 60)')
    p.add_argument('--application-identity', default=None, help='override 64-hex application identity stamped into headers')
    p.add_argument('--port-define', action='append', default=[], help='extra preprocessor define (NAME or NAME=VAL) for card-port inputs')
    a = p.parse_args(argv)
    if a.timeout < 1:
        p.error('--timeout must be a positive integer')
    r = build(a.firmware, a.output_dir, card_port_inputs=a.card_port_inputs, overwrite=a.overwrite,
              timeout=a.timeout, application_identity=a.application_identity,
              extra_defines=tuple(a.port_define))
    if not a.card_port_inputs:
        print(json.dumps({k: r[k] for k in ('target', 'code_bytes', 'candidate_sha256', 'boot_prefix_unchanged', 'flashable')}))


if __name__ == '__main__':
    main()
