#!/usr/bin/env python3
"""Export the Python reference's constants to C, exactly (PLAN.md 1.4).

Every number the frozen design (feasibility/fs at dce0abc) computes at import time with NumPy or the math
module, and every constant it names, is written as a hexadecimal float, so the C side never recomputes
them (NumPy's sin and cos of the zone tables, radians, sums such as 0.9 + 0.3) and holds the reference's
very bits. The network's weights (feasibility/net.npz) and the reflex's fixed random layer go into a
separate .c file. A SHA-256 over every exported value, in the order written, is part of the output; the
host test H5 recomputes it from the C values.

    export_constants.py [--out-h src/common/fs_const.h] [--out-c src/common/fs_weights.c]

It must run with the environment of the final run (NumPy 2.5.5) and refuses a feasibility/fs that is
not the frozen design (tools/record_inputs.py checks the same).
"""
import argparse
import hashlib
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'feasibility'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))

from record_inputs import check_frozen  # noqa: E402

check_frozen()

from fs import core, drivers, fast, foresight2, reflex, rules, world  # noqa: E402

CFG = drivers.Cfg(L=0.1, LF=0.1)        # the final run's configuration (evaluate.py --cfg L=0.1,LF=0.1)

# (C name, value): scalars are doubles unless they are Python ints
SCALARS = [
    ('FS_G', core.G), ('FS_FRONT', core.FRONT), ('FS_REAR', core.REAR), ('FS_HALF_W', core.HALF_W),
    ('FS_LANE_HALF', core.LANE_HALF), ('FS_ONC_Y', core.ONC_Y), ('FS_ROAD_LEFT', core.ROAD_LEFT),
    ('FS_NO_PARK', core.NO_PARK), ('FS_PED_R', core.PED_R),
    ('FS_ABSENT_PED', core.ABSENT['ped']), ('FS_ABSENT_PDX', core.ABSENT['pdx']),
    ('FS_ABSENT_PY', core.ABSENT['py']), ('FS_ABSENT_PVX', core.ABSENT['pvx']),
    ('FS_ABSENT_PVY', core.ABSENT['pvy']), ('FS_NO_ONC_DX', core.NO_ONC[0]), ('FS_NO_ONC_V', core.NO_ONC[1]),
    # the nominal vehicle (core.NOM), as the AI's models use it
    ('FS_NOM_M', core.NOM.m), ('FS_NOM_IZ', core.NOM.Iz), ('FS_NOM_LF', core.NOM.lf), ('FS_NOM_LR', core.NOM.lr),
    ('FS_NOM_H', core.NOM.h), ('FS_NOM_CF', core.NOM.Cf), ('FS_NOM_CR', core.NOM.Cr),
    ('FS_NOM_TAU_D', core.NOM.tau_d), ('FS_NOM_DDOT_MAX', core.NOM.ddot_max), ('FS_NOM_DMAX', core.NOM.dmax),
    ('FS_NOM_TAU_A', core.NOM.tau_a), ('FS_NOM_AMIN', core.NOM.amin), ('FS_NOM_AMAX', core.NOM.amax),
    ('FS_NOM_BRAKE_FRONT', core.NOM.brake_front), ('FS_NOM_L', core.NOM.L),
    # fast signals and the world
    ('FS_ZN', fast.ZN), ('FS_RMAX', fast.RMAX), ('FS_ZONE_LAT', fast.ZONE_LAT), ('FS_K_US', fast.K_US),
    ('FS_DT', world.DT), ('FS_SENSOR_LAT', world.SENSOR_LAT), ('FS_RANGE', world.RANGE),
    ('FS_TRACK_E0', world.TRACK_E0), ('FS_TRACK_TAU', world.TRACK_TAU),
    # the brake rules (fs/rules.py)
    ('FS_RULE_W_PATH', rules.W_PATH), ('FS_SEG_DR', rules.SEG_DR), ('FS_SEG_DY', rules.SEG_DY),
    ('FS_GATE_X', rules.GATE_X), ('FS_GATE_Y', rules.GATE_Y), ('FS_X_MAX', rules.X_MAX), ('FS_HIST', rules.HIST),
    ('FS_VLAT_MAX', rules.VLAT_MAX), ('FS_VLAT_MIN', rules.VLAT_MIN), ('FS_WIN', rules.WIN),
    ('FS_N_TICKS', rules.N_TICKS),
    # the second design's pieces the reflex reuses (fs/foresight2.py)
    ('FS_DEV_N', foresight2.DEV_N), ('FS_SIG_Y', foresight2.SIG_Y), ('FS_SIG_PSI', foresight2.SIG_PSI),
    ('FS_DEV_RMAX', foresight2.DEV_RMAX), ('FS_OBJ_R', foresight2.OBJ_R),
    # the reflex (fs/reflex.py)
    ('FS_DZ', reflex.DZ), ('FS_NEXT', reflex.NEXT), ('FS_ZE', reflex.ZE), ('FS_CL_DR', reflex.CL_DR),
    ('FS_CL_W', reflex.CL_W), ('FS_HIST_T', reflex.HIST_T), ('FS_AGE_CAP', reflex.AGE_CAP),
    ('FS_STEP', reflex.STEP), ('FS_HORIZON', reflex.HORIZON), ('FS_NH', reflex.NH), ('FS_RIDGE', reflex.RIDGE),
    ('FS_ENV_MARGIN', reflex.ENV_MARGIN), ('FS_ENV_FRAC', reflex.ENV_FRAC), ('FS_MOV_THR', reflex.MOV_THR),
    ('FS_MOV_K', reflex.MOV_K), ('FS_MOV_N', reflex.MOV_N), ('FS_MOV_ONC', reflex.MOV_ONC),
    ('FS_DEV_OFF', reflex.DEV_OFF), ('FS_ENV_BACK', reflex.ENV_BACK), ('FS_OUT_MARGIN', reflex.OUT_MARGIN),
    ('FS_JUMP_X', reflex.JUMP_X), ('FS_JUMP_Y', reflex.JUMP_Y), ('FS_GAP_T', reflex.GAP_T), ('FS_NF', reflex.NF),
    ('FS_KNOWN_GX', reflex.KNOWN_GX), ('FS_KNOWN_GY', reflex.KNOWN_GY), ('FS_X_W_PATH', reflex.W_PATH),
    # the AI's timing (drivers.Cfg with the final run's L and LF)
    ('FS_P', CFG.P), ('FS_L', CFG.L), ('FS_LF', CFG.LF), ('FS_T_VALID', CFG.T_VALID),
    ('FS_WATCHDOG', CFG.WATCHDOG),
]

