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
