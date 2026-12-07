/*
 * fs_drop_root(): give up root and keep only the abilities listed (privilege.h says what and why). Copied from
 * Trimaran's src/common/privilege.c (tmr_drop_root(), take_type(); bcfe765, MIT), with the list of abilities
 * and the policy's type given by the caller. QNX only.
 */
#include "privilege.h"

#include <errno.h>
#include <grp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/procmgr.h>
#include <secpol/secpol.h>

#include "shm.h"

#define FS_STR_(x) #x
#define FS_STR(x) FS_STR_(x)

/* fs_sim and the loops keep PRIORITY for the one priority each sets after giving up root (shm.h: fs_sim's 55 in
   real-time mode, the loops' 60); every other priority of this project is at most FS_PRIO_UNPRIV_MAX, the top of
   the range our image asks for a process without PRIORITY (scripts/image.sh); fs_slm is configured to start fs_fault at its 58 */
const struct fs_identity fs_identities[FS_WHO_N] = {
    [FS_WHO_SIM] = {"fs_sim", "sim", FS_UID_SIM, FS_UID_SIM, "fs_sim_t",
                    "pathspace,public_channel,connection,priority:" FS_STR(FS_PRIO_SIM)},
    [FS_WHO_LOOP] = {"fs_loop", "loop", FS_UID_LOOP, FS_UID_LOOP, "fs_loop_t",
                     "pathspace,public_channel,mem_lock,connection,priority:" FS_STR(FS_PRIO_LOOP)},
    [FS_WHO_AI] = {"fs_ai", "ai", FS_UID_AI, FS_UID_AI, "fs_ai_t", "pathspace,public_channel"},
    [FS_WHO_REC] = {"fs_rec", "rec", FS_UID_REC, FS_UID_REC, "fs_rec_t", "none"},
    [FS_WHO_FAULT] = {"fs_fault", "fault", FS_UID_AI, FS_GID_FAULT, "fs_fault_t", "pathspace,public_channel"},
};

/* Every ability of <sys/procmgr.h>, by its name there, with the header's numbers, as Trimaran's (not
   procmgr_ability_lookup()). */
static const struct {
    unsigned id;
    const char *name;
    unsigned flags;            /* <sys/procmgr.h>'s: ABLE_NO_SUBRANGE, for which parse_keep() refuses a subrange */
} names[] = {
#define DEFINE_ABILITY(id, upper, lower, flags) {id, lower, flags},
    DEFINE_ABILITIES
#undef DEFINE_ABILITY
};
#define NNAMES (sizeof names / sizeof names[0])

/* The subranges of a keep list ("priority:55"): the ability's id and the range, lo to hi */
#define FS_MAX_SUBRANGES 8
struct subrange {
    unsigned id;
    uint64_t lo, hi;
};

static int has_type; /* this process has a type of a security policy; set by take_type() */

int fs_policy_typed(void)
{
    return has_type;
}

static int fail(char *why, size_t why_size, int err, const char *fmt, ...)
{
    char what[160];
    va_list ap;
    if (err == 0) err = EPERM;
    va_start(ap, fmt);
    vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    snprintf(why, why_size, "%s: %s", what, strerror(err));
    return err;
}

/* A number of a subrange, in decimal, all of s; 0 or -1 */
static int parse_u64(const char *s, uint64_t *v)
{
    char *end;
    if (*s < '0' || *s > '9') return -1;
    errno = 0;
    unsigned long long x = strtoull(s, &end, 10);
    if (errno != 0 || *end != '\0') return -1;
    *v = (uint64_t)x;
    return 0;
}

/*
 * keep[] from the list of names; FS_TEST_WITHOUT takes one away (with its subranges). An entry is an ability's
 * name, alone (the whole of it) or with one subrange: "priority:55" (asks for the subrange 55 to 55) or "priority:55-60" (55 to
 * 60). An ability may be listed more than once with a subrange, each time with one more, but not both with and
 * without one, and not with one if its flags have ABLE_NO_SUBRANGE. 1 in keep[] for an ability kept whole, 2 for
 * one kept for its subranges alone, which go into sub[] (*nsub of them). 0 or an errno value.
 */
