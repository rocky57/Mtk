#!/usr/bin/env python3
import os, re, subprocess, tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
PAYLOAD = P.parent

probe_src = (P / 'pd10-vcodec-probe.c').read_text(encoding='utf-8')
code_only = re.sub(r'/\*.*?\*/|//[^\n]*', '', probe_src, flags=re.S)
# Stage-2b probe MUST remain strictly MMIO read-only (zero writel/writew/writeb),
# guard IRQ polarity checks with disable_irq_nosync() + free_irq(), expose /dev/pd10-vcodec
# with per-fd cleanup in release(), and never touch shared LARB3.
for bad in ('writel(', 'writew(', 'writeb(', 'LARB3', '0xc20c1000'):
    assert bad not in code_only, f'Stage-2b Vcodec probe must be MMIO read-only & LARB3-free: found {bad}'
assert 'disable_irq_nosync(irq)' in code_only
assert 'free_irq(s->vdec_irq, s)' in code_only and 'free_irq(s->venc_irq, s)' in code_only
assert 'free_irq(s->m4u_irq, s)' in code_only and 'free_irq(s->jpeg_irq, s)' in code_only
assert 'IRQF_TRIGGER_HIGH' in code_only
assert 'pd10_vcodec_selftest_m4u_pt' in code_only and 'pd10_vcodec_selftest_jpeg_parse' in code_only
assert 'misc_register(&s->misc)' in code_only and 'misc_deregister(&s->misc)' in code_only
assert 'pd10_vcodec_release' in code_only
assert 'devm_platform_ioremap_resource_byname(pdev, "vdec")' in code_only
assert 'devm_platform_ioremap_resource_byname(pdev, "venc")' in code_only
assert 'devm_ioremap(dev, larb2_res->start, resource_size(larb2_res))' in code_only
assert 'clk_bulk_prepare_enable(' in code_only and 'clk_bulk_disable_unprepare(' in code_only

# Verify clk-mt6575-pd10.c exports stock Vcodec clock 64 (MM10_VBUF) + 65/66/67..70/134 cleanly.
clk_src = (P / 'clk-mt6575-pd10.c').read_text(encoding='utf-8')
m_ids = re.search(r'static const unsigned int ids\[\]=\{([^}]+)\};', clk_src)
m_names = re.search(r'static const char \* const names\[\]=\{([^}]+)\};', clk_src)
m_g = re.search(r'struct pd10_gate g\[(\d+)\];', clk_src)
assert m_ids and m_names and m_g
ids = [x.strip() for x in m_ids.group(1).split(',')]
names = [x.strip() for x in m_names.group(1).split(',')]
assert len(ids) == len(names) == int(m_g.group(1)), (len(ids), len(names), m_g.group(1))
for cid in ('64', '65', '66', '67', '68', '69', '70', '72', '134', '136', '120', '123', '124'):
    assert cid in ids, f'Missing Vcodec/LARB2/JPEG clock id {cid}'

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
    assert 'yecon,pd10-vcodec-probe' not in off, 'Vcodec probe node leaked into default DT'
    on = subprocess.check_output(
        [cc, '-E', '-P', '-DPD10_VCODEC_PROBE=1', '-nostdinc', '-I', str(tmp), '-undef', '-D__DTS__', '-x', 'assembler-with-cpp', str(dts)],
        text=True,
    )
    assert on.count('yecon,pd10-vcodec-probe') == 1, 'Vcodec probe node missing when PD10_VCODEC_PROBE=1'
    assert 'reg = <0xc2084000 0x1000>, <0xc2085000 0x1000>, <0xc2083000 0x1000>, <0xc2081000 0x1000>, <0xc208e000 0x1000>, <0xc209b000 0x1000>;' in on
    assert 'clocks = <&pd10_clk 64>, <&pd10_clk 65>, <&pd10_clk 66>, <&pd10_clk 162>, <&pd10_clk 68>, <&pd10_clk 69>, <&pd10_clk 134>, <&pd10_clk 120>, <&pd10_clk 123>, <&pd10_clk 124>, <&pd10_clk 72>, <&pd10_clk 136>;' in on
    assert 'interrupts = <0 81 8>, <0 82 8>, <0 79 4>, <0 16 8>;' in on

print('PASS: Vcodec Stage-3b read-only MMIO/M4U/JPEG/IRQ probe, /dev/pd10-vcodec UAPI wiring, clock table alignment, and unified.dts opt-in preprocessing')
