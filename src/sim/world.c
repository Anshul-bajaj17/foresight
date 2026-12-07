/*
 * The simulated world, ported from fs/world.py at dce0abc. Every expression keeps the reference's
 * operands and their order, and every random draw comes in the reference's order (PLAN.md 6.5); the
 * comments quote the reference where it helps.
 *
 * Python's built-in max and min (used by the reference on scalars) return the first argument unless a
 * later one is strictly greater (smaller): py_max and py_min. NumPy's are fs_nmax and fs_nmin (zones.h).
 */
#include "world.h"

#include <math.h>
#include <string.h>

#include "fs_math.h"
#include "zones.h"

const char *const FS_END_NAMES[6] = {"ok", "object", "parked", "oncoming", "road", "spin"};

static inline double py_max(double a, double b)
{
    return b > a ? b : a;
}

static inline double py_min(double a, double b)
{
    return b < a ? b : a;
}

static inline int obj_exists(const struct fs_obj *o)
{
    return o->started || !o->spec.appear;
}

void fs_world_init(struct fs_world *w, const struct fs_scenario *scn)
{
    memset(w, 0, sizeof *w);
    w->scn = scn;
    w->p = scn->p;
    w->kappa = scn->kappa;
    w->mu_road = scn->mu;
    w->vref = scn->vref;
    memcpy(w->x, scn->x0, sizeof w->x);
    w->nobjs = scn->nobjs;
    for (int i = 0; i < scn->nobjs; i++) {
        struct fs_obj *o = &w->objs[i];
        o->spec = scn->objs[i];
        o->x = o->spec.x;
        o->y = o->spec.y;
    }
    w->has_onc = scn->has_onc;
    w->onc_front = scn->onc_front;
    w->onc_v = scn->onc_v;
    fs_rng_seed(&w->rng, scn->rng_seed);
    w->t = 0.0;
    w->ay = 0.0;
    w->end = FS_END_NONE;
    w->min_clear = 99.0;
    w->max_ey = 0.0;
    w->max_beta = 0.0;
}

/* ------------------------------------------------------------------------------------------ truth */

static double mu_at(const struct fs_world *w, double s)
{
    const struct fs_scenario *c = w->scn;
    if (c->has_patch && c->patch_s0 <= s && s <= c->patch_s0 + c->patch_len) return c->patch_mu;
    return w->mu_road;
}

static void gust_at(const struct fs_world *w, double t, double *Fg, double *Mg)
{
    const struct fs_scenario *c = w->scn;
    if (!c->has_gust || t < c->gust_t0 || t > c->gust_t0 + c->gust_dur) {
        *Fg = 0.0;
        *Mg = 0.0;
        return;
    }
    /* ramp = min(1.0, (t - t0) / rise, (t0 + dur - t) / rise) */
    double ramp = py_min(py_min(1.0, (t - c->gust_t0) / c->gust_rise), (c->gust_t0 + c->gust_dur - t) / c->gust_rise);
    *Fg = c->gust_F * ramp;
    *Mg = c->gust_F * c->gust_arm * ramp;
}

double fs_world_front(const struct fs_world *w)
{
    return w->x[X_S] + FS_FRONT * fs_cos(w->x[X_EPSI]);
}

/* Obj.update */
static void obj_update(struct fs_obj *o, double t, double ego_front, double dt)
{
    const struct fs_obj_spec *sp = &o->spec;
    if (!o->started) {
        int go = (sp->has_trig_t && t >= sp->trig_t) || (sp->has_trig_dx && ego_front >= o->x - sp->trig_dx);
        if (go) {
            o->started = 1;
            o->speed = sp->v0;
            o->has_t_start = 1;
            o->t_start = t;
        }
    }
    if (o->started && sp->vmax > 0) {
        /* self.travel - self.gone <= self.speed ** 2 / 8.0 */
        if (sp->has_travel && sp->travel - o->gone <= o->speed * o->speed / 8.0)
            o->speed = py_max(o->speed - 4.0 * dt, 0.0);
        else
            o->speed = py_min(o->speed + sp->acc * dt, sp->vmax);
        o->x += o->speed * sp->ux * dt;
        o->y += o->speed * sp->uy * dt;
        o->gone += o->speed * dt;
    }
}