static int parse_keep(const char *list, int *keep, struct subrange *sub, int *nsub, char *why, size_t why_size)
{
    const char *without = getenv("FS_TEST_WITHOUT");
    const char *p = list;
    memset(keep, 0, sizeof(int) * (PROCMGR_AID_MAX + 1));
    *nsub = 0;
    if (p == NULL || strcmp(p, "none") == 0) return 0;
    while (*p) {
        char entry[PROCMGR_ABILITY_NAME_MAX + 48];
        size_t n = strcspn(p, ", ");
        if (n == 0) {
            p++;
            continue;
        }
        if (n >= sizeof entry) return fail(why, why_size, EINVAL, "an ability's entry is too long");
        memcpy(entry, p, n);
        entry[n] = '\0';
        p += n;
        char *range = strchr(entry, ':');
        if (range != NULL) *range++ = '\0';
        size_t i;
        for (i = 0; i < NNAMES; i++)
            if (strcmp(names[i].name, entry) == 0) break;
        if (i == NNAMES) return fail(why, why_size, EINVAL, "no ability is called \"%s\"", entry);
        unsigned id = names[i].id;
        if (without != NULL && strcmp(without, entry) == 0) continue;
        if (range == NULL) {
            if (keep[id] == 2)
                return fail(why, why_size, EINVAL, "%s is listed both whole and with a subrange", entry);
            keep[id] = 1;
            continue;
        }
        uint64_t lo, hi;
        char *dash = strchr(range, '-');
        if (dash != NULL) *dash++ = '\0';
        if (parse_u64(range, &lo) != 0 || (dash != NULL ? parse_u64(dash, &hi) : (hi = lo, 0)) != 0 || lo > hi)
            return fail(why, why_size, EINVAL, "%s's subrange is not \"lo\" or \"lo-hi\" with lo <= hi", entry);
        if (names[i].flags & ABLE_NO_SUBRANGE) return fail(why, why_size, EINVAL, "%s has ABLE_NO_SUBRANGE: no subrange may be given", entry);
        if (keep[id] == 1) return fail(why, why_size, EINVAL, "%s is listed both whole and with a subrange", entry);
        if (*nsub >= FS_MAX_SUBRANGES) return fail(why, why_size, EINVAL, "more than %d subranges", FS_MAX_SUBRANGES);
        keep[id] = 2;
        sub[*nsub].id = id;
        sub[*nsub].lo = lo;
        sub[*nsub].hi = hi;
        (*nsub)++;
    }
    return 0;
}

/*
 * The security policy's type, when a policy is in force (image/fs.secpol; PLAN.md 5.2). A process without a
 * type takes it by the name the policy derives it from (derive_type default fs_ai fs_ai_t), while it is still
 * root. One started with a type keeps it; it must be the type asked for. Either way the process then has a
 * type, and the abilities it keeps are to be those our policy gives that type (image/fs.secpol): below it only denies and locks.
 *
 * With no policy in force nothing is done here, and that is an error unless the caller allows it.
 */
static int take_type(const char *type, unsigned flags, char *why, size_t why_size)
{
    uint32_t policy = 0;
    char derive[64];
    size_t len = strlen(type);

    has_type = 0;
    if (len < 3 || len >= sizeof derive || strcmp(type + len - 2, "_t") != 0)
        return fail(why, why_size, EINVAL, "the policy's type \"%s\" must end in _t", type);
    if (secpol_get_policy_id(&policy) != 0 || policy == SECPOL_POLICY_ID_NO_POLICY) {
        if (flags & FS_DROP_POLICY_OPTIONAL) return 0;
        return fail(why, why_size, ENOTSUP, "no security policy is in force, and %s needs one", type);
    }
    memcpy(derive, type, len - 2);
    derive[len - 2] = '\0';
    if (secpol_type_id() == 0) {
        if (secpol_resolve_name(NULL, derive, 0) == SECPOL_INVALID_TYPE)
            return fail(why, why_size, ESRCH, "the security policy in force does not derive %s from \"%s\"", type,
                        derive);
        if (secpol_transition_type(NULL, derive, 0) != 0)
            return fail(why, why_size, errno, "the security policy's type %s could not be taken", type);
    }
    /* The type is checked by its id: the id the policy in force gives the type's name, against this process's. */
    uint32_t want = secpol_get_type_id(NULL, type);
    uint32_t now = secpol_type_id();
    if (want == SECPOL_INVALID_TYPE)
        return fail(why, why_size, ESRCH, "the security policy in force has no type %s", type);
    if (now != want)
        return fail(why, why_size, EPERM, "the process has the type id %u, not %s (id %u)", (unsigned)now, type,
                    (unsigned)want);
    has_type = 1;
    return 0;
}

