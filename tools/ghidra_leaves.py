#!/usr/bin/env python3
"""Decompile every leaf function (no calls) under MAXB bytes of a Ghidra program into OUT, for
finding the firmware's library routines by shape (docs/findings/fwlib.md). Read-only. Run from
the devenv shell (PyGhidra):
    python3 tools/ghidra_leaves.py "$GHIDRA_PROJ" dn1 /os144/section_3_MAIN_OS.bin out/leaves.c 400
"""
import sys, pyghidra
proj_dir, name, prog, out = sys.argv[1:5]
maxb = int(sys.argv[5]) if len(sys.argv) > 5 else 400
pyghidra.start(verbose=False)
with pyghidra.open_project(proj_dir, name) as project:
    from ghidra.util.task import TaskMonitor
    from ghidra.app.decompiler import DecompInterface
    p = project.getProjectData().getFile(prog).getDomainObject(project, False, False, TaskMonitor.DUMMY)
    try:
        fm, rm = p.getFunctionManager(), p.getReferenceManager()
        dec = DecompInterface(); dec.openProgram(p)
        n = 0
        with open(out, 'w') as f:
            for fn in fm.getFunctions(True):
                size = fn.getBody().getNumAddresses()
                if size > maxb or fn.isThunk() or fn.getCalledFunctions(TaskMonitor.DUMMY).size() > 0:
                    continue
                callers = sum(1 for r in rm.getReferencesTo(fn.getEntryPoint()) if r.getReferenceType().isCall())
                res = dec.decompileFunction(fn, 30, TaskMonitor.DUMMY)
                if not res.decompileCompleted():
                    continue
                f.write('#### 0x%08x size=%d callers=%d\n%s\n' % (fn.getEntryPoint().getOffset(), size, callers,
                        res.getDecompiledFunction().getC()))
                n += 1
        print(n, 'leaf functions')
    finally:
        p.release(project)
