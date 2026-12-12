"""Report a program's output and exit status for FileCheck."""

import argparse
import codecs
import subprocess

def unescape(text):
    return codecs.escape_decode(text.encode("ascii"))[0]

parser = argparse.ArgumentParser()
parser.add_argument("executable")
parser.add_argument("--stdin", type=unescape, default=b"")
args = parser.parse_args()

result = subprocess.run(
    [args.executable], input=args.stdin, stdout=subprocess.PIPE, timeout=10)

stdout = codecs.escape_encode(result.stdout)[0].decode("ascii")
print(f"stdout: {stdout}" if stdout else "stdout:")
print(f"exit: {result.returncode}")