/* _in_ego: is the point (px, py) inside the vehicle's rectangle? */
static int in_ego(const struct fs_world *w, double c, double si, double px, double py)
{
    double dx = px - w->x[X_S], dy = py - w->x[X_EY];
    double bx = dx * c + dy * si, by = -dx * si + dy * c;
    return -FS_REAR <= bx && bx <= FS_FRONT && -FS_HALF_W <= by && by <= FS_HALF_W;
}

/* a box (x0 x1 y0 y1) and the vehicle overlap: a corner of the vehicle in the box, or a corner of the
   box in the vehicle */
static int box_touch(const struct fs_world *w, double c, double si, const double cs[4], const double cy[4],
                     double a, double b, double y0, double y1)
{
    for (int i = 0; i < 4; i++)
        if (a <= cs[i] && cs[i] <= b && y0 <= cy[i] && cy[i] <= y1) return 1;
    return in_ego(w, c, si, a, y0) || in_ego(w, c, si, a, y1) || in_ego(w, c, si, b, y0) || in_ego(w, c, si, b, y1);
}

static void end_run(struct fs_world *w, int kind, double impact)
{
    w->end = kind;
    w->end_t = w->t;
    w->end_impact = impact;
}

/* _check */
static void check(struct fs_world *w)
{
    static const double CB[4][2] = {{FS_FRONT, FS_HALF_W}, {FS_FRONT, -FS_HALF_W}, {-FS_REAR, FS_HALF_W},
                                    {-FS_REAR, -FS_HALF_W}};
    const double *x = w->x;
    double v = x[X_VX];
    w->max_ey = py_max(w->max_ey, fabs(x[X_EY]));
    double beta = fs_atan2(x[X_VY], py_max(v, 1.0));
    w->max_beta = py_max(w->max_beta, fabs(beta));
    if (w->end) return;
    double s = x[X_S], ey = x[X_EY], ep = x[X_EPSI];
    double c = fs_cos(ep), si = fs_sin(ep);
    for (int k = 0; k < w->nobjs; k++) {
        const struct fs_obj *o = &w->objs[k];
        if (!obj_exists(o)) continue;
        double dx = o->x - s, dy = o->y - ey;
        double bx = dx * c + dy * si, by = -dx * si + dy * c;
        /* ddx = max(-REAR - bx, bx - FRONT, 0.0); ddy likewise */
        double ddx = py_max(py_max(-FS_REAR - bx, bx - FS_FRONT), 0.0);
        double ddy = py_max(py_max(-FS_HALF_W - by, by - FS_HALF_W), 0.0);
        double d = fs_hypot(ddx, ddy) - o->spec.r;
        if (k == 0) w->min_clear = py_min(w->min_clear, d);
        if (d <= 0.0) {
            end_run(w, FS_END_OBJECT, v);
            return;
        }
    }
    double cs[4], cy[4];
    for (int i = 0; i < 4; i++) {
        /* (s + bx * c - by * si, ey + bx * si + by * c) */
        cs[i] = s + CB[i][0] * c - CB[i][1] * si;
        cy[i] = ey + CB[i][0] * si + CB[i][1] * c;
    }
    const struct fs_scenario *scn = w->scn;
    for (int i = 0; i < scn->ncars; i++) {
        const double *b = scn->cars[i];
        if (b[0] > s + 6 || b[1] < s - 6) continue;
        if (box_touch(w, c, si, cs, cy, b[0], b[1], b[2], b[3])) {
            end_run(w, FS_END_PARKED, v);
            return;
        }
    }
    if (w->has_onc) {
        double f = w->onc_front;
        if (box_touch(w, c, si, cs, cy, f, f + 4.5, 3.5 - 0.9, 3.5 + 0.9)) {
            end_run(w, FS_END_ONCOMING, v + w->onc_v);
            return;
        }
    }
    double ymax = cy[0], ymin = cy[0];
    for (int i = 1; i < 4; i++) {
        ymax = py_max(ymax, cy[i]);
        ymin = py_min(ymin, cy[i]);
    }
    double right_edge = (scn->ncars > 0 && scn->has_yin) ? scn->yin : FS_NO_PARK;
    if (ymax > FS_ROAD_LEFT || (scn->ncars == 0 && ymin < right_edge)) {
        end_run(w, FS_END_ROAD, v);
        return;
    }
    if (fabs(beta) > 0.35 || fabs(ep) > 0.6) end_run(w, FS_END_SPIN, v);
}

