/*
 * The shared objects' creation and mapping (shm.h). POSIX only.
 */
#include "shm.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void *fs_shm_create(const char *name, size_t size)
{
    /* a fresh object: a reader that mapped one of an earlier run keeps that one, never a half-made one */
    (void)shm_unlink(name);
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0644);
    void *p;
    if (fd == -1) return NULL;
    /* the mode is set again: shm_open's is masked by the umask */
    if (fchmod(fd, 0644) == -1 || ftruncate(fd, (off_t)size) == -1) {
        int e = errno;
        close(fd);
        errno = e;
        return NULL;
    }
    p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) return NULL;
    memset(p, 0, size);
    return p;
}

void *fs_shm_create_owned(const char *name, size_t size, uid_t uid, gid_t gid, mode_t mode)
{
    (void)shm_unlink(name);
    /* made with mode 0600 (its maker's only); the owner, the group and then the mode are set before it is used */
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    void *p;
    if (fd == -1) return NULL;
    if (fchown(fd, uid, gid) == -1 || fchmod(fd, mode) == -1 || ftruncate(fd, (off_t)size) == -1) {
        int e = errno;
        close(fd);
        (void)shm_unlink(name);
        errno = e;
        return NULL;
    }
    p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) return NULL;
    memset(p, 0, size);
    return p;
}

const void *fs_shm_open_ro(const char *name, size_t size, int wait_ms)
{
    struct timespec ten_ms = {0, 10000000L};
    for (int waited = 0;; waited += 10) {
        int fd = shm_open(name, O_RDONLY, 0);
        if (fd != -1) {
            struct stat st;
            if (fstat(fd, &st) == 0 && (size_t)st.st_size == size) {
                void *p = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
                close(fd);
                return p == MAP_FAILED ? NULL : p;
            }
            close(fd);
        }
        if (waited >= wait_ms) {
            errno = ENOENT;
            return NULL;
        }
        nanosleep(&ten_ms, NULL);
    }
}

void *fs_shm_open_rw(const char *name, size_t size)
{
    /* an object this process's user made earlier (a restarted AI's own): never created here */
    int fd = shm_open(name, O_RDWR, 0);
    struct stat st;
    if (fd == -1) return NULL;
    if (fstat(fd, &st) != 0 || (size_t)st.st_size != size) {
        close(fd);
        errno = EINVAL;
        return NULL;
    }
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return p == MAP_FAILED ? NULL : p;
}

void fs_shm_name(char *buf, size_t n, int k, const char *what)
{
    snprintf(buf, n, "/fs-v%d-%s", k, what);
}
