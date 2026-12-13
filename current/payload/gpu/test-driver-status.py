#!/usr/bin/env python3
"""A 2D PASS, DRM node or EGL files must never turn into a 3D PASS."""
import os
from pathlib import Path
import subprocess
import tempfile

script = Path(__file__).with_name('pd10-driver-status.sh')
subprocess.run(['sh', '-n', str(script)], check=True)
with tempfile.TemporaryDirectory() as td:
    root = Path(td)

    def run():
        result = subprocess.run(['sh', str(script)], check=True,
                                env={**os.environ, 'PD10_STATUS_ROOT': td},
                                capture_output=True, text=True)
        rows = dict(row.split('=', 1) for row in result.stdout.splitlines())
        assert rows['GPU_3D_TEST'] == 'NOT_RUN'
        assert 'PASS' not in rows['GPU_3D']
        assert rows['AUDIO_OUTPUT_TEST'] == 'NOT_RUN'
        assert 'PASS' not in rows['AUDIO_OUTPUT']
        return rows

    def char(path):
        dest = root / path.lstrip('/')
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.symlink_to('/dev/null')

    def write(path, text):
        dest = root / path.lstrip('/')
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(text)
        return dest

    rows = run()
    assert rows['GPU_3D'] == 'UNAVAILABLE_MISSING_SGX_KERNEL_INTERFACE'
    # A fixture without /proc must not acquire the host's boot or taint state.
    for field in ['BOOT_ID', 'SNAPSHOT_UPTIME_SECONDS', 'KERNEL_TAINT_RAW',
                  'BT_HCI_REQUESTED']:
        assert rows[field] == 'UNAVAILABLE', (field, rows[field])
    assert rows['WLAN_MODULE_INITSTATE'] == 'ABSENT'
    assert rows['AUDIO_NATIVE_MODULE_FILE_PRESENT'] == '0'
    assert rows['AUDIO_NATIVE_MODULE_INITSTATE'] == 'ABSENT'
    assert rows['ALSA_PLAYBACK_DEVICES'] == '0'
    assert rows['AUDIO_PLAYER_PCM_PRESENT'] == '0'
    assert rows['AUDIO_OUTPUT'] == 'UNAVAILABLE_NATIVE_PLAYBACK_NOT_PACKAGED'
    # A loaded silent diagnostic is still an image without native PCM playback.
    write('/lib/pd10/pd10-audio-diag.ko', 'diagnostic fixture')
    write('/sys/module/pd10_audio_diag/initstate', 'live\n')
    rows = run()
    assert rows['AUDIO_DIAG_MODULE_FILE_PRESENT'] == '1'
    assert rows['AUDIO_DIAG_MODULE_LOADED'] == '1'
    assert rows['AUDIO_NATIVE_MODULE_FILE_PRESENT'] == '0'
    assert rows['AUDIO_OUTPUT'] == 'UNAVAILABLE_NATIVE_PLAYBACK_NOT_PACKAGED'
    write('/lib/pd10/pd10-audio-native.ko', 'native fixture; not a valid ELF')
    rows = run()
    assert rows['AUDIO_NATIVE_MODULE_FILE_PRESENT'] == '1'
    assert rows['AUDIO_NATIVE_MODULE_INITSTATE'] == 'ABSENT'
    assert rows['AUDIO_OUTPUT'] == 'UNAVAILABLE_NATIVE_MODULE_NOT_LOADED'
    audio_state = write('/sys/module/pd10_audio_native/initstate', 'coming\n')
    rows = run()
    assert rows['AUDIO_NATIVE_MODULE_INITSTATE'] == 'coming'
    assert rows['AUDIO_OUTPUT'] == 'UNAVAILABLE_NATIVE_MODULE_WITHOUT_PCM_DEVICE'
    audio_state.write_text('live\n')
    assert run()['AUDIO_OUTPUT'] == 'UNAVAILABLE_NATIVE_MODULE_WITHOUT_PCM_DEVICE'
    audio_state.unlink()
    assert run()['AUDIO_NATIVE_MODULE_INITSTATE'] == 'UNAVAILABLE'
    # A regular placeholder file does not create an ALSA character device.
    placeholder = write('/dev/snd/pcmC0D0p', 'not PCM')
    assert run()['AUDIO_PLAYER_PCM_PRESENT'] == '0'
    placeholder.unlink()
    char('/dev/snd/pcmC1D0p')
    rows = run()
    assert rows['ALSA_PLAYBACK_DEVICES'] == '1'
    assert rows['AUDIO_PLAYER_PCM_PRESENT'] == '0'
    assert rows['AUDIO_OUTPUT'] == 'OTHER_PCM_PRESENT_PLAYER_DEVICE_ABSENT'
    char('/dev/snd/pcmC0D0p')
    rows = run()
    assert rows['ALSA_PLAYBACK_DEVICES'] == '2'
    assert rows['AUDIO_PLAYER_PCM_PRESENT'] == '1'
    assert rows['AUDIO_OUTPUT'] == 'PCM_DEVICE_PRESENT_PLAYBACK_UNVERIFIED'
    boot_id = '133c25f8-0c8b-499e-9dcf-925e9771bbbf'
    write('/proc/sys/kernel/random/boot_id', boot_id + '\n')
    write('/proc/uptime', '15.62 12.90\n')
    taint = write('/proc/sys/kernel/tainted', '4224\n')
    state = write('/sys/module/wlan_mt6620/initstate', 'coming\n')
    chosen = root / 'sys/firmware/devicetree/base/chosen'
    chosen.mkdir(parents=True)
    rows = run()
    assert rows['BOOT_ID'] == boot_id
    assert rows['SNAPSHOT_UPTIME_SECONDS'] == '15.62'
    assert rows['KERNEL_TAINT_RAW'] == '4224'
    assert rows['WLAN_MODULE_INITSTATE'] == 'coming'
    assert rows['BT_HCI_REQUESTED'] == '0'
    assert rows['HCI_DEVICES'] == '0'
    # A request without an HCI device is observably different from disabled BT.
    (chosen / 'yecon,bt-hci').touch()
    state.write_text('live\n')
    rows = run()
    assert rows['BT_HCI_REQUESTED'] == '1'
    assert rows['HCI_DEVICES'] == '0'
    assert rows['WLAN_MODULE_INITSTATE'] == 'live'
    # Losing a readable sysfs attribute is not proof of an absent module.
    state.unlink()
    taint.write_text('invalid\n')
    rows = run()
    assert rows['WLAN_MODULE_INITSTATE'] == 'UNAVAILABLE'
    assert rows['KERNEL_TAINT_RAW'] == 'UNAVAILABLE'
    char('/dev/fb0')
    char('/dev/pd10-g2d')
    char('/dev/dri/renderD128')
    home = root / 'run/pd10/home.txt'
    home.parent.mkdir(parents=True)
    home.write_text('HOME G2D capabilities copy=PASS blend=PASS\n')
    rows = run()
    assert rows['G2D_2D'] == 'READBACK_VERIFIED_COPY_BLEND'
    assert rows['GPU_3D'] == 'UNAVAILABLE_MISSING_SGX_KERNEL_INTERFACE'
    assert rows['DRM_RENDER_NODES'] == '1'
    # Registering a module and device still provides no userspace ABI.
    (root / 'sys/module/pvrsrvkm').mkdir(parents=True)
    char('/dev/pvrsrvkm')
    assert run()['GPU_3D'] == 'UNAVAILABLE_MISSING_EGL_GLES'
    for lib in ['libEGL.so.1', 'libGLESv2.so.2']:
        dest = root / 'usr/lib' / lib
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text('not a valid ELF; presence must not imply ABI or rendering')
    assert run()['GPU_3D'] == 'UNVERIFIED_KERNEL_USERSPACE_ABI_AND_RENDERING'
    home.write_text('old unrelated text G2D copy=PASS\n')
    assert run()['G2D_2D'] == 'DEVICE_PRESENT_UNTESTED'
    # Merely copying a stale log cannot certify a nonexistent G2D device.
    (root / 'dev/pd10-g2d').unlink()
    home.write_text('HOME G2D capabilities copy=PASS blend=PASS\n')
    assert run()['G2D_2D'] == 'DEVICE_ABSENT'
    print('PASS: passive graphics inventory separates G2D, driver presence, ABI and rendering')
    print('PASS: fixture-isolated snapshot time, raw taint, WLAN initialization and requested BT')
    print('PASS: passive audio inventory separates packaged/loaded modules, diagnostic DMA, PCM device and audible output')