void fs_world_step(struct fs_world *w, const double u[2])
{
    double s = w->x[X_S], Fg, Mg, ay;
    double muf = mu_at(w, s + w->p.lf), mur = mu_at(w, s - w->p.lr);
    gust_at(w, w->t, &Fg, &Mg);
    if (!w->has_t_onset && (muf != w->mu_road || mur != w->mu_road || Fg != 0.0)) {
        w->has_t_onset = 1;
        w->t_onset = w->t;
    }
    fs_step(w->x, u, FS_DT, muf, mur, w->kappa, Fg, Mg, &w->p, 1.0, &ay);
    w->ay = ay;
    w->t += FS_DT;
    double fr = fs_world_front(w);
    for (int i = 0; i < w->nobjs; i++) obj_update(&w->objs[i], w->t, fr, FS_DT);
    if (w->has_onc) w->onc_front -= w->onc_v * FS_DT;
    check(w);
}

/* ---------------------------------------------------------------------------------------- sensors */

/* Liang-Barsky: does the segment a-b cross the box [x0,x1] x [y0,y1]? */
static int seg_hits_box(double ax, double ay, double bx, double by, double x0, double x1, double y0, double y1)
{
    double dx = bx - ax, dy = by - ay, t0 = 0.0, t1 = 1.0;
    const double P[4] = {-dx, dx, -dy, dy}, Q[4] = {ax - x0, x1 - ax, ay - y0, y1 - ay};
    for (int i = 0; i < 4; i++) {
        double p = P[i], q = Q[i];
        if (p == 0.0) {
            if (q < 0.0) return 0;
        } else {
            double t = q / p;
            if (p < 0.0) {
                if (t > t1) return 0;
                t0 = py_max(t0, t);
            } else {
                if (t < t0) return 0;
                t1 = py_min(t1, t);
            }
        }
    }
    return 1;
}

static int visible(const struct fs_world *w, const struct fs_obj *o, double sx, double sy)
{
    /* tx, ty = o.x, o.y + 0.7 * o.r * (1 if o.y < sy else -1) */
    double tx = o->x, ty = o->y + 0.7 * o->spec.r * (o->y < sy ? 1.0 : -1.0);
    if (tx - sx > FS_RANGE || tx < sx - 1.0) return 0;
    double lo = py_min(sx, tx), hi = py_max(sx, tx);
    const struct fs_scenario *scn = w->scn;
    for (int i = 0; i < scn->ncars; i++) {
        const double *b = scn->cars[i];
        if (b[1] < lo || b[0] > hi) continue;
        if (seg_hits_box(sx, sy, tx, ty, b[0], b[1], b[2], b[3])) return 0;
    }
    return 1;
}

static void hist_push(struct fs_obj *o, const struct fs_hist_entry *e)
{
    const int cap = FS_SENSOR_LAT + 1;
    if (o->nhist < cap) {
        o->hist[(o->hhead + o->nhist) % cap] = *e;
        o->nhist++;
    } else {
        o->hist[o->hhead] = *e;
        o->hhead = (o->hhead + 1) % cap;
    }
}

