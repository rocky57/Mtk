#!/usr/bin/env python3
"""Read the last explicit SGX531 M12 run in sgx-performance.txt. Use on a host, outside Termux."""
import argparse
from collections import Counter
from pathlib import Path
from statistics import median

SCENES = ('CLEAR', 'RECT', 'TEXTURE', 'STATIC_HOME', 'BUDDY', 'SHADE')
SUBMIT = 'geom_us bin_us ioctl_us kernel_us triangles tiles entries programs'.split()
QUEUE = 'prepare_us draw_us finish_swap_us gl_finish_us egl_swap_us gbm_lock_us gbm_fd_us kms_queue_us to_queue_us'.split()


def read_run(lines):
    frames = {}
    running = done = False
    summaries = []
    for line in lines:
        if '[m12] begin ' in line:
            frames.clear()
            summaries.clear()
            running, done = True, False
        if not running:
            continue
        if '[m12] end=' in line:
            done = 'end=DONE ' in line and tuple(summaries) == SCENES
            running = False
            continue
        if line.startswith('[m12-summary] '):
            summaries.append(line.split()[1].split('=')[-1])
        if not line.startswith('M12 '):
            continue
        _, frame, scene, *values = line.split()
        fid = int(frame)
        if fid in frames:
            raise ValueError(f'duplicate frame {fid}')
        row = frames[fid] = Counter()
        row['scene'] = scene
        keys = ['index', 'confirmed', 'latency_us', 'period_us', 'draws', 'switches', 'error'] + QUEUE
        row.update(dict(zip(keys, map(int, values[:len(keys)]), strict=True)))
        for job in values[len(keys):]:
            fields = dict(zip(SUBMIT + ['rc', 'irq', 'bif', 'fault'], job.split(','), strict=True))
            row['submit'] += 1
            for key in SUBMIT:
                row[key] += int(fields[key])
            row['irq_missing'] += int(fields['irq']) == 0
            row['bif_errors'] += bool(int(fields['fault'], 16) or int(fields['bif'], 16) & 0x3fff)
            row['rc_errors'] += int(fields['rc']) != 0
    return frames, done


def report(lines):
    frames, done = read_run(lines)
    valid = done and len(frames) == 210
    prev = None
    for pos, (fid, row) in enumerate(sorted(frames.items())):
        bad = (row['submit'] < 1
               or any(row[k] for k in ('error', 'rc_errors', 'bif_errors', 'irq_missing'))
               or pos >= 210 or row.get('scene') != SCENES[pos // 35]
               or row.get('index') != pos % 35 or row['period_us'] <= 0
               or (prev and (fid, row['confirmed']) != prev)
               or (pos < 105 and row['draws'] != int(pos >= 35)))
        if bad:
            valid = False
            print(f'INVALID frame={fid} irq_missing={row["irq_missing"]} bif_errors={row["bif_errors"]} rc_errors={row["rc_errors"]}')
        prev = (fid + 1, row['confirmed'] + 1)
    for name in SCENES:
        rows = [r for r in frames.values() if r.get('scene') == name and r['index'] >= 5]
        if len(rows) != 30:
            print(f'{name} incomplete n={len(rows)}')
            continue
        keys = ['period_us', 'latency_us', 'draws', 'switches', 'submit'] + QUEUE + SUBMIT
        metrics = ' '.join(f'{key}={median(r[key] for r in rows):g}' for key in keys)
        times = sorted(r['period_us'] for r in rows)
        print(f'{name} n=30 fps={30e6/max(1,sum(times)):.2f} p95_us={times[28]} medians {metrics}')
    print('M12 COMPLETE' if valid else 'M12 INCOMPLETE OR INVALID')
    return valid


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    with parser.parse_args().log.open(errors='replace') as log:
        try:
            raise SystemExit(0 if report(log) else 1)
        except (ValueError, KeyError) as exc:
            raise SystemExit(f'Invalid M12 log entry: {exc}') from exc
