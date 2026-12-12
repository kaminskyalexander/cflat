import os

import lit.formats

if not hasattr(config, "cflat"):
    lit_config.fatal("Run lit against the build tree, e.g. lit -v build/test")

config.name = "cflat"
config.test_format = lit.formats.ShTest()
config.test_source_root = os.path.dirname(__file__)
config.suffixes = [".cf", ".test"]
config.excludes = ["inputs"]

config.substitutions.extend([
    ("%llc", f'"{config.llc}"'),
    ("FileCheck", f'"{config.filecheck}"'),
    ("%cflat", f'"{config.cflat}"'),
])
