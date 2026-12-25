// SPDX-License-Identifier: Apache-2.0
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#define JAIL_ROOT "/mnt/vendor/nabu-tee-jail"

static void require(int rc, const char *where) {
    if (rc < 0) { perror(where); exit(1); }
}

static void mkdir_p(const char *path, mode_t mode) {
    if (mkdir(path, mode) < 0 && errno != EEXIST) {
        perror(path);
        exit(1);
    }
}

static void bind_cover(const char *src, const char *dst) {
    require(mount(src, dst, NULL, MS_BIND, NULL), dst);
}

int main(int argc, char **argv) {
    int ro_persist = 0;
    if (argc == 2 && strcmp(argv[1], "--ro-persist") == 0) {
        ro_persist = 1;
    } else if (argc != 1) {
        return 2;
    }
    require(unshare(CLONE_NEWNS), "mount namespace");
    require(mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL), "private mounts");

    /*
     * Verify init pre-mounted a RAM-only tmpfs jail before binding over
     * /dev/block, /data, and /mnt/vendor (vendor domains cannot call
     * mount("tmpfs", ...) under SELinux Enforcing due to domain.te neverallow).
     */
    struct statfs sfs;
    require(statfs(JAIL_ROOT, &sfs), "statfs jail");
    if ((unsigned long)sfs.f_type != TMPFS_MAGIC) {
        fprintf(stderr, "nabu-tee: %s is not tmpfs\n", JAIL_ROOT);
        return 5;
    }

    int persist_src_fd = -1;
    if (ro_persist) {
        persist_src_fd = open("/mnt/vendor/persist/data", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        require(persist_src_fd, "open real persist/data");
    }

    mkdir_p(JAIL_ROOT "/mnt_vendor", 0755);
    mkdir_p(JAIL_ROOT "/dev_block", 0755);
    mkdir_p(JAIL_ROOT "/data", 0755);

    /* Bind /mnt/vendor last because JAIL_ROOT lives underneath it. */
    bind_cover(JAIL_ROOT "/dev_block", "/dev/block");
    bind_cover(JAIL_ROOT "/data", "/data");
    bind_cover(JAIL_ROOT "/mnt_vendor", "/mnt/vendor");

    if (!access("/persist", F_OK) || !access("/dev/sg1", F_OK)) return 3;
    require(access("/sys/module/nabu_rpmb", F_OK), "RPMB module");
    require(access("/dev/sg0", F_OK), "RPMB node");
    mkdir_p("/mnt/vendor/persist", 0755);
    mkdir_p("/mnt/vendor/persist/data", 0700);
    if (ro_persist) {
        char src_path[64];
        snprintf(src_path, sizeof(src_path), "/proc/self/fd/%d", persist_src_fd);
        require(mount(src_path, "/mnt/vendor/persist/data", NULL, MS_BIND | MS_REC, NULL), "bind persist/data");
        require(mount(NULL, "/mnt/vendor/persist/data", NULL,
                      MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL),
                "remount ro persist/data");
        close(persist_src_fd);
    } else {
        require(chown("/mnt/vendor/persist/data", 1000, 1000), "ownership");
    }
    mkdir_p("/dev/block/1d84000.ufshc", 0755);
    if (unlink("/dev/block/bootdevice") < 0 && errno != ENOENT) {
        perror("unlink bootdevice");
        return 1;
    }
    require(symlink("/dev/block/1d84000.ufshc", "/dev/block/bootdevice"), "controller");
    mkdir_p("/dev/block/bootdevice/by-name", 0755);
    int fd = open("/dev/block/bootdevice/by-name/ssd", O_CREAT | O_RDWR | O_TRUNC, 0600);
    require(fd, "scratch SSD");
    require(ftruncate(fd, 65536), "scratch size");
    close(fd);
    execl("/vendor/bin/qseecomd", "qseecomd", (char *)NULL);
    perror("qseecomd");
    return 4;
}