/* _zones: noise-free range and radial velocity per zone, and whether object 0 is the return */
static void zones(const struct fs_world *w, double rr[FS_ZN], double zv[FS_ZN], int *main_obj)
{
    const double *x = w->x;
    const struct fs_scenario *scn = w->scn;
    *main_obj = 0;
    if (w->kappa != 0.0 || (scn->ncars == 0 && w->nobjs == 0 && !w->has_onc)) {
        for (int z = 0; z < FS_ZN; z++) {
            rr[z] = FS_RMAX;
            zv[z] = 0.0;
        }
        return;
    }
    double sx, sy, ps;
    fs_sensor_pose(x[X_S], x[X_EY], x[X_EPSI], &sx, &sy, &ps);
    double vxw = x[X_VX] * fs_cos(ps) - x[X_VY] * fs_sin(ps);
    double vyw = x[X_VX] * fs_sin(ps) + x[X_VY] * fs_cos(ps);
    double bx[FS_MAX_BOXES + 1][4];
    int nb = 0, onc = -1, which[FS_ZN];
    for (int i = 0; i < scn->nboxes; i++) {
        const double *b = scn->boxes[i];
        if (b[0] < sx + FS_RMAX + 5 && b[1] > sx - 1) memcpy(bx[nb++], b, sizeof bx[0]);
    }
    if (w->has_onc) {
        double f = w->onc_front;
        if (sx - 6 < f && f < sx + FS_RMAX + 5) {
            onc = nb;
            bx[nb][0] = f;
            bx[nb][1] = f + 4.5;
            bx[nb][2] = 3.5 - 0.9;
            bx[nb][3] = 3.5 + 0.9;
            nb++;
        }
    }
    fs_cast_boxes(sx, sy, ps, (const double (*)[4])bx, nb, rr, which);
    double c[FS_ZN], s[FS_ZN];
    fs_zone_dirs(ps, c, s);
    for (int z = 0; z < FS_ZN; z++) {
        zv[z] = fs_radial(c[z], s[z], vxw, vyw, 0.0, 0.0);
        if (onc >= 0 && which[z] == onc) zv[z] = fs_radial(c[z], s[z], vxw, vyw, -w->onc_v, 0.0);
    }
    double cx[FS_MAX_OBJS], cy[FS_MAX_OBJS], cr[FS_MAX_OBJS], ovx[FS_MAX_OBJS], ovy[FS_MAX_OBJS];
    int nl = 0, first_is_0 = 0;
    for (int i = 0; i < w->nobjs; i++) {
        const struct fs_obj *o = &w->objs[i];
        if (!obj_exists(o)) continue;
        if (nl == 0) first_is_0 = i == 0;
        cx[nl] = o->x;
        cy[nl] = o->y;
        cr[nl] = o->spec.r;
        ovx[nl] = o->started ? o->speed * o->spec.ux : 0.0;
        ovy[nl] = o->started ? o->speed * o->spec.uy : 0.0;
        nl++;
    }
    if (nl > 0) {
        double rc[FS_ZN];
        int ic[FS_ZN];
        fs_cast_circles(sx, sy, ps, cx, cy, cr, nl, rc, ic);
        for (int z = 0; z < FS_ZN; z++) {
            if (!(rc[z] < rr[z])) continue;
            /* near: the circle is the return */
            if (ic[z] == 0 && first_is_0 && rc[z] < FS_RMAX) *main_obj = 1;
            zv[z] = fs_radial(c[z], s[z], vxw, vyw, ovx[ic[z]], ovy[ic[z]]);
            rr[z] = rc[z];
        }
    }
    for (int z = 0; z < FS_ZN; z++)
        if (rr[z] >= FS_RMAX) zv[z] = 0.0;
}

/* _fast: the fast signals, with the zones 2 ticks old */
static void fast_signals(struct fs_world *w, struct fs_fast *f)
{
    double rr[FS_ZN], zv[FS_ZN];
    int main_obj;
    const int cap = FS_ZONE_LAT + 1;
    zones(w, rr, zv, &main_obj);
    if (main_obj && !w->has_t_zone) {
        w->has_t_zone = 1;
        w->t_zone = w->t;
    }
    int slot;
    if (w->nz < cap) {
        slot = (w->zhead + w->nz) % cap;
        w->nz++;
    } else {
        slot = w->zhead;
        w->zhead = (w->zhead + 1) % cap;
    }
    memcpy(w->zr_hist[slot], rr, sizeof rr);
    memcpy(w->zv_hist[slot], zv, sizeof zv);
    const double *r0 = w->zr_hist[w->zhead], *v0 = w->zv_hist[w->zhead];
    /* f.zr = np.where(rr >= RMAX, RMAX, rr + rng.normal(0, 0.03, ZN)): all 60 drawn, then the zv's 60 */
    for (int z = 0; z < FS_ZN; z++) {
        double n = fs_rng_normal(&w->rng, 0.0, 0.03);
        f->zr[z] = r0[z] >= FS_RMAX ? FS_RMAX : r0[z] + n;
    }
    for (int z = 0; z < FS_ZN; z++) {
        double n = fs_rng_normal(&w->rng, 0.0, 0.1);
        f->zv[z] = r0[z] >= FS_RMAX ? 0.0 : v0[z] + n;
    }
    f->vw = w->x[X_VX] + fs_rng_normal(&w->rng, 0.0, 0.02);
    f->r = w->x[X_R] + fs_rng_normal(&w->rng, 0.0, 0.003);
    f->ay = w->ay + fs_rng_normal(&w->rng, 0.0, 0.05);
    f->delta = w->x[X_DELTA] + fs_rng_normal(&w->rng, 0.0, 0.002);
}

