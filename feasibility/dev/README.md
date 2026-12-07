# Development diagnostics

Scripts used on development seeds (1 to 999) to find the changes listed in RESULTS.md. They are
kept for the record, not as part of the experiment; run them from `feasibility/`, for example
`OPENBLAS_NUM_THREADS=1 python3 dev/smoke3.py child:3,object:153 foresight,foresight-brake`.

- `resid.py`, `rsum.py`: drive as the AI alone, run foresight's triggers alongside, and count
  triggers before the hazard (false triggers) and after it.
- `prederr2.py`: how far the AI's prediction of its own sensor pose is from reality.
- `diag3.py`, `childdbg.py`: what a zone saw against what the table expected, at each trigger.
- `trace2.py`: commands, speed and the child's position for several vehicles side by side.
- `smoke3.py`: a few scenarios with chosen vehicles, in parallel.
- `cmp5.py`: two runs of foresight on the same development seeds (the tie-break comparison).
