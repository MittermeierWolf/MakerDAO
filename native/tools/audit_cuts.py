#!/usr/bin/env python3
"""Read-only pose audit over all ``.dlg``/``.cut`` resources in the install.

Reports cut actors with ``pose == -1``, missing ``pose_<N>`` /
``transition_<prev>_<cur>`` cub nodes (and missing pose clips), and named cut
actors that do not bind to an area creature. Writes nothing to the game root.

Example::

    .venv/bin/python native/tools/audit_cuts.py "<install root>" \\
        --json native/build/scratch/cut_audit.json \\
        --tsv native/build/scratch/cut_audit.tsv
"""

from __future__ import annotations

import sys

from dao_port.cut_audit import main

if __name__ == "__main__":
    sys.exit(main())