int fs_drop_root(const char *type, uid_t uid, gid_t gid, const char *keep_list, unsigned flags, char *why,
                 size_t why_size)
{
    int keep[PROCMGR_AID_MAX + 1];
    struct subrange sub[FS_MAX_SUBRANGES];
    int nsub;
    int root = geteuid() == 0;
    int rc;

    if (uid == 0 || gid == 0) return fail(why, why_size, EINVAL, "the user and the group must not be root (0)");
    if (!root && (getuid() != uid || geteuid() != uid || getgid() != gid || getegid() != gid))
        return fail(why, why_size, EPERM, "started as user %d group %d, not as %d:%d", (int)geteuid(),
                    (int)getegid(), (int)uid, (int)gid);
    rc = parse_keep(keep_list, keep, sub, &nsub, why, why_size);
    if (rc != 0) return rc;
    rc = take_type(type, flags, why, why_size);
    if (rc != 0) return rc;

    /*
     * Each ability in a call of its own, as Trimaran's: nothing depends on what a list does with the abilities
     * it does not name. One that is not kept is denied and locked for root and for every other user, and so is
     * what this process would pass on. One that is kept is allowed if the process is root without a type (with a
     * type, it is left to our policy, image/fs.secpol; not root, to the launcher), locked, and not passed on (none of these processes
     * starts another). One kept for its subranges alone ("priority:55") is allowed for those subranges in the same
     * case: each subrange in a call of its own, whose one entry carries ALLOW and SUBRANGE together (procmgr_ability()'s
     * documented form of a subrange request), before it is locked; it is never allowed without a subrange
     * (with a type, the subranges are left to our policy too: image/fs.secpol). S9 checks the subranges each process
     * holds. Root keeps SETUID and SETGID unlocked
     * for the moment, for the setgid() and setuid() below; they are denied and locked after them.
     */
    for (unsigned id = 0; id <= PROCMGR_AID_MAX; id++) {
        unsigned pass_on = keep[id] ? PROCMGR_AOP_INHERIT_NO : PROCMGR_AOP_INHERIT_YES;
        if (has_type && id == PROCMGR_AID_CHANNEL_CONNECT) {
            /* The policy's, for the channel types this type may connect to (image/fs.secpol), as Trimaran's
               proxy left it */
            continue;
        }
        if (root && (id == PROCMGR_AID_SETUID || id == PROCMGR_AID_SETGID)) {
            rc = procmgr_ability(0, PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_INHERIT_YES | id,
                                 PROCMGR_AID_EOL);
        } else if (!keep[id]) {
            rc = procmgr_ability(0, PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | pass_on | id,
                                 PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | pass_on | id,
                                 PROCMGR_AID_EOL);
        } else if (keep[id] == 1) {
            rc = procmgr_ability(0,
                                 PROCMGR_ADN_NONROOT | (root && !has_type ? PROCMGR_AOP_ALLOW : 0u) | PROCMGR_AOP_LOCK |
                                     pass_on | id,
                                 PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | pass_on | id, PROCMGR_AID_EOL);
        } else {
            rc = EOK;
            if (root && !has_type)
                for (int s = 0; s < nsub && rc == EOK; s++)
                    if (sub[s].id == id)
                        rc = procmgr_ability(0,
                                             PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AOP_SUBRANGE | pass_on |
                                                 id,
                                             sub[s].lo, sub[s].hi, PROCMGR_AID_EOL);
            if (rc == EOK)
                rc = procmgr_ability(0, PROCMGR_ADN_NONROOT | PROCMGR_AOP_LOCK | pass_on | id,
                                     PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | pass_on | id,
                                     PROCMGR_AID_EOL);
        }
        if (rc != EOK) return fail(why, why_size, rc, "procmgr_ability() for ability %u", id);
    }

    if (root) {
        /* meant for good (checked at the end): the real, the effective and the saved ids, and no group but this one */
        if (setgroups(1, &gid) == -1) return fail(why, why_size, errno, "setgroups()");
        if (setgid(gid) == -1) return fail(why, why_size, errno, "setgid()");
        if (setuid(uid) == -1) return fail(why, why_size, errno, "setuid()");
    }
    if (getuid() != uid || geteuid() != uid || getgid() != gid || getegid() != gid)
        return fail(why, why_size, EPERM, "the user or the group is not the one that was asked for");
    {
        gid_t groups[8];
        int n = getgroups(8, groups);
        if (n < 0 || n > 1 || (n == 1 && groups[0] != gid))
            return fail(why, why_size, EPERM, "a group other than %d is left", (int)gid);
    }

    /* Now root's two as well, and whatever is left; those locked above are meant to stay as they are (S9 checks). */
    rc = procmgr_ability(0,
                         PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK |
                             PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_SETUID,
                         PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK |
                             PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_SETGID,
                         PROCMGR_AID_EOL);
    if (rc == EOK)
        rc = procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK |
                                    PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_EOL);
    if (rc != EOK) return fail(why, why_size, rc, "procmgr_ability() for the abilities that are left");
    if (setuid(0) == 0 || seteuid(0) == 0) return fail(why, why_size, EPERM, "root could be taken back");
    if (setgid(0) == 0 || setegid(0) == 0) return fail(why, why_size, EPERM, "root's group could be taken back");
    return 0;
}

int fs_not_root(enum fs_who who)
{
    const struct fs_identity *id = &fs_identities[who];
    char why[256];
    unsigned flags = FS_DROP_POLICY_OPTIONAL;
    /* An image that carries a policy (scripts/image.sh) must have it in force: a failed secpolpush is no
       reason to run without types. */
    if (access("/proc/boot/secpol.bin", F_OK) == 0) flags = 0;
    if (fs_drop_root(id->type, id->uid, id->gid, id->keep, flags, why, sizeof why) != 0) {
        fprintf(stderr, "%s: cannot give up root and the abilities it does not need: %s\n", id->program, why);
        return -1;
    }
    if (!fs_policy_typed())
        fprintf(stderr, "%s: no security policy is in force: running as %d:%d without a type\n", id->program,
                (int)id->uid, (int)id->gid);
    return 0;
}

const struct fs_identity *fs_identity_by_name(const char *who)
{
    for (int i = 0; i < FS_WHO_N; i++)
        if (strcmp(fs_identities[i].who, who) == 0) return &fs_identities[i];
    return NULL;
}
