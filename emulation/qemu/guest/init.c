/* SPDX-License-Identifier: GPL-2.0-only */
/* Minimal static PID 1: boot + unchanged PD10 MMC host integration tests.
 * Synthetic images only. No raw-register access and no storage writes.
 */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define LAB_RECORD_MAX 768
static int lab_kmsg_fd = -1;

static void channel_error(const char *operation, int error) __attribute__((noreturn));
static void channel_error(const char *operation, int error)
{
    /* A broken result channel must never fall back to a console PASS. This
     * best-effort diagnostic is ERROR only; the host also fails on timeout. */
    char message[256];
    int n = snprintf(message, sizeof(message),
                     "PD10_LAB_ERROR=result channel %s errno=%d\n", operation, error);
    if (n > 0) {
        size_t length = (size_t)n < sizeof(message) ? (size_t)n : sizeof(message) - 1;
        ssize_t ignored = write(STDERR_FILENO, message, length);
        (void)ignored;
    }
    for (;;) pause();
}

static void lab_record(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void lab_record(const char *fmt, ...)
{
    char record[LAB_RECORD_MAX];
    va_list ap;
    int n;
    ssize_t written;
    if (lab_kmsg_fd < 0) channel_error("not open", EBADF);
    memcpy(record, "<5>", 3);
    va_start(ap, fmt);
    n = vsnprintf(record + 3, sizeof(record) - 3, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof(record) - 3)
        channel_error("format length", EOVERFLOW);
    if (memchr(record + 3, '\n', (size_t)n) || memchr(record + 3, '\r', (size_t)n))
        channel_error("embedded newline", EINVAL);
    size_t length = 3 + (size_t)n;
    record[length++] = '\n';
    /* /dev/kmsg creates one printk record per write. Retry only EINTR; a
     * short write is a failed record, never a request to append a fragment. */
    do {
        written = write(lab_kmsg_fd, record, length);
    } while (written < 0 && errno == EINTR);
    if (written < 0) channel_error("write", errno);
    if ((size_t)written != length) channel_error("short write", EIO);
}

static void finish(bool ok) __attribute__((noreturn));
static void finish(bool ok)
{
    lab_record("PD10_LAB_RESULT=%s", ok ? "PASS" : "FAIL");
    sync();
    reboot(RB_POWER_OFF);
    /* This board has no PMIC poweroff model. The host runner observes the
     * result and terminates QEMU; remaining alive is not itself a pass. */
    for (;;) pause();
}

static void fail(const char *fmt, ...)
{
    char message[640];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(message, sizeof(message), fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof(message)) channel_error("error format length", EOVERFLOW);
    lab_record("PD10_LAB_ERROR=%s", message);
    finish(false);
}

static void sleep_ms(unsigned int ms)
{
    struct timespec delay = { ms / 1000, (long)(ms % 1000) * 1000000 };
    while (nanosleep(&delay, &delay) && errno == EINTR) {}
}

static void mount_fs(const char *type, const char *path)
{
    if (mount(type, path, type, 0, NULL) && errno != EBUSY)
        fail("mount %s: %s", path, strerror(errno));
}

static int read_text(const char *path, char *out, size_t capacity)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n;
    if (fd < 0) return -1;
    n = read(fd, out, capacity - 1);
    close(fd);
    if (n < 0) return -1;
    out[n] = '\0';
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = '\0';
    return 0;
}

static void check_driver(const char *node, const char *expected)
{
    char path[256], target[512];
    ssize_t n;
    snprintf(path, sizeof(path), "/sys/bus/platform/devices/%s/driver", node);
    n = readlink(path, target, sizeof(target) - 1);
    if (n < 0) fail("driver missing %s: %s", node, strerror(errno));
    target[n] = '\0';
    const char *base = strrchr(target, '/');
    if (!base || strcmp(base + 1, expected))
        fail("driver mismatch %s: %s", node, target);
    lab_record("PD10_LAB_DRIVER=%s:%s", node, expected);
}

static bool find_card(const char *wanted, char *name, size_t capacity)
{
    DIR *dir = opendir("/sys/class/block");
    struct dirent *entry;
    bool found = false;
    if (!dir) return false;
    while ((entry = readdir(dir))) {
        char path[512], type[32];
        const char *tail;
        if (strncmp(entry->d_name, "mmcblk", 6)) continue;
        for (tail = entry->d_name + 6; *tail >= '0' && *tail <= '9'; tail++) {}
        if (*tail || tail == entry->d_name + 6) continue;
        snprintf(path, sizeof(path), "/sys/class/block/%s/device/type", entry->d_name);
        if (read_text(path, type, sizeof(type)) || strcmp(type, wanted)) continue;
        if (strlen(entry->d_name) >= capacity) fail("device name overflow");
        strcpy(name, entry->d_name);
        found = true;
        break;
    }
    closedir(dir);
    return found;
}

