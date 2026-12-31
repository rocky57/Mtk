/* SPDX-License-Identifier: GPL-2.0-only */
/* Minimal pure-C SBC encoder + RTP/L2CAP A2DP media sender for PD10. */
#ifndef NANO_BT_A2DP_SBC_H
#define NANO_BT_A2DP_SBC_H

#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BT_A2DP_FIFO "/run/pd10/bt-a2dp.pcm"

/* Standard SBC 8-subband analysis prototype window (scaled by 2^15). */
static const int16_t bt_sbc_proto_8[80] = {
 0, 1, 2, 4, 8, 13, 19, 24,
 27, 24, 15, -3, -32, -73, -124, -182,
 -243, -299, -342, -365, -359, -315, -228, -94,
 86, 305, 551, 809, 1060, 1283, 1458, 1568,
 1600, 1548, 1409, 1185, 886, 526, 125, -291,
 -700, -1080, -1410, -1675, -1863, -1968, -1990, -1931,
 -1800, -1609, -1373, -1108, -830, -552, -287, -45,
 169, 349, 495, 606, 683, 731, 752, 752,
 735, 706, 668, 625, 578, 529, 479, 430,
 381, 333, 287, 243, 200, 159, 120, 83
};

static uint8_t bt_sbc_crc8(const uint8_t *data, size_t bits)
{
 uint8_t crc = 0x0f;
 for (size_t i = 0; i < bits; i++) {
  uint8_t b = (data[i >> 3] >> (7 - (i & 7))) & 1U;
  uint8_t msb = (crc >> 7) & 1U;
  crc = (uint8_t)(crc << 1);
  if (msb ^ b) crc ^= 0x1dU;
 }
 return crc;
}

static void bt_sbc_put_bits(uint8_t *buf, size_t *bit_pos, uint32_t val, unsigned nbits)
{
 for (unsigned i = nbits; i > 0; i--) {
  size_t bp = *bit_pos;
  if ((val >> (i - 1)) & 1U) buf[bp >> 3] |= (uint8_t)(1U << (7 - (bp & 7)));
  (*bit_pos)++;
 }
}

/* Encode 128 stereo PCM frames (512 bytes S16LE) into 1 SBC frame (16 blocks, 8 subbands, bitpool=35, 83 bytes). */
static size_t bt_sbc_encode_frame(const int16_t *pcm, uint8_t freq_code, uint8_t *out)
{
 const unsigned blocks = 16, subbands = 8, channels = 2, bitpool = 35;
 /* 4-byte header + 8-byte scalefactors + 16*35 bits = 560 bits = 70 bytes -> 83 bytes total */
 memset(out, 0, 83);
 out[0] = 0x9cU; /* syncword */
 out[1] = (uint8_t)(((freq_code & 3U) << 6) | (3U << 4) | (1U << 2) | 1U); /* 16 blk, stereo, loudness, 8 sb */
 out[2] = (uint8_t)bitpool;

 int32_t sb[2][16][8];
 for (unsigned ch = 0; ch < channels; ch++) {
  for (unsigned b = 0; b < blocks; b++) {
   for (unsigned s = 0; s < subbands; s++) {
    int32_t acc = 0;
    for (unsigned k = 0; k < 8; k++) {
     unsigned idx = b * subbands + k;
     int32_t x = pcm[idx * 2 + ch];
     acc += (x * bt_sbc_proto_8[(k * 8 + s) % 80]) >> 15;
    }
    sb[ch][b][s] = acc;
   }
  }
 }

 uint8_t sf[2][8];
 for (unsigned ch = 0; ch < channels; ch++) {
  for (unsigned s = 0; s < subbands; s++) {
   int32_t mx = 1;
   for (unsigned b = 0; b < blocks; b++) {
    int32_t v = sb[ch][b][s] < 0 ? -sb[ch][b][s] : sb[ch][b][s];
    if (v > mx) mx = v;
   }
   uint8_t f = 0;
   while (f < 15 && (1 << (f + 1)) < mx) f++;
   sf[ch][s] = f;
  }
 }

 /* Bit allocation: distribute 35 bits across 16 (ch, subband) pairs proportionally to scalefactor. */
 uint8_t bits[2][8];
 memset(bits, 0, sizeof bits);
 int rem = (int)bitpool;
 for (int pass = 0; pass < 8 && rem > 0; pass++) {
  for (unsigned ch = 0; ch < channels && rem > 0; ch++) {
   for (unsigned s = 0; s < subbands && rem > 0; s++) {
    if (sf[ch][s] >= (uint8_t)(12 - pass * 2) && bits[ch][s] < 8) {
     bits[ch][s]++;
     rem--;
    }
   }
  }
 }
 while (rem > 0) {
  int prog = 0;
  for (unsigned ch = 0; ch < channels && rem > 0; ch++) {
   for (unsigned s = 0; s < subbands && rem > 0; s++) {
    if (bits[ch][s] < 8) { bits[ch][s]++; rem--; prog = 1; }
   }
  }
  if (!prog) break;
 }

 size_t bp = 32;
 for (unsigned ch = 0; ch < channels; ch++)
  for (unsigned s = 0; s < subbands; s++)
   bt_sbc_put_bits(out, &bp, sf[ch][s], 4);
 out[3] = bt_sbc_crc8(out + 1, 16 + 64);

 for (unsigned b = 0; b < blocks; b++) {
  for (unsigned ch = 0; ch < channels; ch++) {
   for (unsigned s = 0; s < subbands; s++) {
    unsigned nb = bits[ch][s];
    if (!nb) continue;
    int32_t scale = 1 << sf[ch][s];
    int32_t levels = (1 << nb) - 1;
    int32_t q = ((sb[ch][b][s] + scale) * levels) / (2 * scale);
    if (q < 0) q = 0;
    if (q >= (1 << nb)) q = (1 << nb) - 1;
    bt_sbc_put_bits(out, &bp, (uint32_t)q, nb);
   }
  }
 }
 return 83;
}

