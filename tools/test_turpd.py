#!/usr/bin/env python3
"""Everything the register saves fits its project block and loads back.

    python3 tools/test_turpd.py
"""
import ctypes
import os
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(here, '..', 'src')

out = os.path.join(tempfile.mkdtemp(), 'turpd.so')
subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                       '-shared', '-fPIC', '-I', SRC, '-o', out,
                       os.path.join(here, '..', 'tests', 'harness', 'turpd.c')]
                      + [os.path.join(SRC, 'turing', f) for f in ('turing.c', 'lookahead.c', 'pitch.c', 'shiftreg.c')])
got = ctypes.CDLL(out).turpd_roundtrip()
print('turpd: %s' % ('OK' if not got else 'FAILED check %d' % got))
sys.exit(got)
