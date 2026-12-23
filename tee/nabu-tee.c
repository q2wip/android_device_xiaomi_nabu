// SPDX-License-Identifier: Apache-2.0
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

static void require(int rc, const char *where) {
    if (rc<0) { perror(where); exit(1); }
}
static void cover(const char *path) {
    require(mount("tmpfs",path,"tmpfs",MS_NOSUID|MS_NODEV|MS_NOEXEC,"size=4m,mode=0755"),path);
}
int main(int argc,char **argv) {
    (void)argv;
    if(argc!=1)return 2;
    require(unshare(CLONE_NEWNS),"mount namespace");
    require(mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL),"private mounts");
    cover("/mnt/vendor"); cover("/dev/block"); cover("/data");
    if (!access("/persist",F_OK) || !access("/dev/sg1",F_OK)) return 3;
    require(access("/sys/module/nabu_rpmb",F_OK),"RPMB module");
    require(access("/dev/sg0",F_OK),"RPMB node");
    require(mkdir("/mnt/vendor/persist",0755),"temporary tree");
    require(mkdir("/mnt/vendor/persist/data",0700),"temporary data");
    require(chown("/mnt/vendor/persist/data",1000,1000),"ownership");
    require(mkdir("/dev/block/1d84000.ufshc",0755),"ufs");
    require(symlink("/dev/block/1d84000.ufshc","/dev/block/bootdevice"),"controller");
    require(mkdir("/dev/block/bootdevice/by-name",0755),"by-name");
    int fd=open("/dev/block/bootdevice/by-name/ssd",O_CREAT|O_EXCL|O_RDWR,0600);
    require(fd,"scratch SSD");
    require(ftruncate(fd,65536),"scratch size"); close(fd);
    execl("/vendor/bin/qseecomd","qseecomd",(char*)NULL);
    perror("qseecomd");return 4;
}