/* Stream PCM from /run/pd10/bt-a2dp.pcm over A2DP L2CAP media socket until sig_fd closes. */
static void bt_a2dp_stream_loop(int sig_fd, int media_fd, uint8_t freq_code)
{
 unlink(BT_A2DP_FIFO);
 (void)mkfifo(BT_A2DP_FIFO, 0666);
 int pfd = open(BT_A2DP_FIFO, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
 uint16_t seq = 1;
 uint32_t ts = 0;
 uint8_t pkt[13 + 5 * 83];
 int16_t pcm[128 * 2];
 size_t pcm_fill = 0;
 uint8_t tx_lbl = 5;

 for (;;) {
  struct pollfd pfds[2] = {
   { .fd = sig_fd, .events = POLLIN | POLLHUP | POLLERR },
   { .fd = pfd, .events = pfd >= 0 ? POLLIN : 0 }
  };
  int prc = poll(pfds, pfd >= 0 ? 2 : 1, 200);
  if (prc < 0) { if (errno == EINTR) continue; break; }
  if (pfds[0].revents & (POLLHUP | POLLERR | POLLNVAL)) break;
  if (pfds[0].revents & POLLIN) {
   uint8_t sink[64];
   ssize_t nr = read(sig_fd, sink, sizeof sink);
   if (nr <= 0 && errno != EAGAIN && errno != EINTR) break;
  }
  if (pfd >= 0 && (pfds[1].revents & POLLIN)) {
   uint8_t *dst = (uint8_t *)pcm + pcm_fill;
   ssize_t nr = read(pfd, dst, sizeof pcm - pcm_fill);
   if (nr > 0) {
    pcm_fill += (size_t)nr;
    if (pcm_fill == sizeof pcm) {
     pkt[0] = 0x80U; pkt[1] = 0x60U;
     pkt[2] = (uint8_t)(seq >> 8); pkt[3] = (uint8_t)(seq & 0xffU);
     pkt[4] = (uint8_t)(ts >> 24); pkt[5] = (uint8_t)((ts >> 16) & 0xffU);
     pkt[6] = (uint8_t)((ts >> 8) & 0xffU); pkt[7] = (uint8_t)(ts & 0xffU);
     pkt[8] = 0; pkt[9] = 0; pkt[10] = 0; pkt[11] = 1;
     pkt[12] = 1; /* 1 SBC frame */
     size_t flen = bt_sbc_encode_frame(pcm, freq_code, pkt + 13);
     if (write(media_fd, pkt, 13 + flen) < 0 && errno != EAGAIN && errno != EINTR) break;
     seq++; ts += 128; pcm_fill = 0;
    }
   } else if (nr == 0) {
    close(pfd);
    pfd = open(BT_A2DP_FIFO, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    pcm_fill = 0;
   }
  } else if (prc == 0) {
   uint8_t ka[2] = { (uint8_t)((tx_lbl++ & 0x0fU) << 4), 0x01U };
   if (write(sig_fd, ka, sizeof ka) != (ssize_t)sizeof ka) break;
  }
 }
 if (pfd >= 0) close(pfd);
 unlink(BT_A2DP_FIFO);
}

#endif