ARRAYS = [
    ('FS_IN_OFF', core.IN_OFF), ('FS_IN_SCL', core.IN_SCL),
    ('FS_Z_EDGES', fast.Z_EDGES), ('FS_Z_CEN', fast.Z_CEN), ('FS_RAYS', fast.RAYS),
    ('FS_SIN_E', rules.SIN_E), ('FS_COS_E', rules.COS_E), ('FS_COS_C', rules.COS_C), ('FS_SIN_C', rules.SIN_C),
    ('FS_PERT_DY', np.array([q[0] for q in foresight2.PERT])),
    ('FS_PERT_DP', np.array([q[1] for q in foresight2.PERT])),
    ('FS_ZE_CEN', reflex.ZE_CEN), ('FS_RAYS_E', reflex.RAYS_E),
    ('FS_STOP_LINES', np.array(reflex.STOP_LINES)), ('FS_ENV_ABS', reflex.ENV_ABS),
]

# the reflex module recomputes these; they must be the same values as the rules' (checked here)
assert np.array_equal(reflex.COS_C, rules.COS_C) and np.array_equal(reflex.SIN_C, rules.SIN_C)
assert np.array_equal(reflex.SIN_E, rules.SIN_E)
assert list(reflex.ENV_IDX) == [0, 1, 2, 3, 4]
assert list(core.OBS) == ['v', 'vy', 'r', 'ey', 'epsi', 'delta', 'a', 'kappa', 'mu', 'vref', 'ped', 'pdx', 'py',
                          'pvx', 'pvy', 'ypark', 'odx', 'ov']

