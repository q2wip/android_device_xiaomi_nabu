#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <linux/rtc.h>

#define RTC_EPOCH_PATH "/data/local/tmp/rtc_epoch"
#define RTC_EPOCH_DONE "/data/local/tmp/rtc_epoch.done"
#define RTC_SYNC_INTERVAL_SEC 300

static int write_rtc_epoch(time_t secs, int report_readback)
{
    struct tm tm;
    if (!gmtime_r(&secs, &tm)) {
        fprintf(stderr, "nabu-rtc-set: gmtime_r failed\n");
        return 1;
    }

    struct rtc_time rt = {
        .tm_sec = tm.tm_sec,
        .tm_min = tm.tm_min,
        .tm_hour = tm.tm_hour,
        .tm_mday = tm.tm_mday,
        .tm_mon = tm.tm_mon,
        .tm_year = tm.tm_year,
        .tm_wday = tm.tm_wday,
        .tm_yday = tm.tm_yday,
        .tm_isdst = 0,
    };

    int fd = open("/dev/rtc0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "nabu-rtc-set: open /dev/rtc0: %s\n", strerror(errno));
        return 1;
    }
    if (ioctl(fd, RTC_SET_TIME, &rt) < 0) {
        fprintf(stderr, "nabu-rtc-set: RTC_SET_TIME: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    if (report_readback) {
        struct rtc_time chk;
        if (ioctl(fd, RTC_RD_TIME, &chk) == 0) {
            fprintf(stderr, "nabu-rtc-set: rtc now %04d-%02d-%02d %02d:%02d:%02d UTC\n",
                    chk.tm_year + 1900, chk.tm_mon + 1, chk.tm_mday,
                    chk.tm_hour, chk.tm_min, chk.tm_sec);
        }
    }
    close(fd);
    return 0;
}

static void rtc_sync_daemon(void)
{
    fprintf(stderr, "nabu-rtc-set: sync daemon started (interval=%ds)\n",
            RTC_SYNC_INTERVAL_SEC);

    for (;;) {
        time_t now = time(NULL);

        if (now > 0 && now <= 4294967295LL)
            write_rtc_epoch(now, 0);

        struct timespec delay = {
            .tv_sec = RTC_SYNC_INTERVAL_SEC,
            .tv_nsec = 0,
        };
        nanosleep(&delay, NULL);
    }
}

int main(int argc, char **argv)
{
    char buf[64];
    const char *arg = NULL;
    int from_file = 0;

    if (argc == 2 && strcmp(argv[1], "--sync-daemon") == 0)
        rtc_sync_daemon();

    if (argc == 2) {
        arg = argv[1];
    } else if (argc == 1) {
        FILE *f = fopen(RTC_EPOCH_PATH, "r");
        if (!f) {
            if (errno == ENOENT) {
                fprintf(stderr, "nabu-rtc-set: no %s, skipping\n", RTC_EPOCH_PATH);
                return 0;
            }
            fprintf(stderr, "nabu-rtc-set: open %s: %s\n", RTC_EPOCH_PATH, strerror(errno));
            return 1;
        }
        size_t n = fread(buf, 1, sizeof(buf), f);
        int failed = ferror(f);
        fclose(f);
        if (failed || !n || n == sizeof(buf) || memchr(buf, 0, n)) {
            fprintf(stderr, "nabu-rtc-set: malformed epoch file\n");
            return 2;
        }
        if (buf[n - 1] == '\n') {
            --n;
            if (n && buf[n - 1] == '\r')
                --n;
        }
        buf[n] = 0;
        arg = buf;
        from_file = 1;
    } else {
        fprintf(stderr, "usage: %s [epoch-seconds]\n", argv[0]);
        return 2;
    }

    char *end = NULL;
    errno = 0;
    long long val = strtoll(arg, &end, 10);
    if (errno || arg[0] < '0' || arg[0] > '9' || *end != '\0' || val <= 0 || val > 4294967295LL) {
        fprintf(stderr, "nabu-rtc-set: invalid epoch: %s\n", arg);
        return 2;
    }

    time_t secs = (time_t)val;
    if (write_rtc_epoch(secs, 1) != 0)
        return 1;

    struct timespec ts = { .tv_sec = secs, .tv_nsec = 0 };
    if (clock_settime(CLOCK_REALTIME, &ts) < 0) {
        fprintf(stderr, "nabu-rtc-set: clock_settime: %s\n", strerror(errno));
        return 1;
    }
    fprintf(stderr, "nabu-rtc-set: set epoch=%lld\n", val);
    if (from_file)
        rename(RTC_EPOCH_PATH, RTC_EPOCH_DONE);
    return 0;
}
