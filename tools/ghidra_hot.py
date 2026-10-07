#!/usr/bin/env python3
"""The firmware's functions ranked by how many functions call them (docs/findings/fwlib.md).
Read-only. From the devenv shell (PyGhidra):
    python3 tools/ghidra_hot.py "$GHIDRA_PROJ" dn1 /os144/section_3_MAIN_OS.bin 60
"""
import sys, pyghidra
proj_dir, name, prog = sys.argv[1:4]
n = int(sys.argv[4]) if len(sys.argv) > 4 else 60
pyghidra.start(verbose=False)
with pyghidra.open_project(proj_dir, name) as project:
    df = project.getProjectData().getFile(prog)
    from ghidra.util.task import TaskMonitor
    p = df.getDomainObject(project, False, False, TaskMonitor.DUMMY)
    try:
        fm, rm = p.getFunctionManager(), p.getReferenceManager()
        rows = []
        for f in fm.getFunctions(True):
            callers = set()
            for r in rm.getReferencesTo(f.getEntryPoint()):
                if r.getReferenceType().isCall():
                    g = fm.getFunctionContaining(r.getFromAddress())
                    callers.add(g.getEntryPoint().getOffset() if g else r.getFromAddress().getOffset())
            rows.append((len(callers), f.getEntryPoint().getOffset(), f.getBody().getNumAddresses(), f.getParameterCount()))
        rows.sort(reverse=True)
        for c, a, size, pc in rows[:n]:
            print('0x%08x  %5d callers  %5d bytes  %d params' % (a, c, size, pc))
    finally:
        p.release(project)