NET = np.load(os.path.join(ROOT, 'feasibility', 'net.npz'))
WEIGHTS = [('FS_W0', NET['W0']), ('FS_B0', NET['b0']), ('FS_W1', NET['W1']), ('FS_B1', NET['b1']),
           ('FS_W2', NET['W2']), ('FS_B2', NET['b2']), ('FS_A_ELM', reflex.A_ELM), ('FS_B_ELM', reflex.B_ELM)]
assert NET['W0'].shape == (96, 18) and NET['W1'].shape == (96, 96) and NET['W2'].shape == (2, 96)


def hexd(v):
    v = float(v)
    if v == 0.0:
        return '-0.0' if np.signbit(v) else '0.0'
    return v.hex()


def c_array(name, a, static):
    """A C array definition; a 2-D array gets one brace group per row (gcc's -Wmissing-braces)."""
    a = np.asarray(a, float)
    assert a.ndim in (1, 2)
    dims = ''.join(f'[{n}]' for n in a.shape)

    def body(v, indent):
        flat = [hexd(x) for x in v]
        return ['    ' * indent + ', '.join(flat[i:i + 4]) + ',' for i in range(0, len(flat), 4)]

    if a.ndim == 1:
        lines = body(a, 1)
    else:
        lines = []
        for row in a:
            lines += ['    {'] + body(row, 2) + ['    },']
    return f'{"static " if static else ""}const double {name}{dims} = {{\n' + '\n'.join(lines) + '\n};\n'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out-h', default=os.path.join(ROOT, 'src', 'common', 'fs_const.h'))
    ap.add_argument('--out-c', default=os.path.join(ROOT, 'src', 'common', 'fs_weights.c'))
    a = ap.parse_args()
    h = hashlib.sha256()
    head = ('/*\n * Generated by tools/export_constants.py from the frozen design (feasibility/fs at dce0abc)\n'
            f' * with NumPy {np.__version__}. Do not edit: run the tool again. Every value is the reference\'s,\n'
            ' * bit for bit (hexadecimal floats).\n */\n')
    out = [head, '#ifndef FS_CONST_H\n#define FS_CONST_H\n\n']
    for name, v in SCALARS:
        if isinstance(v, (int, np.integer)) and not isinstance(v, bool):
            out.append(f'#define {name} {int(v)}\n')
            h.update(struct.pack('<q', int(v)))
        else:
            out.append(f'static const double {name} = {hexd(v)};\n')
            h.update(struct.pack('<d', float(v)))
    out.append('\n')
    for name, arr in ARRAYS:
        out.append(c_array(name, arr, True))
        h.update(np.ascontiguousarray(arr, '<f8').tobytes())
    out.append('\n/* fs_weights.c: the network (feasibility/net.npz; W has the shape (outputs, inputs)) and the\n'
               '   reflex\'s fixed random layer */\n')
    for name, arr in WEIGHTS:
        dims = ''.join(f'[{n}]' for n in arr.shape)
        out.append(f'extern const double {name}{dims};\n')
        h.update(np.ascontiguousarray(arr, '<f8').tobytes())
    digest = h.hexdigest()
    out.append('\n/* SHA-256 of every value above and in fs_weights.c, in the order written, as little-endian bytes\n'
               '   (integers as 64-bit); the host test H5 recomputes it */\n')
    out.append(f'#define FS_CONST_SHA256 "{digest}"\n\n#endif\n')
    with open(a.out_h, 'w') as f:
        f.writelines(out)
    cw = [head, '#include "fs_const.h"\n\n']
    for name, arr in WEIGHTS:
        cw.append(c_array(name, arr, False))
        cw.append('\n')
    with open(a.out_c, 'w') as f:
        f.writelines(cw)
    print(f'{a.out_h}, {a.out_c}: {len(SCALARS)} scalars, {len(ARRAYS)} tables, {len(WEIGHTS)} weight arrays; '
          f'SHA-256 {digest}')


if __name__ == '__main__':
    main()