static void check_blocks(const char *name, const char *type)
{
    char path[128];
    void *allocation = NULL;
    uint64_t bytes = 0;
    int fd, logical = 0;
    snprintf(path, sizeof(path), "/dev/%s", name);
    fd = open(path, O_RDONLY | O_DIRECT | O_CLOEXEC);
    if (fd < 0) fail("open %s: %s", path, strerror(errno));
    if (ioctl(fd, BLKGETSIZE64, &bytes) || ioctl(fd, BLKSSZGET, &logical))
        fail("block geometry %s: %s", path, strerror(errno));
    if (logical != 512 || bytes < (uint64_t)7952 * 512)
        fail("unexpected geometry %s sectors=%llu logical=%d", type,
             (unsigned long long)(bytes / 512), logical);
    if (!strcmp(type, "MMC") && bytes != UINT64_C(7634944) * 512)
        fail("eMMC profile capacity mismatch: %llu", (unsigned long long)bytes);
    if (posix_memalign(&allocation, 4096, 8192)) fail("buffer allocation failed");
    unsigned char *buf = allocation;
    const uint32_t first[] = {0, 7936};
    const size_t lengths[] = {512, 8192};
    for (unsigned int t = 0; t < 2; t++) {
        memset(buf, 0xcc, 8192);
        ssize_t got = pread(fd, buf, lengths[t], (off_t)first[t] * 512);
        if (got != (ssize_t)lengths[t])
            fail("%s read lba=%u wanted=%zu got=%zd errno=%d", type, first[t], lengths[t], got, errno);
        for (size_t i = 0; i < lengths[t]; i++) {
            uint32_t lba = first[t] + (uint32_t)(i / 512);
            unsigned char expected = (unsigned char)((i % 512 + lba) & 255);
            if (buf[i] != expected)
                fail("%s data mismatch lba=%u offset=%zu expected=%u actual=%u",
                     type, lba, i % 512, expected, buf[i]);
        }
        lab_record("PD10_LAB_READ=%s lba=%u bytes=%zu PASS", type, first[t], lengths[t]);
    }
    free(allocation);
    close(fd);
}

int main(void)
{
    char emmc[64] = "", sd[64] = "", layout[1024] = "";
    struct timespec before, after;
    if (getpid() != 1) {
        fputs("This binary is a laboratory initramfs PID 1, not a host tool.\n", stderr);
        return 2;
    }
    int console = open("/dev/console", O_RDWR);
    if (console >= 0) {
        dup2(console, STDIN_FILENO);
        dup2(console, STDOUT_FILENO);
        dup2(console, STDERR_FILENO);
        if (console > STDERR_FILENO) close(console);
    }
    /* This node is in the initramfs. Keep the open descriptor across the
     * devtmpfs mount so even early mount failures use the same record path. */
    lab_kmsg_fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (lab_kmsg_fd < 0) channel_error("open /dev/kmsg", errno);
    mount_fs("proc", "/proc");
    mount_fs("sysfs", "/sys");
    mount_fs("devtmpfs", "/dev");
    lab_record("PD10_LAB_PID1=READY");
    if (clock_gettime(CLOCK_MONOTONIC, &before)) fail("clock_gettime start");
    sleep_ms(500);
    if (clock_gettime(CLOCK_MONOTONIC, &after)) fail("clock_gettime end");
    double delta = after.tv_sec - before.tv_sec + (after.tv_nsec - before.tv_nsec) / 1e9;
    if (delta < 0.4) fail("monotonic timer did not advance: %f", delta);
    lab_record("PD10_LAB_TIMER=PASS elapsed=%.6f", delta);
    /* Enumeration uses asynchronous MMC workers. Bound this wait; the host
     * also has a wall-clock timeout if guest timer/interrupt delivery stalls. */
    for (unsigned int i = 0; i < 600; i++) {
        bool have_emmc = find_card("MMC", emmc, sizeof(emmc));
        bool have_sd = find_card("SD", sd, sizeof(sd));
        if (have_emmc && have_sd) break;
        sleep_ms(100);
    }
    if (!emmc[0] || !sd[0]) fail("enumeration incomplete eMMC=%s SD=%s", emmc, sd);
    check_driver("c1220000.mmc", "pd10-extra-mmc");
    check_driver("c1230000.mmc", "pd10-msdc-pio");
    if (read_text("/sys/bus/platform/devices/c1220000.mmc/emmc_layout", layout, sizeof(layout)))
        fail("missing eMMC EXT_CSD layout status");
    lab_record("PD10_LAB_EMMC_LAYOUT=%s", layout);
    if (!strstr(layout, "valid=1 ") || !strstr(layout, "raw_sectors=7634944 ") ||
        !strstr(layout, "boot_bytes=1048576 ") || !strstr(layout, "rpmb_bytes=131072 ") ||
        !strstr(layout, "mbr_lba=7936 ") || !strstr(layout, "user_partition=0 "))
        fail("eMMC EXT_CSD profile did not match test fixture");
    check_blocks(emmc, "MMC");
    check_blocks(sd, "SD");
    lab_record("PD10_LAB_COVERAGE=kernel,PID1,GPT,UART,MMC-core,PD10-PIO-read");
    finish(true);
}
