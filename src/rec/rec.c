/*
 * fs_rec's records into scenes (rec.h; decision 37).
 */
#include "rec.h"

#include <string.h>

#include "run.h"
#include "scenario.h"
#include "scene.h"

int rec_take(struct rec *rc, const struct fs_truth *r)
{
    char err[256];
    if (r->run != rc->run) {
        if (rc->run != 0) {
            fprintf(stderr, "fs_rec: run %d began before every vehicle of run %d had ended\n", r->run, rc->run);
            return -1;
        }
        int no = scene_of(r->cls, (long)r->seed);
        if (no == 0) {
            fprintf(stderr, "fs_rec: run %d is %s %lld, not one of the five scenes\n", r->run, r->cls,
                    (long long)r->seed);
            return -1;
        }
        if (r->nactive != 4) {
            fprintf(stderr, "fs_rec: run %d (%s %lld) has %d vehicles, not the four of a scene\n", r->run, r->cls,
                    (long long)r->seed, r->nactive);
            return -1;
        }
        static struct fs_scenario scn;
        int f = fs_scenario_find(rc->scenarios, r->cls, (long)r->seed, &scn, err, sizeof err);
        if (f != 1) {
            fprintf(stderr, "fs_rec: %s %lld: %s\n", r->cls, (long long)r->seed, f == 0 ? "not in the scenarios" : err);
            return -1;
        }
        if (scene_begin(no, &scn) != 0) return -1;
        rc->run = r->run;
        rc->ndone = 0;
    }
    if (scene_take(r) != 0) {
        fprintf(stderr, "fs_rec: run %d: the record of %s at tick %d%s is not in its place\n", r->run,
                r->vehicle >= 0 && r->vehicle < 4 ? FS_VEHICLE_NAMES[r->vehicle] : "?", r->tick,
                r->final ? " (final)" : "");
        return -1;
    }
    if (!r->final) return 0;
    if (scene_outcome_from_truth(r->vehicle) != 0 || scene_veh_done(r->vehicle) != 0) return -1;
    if (++rc->ndone < 4) return 0;
    int st = scene_write(rc->out, rc->source, rc->reference, NULL);
    rc->run = 0;
    rc->scenes++;
    if (st != 0) rc->failed++;
    return st == 2 ? -1 : 0;
}

int rec_end(struct rec *rc)
{
    if (rc->run != 0) {
        fprintf(stderr, "fs_rec: the batch ended before every vehicle of run %d had ended\n", rc->run);
        return -1;
    }
    return rc->failed ? -1 : 0;
}
