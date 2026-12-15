/* SPDX-License-Identifier: GPL-2.0-only */
/* PD10 ALSA control client. This program never runs the speaker test implicitly. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <sound/asound.h>
#include "../media/pd10-audio-diagnostics.h"

#ifndef PD10_CTL_DIR
#define PD10_CTL_DIR "/dev/snd"
#endif

static bool control_name(const char *name)
{
    const unsigned char *p;
    if (strncmp(name, "controlC", 8) || !name[8]) return false;
    for (p = (const unsigned char *)name + 8; *p; ++p)
        if (*p < '0' || *p > '9') return false;
    return true;
}

static int find_card(bool write_access, struct snd_ctl_card_info *card,
                     char *selected, size_t selected_size)
{
    DIR *dir = opendir(PD10_CTL_DIR);
    struct dirent *entry;
    int chosen = -1, saved_error = ENODEV;
    if (!dir) return -1;
    while ((entry = readdir(dir))) {
        char path[PATH_MAX];
        struct snd_ctl_card_info candidate;
        int fd, length;
        if (!control_name(entry->d_name)) continue;
        length = snprintf(path, sizeof(path), "%s/%s", PD10_CTL_DIR, entry->d_name);
        if (length < 0 || (size_t)length >= sizeof(path)) continue;
        fd = open(path, (write_access ? O_RDWR : O_RDONLY) | O_CLOEXEC);
        if (fd < 0) { if (errno == EACCES) saved_error = EACCES; continue; }
        memset(&candidate, 0, sizeof(candidate));
        if (ioctl(fd, SNDRV_CTL_IOCTL_CARD_INFO, &candidate) < 0 ||
            strncmp((const char *)candidate.driver, "PD10-native", sizeof(candidate.driver))) {
            close(fd); continue;
        }
        if (chosen >= 0) {
            close(fd); close(chosen); closedir(dir); errno = EEXIST; return -1;
        }
        chosen = fd; *card = candidate;
        snprintf(selected, selected_size, "%s", path);
    }
    closedir(dir);
    if (chosen < 0) errno = saved_error;
    return chosen;
}

static int control_info(int fd, const char *name, snd_ctl_elem_type_t type,
                        bool writable, struct snd_ctl_elem_info *info)
{
    memset(info, 0, sizeof(*info));
    info->id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    snprintf((char *)info->id.name, sizeof(info->id.name), "%s", name);
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, info) < 0) return -1;
    if (info->type != type || info->count != 1 ||
        !(info->access & SNDRV_CTL_ELEM_ACCESS_READ) ||
        (writable && !(info->access & SNDRV_CTL_ELEM_ACCESS_WRITE))) {
        errno = EPROTO; return -1;
    }
    return 0;
}

static int read_value(int fd, const struct snd_ctl_elem_info *info, long *value)
{
    struct snd_ctl_elem_value data;
    memset(&data, 0, sizeof(data)); data.id = info->id;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &data) < 0) return -1;
    *value = data.value.integer.value[0];
    return 0;
}

static int write_value(int fd, const struct snd_ctl_elem_info *info, long value)
{
    struct snd_ctl_elem_value data;
    memset(&data, 0, sizeof(data)); data.id = info->id;
    data.value.integer.value[0] = value;
    return ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &data);
}

static void usage(FILE *stream)
{
    fputs("Usage: pd10-audio-control [status | volume 0..4 | tone]\n"
          "status: report PD10 controls; never enable a test tone\n"
          "volume: set the speaker gain code and verify control readback\n"
          "tone: explicitly request one bounded 500 ms speaker test\n"
          "A ready PCM route is not proof of audible hardware output.\n", stream);
}

int main(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "status";
    bool volume = !strcmp(action, "volume"), tone = !strcmp(action, "tone");
    struct snd_ctl_card_info card;
    struct snd_ctl_elem_info gain, ready, test;
    char path[PATH_MAX];
    long value, pcm_ready;
    int fd, result = 1;
    if (argc == 2 && (!strcmp(action, "--help") || !strcmp(action, "-h"))) { usage(stdout); return 0; }
    if ((volume && (argc != 3 || strlen(argv[2]) != 1 || argv[2][0] < '0' || argv[2][0] > '4')) ||
        (tone && argc != 2) || (!volume && !tone && (strcmp(action, "status") || argc > 2))) {
        usage(stderr); return 2;
    }
    fd = find_card(volume || tone, &card, path, sizeof(path));
    if (fd < 0) { fprintf(stderr, "PD10 control unavailable: %s\n", strerror(errno)); return 1; }
    if (control_info(fd, "Speaker Playback Volume", SNDRV_CTL_ELEM_TYPE_INTEGER, volume, &gain) < 0 ||
        gain.value.integer.min != 0 || gain.value.integer.max != 4) {
        fputs("PD10 speaker volume control is unavailable or incompatible\n", stderr); goto out;
    }
    if (volume) {
        long requested = argv[2][0] - '0';
        if (write_value(fd, &gain, requested) < 0 || read_value(fd, &gain, &value) < 0) {
            fprintf(stderr, "Speaker volume failed: errno=%d (%s)\n", errno, strerror(errno));
            pd10_audio_dump_diagnostics(stderr); goto out;
        }
        if (value != requested) { fputs("Speaker volume readback mismatch\n", stderr); goto out; }
        printf("Speaker Playback Volume=%ld/4; hardware-output-unverified\n", value);
    } else if (tone) {
        if (control_info(fd, "Speaker Test Tone", SNDRV_CTL_ELEM_TYPE_BOOLEAN, true, &test) < 0 ||
            write_value(fd, &test, 1) < 0 || read_value(fd, &test, &value) < 0) {
            fprintf(stderr, "Speaker test failed: errno=%d (%s)\n", errno, strerror(errno));
            pd10_audio_dump_diagnostics(stderr); goto out;
        }
        if (value) { fputs("Speaker test did not return to idle\n", stderr); goto out; }
        puts("Speaker test completed (500 ms request); hardware-output-unverified; confirm audibility by listening.");
        pd10_audio_dump_diagnostics(stdout);
    } else {
        if (read_value(fd, &gain, &value) < 0 || value < 0 || value > 4 ||
            control_info(fd, "PCM Playback Ready", SNDRV_CTL_ELEM_TYPE_BOOLEAN, false, &ready) < 0 ||
            read_value(fd, &ready, &pcm_ready) < 0 || (pcm_ready != 0 && pcm_ready != 1)) {
            fputs("PD10 audio status controls are unavailable or invalid\n", stderr); goto out;
        }
        printf("control=%s\ndriver=PD10-native\nSpeaker Playback Volume=%ld/4\n"
               "PCM Playback Ready=%ld\nhardware-output-unverified\n", path, value, pcm_ready);
        if (!pcm_ready) puts("The normal PCM route is unavailable; the speaker test uses the internal generator.");
        pd10_audio_dump_diagnostics(stdout);
    }
    result = 0;
out:
    close(fd); return result;
}
