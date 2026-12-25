#!/usr/bin/env python3
import os, re, subprocess, tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
PAYLOAD = P.parent

# Verify active Stage-3c/4/5 pd10-vcodec-drv.c safety invariants and stock IRQ ACK/polarity wiring.
drv_src = (P / 'pd10-vcodec-drv.c').read_text(encoding='utf-8')
code_only = re.sub(r'/\*.*?\*/|//[^\n]*', '', drv_src, flags=re.S)
for bad in ('LARB3', '0xc20c1000'):
    assert bad not in code_only, f'Vcodec driver must never touch shared LARB3: found {bad}'
assert 'disable_irq_nosync(irq)' in code_only
assert 'IRQF_NO_AUTOEN' in code_only
assert 'IRQF_TRIGGER_HIGH | IRQF_NO_AUTOEN' in code_only
assert 'PD10_VDEC_INT_ACK' in code_only and 'PD10_VDEC_INT_STA' in code_only
assert 'PD10_VENC_INT_ACK_BIT' in code_only
assert 'PD10_M4U_INT_CLR_BIT' in code_only
assert 'PD10_JPG_DEC_INT_STA' in code_only and 'PD10_JPG_DEC_TRIG' in code_only
assert 'pd10_vcodec_selftest_jpeg_hw' in code_only and 'pd10_vcodec_selftest_m4u_pt' in code_only
assert 'misc_register(&v->misc)' in code_only and 'misc_deregister(&v->misc)' in code_only
assert 'pd10_vcodec_release' in code_only and 'pd10_vcodec_mmap' in code_only
assert 'PD10_VCODEC_IOCTL_REG_RW' in code_only and 'PD10_VCODEC_IOCTL_JPEG_DEC' in code_only
assert 'PD10_VCODEC_IOCTL_CACHE_SYNC' in code_only and 'pd10_vcodec_selftest_fhd_buf' in code_only
assert 'PD10_VDEC_MAX_POOL_BYTES' in code_only
assert 'devm_platform_ioremap_resource_byname(pdev, "vdec")' in code_only
assert 'devm_platform_ioremap_resource_byname(pdev, "venc")' in code_only
assert 'platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-larb0")' in code_only
assert 'platform_get_resource_byname(pdev, IORESOURCE_MEM, "jpeg-codec")' in code_only
assert 'clk_bulk_prepare_enable(' in code_only and 'clk_bulk_disable_unprepare(' in code_only

# Verify active build/packaging/init wiring points to pd10-vcodec-drv (Stage 4 promotion).
assert 'obj-m += pd10-vcodec-drv.o' in (P / 'Makefile').read_text(encoding='utf-8')
assert "'pd10-vcodec-drv'" in (PAYLOAD / 'prepare.py').read_text(encoding='utf-8')
assert 'lab_load pd10-vcodec-drv' in (PAYLOAD / 'init').read_text(encoding='utf-8')
assert 'pd10-vcodec-drv' in (PAYLOAD / 'rebuild.sh').read_text(encoding='utf-8')

# Verify clk-mt6575-pd10.c exports all Vcodec, LARB2, LARB0, and JPEG clocks cleanly.
clk_src = (P / 'clk-mt6575-pd10.c').read_text(encoding='utf-8')
m_ids = re.search(r'static const unsigned int ids\[\]=\{([^}]+)\};', clk_src)
m_names = re.search(r'static const char \* const names\[\]=\{([^}]+)\};', clk_src)
m_g = re.search(r'struct pd10_gate g\[(\d+)\];', clk_src)
assert m_ids and m_names and m_g
ids = [x.strip() for x in m_ids.group(1).split(',')]
names = [x.strip() for x in m_names.group(1).split(',')]
assert len(ids) == len(names) == int(m_g.group(1)), (len(ids), len(names), m_g.group(1))
for cid in ('64', '65', '66', '67', '68', '69', '70', '72', '134', '136', '120', '123', '124'):
    assert cid in ids, f'Missing Vcodec/LARB0/LARB2/JPEG clock id {cid}'

# Verify actual #ifdef PD10_VCODEC_PROBE preprocessing in unified.dts.
with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    (tmp / 'pd10-home.dts').write_text('/* stub for isolated unified.dts cpp check */\n')
    cc = os.environ.get('CC', 'cc')
    dts = PAYLOAD / 'unified.dts'
    off = subprocess.check_output(
        [cc, '-E', '-P', '-nostdinc', '-I', str(tmp), '-undef', '-D__DTS__', '-x', 'assembler-with-cpp', str(dts)],
        text=True,
    )
    assert 'yecon,pd10-vcodec-probe' not in off and 'yecon,pd10-vcodec-drv' not in off, 'Vcodec node leaked into default DT'
    on = subprocess.check_output(
        [cc, '-E', '-P', '-DPD10_VCODEC_PROBE=1', '-nostdinc', '-I', str(tmp), '-undef', '-D__DTS__', '-x', 'assembler-with-cpp', str(dts)],
        text=True,
    )
    assert on.count('yecon,pd10-vcodec-drv') == 1, 'Vcodec driver compat missing when PD10_VCODEC_PROBE=1'
    assert on.count('yecon,pd10-vcodec-probe') == 1, 'Vcodec probe compat missing when PD10_VCODEC_PROBE=1'
    assert 'reg = <0xc2084000 0x1000>, <0xc2085000 0x1000>, <0xc2083000 0x1000>, <0xc2081000 0x1000>, <0xc208e000 0x1000>, <0xc209b000 0x1000>, <0xc0008000 0x1000>;' in on
    assert 'clocks = <&pd10_clk 64>, <&pd10_clk 65>, <&pd10_clk 66>, <&pd10_clk 162>, <&pd10_clk 68>, <&pd10_clk 69>, <&pd10_clk 134>, <&pd10_clk 120>, <&pd10_clk 123>, <&pd10_clk 124>, <&pd10_clk 72>, <&pd10_clk 136>;' in on
    assert 'interrupts = <0 81 8>, <0 82 8>, <0 79 4>, <0 16 8>;' in on

print('PASS: Vcodec Stage-3c/4/5 active driver safety invariants, build/DT wiring, and clock table alignment verified')
