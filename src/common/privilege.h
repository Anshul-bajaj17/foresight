/*
 * Not root (PLAN.md 5.1): every process of this project except fs_slm gives up root when it starts and keeps
 * only the abilities it needs. Copied from Trimaran's include/tmr/privilege.h and src/common/privilege.c
 * (tmr_drop_root(), take_type(); bcfe765, MIT) and changed for this project: the user, the group, the type of
 * the security policy and the abilities kept are the caller's, not a role's.
 *
 * fs_drop_root() is called early in main(), before the process takes any part in a run (fs_ai sets its priority
 * first, fs_fault makes /fs-fault and checks its priority, fs_sim makes the truth object and fs_rec's object, each
 * while still root), and does, in this order (PLAN.md 5.1):
 *
 *   1. the policy's type: with a security policy in force (image/fs.secpol) the process takes its type, by the
 *      name the policy derives it from (secpol_transition_type(), as Trimaran's take_type()): "fs_ai" gives
 *      "fs_ai_t". A process that was started with a type already (as tests/target/fs_slm.sh asks with <SLM:type>, or on -T) keeps it,
 *      and it must be the one asked for;
 *   2. every ability not listed is denied and locked, for root and for every other user; those listed are
 *      locked as they are, allowed first only if the process is root without a type (with a type, they are left to our policy,
 *      image/fs.secpol), and one listed with a subrange is given that subrange in the same case.
 *      One exception: with a type, CHANNEL_CONNECT is left to our policy and not locked, as our
 *      policy's channel rules (image/fs.secpol) are meant to decide which channels the process may connect to (privilege.c);
 *   3. setgroups(), setgid(), setuid(): real, effective and saved ids, no other group;
 *   4. the ids are verified;
 *   5. setuid(0) and setgid(0) are tried and must be refused (root cannot be taken back).
 *
 * It fails closed: if anything above cannot be done it returns an error and the caller must end. With no
 * policy in force it goes on without a type only if the caller allows it (FS_DROP_POLICY_OPTIONAL), as
 * Trimaran's programs did on its image without the policy; fs_not_root() allows it unless the image carries a
 * policy (/proc/boot/secpol.bin), which must then be in force. FS_TEST_WITHOUT=<ability> in the environment
 * leaves one ability of the list out; it can only take away (for S9, as Trimaran's TMR_TEST_WITHOUT).
 *
 * The abilities each process keeps, and why (PLAN.md 5.1; the list was decided with
 * tests/target/probe_abilities.sh, decision 26, and S9 checks it at every run):
 *
 *   fs_sim    981:981  fs_sim_t    pathspace, public_channel,  its channel and name "fs-sim" (ChannelCreate(),
 *                                  connection, priority:55     name_attach()); its pulses to the loops and the
 *                                                              AIs, which belong to other users; its priority in
 *                                                              real-time mode, 55 (FS_PRIO_SIM), and no other
 *   fs_loop   982:982  fs_loop_t   pathspace, public_channel,  its channel and name "fs-loop-<k>"; mlockall();
 *                                  mem_lock, connection,       its pulses to fs_sim, another user; its priority,
 *                                  priority:60                 60 (FS_PRIO_LOOP), and no other
 *   fs_ai     983:983  fs_ai_t     pathspace, public_channel   its channel and name "fs-ai-<k>"
 *   fs_rec    984:984  fs_rec_t    none                        it reads shared objects and writes a file
 *   fs_fault  983:985  fs_fault_t  pathspace, public_channel   its channel and name "fs-fault". It signals the
 *                                                              AIs as their own user (983) and holds no SIGNAL
 *                                                              ability: that user's processes are the only ones
 *                                                              it is meant to signal (PLAN.md 2.1). Its priority,
 *                                                              58 (FS_PRIO_FAULT), is the one fs_slm is configured to start it
 *                                                              at (<SLM:priority>); it never sets one
 *
 * Nothing else is kept (no SIGNAL or TIMER, and PRIORITY only as above): the list is what the programs use
 * (PLAN.md 5.1, decisions 26 and 32). Our image asks for the priority range of a process without PRIORITY to end at 20
 * (FS_PRIO_UNPRIV_MAX, scripts/image.sh): the AIs (20), fs_sim in step mode (10) and the recorder keep nothing
 * for theirs, and every pulse between our processes is sent at a priority in that range (shm.h, FS_PRIO_PULSE).
 */
#ifndef FS_PRIVILEGE_H
#define FS_PRIVILEGE_H

#include <stddef.h>
#include <sys/types.h>

/* fs_drop_root()'s flags */
#define FS_DROP_POLICY_OPTIONAL 1u     /* no policy in force: go on without a type (fs_policy_typed() then says 0) */

/*
 * Gives up root as above. type is the policy's type ("fs_ai_t"; it must end in "_t", and the policy derives it
 * from the name without the "_t"); uid and gid must not be 0; keep is the abilities to keep, by their names
 * in <sys/procmgr.h> ("pathspace,public_channel"), separated by commas or spaces, or "" or "none" for none.
 * A name may carry a subrange, in decimal: "priority:55" asks for PRIORITY with the subrange 55 to 55, "priority:55-60"
 * with 55 to 60 (S9 checks what each process holds); the name may be listed again with another subrange, but not also without one.
 * A process that is not root must already be that user and group. Returns 0, or an errno value with one
 * line in why[] that names what failed.
 */
int fs_drop_root(const char *type, uid_t uid, gid_t gid, const char *keep, unsigned flags, char *why,
                 size_t why_size);

/* After fs_drop_root(): 1 if this process has a type of a security policy, 0 if not. */
int fs_policy_typed(void);

/* The project's processes (PLAN.md 2.1) and who each runs as */
enum fs_who { FS_WHO_SIM, FS_WHO_LOOP, FS_WHO_AI, FS_WHO_REC, FS_WHO_FAULT, FS_WHO_N };

struct fs_identity {
    const char *program;       /* "fs_ai" */
    const char *who;           /* "ai": the probe's name for it */
    uid_t uid;
    gid_t gid;
    const char *type;          /* "fs_ai_t" */
    const char *keep;          /* the abilities kept */
};

extern const struct fs_identity fs_identities[FS_WHO_N];

/* The users (PLAN.md 2.1). fs_fault runs as the AI's user, in a group of its own (privilege.h's table). */
#define FS_UID_SIM 981
#define FS_UID_LOOP 982
#define FS_UID_AI 983
#define FS_UID_REC 984
#define FS_GID_FAULT 985

/* For a process's main(): fs_drop_root() with the process's identity. With no policy in force it goes on
   without a type, and says so on stderr, unless the image carries a policy (/proc/boot/secpol.bin), which must
   then be in force. Prints why and returns -1 on an error. */
int fs_not_root(enum fs_who who);

/* The identity of a process by its probe name ("sim", "loop", "ai", "rec", "fault"); NULL if none. */
const struct fs_identity *fs_identity_by_name(const char *who);

#endif