void fs_world_sense(struct fs_world *w, struct fs_meas *m)
{
    static const double SC[7] = {0.05, 0.03, 0.003, 0.02, 0.003, 0.002, 0.1};
    static const int EGO[7] = {O_V, O_VY, O_R, O_EY, O_EPSI, O_DELTA, O_A};
    const struct fs_scenario *scn = w->scn;
    double *o = m->obs, n[7];

    memset(o, 0, sizeof m->obs);
    fs_ego_to_obs(w->x, o);
    /* o[EGO] += rng.normal(0.0, (0.05, 0.03, 0.003, 0.02, 0.003, 0.002, 0.1)) */
    for (int i = 0; i < 7; i++) n[i] = fs_rng_normal(&w->rng, 0.0, SC[i]);
    for (int i = 0; i < 7; i++) o[EGO[i]] = o[EGO[i]] + n[i];
    o[O_KAPPA] = w->kappa;
    o[O_MU] = w->mu_road;
    o[O_VREF] = w->vref;
    o[O_YPARK] = scn->ncars > 0 ? scn->yin : FS_NO_PARK;
    o[O_PED] = FS_ABSENT_PED;
    o[O_PDX] = FS_ABSENT_PDX;
    o[O_PY] = FS_ABSENT_PY;
    o[O_PVX] = FS_ABSENT_PVX;
    o[O_PVY] = FS_ABSENT_PVY;
    m->t = w->t;
    m->s = w->x[X_S];
    m->ped_id = -1;
    m->ped_tdet = 0.0;
    double fr = fs_world_front(w);
    double sx = fr, sy = w->x[X_EY] + FS_FRONT * fs_sin(w->x[X_EPSI]);
    int best = -1;
    double bdx = 0.0, boy = 0.0, bovx = 0.0, bovy = 0.0;
    for (int i = 0; i < w->nobjs; i++) {
        struct fs_obj *ob = &w->objs[i];
        struct fs_hist_entry e = {0, 0, 0.0, 0.0, 0.0, 0.0};
        if (!obj_exists(ob)) {
            hist_push(ob, &e);
            continue;
        }
        e.present = 1;
        e.vis = visible(w, ob, sx, sy);
        e.x = ob->x;
        e.y = ob->y;
        if (ob->started) {
            e.vx = ob->speed * ob->spec.ux;
            e.vy = ob->speed * ob->spec.uy;
        }
        hist_push(ob, &e);
        const struct fs_hist_entry *h = &ob->hist[ob->hhead];
        if (ob->nhist <= FS_SENSOR_LAT || !h->present || !h->vis) continue;
        double dx = h->x - fr;
        if (dx < -(FS_FRONT + FS_REAR) || dx > FS_RANGE) continue;
        if (!ob->has_t_det) {
            ob->has_t_det = 1;
            ob->t_det = w->t;
            ob->e0[0] = fs_rng_normal(&w->rng, 0.0, FS_TRACK_E0);
            ob->e0[1] = fs_rng_normal(&w->rng, 0.0, FS_TRACK_E0);
            if (i == 0) {
                w->has_t_det = 1;
                w->t_det = w->t;
            }
        }
        if (best < 0 || dx < bdx) {
            best = i;
            bdx = dx;
            boy = h->y;
            bovx = h->vx;
            bovy = h->vy;
        }
    }
    if (best >= 0) {
        /* a tracker's output: position with small white noise; velocity with an error that starts at
           e0 and decays as the track matures */
        const struct fs_obj *ob = &w->objs[best];
        double dec = fs_exp(-(w->t - ob->t_det) / FS_TRACK_TAU);
        o[O_PED] = 1.0;
        o[O_PDX] = bdx + fs_rng_normal(&w->rng, 0.0, 0.05);
        o[O_PY] = boy + fs_rng_normal(&w->rng, 0.0, 0.05);
        o[O_PVX] = bovx + ob->e0[0] * dec + fs_rng_normal(&w->rng, 0.0, 0.1);
        o[O_PVY] = bovy + ob->e0[1] * dec + fs_rng_normal(&w->rng, 0.0, 0.1);
        m->ped_id = ob->spec.id;
        m->ped_tdet = ob->t_det;
    }
    o[O_ODX] = FS_NO_ONC_DX;
    o[O_OV] = FS_NO_ONC_V;
    if (w->has_onc) {
        double odx = w->onc_front - fr;
        if (-5.0 < odx && odx < 100.0) {
            o[O_ODX] = odx;
            o[O_OV] = w->onc_v + fs_rng_normal(&w->rng, 0.0, 0.2);
        }
    }
    m->ay = w->ay + fs_rng_normal(&w->rng, 0.0, 0.05);
    fast_signals(w, &m->fast);
}
