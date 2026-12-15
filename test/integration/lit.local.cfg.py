import os
import sys

if not config.integration:
    config.unsupported = True

runner = os.path.join(config.test_source_root, "integration", "run.py")
config.substitutions.extend([
    ("%ld", f'"{config.ld}" -no-pie -I "{config.loader}" "{config.crt1}"'),
    ("%libcflat", f'"{config.runtime}"'),
    ("%run", f'"{sys.executable}" "{runner}"'),
])

backend = lit_config.params.get("backend", "ir")
if backend == "mir":
    options = "--emit-mir"
    config.substitutions[0:0] = [
        ("%cflat", f'"{config.cflat}" {options}'),
        ("%llc", f'"{config.llc}" -x mir -start-after=finalize-isel '
                 '-verify-machineinstrs'),
    ]
elif backend != "ir":
    lit_config.fatal(f"unknown integration backend: {backend}")
